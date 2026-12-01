// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Scaler preview: src/video/rm_video_scale on the computer.
//
//   scaler_preview --test
//       checks rm_video_fit against the targets in retro_metro_plan.md
//       ("Video scaling") for every system and mode; exit 1 on a mismatch
//
//   scaler_preview <out dir> [--frame <system>=<file.rgb>] ...
//       renders every system in every mode as the 1280x720 screen the board
//       would show: <system>_<mode>.png, plus <system>_original_smooth.png.
//       Without --frame, a test pattern: the circle must look round in
//       Original mode (correct aspect), the red bands are overscan (gone
//       when cropped), the corner checkerboard shows uneven pixels. A frame
//       file is raw RGB888 at the system's native size (make one with
//       `magick shot.png -filter point -resize 256x240! rgb:frame.rgb`).

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <map>
#include <string>
#include <vector>

#include "miniz.h"
#include "video/rm_video_scale.h"

static const char *SYSTEMS[] = {"nes", "snes", "pcengine", "megadrive", "mastersystem", "coleco", "atari2600",
                                "gb", "gbc", "gamegear", "gba", "atarilynx", "doom"};
static const char *MODES[] = {"original", "pixelperfect", "stretch"};

static uint16_t rgb565(int r, int g, int b) { return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

// ---- Test --------------------------------------------------------------------

static int run_tests() {
  struct Want { const char *sys; int mode; bool crop; int w, h; };
  // From the plan's table (crop on is the default; NES differs uncropped).
  // Original: whole-number height, aspect-correct width.
  const Want wants[] = {
    {"nes", 0, true, 896, 672},       {"nes", 1, true, 768, 672},      {"nes", 1, false, 768, 720},
    {"nes", 0, false, 960, 720},      {"snes", 0, true, 896, 672},     {"snes", 1, true, 768, 672},
    {"pcengine", 1, true, 768, 672},  {"megadrive", 0, true, 896, 672}, {"megadrive", 1, true, 960, 672},
    {"mastersystem", 0, true, 768, 576}, {"mastersystem", 1, true, 768, 576}, {"coleco", 1, true, 768, 576},
    {"gb", 0, true, 800, 720},        {"gb", 1, true, 800, 720},       {"gbc", 0, true, 800, 720},
    {"gamegear", 1, true, 800, 720},  {"gba", 0, true, 960, 640},     {"gba", 1, true, 960, 640},
    {"atarilynx", 0, true, 1120, 714}, {"atarilynx", 1, true, 1120, 714}, {"doom", 0, true, 800, 600},
    {"coleco", 0, true, 768, 576},    {"atari2600", 0, true, 768, 576}, {"gamegear", 0, true, 800, 720},
    {"doom", 1, true, 960, 600},      {"nes", 2, true, 1280, 720},     {"gba", 2, true, 1280, 720},
  };
  int fails = 0, n = 0;
  for (const Want &w : wants) {
    rm_video_rect_t r;
    rm_video_fit(rm_video_system_format(w.sys), (rm_aspect_mode_t)w.mode, w.crop, RM_SCREEN_W, RM_SCREEN_H, &r);
    n++;
    bool centered = r.dst_x == (RM_SCREEN_W - r.dst_w) / 2 && r.dst_y == (RM_SCREEN_H - r.dst_h) / 2;
    if (r.dst_w != w.w || r.dst_h != w.h || !centered) {
      printf("FAIL %-12s %-12s crop=%d: got %ux%u at %u,%u, want %dx%d centered\n", w.sys, MODES[w.mode], w.crop,
             r.dst_w, r.dst_h, r.dst_x, r.dst_y, w.w, w.h);
      fails++;
    }
  }
  // NES crop removes 8 lines top and bottom.
  rm_video_rect_t r;
  rm_video_fit(rm_video_system_format("nes"), RM_ASPECT_ORIGINAL, true, RM_SCREEN_W, RM_SCREEN_H, &r);
  n++;
  if (r.src_y != 8 || r.src_h != 224) printf("FAIL nes crop: src %u+%u\n", r.src_y, r.src_h), fails++;
  // A mid-game size change (Genesis H32, 256 wide) keeps 4:3.
  rm_video_format_t h32 = *rm_video_system_format("megadrive");
  h32.w = 256;
  rm_video_fit(&h32, RM_ASPECT_ORIGINAL, true, RM_SCREEN_W, RM_SCREEN_H, &r);
  n++;
  if (r.dst_w != 896 || r.dst_h != 672) printf("FAIL megadrive H32: %ux%u\n", r.dst_w, r.dst_h), fails++;
  // Blit: a 2x2 checker scaled 4x lands as 4x4 blocks.
  uint16_t src[4] = {1, 2, 3, 4}, dst[8 * 8] = {0};
  rm_video_rect_t b = {0, 0, 2, 2, 0, 0, 8, 8};
  rm_video_blit_rgb565(src, 2, dst, 8, &b);
  n++;
  if (dst[0] != 1 || dst[3] != 1 || dst[4] != 2 || dst[7] != 2 || dst[4 * 8] != 3 || dst[63] != 4)
    printf("FAIL blit 4x\n"), fails++;
  printf("%d checks, %d failed\n", n, fails);
  return fails ? 1 : 0;
}

// ---- Rendering ------------------------------------------------------------------

// Test pattern at the format's native size (RGB565).
static std::vector<uint16_t> pattern(const rm_video_format_t &f) {
  std::vector<uint16_t> px((size_t)f.w * f.h);
  int vx0 = f.crop_left, vy0 = f.crop_top, vw = f.w - f.crop_left - f.crop_right, vh = f.h - f.crop_top - f.crop_bottom;
  // A circle that is round on screen when the aspect is right: in source
  // pixels, x radius = y radius * (sw / sh) / display aspect.
  double aspect = f.dar_num ? (double)f.dar_num / f.dar_den : (double)vw / vh;
  double ry = vh * 0.36, rx = ry * ((double)vw / vh) / aspect;
  double cx = vx0 + vw / 2.0, cy = vy0 + vh / 2.0;
  for (int y = 0; y < f.h; y++) {
    for (int x = 0; x < f.w; x++) {
      bool overscan = y < vy0 || y >= vy0 + vh || x < vx0 || x >= vx0 + vw;
      uint16_t c = rgb565(24, 20, 60);
      if ((x - vx0) % 16 == 0 || (y - vy0) % 16 == 0) c = rgb565(70, 70, 110);   // grid
      if (x == vx0 || y == vy0 || x == vx0 + vw - 1 || y == vy0 + vh - 1) c = rgb565(255, 255, 255);  // edge
      double d = sqrt(pow((x + 0.5 - cx) / rx, 2) + pow((y + 0.5 - cy) / ry, 2));
      if (d > 0.88 && d < 1.0) c = rgb565(255, 210, 40);                         // ring
      if (d < 0.08) c = rgb565(255, 210, 40);                                    // center dot
      if (x >= vx0 + 4 && x < vx0 + 20 && y >= vy0 + 4 && y < vy0 + 20)
        c = ((x + y) & 1) ? rgb565(255, 255, 255) : rgb565(0, 0, 0);             // 1-px checker
      int bar = y >= vy0 + vh - 14 && y < vy0 + vh - 4 ? (x - vx0) * 7 / vw : -1;   // color bars
      static const int bars[7][3] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0},
                                     {255, 0, 255}, {255, 0, 0}, {0, 0, 255}};
      if (bar >= 0 && bar < 7 && x >= vx0 && x < vx0 + vw) c = rgb565(bars[bar][0], bars[bar][1], bars[bar][2]);
      if (overscan) c = ((x / 4 + y) & 1) ? rgb565(200, 30, 30) : rgb565(120, 10, 10);  // overscan: red stripes
      px[(size_t)y * f.w + x] = c;
    }
  }
  return px;
}

