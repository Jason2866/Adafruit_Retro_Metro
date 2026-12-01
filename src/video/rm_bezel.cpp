// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_bezel.h.

#include "video/rm_bezel.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

#include "settings/rm_settings.h"
#include "video/rm_video_scale.h"

namespace {

std::vector<std::string> g_sets;
std::vector<const char *> g_choices;

// "/a/b/../c/./d" -> "/a/c/d".
std::string normalize(const std::string &path) {
  std::vector<std::string> parts;
  size_t i = 0;
  while (i <= path.size()) {
    size_t j = path.find('/', i);
    if (j == std::string::npos) j = path.size();
    std::string p = path.substr(i, j - i);
    if (p == "..") {
      if (!parts.empty()) parts.pop_back();
    } else if (!p.empty() && p != ".") {
      parts.push_back(p);
    }
    i = j + 1;
  }
  std::string out;
  for (auto &p : parts) out += "/" + p;
  return out.empty() ? "/" : out;
}

// Follows a symbolic link to the file it names, the same on a computer and
// on the board. Batocera's sets share pictures by links. macOS copying them
// to a FAT card writes each as a small "XSym" text file (FAT can't hold a
// link): the Mac still sees a link, the board an ordinary file. So both
// forms are read here, and both sides end at the same path (and the same
// cache name, launcher_art.cpp). False if the end isn't there.
bool resolve(const std::string &path, std::string *out, int depth = 0) {
  if (depth > 8) return false;
  std::string dir = path.substr(0, path.rfind('/'));
  std::string target;
#if !defined(ARDUINO_ARCH_ESP32)
  struct stat ls;
  if (lstat(path.c_str(), &ls) == 0 && S_ISLNK(ls.st_mode)) {
    char buf[512];
    ssize_t n = readlink(path.c_str(), buf, sizeof(buf) - 1);
    if (n <= 0) return false;
    target.assign(buf, (size_t)n);
  }
#endif
  if (target.empty()) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char head[1100];
    size_t n = fread(head, 1, sizeof(head) - 1, f);
    fclose(f);
    head[n] = 0;
    // XSym\n<length>\n<md5>\n<target>\n<padding>
    if (n >= 5 && !memcmp(head, "XSym\n", 5)) {
      char *line = head + 5;
      int len = atoi(line);
      for (int k = 0; k < 2 && line; k++) line = strchr(line, '\n') ? strchr(line, '\n') + 1 : nullptr;
      if (!line || len <= 0 || line + len > head + n) return false;
      target.assign(line, (size_t)len);
    }
  }
  if (target.empty()) {
    *out = path;
    return true;
  }
  return resolve(normalize(target[0] == '/' ? target : dir + "/" + target), out, depth + 1);
}

// A PNG we can use: the file at the end of any links, starting with PNG's signature.
bool usable_png(const std::string &path, std::string *real) {
  if (!resolve(path, real)) return false;
  FILE *f = fopen(real->c_str(), "rb");
  if (!f) return false;
  unsigned char sig[8] = {0};
  bool ok = fread(sig, 1, 8, f) == 8 && !memcmp(sig, "\x89PNG\r\n\x1a\n", 8);
  fclose(f);
  return ok;
}

// A number after "key": in a small JSON object; false if absent.
bool json_number(const std::string &json, const char *key, double *out) {
  std::string k = std::string("\"") + key + "\"";
  size_t p = json.find(k);
  if (p == std::string::npos) return false;
  p = json.find(':', p + k.size());
  if (p == std::string::npos) return false;
  p++;
  while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '"')) p++;
  char *end;
  double v = strtod(json.c_str() + p, &end);
  if (end == json.c_str() + p) return false;
  *out = v;
  return true;
}

