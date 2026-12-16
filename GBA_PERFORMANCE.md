# GBA (mGBA) performance on ESP32-P4 — findings and recommendations

Work done on branch `profiler_gba`. Test game: *Spyro: Season of Ice* (GBA,
SD-streamed, real BIOS) on the Retro Metro ESP32-P4.

## Summary of changes

### Kept (performance fixes)

- **Presentation-aligned frame skipping** (`src/game/rm_game.cpp`,
  `src/machines/gba/core/src/gba/core.c`, `src/machines/gba/rm_gba.cpp`)
  - `rm_game_tick()` already knew which emulated frame would be presented
    (the last one of each tick batch), but `opts.frameskip` is a
    render-every-Nth rate whose phase drifts — it rasterized roughly half of
    all frames, including catch-up frames that are never shown.
  - New `GBACoreSkipFrameDraw(core, skip)` sets `GBAVideo.frameskipCounter`
    directly for exactly the next frame; `gba_skip_video()` calls it instead
    of toggling `opts.frameskip`. Only presented frames are rasterized now
    (`rendered ≈ shown` was confirmed in logs before the profiler was
    removed).
- **DMA fast path** (`src/machines/gba/core/src/gba/dma.c`)
  - `GBADMAService()` runs once per transferred unit (every 2/4 bytes) and its
    tail re-scanned all 4 channels plus called `GBADMAUpdate()` (another
    4-channel rescan + timing deschedule/schedule) — thousands of times per
    frame on FIFO-heavy games.
  - When the serving channel still has units queued and no other channel is
    pending, `dmaEvent` is now rescheduled directly at `info->when`, skipping
    both scans. Measured: the per-unit tail (`upd`) dropped from ~3–4.6% to
    ~1.9–2.7% of core work; total DMA share ~8–11% → ~6.4–9.3%.
- **Frame-pacing diagnostics** (`rm_game_frame_stats()` in
  `src/game/rm_game.{h,cpp}`, logged in `RetroMetro/main.cpp`)
  - `game:` log line now reports catch-up frames, presenter skips, pacing
    skips, and game-task run/idle time. Two integer counters per tick — no
    timers, no measurable cost.

### Removed again (cycle profiler)

A full cycle-count profiler (`gba_prof.h/.c`, `GBA_PROF_*` buckets) was built
and used for the measurements below, then **removed completely** because the
instrumentation (~6 `mcycle` CSR reads per emulated instruction plus timed
interpreter variants) cost ~15–25% and disturbed audio. All of it is gone:
buckets, timed `ARMStep`/`ThumbStep` variants, memory-access wrapper layer,
per-event timers, fetch-path counters, the in-game "GBA profiler" menu row,
and the L+R+X+Y button combo. Verified: no `gba_prof` symbols remain in
`firmware.elf`.

## Profiling findings (measured with the profiler, now removed)

Steady state, Spyro, profiler ON (numbers inflated ~15–25% by instrumentation
themselves — true shares are somewhat lower, especially fetch/dispatch):

| bucket | ~share of core work | notes |
|---|---|---|
| handlers | ~26–28% | interpreter instruction bodies — the biggest single cost |
| events | ~27–31% | timers/DMA/video/audio event pump |
| ├ audio | ~5–6% | sample event + `audio_post_buffer` |
| ├ render | ~9–12% | software scanline drawing (already minimized) |
| ├ dma | ~6–9% | after fast path; was ~8–11% |
| └ other | ~5% | timers, SIO, `mTimingTick` overhead |
| fetch | ~15–17% | prefetch bookkeeping + checks + the load itself |
| ├ prefetch-load | ~7–8% | the actual `LOAD_32`/`LOAD_16` |
| dispatch | ~6–8% | PC/prefetch advance, condition check, decode lookup |
| mem | ~12–14% | data load/store/multiple accesses |

Other measured facts:

- **Emulated ≈ 15–23 fps, shown ≈ 7–10 fps.** The gap is pacing: the task is
  CPU-saturated (~10 s run / ~0.1 s idle per 10 s log interval), chronically
  ~300+ pacing skips per interval, so it never reaches the 60 fps the GBA
  needs. Catch-up runs extra frames per tick but they aren't presented.