static bool load_rgb(const std::string &path, const rm_video_format_t &f, std::vector<uint16_t> *out) {
  FILE *fp = fopen(path.c_str(), "rb");
  if (!fp) return false;
  std::vector<uint8_t> rgb((size_t)f.w * f.h * 3);
  bool ok = fread(rgb.data(), 1, rgb.size(), fp) == rgb.size();
  fclose(fp);
  if (!ok) return false;
  out->resize((size_t)f.w * f.h);
  for (size_t i = 0; i < out->size(); i++) (*out)[i] = rgb565(rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]);
  return true;
}

// Bilinear version of the blit, to preview "Smooth pixels" (the PPA's own
// filter may differ; this shows the idea).
static void blit_bilinear(const uint16_t *src, int ss, uint16_t *dst, int ds, const rm_video_rect_t &r) {
  auto ch = [](uint16_t p, int c) { return c == 0 ? (p >> 11) << 3 : c == 1 ? ((p >> 5) & 63) << 2 : (p & 31) << 3; };
  for (int y = 0; y < r.dst_h; y++) {
    double sy = (y + 0.5) * r.src_h / r.dst_h - 0.5;
    int y0 = sy < 0 ? 0 : (int)sy, y1 = y0 + 1 < r.src_h ? y0 + 1 : y0;
    double fy = sy - y0 < 0 ? 0 : sy - y0;
    for (int x = 0; x < r.dst_w; x++) {
      double sx = (x + 0.5) * r.src_w / r.dst_w - 0.5;
      int x0 = sx < 0 ? 0 : (int)sx, x1 = x0 + 1 < r.src_w ? x0 + 1 : x0;
      double fx = sx - x0 < 0 ? 0 : sx - x0;
      const uint16_t *row0 = src + (r.src_y + y0) * ss + r.src_x, *row1 = src + (r.src_y + y1) * ss + r.src_x;
      int c[3];
      for (int k = 0; k < 3; k++) {
        double a = ch(row0[x0], k) * (1 - fx) + ch(row0[x1], k) * fx;
        double b = ch(row1[x0], k) * (1 - fx) + ch(row1[x1], k) * fx;
        c[k] = (int)(a * (1 - fy) + b * fy + 0.5);
      }
      dst[(r.dst_y + y) * ds + r.dst_x + x] = rgb565(c[0], c[1], c[2]);
    }
  }
}

