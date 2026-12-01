// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "theme/rm_theme.h"
#include "audio/rm_audio_ui.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

std::vector<rm_theme_t> g_themes;
std::vector<const char *> g_choices;

bool read_file(const std::string &path, std::string *out, size_t max) {
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) return false;
  char buf[1024];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && out->size() < max) out->append(buf, n);
  fclose(f);
  return true;
}

// Text of the first <tag>...</tag> after `from`, XML entities for & < > decoded.
std::string tag_text(const std::string &s, const char *tag) {
  std::string open = std::string("<") + tag + ">", close = std::string("</") + tag + ">";
  size_t a = s.find(open);
  if (a == std::string::npos) return "";
  a += open.size();
  size_t b = s.find(close, a);
  if (b == std::string::npos) return "";
  std::string v = s.substr(a, b - a);
  const char *ents[][2] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&amp;", "&"}};
  for (auto &e : ents)
    for (size_t p; (p = v.find(e[0])) != std::string::npos;) v.replace(p, strlen(e[0]), e[1]);
  return v;
}

bool color(const std::string &s, const char *name, uint32_t *out) {
  std::string key = std::string("<color name=\"") + name + "\">";
  size_t a = s.find(key);
  if (a == std::string::npos) return false;
  char *end;
  unsigned long v = strtoul(s.c_str() + a + key.size(), &end, 16);
  if (end - (s.c_str() + a + key.size()) < 6) return false;
  *out = (uint32_t)(v & 0xFFFFFF);
  return true;
}

bool exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0;
}

// <tag ... name="123" ...> -> 123, or `def`.
int attr_int(const std::string &s, const char *tag, const char *name, int def) {
  size_t a = s.find(std::string("<") + tag + " ");
  if (a == std::string::npos) return def;
  size_t end = s.find('>', a);
  std::string key = std::string(" ") + name + "=\"";
  size_t k = s.find(key, a);
  if (k == std::string::npos || k > end) return def;
  return atoi(s.c_str() + k + key.size());
}

bool attr_bool(const std::string &s, const char *tag, const char *name, bool def) {
  size_t a = s.find(std::string("<") + tag + " ");
  if (a == std::string::npos) return def;
  size_t end = s.find('>', a);
  std::string key = std::string(" ") + name + "=\"";
  size_t k = s.find(key, a);
  if (k == std::string::npos || k > end) return def;
  const char *v = s.c_str() + k + key.size();
  return !strncasecmp(v, "true", 4) || *v == '1' || !strncasecmp(v, "yes", 3);
}

// <tag ... name="text" ...> -> text, or "".
std::string attr_str(const std::string &s, const char *tag, const char *name) {
  size_t a = s.find(std::string("<") + tag + " ");
  if (a == std::string::npos) return "";
  size_t end = s.find('>', a);
  std::string key = std::string(" ") + name + "=\"";
  size_t k = s.find(key, a);
  if (k == std::string::npos || k > end) return "";
  size_t v = k + key.size(), q = s.find('"', v);
  return q == std::string::npos || q > end ? "" : s.substr(v, q - v);
}

int count_frames(const char *dir, const char *anim) {
  char p[512];
  int n = 0;
  while (n < 64) {
    snprintf(p, sizeof(p), "%s/mascot/%s_%d.png", dir, anim, n);
    if (!exists(p)) break;
    n++;
  }
  return n;
}

void copy(char *dst, size_t cap, const std::string &src) {
  snprintf(dst, cap, "%s", src.c_str());
}

}  // namespace