- **Every instruction fetch is a PSRAM read.** EWRAM (256 KiB) and the ROM
  cache pages both live in SPIRAM; ~60% of fetches are non-ROM (code copied
  to WRAM — Spyro keeps a lot there). `prefetch-load` ≈ 24 host cycles/load,
  i.e. PSRAM-with-cache-hit latency, not a pathological path.
- **ROM-cache remap path is dead**: ~330 fetch-region remaps/frame
  (~0.1–0.3 ms) — branches re-resolve via `ARMWritePC → setActiveRegion`,
  sequential crossings are rare. Not worth optimizing.
- **DMA volume**: ~2000–3500 `GBADMAService` units/frame, dominated by
  channel 3 (~1200–2900, likely audio FIFO), ch0 ~300–600, ch1 ~55, ch2 0.
- **`mem` bucket is mostly PSRAM-backed WRAM traffic** plus ROM-cache fills
  when they occur (`romfill` ≈ 0% in steady state — the SD→PSRAM page cache
  works).

## Where the bottlenecks are

1. **The interpreter itself** — handlers + fetch + dispatch + mem ≈ 60–70% of
   core work is the mGBA ARM/Thumb interpreter loop. On a 360 MHz ESP32-P4
   this caps emulation around ~20–25 GBA fps for this game. **Only a JIT /
   dynamic recompiler meaningfully attacks this** — the same conclusion mGBA
   reached upstream (its dynarec is ARM-host only; a RISC-V dynarec would be
   a large project).
2. **Event pump overhead** — ~28–31%, of which render ~10% is already near
   minimal (only presented frames rasterize), audio ~6%, DMA ~7% (post-fix),
   and ~5% "other" is `mTimingTick` + timer bookkeeping per event.
3. **PSRAM latency on fetches and WRAM accesses** — every instruction fetch
   and most data accesses go through SPIRAM. Mitigations are bounded by the
   ~118 KiB of free internal RAM: a small hot-code mirror (e.g. cache the
   currently executing 8–16 KiB region in DIRAM and remap `activeRegion`)
   could cut fetch latency, but WRAM-resident code (60% of fetches) would
   need the mirror to follow execution — complexity vs. payoff is dubious.
4. **Pacing, not just speed** — even at the current ~20 emulated fps the
   shown rate (~8) suffers because the task never catches up. The skips are
   a symptom of being ~3× too slow for 60 fps, not a bug.

## What should be optimized (priority order)

1. **Accept the interpreter ceiling or pursue a JIT.** Nothing short of a
   dynarec gets Spyro-class GBA games to full speed. If 8–10 shown fps is
   tolerable for the target use, stop here — the remaining wins are small.
2. **Audio event cost (~6%)**: `_sample` runs at the audio rate and does
   mixing + resampling in `audio_post_buffer`. Batching or cheaper
   resampling (the current per-sample linear interp in C) is a candidate,
   but it's already a small slice.
3. **`mTiming` event overhead (~5% "other" + parts of dma/audio)**: the
   timing wheel is generic; a GBA-specific fast path for the hottest events
   (audio sample, DMA, Hblank/Vblank) could shave a few percent.
4. **Render (~10%)**: already reduced to presented frames only. Further
   gains need a cheaper scanline path (e.g. dirty-rectangle tracking,
   skipping fully-covered scanlines) — moderate effort, small payoff since
   only ~1 in 3 emulated frames renders anyway.
5. **Fetch/dispatch micro-opts (~8–10% recoverable at best)**: fuse the
   window check into `check_pc`, skip `validate` when `activeMask` is known
   good. Worth maybe 1–2 shown fps; do only if pursuing incremental wins.
6. **WRAM placement**: moving hot WRAM regions (or the audio FIFO buffers)
   into internal SRAM is impossible — EWRAM is fixed 256 KiB in SPIRAM by
   the GBA memory map; only a cache/mirror scheme helps, see above.

## Bottom line

The emulator is interpreter-bound on this hardware. The cheap wins are
already taken (presentation-aligned skipping, DMA fast path, ROM page cache).
Remaining realistic upside without a JIT is on the order of 10–20% — enough
to move shown fps from ~8 toward ~10, not to reach 60. If full-speed GBA is
the goal, the project needs a RISC-V dynarec for the mGBA ARM core — a
multi-week effort, and the only path that changes the answer.