static bool write_png(const std::string &file, const std::vector<uint16_t> &screen) {
  std::vector<uint8_t> rgb((size_t)RM_SCREEN_W * RM_SCREEN_H * 3);
  for (size_t i = 0; i < screen.size(); i++) {
    uint16_t p = screen[i];
    int r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
    rgb[i * 3] = (uint8_t)((r << 3) | (r >> 2));
    rgb[i * 3 + 1] = (uint8_t)((g << 2) | (g >> 4));
    rgb[i * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
  }
  size_t len = 0;
  void *png = tdefl_write_image_to_png_file_in_memory_ex(rgb.data(), RM_SCREEN_W, RM_SCREEN_H, 3, &len, 6, MZ_FALSE);
  FILE *f = fopen(file.c_str(), "wb");
  bool ok = png && f && fwrite(png, 1, len, f) == len;
  if (f) fclose(f);
  mz_free(png);
  return ok;
}

static int render(const std::string &out, const std::map<std::string, std::string> &frames) {
  mkdir(out.c_str(), 0755);
  printf("%-13s %-13s %-9s %-11s %s\n", "system", "mode", "source", "screen", "scale x / y");
  for (const char *sys : SYSTEMS) {
    const rm_video_format_t &f = *rm_video_system_format(sys);
    std::vector<uint16_t> src;
    auto it = frames.find(sys);
    if (it == frames.end() || !load_rgb(it->second, f, &src)) src = pattern(f);
    for (int m = 0; m < 3; m++) {
      for (int smooth = 0; smooth < (m == 0 ? 2 : 1); smooth++) {
        rm_video_rect_t r;
        rm_video_fit(&f, (rm_aspect_mode_t)m, true, RM_SCREEN_W, RM_SCREEN_H, &r);
        std::vector<uint16_t> screen((size_t)RM_SCREEN_W * RM_SCREEN_H, 0);
        if (smooth) blit_bilinear(src.data(), f.w, screen.data(), RM_SCREEN_W, r);
        else rm_video_blit_rgb565(src.data(), f.w, screen.data(), RM_SCREEN_W, &r);
        std::string file = out + "/" + sys + "_" + MODES[m] + (smooth ? "_smooth" : "") + ".png";
        if (!write_png(file, screen)) return 1;
        if (!smooth) {
          char s[32], d[32];
          snprintf(s, sizeof(s), "%ux%u", r.src_w, r.src_h);
          snprintf(d, sizeof(d), "%ux%u", r.dst_w, r.dst_h);
          printf("%-13s %-13s %-9s %-11s %.2f / %.2f\n", sys, MODES[m], s, d, (double)r.dst_w / r.src_w,
                 (double)r.dst_h / r.src_h);
        }
      }
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc >= 2 && !strcmp(argv[1], "--test")) return run_tests();
  if (argc < 2) {
    fprintf(stderr, "usage: %s --test | <out dir> [--frame <system>=<file.rgb>]...\n", argv[0]);
    return 2;
  }
  std::map<std::string, std::string> frames;
  for (int i = 2; i + 1 < argc; i += 2) {
    if (strcmp(argv[i], "--frame")) continue;
    std::string kv = argv[i + 1];
    size_t eq = kv.find('=');
    if (eq != std::string::npos) frames[kv.substr(0, eq)] = kv.substr(eq + 1);
  }
  return render(argv[1], frames);
}
