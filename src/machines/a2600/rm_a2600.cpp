// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: GPL-2.0-only

// Stella's core driven the way libretro's stella2014 frontend (libretro.cxx,
// GPL-2.0) drives it: OSystem from the core's stubs, Settings, the
// cartridge, then the Console; one TIA update a frame; the TIA's sound
// fragment; StateManager for states.

#include "arch/rm_psram.h"  // Retro_Metro
#include "machines/a2600/rm_a2600.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

#include "machines/a2600/core/Cart.hxx"
#include "machines/a2600/core/Console.hxx"
#include "machines/a2600/core/Event.hxx"
#include "machines/a2600/core/MD5.hxx"
#include "machines/a2600/core/Props.hxx"
#include "machines/a2600/core/PropsSet.hxx"
#include "machines/a2600/core/Serializer.hxx"
#include "machines/a2600/core/Settings.hxx"
#include "machines/a2600/core/Sound.hxx"
#include "machines/a2600/core/StateManager.hxx"
#include "machines/a2600/core/Switches.hxx"
#include "machines/a2600/core/TIA.hxx"
#include "machines/a2600/core/rm_a2600_stream.h"
#include "machines/a2600/core/Paddles.hxx"
#include "machines/a2600/core/SerialPort.hxx"
#include "machines/a2600/core/Stubs.hxx"  // OSystem's methods: compiled once, here (after the two above)

// KidVid's tape files (the core declares these itself, C linkage) on stdio.
extern "C" {
RFILE *rfopen(const char *path, const char *mode) { return fopen(path, mode); }
int rfclose(RFILE *f) { return fclose(f); }
int64_t rfseek(RFILE *f, int64_t offset, int origin) { return fseek(f, (long)offset, origin); }
int rfgetc(RFILE *f) { return fgetc(f); }
}

namespace {

const uint32_t TIA_RATE = 31400;  // the TIA's sound rate as Stella makes it
const int MAX_LINES = 320;        // the TIA's frame buffer height

Console *g_console;
Cartridge *g_cart;
Settings *g_settings;
OSystem g_osystem;
StateManager g_states(&g_osystem);

uint16_t *g_frame;  // RGB565 out, 160 x MAX_LINES
uint16_t g_pal[256];
const uint32_t *g_pal_src;
rm_video_format_t g_fmt;
uint32_t g_pad;
uint32_t g_rate;
double g_due;
RM_PSRAM_ARRAY(int16_t, g_audio, 2 * 2048, );  // Retro_Metro: in PSRAM (src/arch/rm_psram.h)  // this frame's TIA samples, stereo
uint32_t g_audio_n;
int32_t g_dc_x, g_dc_y;     // DC-blocking filter (the TIA's output sits above zero)
std::string g_info;

void mkdirs_for(const std::string &file) {
  for (size_t i = 1; (i = file.find('/', i)) != std::string::npos; i++) mkdir(file.substr(0, i).c_str(), 0755);
}

void unload() {
  if (g_console) delete g_console;  // owns the system, which owns the cartridge
  else if (g_cart) delete g_cart;
  g_console = nullptr;
  g_cart = nullptr;
  delete g_settings;
  g_settings = nullptr;
  g_osystem.myConsole = nullptr;
}

}  // namespace

bool rm_a2600_start(uint8_t *rom, size_t size, uint32_t rate, const char *save_path, char *err, size_t cap) {
  (void)save_path;
  unload();
  if (size < 2048 || size > 512 * 1024) return snprintf(err, cap, "not an Atari 2600 ROM"), false;
  if (!g_frame) g_frame = new (std::nothrow) uint16_t[160 * MAX_LINES];
  if (!g_frame) return snprintf(err, cap, "out of memory"), false;

  std::string md5 = MD5(rom, (uint32_t)size);
  Properties props;
  g_osystem.propSet().getMD5(md5, props);  // Stella's game database: cart type, controllers, ...
  std::string type = props.get(Cartridge_Type), id;
  g_settings = new Settings(&g_osystem);
  g_settings->setValue("romloadcount", false);
  g_settings->setValue("palette", "standard");
  g_cart = Cartridge::create(rom, (uint32_t)size, md5, type, id, g_osystem, *g_settings);
  if (!g_cart) {
    unload();
    return snprintf(err, cap, "not an Atari 2600 ROM Stella can read"), false;
  }
  g_console = new Console(&g_osystem, g_cart, props);
  g_osystem.myConsole = g_console;
  g_console->initializeVideo();
  g_console->initializeAudio();
  g_info = Cartridge::about();
  g_pal_src = nullptr;
  g_pad = 0;
  g_rate = rate;
  g_due = 0;
  g_dc_x = g_dc_y = 0;
  g_fmt = rm_video_format_t{160, 192, 4, 3, 0, 0, 0, 0};
  memset(g_frame, 0, 160 * MAX_LINES * sizeof(uint16_t));
  return true;
}

void rm_a2600_stop(void) { unload(); }

void rm_a2600_set_pad(uint32_t b) { g_pad = b; }

