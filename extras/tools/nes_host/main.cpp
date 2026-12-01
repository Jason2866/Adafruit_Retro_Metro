// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// NES host harness: src/machines/nes (nofrendo via rm_nes) run headless on a
// computer, through the same ROM loader and video scaler as the board.
//
//   nes_host <rom (.nes or .zip)> [options]
//     --frames N            frames to run (default 600 = 10 s)
//     --input "start@120:6,right@200:90,a@260:8"
//                           hold buttons from frame F for D frames
//                           (a b select start up down left right; "+" joins: right+a@300:20)
//     --shot F:file.png     the 1280x720 screen after frame F (repeatable)
//     --wav file.wav        the audio
//     --record file.mp4     60 fps video of the screen, with sound (needs ffmpeg)
//     --aspect original|pixelperfect|stretch   --smooth   --nocrop
//     --save file.sav       battery save path (read at start, written at end)
//     --state-test          save a state at frame 400, play on to 600, load it,
//                           replay 400-600 with the same input: the pictures must
//                           match (exit 1 if not)
//   Prints the mapper, frame time and audio stats.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <chrono>
#include <string>
#include <vector>

#include "machines/nes/rm_nes.h"
#include "miniz.h"
#include "rom/rm_rom_loader.h"
#include "video/rm_video_scale.h"

static const uint32_t RATE = 32000;

struct Hold {
  uint8_t bits;
  int from, len;
};

static uint8_t button_bits(const std::string &names) {
  uint8_t b = 0;
  size_t p = 0;
  while (p <= names.size()) {
    size_t q = names.find('+', p);
    std::string n = names.substr(p, q == std::string::npos ? std::string::npos : q - p);
    if (n == "a") b |= NES_BTN_A;
    else if (n == "b") b |= NES_BTN_B;
    else if (n == "select") b |= NES_BTN_SELECT;
    else if (n == "start") b |= NES_BTN_START;
    else if (n == "up") b |= NES_BTN_UP;
    else if (n == "down") b |= NES_BTN_DOWN;
    else if (n == "left") b |= NES_BTN_LEFT;
    else if (n == "right") b |= NES_BTN_RIGHT;
    else fprintf(stderr, "unknown button \"%s\"\n", n.c_str());
    if (q == std::string::npos) break;
    p = q + 1;
  }
  return b;
}

static std::vector<Hold> parse_input(const std::string &s) {
  std::vector<Hold> v;
  size_t p = 0;
  while (p < s.size()) {
    size_t c = s.find(',', p);
    std::string item = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
    size_t at = item.find('@'), colon = item.find(':');
    if (at != std::string::npos) {
      Hold h{button_bits(item.substr(0, at)), atoi(item.c_str() + at + 1),
             colon == std::string::npos ? 1 : atoi(item.c_str() + colon + 1)};
      v.push_back(h);
    }
    if (c == std::string::npos) break;
    p = c + 1;
  }
  return v;
}

