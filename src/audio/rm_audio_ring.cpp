// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_audio_ring.h.
//
// Indices run freely (uint32 wraparound) and are masked into the ring.
// `head` is written only by the producer and `tail` only by the consumer;
// each publishes with a release store and reads the other's with an acquire
// load, which is what keeps the samples and the indices in order between the
// P4's two cores (volatile alone doesn't).
//
// Restart without a lock: the producer records where the old audio ends
// (drop_pos, then bumps drop_seq), writes the silence after it, and only then
// moves head. The consumer, at its next pull, sees the new drop_seq and jumps
// its tail to drop_pos. Until it does, the producer measures the level from
// drop_pos (its "floor"), so the stale audio doesn't make it drop samples.

#include "audio/rm_audio_ring.h"
#include "audio/rm_audio_ui.h"

#include <string.h>

#include <atomic>

namespace {

const uint32_t MASK = RM_AUDIO_RING_SIZE - 1u;
const uint32_t DEADBAND = 128u;     // no correction within this of the target
const uint32_t MAX_CORRECTION = 3u; // samples a frame, at most

int16_t g_ring[RM_AUDIO_RING_SIZE];
std::atomic<uint32_t> g_head{0}, g_tail{0};
std::atomic<uint32_t> g_drop_pos{0}, g_drop_seq{0};
std::atomic<bool> g_paused{false};
std::atomic<uint32_t> g_target{RM_AUDIO_RING_TARGET_DEFAULT};
std::atomic<uint32_t> g_volume{RM_AUDIO_VOLUME_FULL};

// Producer-only.
uint32_t g_floor;        // level is measured from max(tail, floor)...
bool g_floor_active;     // ...until the consumer has reached it (then cleared: the signed compare
                         // would be wrong again 2^31 samples, ~18 hours, later)
// Atomic: take_stats reads and clears them from another task.
std::atomic<uint32_t> g_produced{0}, g_overruns{0}, g_dropped{0}, g_repeated{0};
int16_t g_frame[RM_AUDIO_RING_MAX_FRAME + MAX_CORRECTION];

// Consumer-only state, and its counters (read and cleared by take_stats).
uint32_t g_seen_seq;
std::atomic<uint32_t> g_underruns{0}, g_consumed{0}, g_min_depth{0xFFFFFFFFu};

// The level as the producer sees it.
uint32_t producer_depth(uint32_t head) {
  uint32_t tail = g_tail.load(std::memory_order_acquire);
  if (g_floor_active) {
    if ((int32_t)(g_floor - tail) > 0) tail = g_floor;  // a restart the consumer hasn't applied yet
    else g_floor_active = false;
  }
  return head - tail;
}

// Free slots: measured from where the consumer has really read to (acquire:
// its reads of those slots are done), never from the restart floor. Writing
// past this would overwrite audio the consumer may be reading right now,
// even if it's about to be skipped.
uint32_t room(uint32_t head) { return RM_AUDIO_RING_SIZE - (head - g_tail.load(std::memory_order_acquire)); }

// Writes `n` silent samples at head (as many as fit) and publishes them.
void prefill(uint32_t n) {
  uint32_t head = g_head.load(std::memory_order_relaxed);
  uint32_t free = room(head);
  if (n > free) n = free;
  for (uint32_t i = 0; i < n; i++) g_ring[(head + i) & MASK] = 0;
  g_head.store(head + n, std::memory_order_release);
}

}  // namespace

void rm_audio_ring_init(uint32_t target) {
  if (target > RM_AUDIO_RING_SIZE / 2) target = RM_AUDIO_RING_SIZE / 2;
  memset(g_ring, 0, sizeof(g_ring));
  g_head.store(0);
  g_tail.store(0);
  g_drop_pos.store(0);
  g_drop_seq.store(0);
  g_seen_seq = 0;
  g_floor = 0;
  g_floor_active = false;
  g_target.store(target);
  g_volume.store(RM_AUDIO_VOLUME_FULL);
  g_paused.store(false);
  g_produced.store(0, std::memory_order_relaxed);
  g_overruns.store(0, std::memory_order_relaxed);
  g_dropped.store(0, std::memory_order_relaxed);
  g_repeated.store(0, std::memory_order_relaxed);
  g_underruns.store(0);
  g_consumed.store(0);
  g_min_depth.store(0xFFFFFFFFu);
  prefill(target);
}

void rm_audio_ring_set_target(uint32_t samples) {
  if (samples > RM_AUDIO_RING_SIZE / 2) samples = RM_AUDIO_RING_SIZE / 2;
  g_target.store(samples);
}

uint32_t rm_audio_ring_target(void) { return g_target.load(); }

void rm_audio_ring_set_volume(uint32_t volume) {
  g_volume.store(volume > RM_AUDIO_VOLUME_FULL ? RM_AUDIO_VOLUME_FULL : volume);
}