size_t rm_theme_scan(const char *root, rm_theme_log_fn log) {
  g_themes.clear();
  std::string dir = std::string(root) + "/themes";
  DIR *d = opendir(dir.c_str());
  if (!d) {
    // Case-insensitive retry ("Themes").
    if (DIR *r = opendir(root)) {
      while (struct dirent *de = readdir(r)) {
        if (!strcasecmp(de->d_name, "themes")) {
          dir = std::string(root) + "/" + de->d_name;
          break;
        }
      }
      closedir(r);
    }
    d = opendir(dir.c_str());
    if (!d) return 0;
  }
  while (struct dirent *de = readdir(d)) {
    if (de->d_name[0] == '.') continue;
    std::string tdir = dir + "/" + de->d_name;
    std::string xml;
    if (!read_file(tdir + "/theme.xml", &xml, 64 * 1024)) continue;
    if (xml.find("<retroMetroTheme") == std::string::npos) {
      if (log) {
        char line[384];
        snprintf(line, sizeof(line), "theme %s: an EmulationStation theme; convert it with extras/tools/theme_convert.py",
                 de->d_name);
        log(line);
      }
      continue;
    }
    rm_theme_t t;
    memset(&t, 0, sizeof(t));
    std::string name = tag_text(xml, "name");
    copy(t.name, sizeof(t.name), name.empty() ? std::string(de->d_name) : name);
    copy(t.dir, sizeof(t.dir), tdir);
    copy(t.credit, sizeof(t.credit), tag_text(xml, "credit"));
    t.base = 0x58A6FF;
    t.background = 0x0D1117;
    t.text = 0xE8ECF1;
    color(xml, "base", &t.base);
    color(xml, "background", &t.background);
    color(xml, "text", &t.text);
    // Panorama and mascot: files decide what exists, attributes tune them.
    t.panorama_scale = attr_int(xml, "panorama", "scale", 1);
    t.panorama_step = attr_int(xml, "panorama", "step", 300);
    t.panorama_loop = attr_bool(xml, "panorama", "loop", false);
    t.mascot_x = attr_int(xml, "mascot", "x", 640);
    t.mascot_bottom = attr_int(xml, "mascot", "bottom", 660);
    t.mascot_scale = attr_int(xml, "mascot", "scale", 1);
    t.mascot_fps = attr_int(xml, "mascot", "fps", 12);
    std::string snd = attr_str(xml, "sounds", "set");
    t.ui_sounds = snd == "chip" ? RM_UI_SOUNDS_CHIP : snd == "retro" ? RM_UI_SOUNDS_RETRO : -1;
    char p[512];
    while (t.panorama_layers < 8) {
      snprintf(p, sizeof(p), "%s/panorama/layer%d.png", t.dir, t.panorama_layers);
      if (!exists(p)) break;
      t.panorama_layers++;
    }
    t.mascot_frames_idle = count_frames(t.dir, "idle");
    t.mascot_frames_run = count_frames(t.dir, "run");
    t.mascot_frames_run_left = count_frames(t.dir, "run_left");
    t.mascot_frames_jump = count_frames(t.dir, "jump");
    t.splash_fps = attr_int(xml, "splash", "fps", 10);
    t.splash_scale = attr_int(xml, "splash", "scale", 1);
    t.splash_min_ms = attr_int(xml, "splash", "min_ms", 2500);
    snprintf(p, sizeof(p), "%s/splash/base.png", t.dir);
    t.splash_patched = exists(p);
    t.splash_patch_x = attr_int(xml, "splash", "patch_x", 0);
    t.splash_patch_y = attr_int(xml, "splash", "patch_y", 0);
    while (t.splash_frames < 256) {
      snprintf(p, sizeof(p), "%s/splash/%s_%d.png", t.dir, t.splash_patched ? "patch" : "frame", t.splash_frames);
      if (!exists(p)) break;
      t.splash_frames++;
    }
    snprintf(p, sizeof(p), "%s/splash.png", t.dir);
    if (!t.splash_frames && exists(p)) t.splash_frames = -1;  // a still
    g_themes.push_back(t);
  }
  closedir(d);
  std::sort(g_themes.begin(), g_themes.end(),
            [](const rm_theme_t &a, const rm_theme_t &b) { return strcasecmp(a.name, b.name) < 0; });
  return g_themes.size();
}

const char *const *rm_theme_choices(void) {
  g_choices.clear();
  g_choices.push_back("Retro Metro");
  for (auto &t : g_themes) g_choices.push_back(t.name);
  g_choices.push_back(nullptr);
  return g_choices.data();
}

size_t rm_theme_count(void) { return g_themes.size(); }
const rm_theme_t *rm_theme_at(size_t i) { return i < g_themes.size() ? &g_themes[i] : nullptr; }

const rm_theme_t *rm_theme_find(const char *name) {
  for (auto &t : g_themes)
    if (!strcasecmp(t.name, name)) return &t;
  return nullptr;
}

bool rm_theme_asset(const rm_theme_t *t, const char *system_id, const char *asset, char *out, size_t cap) {
  if (!t) return false;
  static const char *const exts[] = {".png", ".jpg"};
  // The system's own file, then the theme-wide one (system_id NULL: only that).
  for (int pass = system_id ? 0 : 1; pass < 2; pass++) {
    for (const char *ext : exts) {
      if (pass == 0) snprintf(out, cap, "%s/%s/%s%s", t->dir, system_id, asset, ext);
      else snprintf(out, cap, "%s/%s%s", t->dir, asset, ext);
      struct stat st;
      if (stat(out, &st) == 0) return true;
    }
  }
  out[0] = 0;
  return false;
}

void rm_theme_panorama_path(const rm_theme_t *t, int i, char *out, size_t cap) {
  snprintf(out, cap, "%s/panorama/layer%d.png", t->dir, i);
}

void rm_theme_mascot_path(const rm_theme_t *t, const char *anim, int n, char *out, size_t cap) {
  snprintf(out, cap, "%s/mascot/%s_%d.png", t->dir, anim, n);
}

void rm_theme_splash_base_path(const rm_theme_t *t, char *out, size_t cap) {
  snprintf(out, cap, "%s/splash/base.png", t->dir);
}

void rm_theme_splash_path(const rm_theme_t *t, int n, char *out, size_t cap) {
  if (t->splash_frames < 0) snprintf(out, cap, "%s/splash.png", t->dir);
  else snprintf(out, cap, "%s/splash/%s_%d.png", t->dir, t->splash_patched ? "patch" : "frame",
                n % (t->splash_frames ? t->splash_frames : 1));
}