// The window from <stem>.info, scaled to the screen. No .info: the 4:3
// window Batocera assumes for a 16:9 bezel.
void read_window(const std::string &stem, rm_bezel_t *b) {
  double w = 1920, h = 1080, top = 0, left = 240, bottom = 0, right = 240;
  std::string info;
  if (!resolve(stem + ".info", &info)) info = stem + ".info";
  if (FILE *f = fopen(info.c_str(), "rb")) {
    std::string json;
    char buf[512];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) json.append(buf, n);
    fclose(f);
    json_number(json, "width", &w);
    json_number(json, "height", &h);
    json_number(json, "top", &top);
    json_number(json, "left", &left);
    json_number(json, "bottom", &bottom);
    json_number(json, "right", &right);
  }
  if (w <= 0 || h <= 0) w = 1920, h = 1080;
  double sx = RM_SCREEN_W / w, sy = RM_SCREEN_H / h;
  int x0 = (int)(left * sx + 0.5), y0 = (int)(top * sy + 0.5);
  int x1 = RM_SCREEN_W - (int)(right * sx + 0.5), y1 = RM_SCREEN_H - (int)(bottom * sy + 0.5);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > RM_SCREEN_W || x1 <= x0) x1 = RM_SCREEN_W, x0 = 0;
  if (y1 > RM_SCREEN_H || y1 <= y0) y1 = RM_SCREEN_H, y0 = 0;
  b->x = (uint16_t)x0;
  b->y = (uint16_t)y0;
  b->w = (uint16_t)(x1 - x0);
  b->h = (uint16_t)(y1 - y0);
}

bool try_stem(const std::string &stem, rm_bezel_t *b) {
  std::string png;
  if (!usable_png(stem + ".png", &png)) return false;
  snprintf(b->png, sizeof(b->png), "%s", png.c_str());  // where any links lead
  read_window(stem, b);
  return true;
}

// Batocera's name for a Retro_Metro system.
const char *batocera_name(const char *id) {
  if (!strcmp(id, "arcade")) return "mame";
  if (!strcmp(id, "atarilynx")) return "lynx";
  if (!strcmp(id, "coleco")) return "colecovision";
  return id;
}

}  // namespace

size_t rm_bezel_scan(const char *card) {
  g_sets.clear();
  std::string dir = std::string(card) + "/bezels";
  if (DIR *d = opendir(dir.c_str())) {
    while (struct dirent *e = readdir(d)) {
      if (e->d_name[0] == '.') continue;
      struct stat st;
      if (stat((dir + "/" + e->d_name).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) g_sets.push_back(e->d_name);
    }
    closedir(d);
  }
  std::sort(g_sets.begin(), g_sets.end(), [](const std::string &a, const std::string &b) {
    return strcasecmp(a.c_str(), b.c_str()) < 0;
  });
  return g_sets.size();
}

const char *const *rm_bezel_choices(void) {
  g_choices.clear();
  g_choices.push_back("Off");
  for (auto &s : g_sets) g_choices.push_back(s.c_str());
  g_choices.push_back(nullptr);
  return g_choices.data();
}

bool rm_bezel_find(const char *card, const char *set, const char *system_id, const char *rom_file, int arcade_rotation,
                   rm_bezel_t *out) {
  if (!set || !*set || !strcasecmp(set, "Off")) return false;
  std::string base = std::string(card) + "/bezels/" + set;
  const char *sys = batocera_name(system_id);
  if (rom_file && *rom_file) {
    std::string rom = rom_file;
    if (size_t dot = rom.rfind('.'); dot != std::string::npos) rom.resize(dot);
    if (try_stem(base + "/games/" + sys + "/" + rom, out)) return true;
  }
  // Vertical arcade games standing upright want a tall window.
  if (!strcmp(system_id, "arcade") && (arcade_rotation == 0 || arcade_rotation == 2)) {
    const char *first = arcade_rotation == 0 ? "-90" : "-270", *second = arcade_rotation == 0 ? "-270" : "-90";
    if (try_stem(base + "/systems/" + sys + first, out)) return true;
    if (try_stem(base + "/systems/" + sys + second, out)) return true;
  }
  if (try_stem(base + "/systems/" + sys, out)) return true;
  return try_stem(base + "/default", out);
}

bool rm_bezel_for_game(const char *card, const char *system_id, const char *rom_file, rm_bezel_t *out) {
  if (g_choices.empty()) rm_bezel_choices();
  int i = rm_settings_get("game.bezel");
  if (i <= 0 || i >= (int)g_choices.size() - 1) return false;  // Off, or out of range
  return rm_bezel_find(card, g_choices[i], system_id, rom_file, rm_settings_get_for("game.arcade_rotation", "arcade"),
                       out);
}