uint32_t rm_audio_ring_volume_for_percent(int percent) {
  if (percent <= 0) return 0;
  if (percent >= 100) return RM_AUDIO_VOLUME_FULL;
  return (uint32_t)(percent * percent * RM_AUDIO_VOLUME_FULL / 10000);
}

void rm_audio_ring_push(const int16_t *samples, uint32_t n) {
  if (n > RM_AUDIO_RING_MAX_FRAME) n = RM_AUDIO_RING_MAX_FRAME;
  // Volume here, once a frame, never in the consumer.
  uint32_t vol = g_volume.load(std::memory_order_relaxed);
  if (vol >= RM_AUDIO_VOLUME_FULL) {
    memcpy(g_frame, samples, n * sizeof(int16_t));
  } else {
    for (uint32_t i = 0; i < n; i++) g_frame[i] = (int16_t)((int32_t)samples[i] * (int32_t)vol / (int32_t)RM_AUDIO_VOLUME_FULL);
  }

  // Nudge the level toward the target, by at most MAX_CORRECTION, stepped by
  // how far off it is.
  uint32_t head = g_head.load(std::memory_order_relaxed);
  uint32_t depth = producer_depth(head), target = g_target.load(std::memory_order_relaxed);
  if (depth > target + DEADBAND) {
    uint32_t k = (depth - target) / DEADBAND;
    if (k > MAX_CORRECTION) k = MAX_CORRECTION;
    if (k > n) k = n;
    n -= k;
    g_dropped.fetch_add(k, std::memory_order_relaxed);
  } else if (depth + DEADBAND < target && n > 0) {
    uint32_t k = (target - depth) / DEADBAND;
    if (k > MAX_CORRECTION) k = MAX_CORRECTION;
    for (uint32_t i = 0; i < k; i++, n++) g_frame[n] = g_frame[n - 1];
    g_repeated.fetch_add(k, std::memory_order_relaxed);
  }

  uint32_t free = room(head);
  uint32_t i = 0;
  for (; i < n && i < free; i++) g_ring[(head + i) & MASK] = g_frame[i];
  head += i;
  g_overruns.fetch_add(n - i, std::memory_order_relaxed);
  g_produced.fetch_add(i, std::memory_order_relaxed);
  g_head.store(head, std::memory_order_release);
}

void rm_audio_ring_pause(void) { g_paused.store(true, std::memory_order_release); }

void rm_audio_ring_restart(void) {
  uint32_t head = g_head.load(std::memory_order_relaxed);
  g_floor = head;
  g_floor_active = true;
  g_drop_pos.store(head, std::memory_order_relaxed);
  g_drop_seq.fetch_add(1, std::memory_order_release);  // publishes drop_pos
  prefill(g_target.load(std::memory_order_relaxed));
  g_paused.store(false, std::memory_order_release);
}

uint32_t rm_audio_ring_pull(int16_t *out, uint32_t n) {
  uint32_t tail = g_tail.load(std::memory_order_relaxed);
  uint32_t seq = g_drop_seq.load(std::memory_order_acquire);
  if (seq != g_seen_seq) {  // a restart: skip the old audio
    uint32_t pos = g_drop_pos.load(std::memory_order_relaxed);
    if ((int32_t)(pos - tail) > 0) tail = pos;
    g_seen_seq = seq;
    g_tail.store(tail, std::memory_order_release);
  }
  if (g_paused.load(std::memory_order_acquire)) {
    memset(out, 0, n * sizeof(int16_t));
    rm_audio_ui_mix(out, n);  // interface sounds play over a paused game too
    return 0;
  }
  uint32_t head = g_head.load(std::memory_order_acquire);
  uint32_t depth = head - tail;
  if (depth < g_min_depth.load(std::memory_order_relaxed)) g_min_depth.store(depth, std::memory_order_relaxed);
  uint32_t take = depth < n ? depth : n;
  for (uint32_t i = 0; i < take; i++) out[i] = g_ring[(tail + i) & MASK];
  if (take < n) {
    memset(out + take, 0, (n - take) * sizeof(int16_t));
    g_underruns.fetch_add(n - take, std::memory_order_relaxed);
  }
  g_consumed.fetch_add(take, std::memory_order_relaxed);
  g_tail.store(tail + take, std::memory_order_release);
  rm_audio_ui_mix(out, n);
  return take;
}

uint32_t rm_audio_ring_depth(void) {
  return g_head.load(std::memory_order_acquire) - g_tail.load(std::memory_order_acquire);
}

void rm_audio_ring_take_stats(rm_audio_ring_stats_t *out) {
  out->underruns = g_underruns.exchange(0);
  out->consumed = g_consumed.exchange(0);
  uint32_t m = g_min_depth.exchange(0xFFFFFFFFu);
  out->min_depth = m == 0xFFFFFFFFu ? 0 : m;
  out->depth = rm_audio_ring_depth();
  out->overruns = g_overruns.exchange(0);
  out->produced = g_produced.exchange(0);
  out->dropped = g_dropped.exchange(0);
  out->repeated = g_repeated.exchange(0);
}