static void to_rgb(const std::vector<uint16_t> &screen, std::vector<uint8_t> &rgb) {
  rgb.resize(screen.size() * 3);
  for (size_t i = 0; i < screen.size(); i++) {
    uint16_t p = screen[i];
    int r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
    rgb[i * 3] = (uint8_t)((r << 3) | (r >> 2));
    rgb[i * 3 + 1] = (uint8_t)((g << 2) | (g >> 4));
    rgb[i * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
  }
}

static void write_png(const std::string &file, const std::vector<uint16_t> &screen) {
  std::vector<uint8_t> rgb;
  to_rgb(screen, rgb);
  size_t len = 0;
  void *png = tdefl_write_image_to_png_file_in_memory_ex(rgb.data(), RM_SCREEN_W, RM_SCREEN_H, 3, &len, 6, MZ_FALSE);
  if (FILE *f = fopen(file.c_str(), "wb")) {
    fwrite(png, 1, len, f);
    fclose(f);
  }
  mz_free(png);
  printf("shot: %s\n", file.c_str());
}

static void write_wav(const std::string &file, const std::vector<int16_t> &s) {
  FILE *f = fopen(file.c_str(), "wb");
  if (!f) return;
  uint32_t data = (uint32_t)(s.size() * 2), riff = 36 + data, rate = RATE, byte_rate = RATE * 2;
  uint16_t fmt = 1, ch = 1, align = 2, bits = 16;
  uint32_t fmt_len = 16;
  fwrite("RIFF", 1, 4, f);
  fwrite(&riff, 4, 1, f);
  fwrite("WAVEfmt ", 1, 8, f);
  fwrite(&fmt_len, 4, 1, f);
  fwrite(&fmt, 2, 1, f);
  fwrite(&ch, 2, 1, f);
  fwrite(&rate, 4, 1, f);
  fwrite(&byte_rate, 4, 1, f);
  fwrite(&align, 2, 1, f);
  fwrite(&bits, 2, 1, f);
  fwrite("data", 1, 4, f);
  fwrite(&data, 4, 1, f);
  fwrite(s.data(), 2, s.size(), f);
  fclose(f);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s <rom> [--frames N] [--input ...] [--shot F:file.png] [--wav f] [--record f.mp4] "
                    "[--aspect original|pixelperfect|stretch] [--nocrop] [--save f.sav]\n", argv[0]);
    return 2;
  }
  int frames = 600;
  std::vector<Hold> input;
  std::vector<std::pair<int, std::string>> shots;
  std::string wav, record, save;
  rm_aspect_mode_t aspect = RM_ASPECT_ORIGINAL;
  bool crop = true, state_test = false;
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--frames") frames = atoi(next().c_str());
    else if (a == "--input") input = parse_input(next());
    else if (a == "--shot") {
      std::string v = next();
      size_t c = v.find(':');
      if (c != std::string::npos) shots.push_back({atoi(v.c_str()), v.substr(c + 1)});
    } else if (a == "--wav") wav = next();
    else if (a == "--record") record = next();
    else if (a == "--save") save = next();
    else if (a == "--nocrop") crop = false;
    else if (a == "--state-test") state_test = true;
    else if (a == "--aspect") {
      std::string m = next();
      aspect = m == "pixelperfect" ? RM_ASPECT_PIXEL_PERFECT : m == "stretch" ? RM_ASPECT_STRETCH : RM_ASPECT_ORIGINAL;
    }
  }

  rm_rom_t rom;
  rm_rom_status_t st = rm_rom_load(argv[1], rm_system_by_id("nes"), 4 * 1024 * 1024, &rom);
  if (st != RM_ROM_OK) {
    fprintf(stderr, "%s: %s\n", argv[1], rm_rom_status_str(st));
    return 1;
  }
  char err[128];
  if (!rm_nes_start(rom.data, rom.size, RATE, save.empty() ? nullptr : save.c_str(), err, sizeof(err))) {
    fprintf(stderr, "%s: %s\n", rom.name, err);
    return 1;
  }
  printf("%s: %zu KB, CRC %08X, mapper %s%s\n", rom.name, rom.size / 1024, (unsigned)rom.crc32, rm_nes_mapper(),
         rm_nes_has_battery() ? ", battery save" : "");

  if (state_test) {
    auto pad_at = [&](int f) {
      uint8_t pad = 0;
      for (const Hold &h : input)
        if (f >= h.from && f < h.from + h.len) pad |= h.bits;
      return pad;
    };
    auto frame_crc = []() { return rm_crc32(0, rm_nes_frame(), NES_LCD_W * NES_LCD_H * 2); };
    static int16_t ab[NES_APU_MAX_SAMPLES];
    std::string state = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/nes_state_test.snss";
    for (int f = 0; f < 400; f++) {
      rm_nes_set_pad(pad_at(f));
      rm_nes_run_frame();
      rm_nes_audio(ab, NES_APU_MAX_SAMPLES);
    }
    bool saved = rm_nes_state_save(state.c_str());
    std::vector<uint32_t> first;
    std::vector<uint16_t> last_a;
    for (int f = 400; f < 600; f++) {
      rm_nes_set_pad(pad_at(f));
      rm_nes_run_frame();
      rm_nes_audio(ab, NES_APU_MAX_SAMPLES);
      first.push_back(frame_crc());
    }
    last_a.assign(rm_nes_frame(), rm_nes_frame() + NES_LCD_W * NES_LCD_H);
    bool loaded = rm_nes_state_load(state.c_str());
    int same = 0, firstdiff = -1;
    for (int f = 400; f < 600; f++) {
      rm_nes_set_pad(pad_at(f));
      rm_nes_run_frame();
      rm_nes_audio(ab, NES_APU_MAX_SAMPLES);
      if (frame_crc() == first[f - 400]) same++;
      else if (firstdiff < 0) firstdiff = f;
    }
    struct stat st;
    long size = stat(state.c_str(), &st) == 0 ? (long)st.st_size : -1;
    int diff_px = 0;
    for (int i = 0; i < NES_LCD_W * NES_LCD_H; i++) diff_px += last_a[i] != rm_nes_frame()[i];
    if (!shots.empty()) {  // --shot F:prefix -> prefix_uninterrupted.png / prefix_after_load.png
      rm_video_rect_t r1;
      rm_video_fit(rm_video_system_format("nes"), aspect, crop, RM_SCREEN_W, RM_SCREEN_H, &r1);
      std::vector<uint16_t> sc((size_t)RM_SCREEN_W * RM_SCREEN_H, 0);
      rm_video_blit_rgb565(last_a.data(), NES_LCD_W, sc.data(), RM_SCREEN_W, &r1);
      write_png(shots[0].second + "_uninterrupted.png", sc);
      rm_video_blit_rgb565(rm_nes_frame(), NES_LCD_W, sc.data(), RM_SCREEN_W, &r1);
      write_png(shots[0].second + "_after_load.png", sc);
    }
    printf("state test: saved %s (%ld bytes), loaded %s, replay matched %d/200 frames, last frame %d px differ%s\n",
           saved ? "ok" : "FAILED", size, loaded ? "ok" : "FAILED", same, diff_px, firstdiff >= 0 ? "" : " -- PASS");
    if (firstdiff >= 0) printf("  first different frame: %d\n", firstdiff);
    remove(state.c_str());
    rm_nes_stop();
    rm_rom_free(&rom);
    return saved && loaded && firstdiff < 0 ? 0 : 1;
  }

  rm_video_rect_t rect;
  rm_video_fit(rm_video_system_format("nes"), aspect, crop, RM_SCREEN_W, RM_SCREEN_H, &rect);
  std::vector<uint16_t> screen((size_t)RM_SCREEN_W * RM_SCREEN_H, 0);
  std::vector<int16_t> audio;
  static int16_t buf[NES_APU_MAX_SAMPLES];

  FILE *video = nullptr;
  std::string vtmp = record + ".video.mp4", atmp = record + ".audio.wav";
  if (!record.empty()) {
    std::string cmd = "ffmpeg -v error -y -f rawvideo -pix_fmt rgb24 -s 1280x720 -r 60.0988 -i - "
                      "-c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p '" + vtmp + "'";
    video = popen(cmd.c_str(), "w");
  }

  double emu_ms = 0, worst = 0;
  std::vector<uint8_t> rgb;
  for (int f = 0; f < frames; f++) {
    uint8_t pad = 0;
    for (const Hold &h : input)
      if (f >= h.from && f < h.from + h.len) pad |= h.bits;
    rm_nes_set_pad(pad);
    auto t0 = std::chrono::steady_clock::now();
    rm_nes_run_frame();
    uint32_t n = rm_nes_audio(buf, NES_APU_MAX_SAMPLES);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    emu_ms += ms;
    if (ms > worst) worst = ms;
    audio.insert(audio.end(), buf, buf + n);
    bool need_screen = video;
    for (auto &s : shots) need_screen |= s.first == f;
    if (need_screen) {
      rm_video_blit_rgb565(rm_nes_frame(), NES_LCD_W, screen.data(), RM_SCREEN_W, &rect);
      for (auto &s : shots)
        if (s.first == f) write_png(s.second, screen);
      if (video) {
        to_rgb(screen, rgb);
        fwrite(rgb.data(), 1, rgb.size(), video);
      }
    }
  }
  printf("%d frames: %.3f ms/frame average, %.3f worst (on this computer; a frame lasts %.2f ms)\n", frames,
         emu_ms / frames, worst, 1000.0 / RM_NES_FPS);
  int peak = 0;
  for (int16_t s : audio) peak = abs(s) > peak ? abs(s) : peak;
  printf("audio: %zu samples (%.2f s at %u Hz), peak %d\n", audio.size(), audio.size() / (double)RATE, RATE, peak);
  if (!wav.empty()) write_wav(wav, audio);
  if (video) {
    pclose(video);
    write_wav(atmp, audio);
    std::string mux = "ffmpeg -v error -y -i '" + vtmp + "' -i '" + atmp + "' -c:v copy -c:a aac -b:a 128k -shortest '" +
                      record + "' && rm -f '" + vtmp + "' '" + atmp + "'";
    if (system(mux.c_str()) == 0) printf("recorded: %s\n", record.c_str());
  }
  if (rm_nes_has_battery()) printf("save: %s\n", rm_nes_save() ? "written" : "unchanged");
  rm_nes_stop();
  rm_rom_free(&rom);
  return 0;
}