void rm_a2600_run_frame(void) {
  if (!g_console) return;
  Event &ev = g_osystem.eventHandler().event();
  ev.set(Event::JoystickZeroUp, (g_pad & RM_A2600_UP) != 0);
  ev.set(Event::JoystickZeroDown, (g_pad & RM_A2600_DOWN) != 0);
  ev.set(Event::JoystickZeroLeft, (g_pad & RM_A2600_LEFT) != 0);
  ev.set(Event::JoystickZeroRight, (g_pad & RM_A2600_RIGHT) != 0);
  ev.set(Event::JoystickZeroFire, (g_pad & RM_A2600_FIRE) != 0);
  ev.set(Event::ConsoleReset, (g_pad & RM_A2600_RESET) != 0);
  ev.set(Event::ConsoleSelect, (g_pad & RM_A2600_SELECT) != 0);
  ev.set(Event::ConsoleLeftDiffA, (g_pad & RM_A2600_DIFF_L) != 0);
  ev.set(Event::ConsoleRightDiffA, (g_pad & RM_A2600_DIFF_R) != 0);
  // The devices read their state from the events only when told to.
  g_console->controller(Controller::Left).update();
  g_console->controller(Controller::Right).update();
  g_console->switches().update();

  TIA &tia = g_console->tia();
  tia.update();

  // The picture: palette indexes to RGB565 (the palette can change: PAL/NTSC
  // detection, a game's own setting).
  const uint32_t *pal = g_console->getPalette(0);
  if (pal != g_pal_src) {
    for (int i = 0; i < 256; i++) {
      uint32_t c = pal[i];
      g_pal[i] = (uint16_t)(((c & 0xF80000) >> 8) | ((c & 0x00FC00) >> 5) | ((c & 0x0000F8) >> 3));
    }
    g_pal_src = pal;
  }
  int h = (int)tia.height();
  if (h <= 0 || h > MAX_LINES) h = 192;
  const uint8_t *in = tia.currentFrameBuffer();
  for (int i = 0; i < 160 * h; i++) g_frame[i] = g_pal[in[i]];
  // 160 x 192 shows at 4:3; taller frames are taller.
  g_fmt.h = (uint16_t)h;
  g_fmt.dar_num = 4 * 192;
  g_fmt.dar_den = (uint16_t)(3 * h);

  // The frame's sound at the TIA's rate (31400 x den / num samples, as the
  // libretro frontend computes it).
  uint32_t num = g_console->getFramerateNum(), den = g_console->getFramerateDen();
  uint32_t n = (uint32_t)((uint64_t)TIA_RATE * den / (num ? num : 1498u));
  if (n > 2048) n = 2048;
  g_osystem.sound().processFragment(g_audio, n);
  g_audio_n = n;
}

const uint16_t *rm_a2600_frame(void) { return g_frame; }
const rm_video_format_t *rm_a2600_frame_format(void) { return &g_fmt; }

// Stereo (the same in both) to mono, the DC offset removed (a one-pole
// high-pass, ~20 Hz), resampled to the frame's share at the output rate.
uint32_t rm_a2600_audio(int16_t *out, uint32_t cap) {
  g_due += g_rate / RM_A2600_FPS;
  uint32_t want = (uint32_t)g_due;
  g_due -= want;
  if (want > cap) want = cap;
  uint32_t n = g_audio_n;
  g_audio_n = 0;
  if (!g_console || n < 2) {
    memset(out, 0, want * sizeof(int16_t));
    return want;
  }
  for (uint32_t i = 0; i < n; i++) {  // in place, into the first n slots
    int32_t x = ((int32_t)g_audio[2 * i] + g_audio[2 * i + 1]) / 2;
    int32_t y = x - g_dc_x + (int32_t)(((int64_t)g_dc_y * 32604) >> 15);  // R = 0.995
    g_dc_x = x;
    g_dc_y = y;
    g_audio[i] = (int16_t)(y > 32767 ? 32767 : y < -32768 ? -32768 : y);
  }
  uint32_t step = (uint32_t)(((uint64_t)(n - 1) << 16) / (want > 1 ? want - 1 : 1));
  for (uint32_t i = 0, pos = 0; i < want; i++, pos += step) {
    uint32_t k = pos >> 16, f = pos & 0xFFFF;
    int32_t a = g_audio[k], b = g_audio[k + 1 < n ? k + 1 : k];
    out[i] = (int16_t)(a + (((b - a) * (int32_t)f) >> 16));
  }
  return want;
}

bool rm_a2600_has_battery(void) { return false; }
bool rm_a2600_save(void) { return false; }

bool rm_a2600_state_save(const char *path) {
  if (!g_console || !path) return false;
  try {
    Serializer s;
    if (!g_states.saveState(s)) return false;
    std::string data = s.get();
    std::string tmp = std::string(path) + ".tmp";
    mkdirs_for(tmp);
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = fclose(f) == 0 && ok;
    if (!ok) return remove(tmp.c_str()), false;
    remove(path);  // FAT's rename won't overwrite
    return rename(tmp.c_str(), path) == 0;
  } catch (...) {
    return false;
  }
}

bool rm_a2600_state_load(const char *path) {
  if (!g_console || !path) return false;
  FILE *f = fopen(path, "rb");
  if (!f) return false;
  std::string data;
  char buf[4096];
  size_t got;
  while ((got = fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, got);
  fclose(f);
  // Stella's serializer throws on a corrupt or truncated state; that means
  // "can't load", never a crash.
  try {
    Serializer s;
    s.set(data);
    return g_states.loadState(s);
  } catch (...) {
    return false;
  }
}

void rm_a2600_reset(void) {
  if (g_console) g_console->system().reset();
}

const char *rm_a2600_info(void) { return g_info.c_str(); }
