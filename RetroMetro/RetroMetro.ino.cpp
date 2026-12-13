# 1 "/var/folders/0k/q9hq3x6x3wb9lv049ttqjg_00000gn/T/tmp9xbx7hbw"
#include <Arduino.h>
# 1 "/Users/claudia/Git/Adafruit_Retro_Metro/RetroMetro/RetroMetro.ino"
# 35 "/Users/claudia/Git/Adafruit_Retro_Metro/RetroMetro/RetroMetro.ino"
#include <Retro_Metro.h>
#include <lvgl.h>
#include "lvgl_private.h"

#include <SD_MMC.h>
#include <esp_heap_caps.h>
#if __has_include("freertos/idf_additions.h")
#include "freertos/idf_additions.h"
#endif
#include <sys/stat.h>
#include <sys/time.h>

#include <string>

#include "audio/rm_audio_ring.h"
#include "audio/rm_audio_tone.h"
#include "catalog/rm_catalog.h"
#include "catalog/rm_catalog_job.h"
#include "game/rm_game.h"
#include "game/rm_game_runner.h"
#include "hal/rm_hal_audio.h"
#include "hal/rm_hal_blit.h"
#include "hal/rm_hal_display.h"
#include "net/rm_net.h"
#include "net/rm_web.h"
#include "net/rm_scrape.h"
#include "hal/rm_hal_gamepad.h"
#include "input/rm_controls.h"
#include "launcher/launcher.h"
#include "launcher/rm_fonts.h"
#include "machines/rm_machine.h"
#include "machines/gba/rm_gba.h"
#include "rom/rm_rom_loader.h"
#include "settings/rm_settings.h"
#include "theme/rm_theme.h"
#include "video/rm_bezel.h"
#include "video/rm_fps_overlay.h"
#include "video/rm_video_scale.h"



SET_LOOP_TASK_STACK_SIZE(24 * 1024);

static const char *CARD = HAL_STORAGE_ROOT;
static const char *ART = "A:";

static const uint32_t SCAN_STACK = 16384;



static const uint32_t GAME_STACK = 32768;
#ifdef RM_BOARD_ESP32_P4_EV
static const uint32_t NET_STACK = 16384;
#else
static const uint32_t NET_STACK = 8192;
#endif


static_assert(LAUNCHER_A == RM_BTN_A && LAUNCHER_START == RM_BTN_START && LAUNCHER_HOME == RM_BTN_MENU,
              "launcher and machine button bits differ");
static void log_line(const char *line);
static void fatal(const char *what, const char *why);
static void area_join(lv_area_t *into, bool *have, const lv_area_t *a);
static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *);
static uint32_t tick_ms();
static void screen_begin();
static uint32_t pads_held();
static uint32_t touch_held(uint32_t now);
static void present_now(const uint16_t *frame, const rm_video_format_t *fmt, const rm_video_rect_t *r, bool refit);
static void presenter_task(void *);
static void game_task(void *);
static void choose_bezel();
static bool game_start_now(const rm_system_t *sys, const rm_entry_t *entry, char *err, size_t cap);
static bool game_start(const rm_system_t *sys, const rm_entry_t *entry, char *err, size_t cap);
static void make_still();
static void wipe_still();
static void game_stop();
static bool game_action(const char *id);
static void drive(uint32_t held, uint32_t now);
static void on_play(const rm_system_t *sys, const rm_entry_t *game, void *);
static bool on_action(const char *id, void *);
static bool on_info(const char *id, char *out, size_t cap, void *);
static void on_setting(const char *key, int value, void *);
static void scan_task(void *);
static void splash_and_scan();
void setup();
static void log_memory();
void loop();
#line 96 "/Users/claudia/Git/Adafruit_Retro_Metro/RetroMetro/RetroMetro.ino"
static void log_line(const char *line) { Serial.println(line); }


static void fatal(const char *what, const char *why) {
  printf("FAILED: %s: %s\n", what, why);
  Serial.printf("FAILED: %s: %s\n", what, why);
  for (;;) delay(1000);
}






static uint16_t *g_canvas;
static bool g_panel_scaled;
static uint16_t g_disp_w = RM_SCREEN_W, g_disp_h = RM_SCREEN_H;
static uint16_t g_ui_dx = 0, g_ui_dy = 0, g_ui_dw = RM_SCREEN_W, g_ui_dh = RM_SCREEN_H;



static struct {
  uint32_t frames, draw_us, blit_us, swap_us, start;
  uint64_t pixels;
} g_ft;




static lv_area_t g_dirty, g_dirty_prev;
static bool g_have_dirty, g_have_prev;

static void area_join(lv_area_t *into, bool *have, const lv_area_t *a) {
  if (!*have) {
    *into = *a;
    *have = true;
    return;
  }
  lv_area_t j;
  lv_area_join(&j, into, a);
  *into = j;
}

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *) {
  g_ft.pixels += (uint64_t)lv_area_get_width(a) * lv_area_get_height(a);
  area_join(&g_dirty, &g_have_dirty, a);

  if (lv_display_flush_is_last(d)) {
    uint32_t t0 = micros();
    hal_display_back_ready();
    uint32_t t1 = micros();
    if (g_panel_scaled) {
      hal_blit_rgb565(g_canvas, RM_SCREEN_W, RM_SCREEN_H, 0, 0, RM_SCREEN_W, RM_SCREEN_H,
                      hal_display_back_buffer(), g_ui_dx, g_ui_dy, g_ui_dw, g_ui_dh);
    } else {
      lv_area_t box = g_dirty;
      bool have = g_have_dirty;
      if (g_have_prev) area_join(&box, &have, &g_dirty_prev);
      else box = {0, 0, RM_SCREEN_W - 1, RM_SCREEN_H - 1};
      hal_blit_rgb565(g_canvas, RM_SCREEN_W, RM_SCREEN_H, box.x1, box.y1, lv_area_get_width(&box), lv_area_get_height(&box),
                      hal_display_back_buffer(), box.x1, box.y1, lv_area_get_width(&box), lv_area_get_height(&box));
    }
    uint32_t t2 = micros();
    hal_display_swap_begin();
    g_dirty_prev = g_dirty;
    g_have_prev = g_have_dirty;
    g_have_dirty = false;
    g_ft.frames++;
    g_ft.draw_us += t0 - g_ft.start;
    g_ft.swap_us += t1 - t0;
    g_ft.blit_us += t2 - t1;
  }
  lv_display_flush_ready(d);
}

static uint32_t tick_ms() { return millis(); }
static void present_idle();

static void screen_begin() {
  if (!hal_display_init()) fatal("display", hal_display_last_error());
  Serial.printf("display: %s, %ux%u native\n", hal_display_name(), hal_display_width(), hal_display_height());
  if (!hal_blit_init()) fatal("PPA", hal_blit_last_error());
  g_panel_scaled = !hal_display_rotated() &&
                   (hal_display_width() != RM_SCREEN_W || hal_display_height() != RM_SCREEN_H);
  if (g_panel_scaled) {
    g_disp_w = hal_display_width();
    g_disp_h = hal_display_height();
    uint32_t sx16 = ((uint32_t)g_disp_w * 16) / RM_SCREEN_W;
    uint32_t sy16 = ((uint32_t)g_disp_h * 16) / RM_SCREEN_H;
    uint16_t out_w = (uint16_t)((RM_SCREEN_W * sx16) / 16);
    uint16_t out_h = (uint16_t)((RM_SCREEN_H * sy16) / 16);
    g_ui_dx = (g_disp_w - out_w) / 2;
    g_ui_dy = (g_disp_h - out_h) / 2;
    g_ui_dw = g_disp_w - 2 * g_ui_dx;
    g_ui_dh = g_disp_h - 2 * g_ui_dy;
  }
  lv_init();
  lv_tick_set_cb(tick_ms);
  lv_display_t *d = lv_display_create(RM_SCREEN_W, RM_SCREEN_H);
  size_t bytes = (size_t)RM_SCREEN_W * RM_SCREEN_H * 2;
  g_canvas = (uint16_t *)heap_caps_aligned_calloc(128, 1, bytes, MALLOC_CAP_SPIRAM);
  if (!g_canvas) fatal("canvas", "out of PSRAM");
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(d, g_canvas, nullptr, bytes, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(d, flush_cb);
  lv_display_add_event_cb(
      d,
      [](lv_event_t *e) {
        (void)e;
        g_ft.start = micros();
        present_idle();
      },
      LV_EVENT_REFR_START, nullptr);
  hal_display_set_backlight((uint8_t)rm_settings_get("system.brightness"));
  hal_touch_init();
  Serial.printf("touch: %s\n", hal_touch_last_error());
}



static uint32_t pads_held() {
  uint32_t m = 0;
  int layout = rm_settings_get("input.layout");
  for (int i = 0; i < HAL_GAMEPAD_MAX; i++) {
    hal_gamepad_state_t s;
    if (hal_gamepad_get(i, &s) && s.supported) m |= rm_controls_from_pad(s.buttons, layout);
  }
  return m;
}


static uint32_t touch_held(uint32_t now) {
  static struct {
    bool down = false, dragged = false, long_fired = false, two_finger = false;
    int16_t start_x = 0, start_y = 0, anchor_x = 0, anchor_y = 0;
    uint32_t down_ms = 0, last_poll_ms = 0;
  } s;

  if (now - s.last_poll_ms < 20) return 0;
  s.last_poll_ms = now;

  uint16_t xs[2], ys[2];
  int n = hal_touch_read(xs, ys, 2);
  if (n < 0) return 0;

  if (n > 0) {
    int16_t lx, ly;
    if (hal_display_rotated()) {
      lx = (int16_t)ys[0];
      ly = (int16_t)(RM_SCREEN_H - 1 - xs[0]);
    } else {
      lx = (int16_t)((uint32_t)xs[0] * RM_SCREEN_W / hal_display_width());
      ly = (int16_t)((uint32_t)ys[0] * RM_SCREEN_H / hal_display_height());
    }

    if (!s.down) {
      s.down = true;
      s.dragged = false;
      s.long_fired = false;
      s.two_finger = (n >= 2);
      s.start_x = s.anchor_x = lx;
      s.start_y = s.anchor_y = ly;
      s.down_ms = now;
      return 0;
    }
    if (n >= 2) s.two_finger = true;

    int16_t dx = lx - s.anchor_x;
    int16_t dy = ly - s.anchor_y;
    int16_t adx = dx < 0 ? -dx : dx;
    int16_t ady = dy < 0 ? -dy : dy;
    int16_t thresh = s.dragged ? 56 : 36;
    if (adx >= thresh || ady >= thresh) {
      s.dragged = true;
      s.anchor_x = lx;
      s.anchor_y = ly;
      if (adx >= ady) return dx > 0 ? LAUNCHER_LEFT : LAUNCHER_RIGHT;
      return dy > 0 ? LAUNCHER_UP : LAUNCHER_DOWN;
    }
    if (!s.dragged && !s.long_fired && (now - s.down_ms >= 650)) {
      s.long_fired = true;
      return LAUNCHER_SELECT;
    }
    return 0;
  }

  if (!s.down) return 0;
  s.down = false;
  if (s.dragged || s.long_fired) return 0;

  if (rm_game_runner_playing()) {
    if (s.two_finger || (s.start_x > 1020 && s.start_y < 120)) return LAUNCHER_HOME;
    return 0;
  }
  if (s.two_finger || (s.start_x < 260 && s.start_y > 600)) return LAUNCHER_B;
  if (s.start_x > 1020 && s.start_y < 120) return LAUNCHER_START;
  return LAUNCHER_A;
}







struct Session {
  bool on = false;
  lv_obj_t *layer = nullptr, *img = nullptr;
  lv_image_dsc_t dsc{};




  uint16_t *screen = nullptr;
  bool has_bezel = false;


  const uint16_t *frame = nullptr;
  rm_video_format_t fmt{};
  rm_video_rect_t rect{};
  uint8_t clear = 0;
  std::string sys, rom;
};
static Session g_s;

static volatile uint32_t g_gt_frames, g_gt_present_us;
static volatile uint32_t g_gt_emulated;
static bool g_wait_release;



static void present_now(const uint16_t *frame, const rm_video_format_t *fmt, const rm_video_rect_t *r, bool refit) {
    hal_display_back_ready();
    uint16_t *fb = hal_display_back_buffer();
    if (refit) g_s.clear = 2;
    if (g_s.clear) {
      if (g_s.has_bezel)
        hal_blit_rgb565(g_s.screen, RM_SCREEN_W, RM_SCREEN_H, 0, 0, RM_SCREEN_W, RM_SCREEN_H, fb, 0, 0, g_disp_w,
                        g_disp_h);
      else
        hal_blit_fill(fb, 0, 0, g_disp_w, g_disp_h, 0);
      g_s.clear--;
    }
    uint16_t dst_x = r->dst_x, dst_y = r->dst_y, dst_w = r->dst_w, dst_h = r->dst_h;
    if (g_panel_scaled) {
      dst_x = (uint16_t)((uint32_t)dst_x * g_disp_w / RM_SCREEN_W);
      dst_y = (uint16_t)((uint32_t)dst_y * g_disp_h / RM_SCREEN_H);
      dst_w = (uint16_t)((uint32_t)dst_w * g_disp_w / RM_SCREEN_W);
      dst_h = (uint16_t)((uint32_t)dst_h * g_disp_h / RM_SCREEN_H);
    }
    hal_blit_rgb565(frame, fmt->w, fmt->h, r->src_x, r->src_y, r->src_w, r->src_h, fb, dst_x, dst_y, dst_w, dst_h);
    rm_fps_shown();
    if (rm_settings_get("game.show_fps")) {
      uint16_t w, h;
      if (const uint16_t *img = rm_fps_image(millis(), &w, &h))
        hal_blit_rgb565(img, w, h, 0, 0, w, h, fb, dst_x + RM_FPS_MARGIN, dst_y + RM_FPS_MARGIN, w, h);
    }


    hal_display_swap_begin();
}
# 366 "/Users/claudia/Git/Adafruit_Retro_Metro/RetroMetro/RetroMetro.ino"
static uint16_t *g_stage;
static const size_t STAGE_CAP = 512 * 480 * 2;
static bool g_stage_from_arena;
static volatile bool g_pbusy;
static bool g_pending_refit;
static SemaphoreHandle_t g_psem;
static struct {
  rm_video_format_t fmt;
  rm_video_rect_t rect;
  bool refit;
} g_job;

static void presenter_task(void *) {
  for (;;) {
    xSemaphoreTake(g_psem, portMAX_DELAY);
    uint32_t t0 = micros();
    present_now(g_stage, &g_job.fmt, &g_job.rect, g_job.refit);
    g_gt_present_us += micros() - t0;
    g_gt_frames++;
    g_pbusy = false;
  }
}


static void present_idle() {
  while (g_pbusy) vTaskDelay(1);
}

static const rm_game_platform_t g_game_platform = {
  [](void *) { return (uint32_t)millis(); },


  [](const uint16_t *frame, const rm_video_format_t *fmt, const rm_video_rect_t *r, bool refit, void *) {
    size_t bytes = (size_t)fmt->w * fmt->h * 2;
    if (!g_stage || !g_psem || bytes > STAGE_CAP) {
      present_idle();
      uint32_t t0 = micros();
      present_now(frame, fmt, r, refit || g_pending_refit);
      g_pending_refit = false;
      g_gt_present_us += micros() - t0;
      g_gt_frames++;
      g_s.frame = frame;
      g_s.fmt = *fmt;
      g_s.rect = *r;
      return;
    }
    if (refit) g_pending_refit = true;
    if (g_pbusy) return;
    memcpy(g_stage, frame, bytes);
    g_job.fmt = *fmt;
    g_job.rect = *r;
    g_job.refit = g_pending_refit;
    g_pending_refit = false;
    g_s.frame = g_stage;
    g_s.fmt = *fmt;
    g_s.rect = *r;
    g_pbusy = true;
    xSemaphoreGive(g_psem);
  },
  [](const int16_t *samples, uint32_t n, void *) {
    rm_audio_ring_push(samples, n);
    g_gt_emulated++;
    rm_fps_emulated();
  },
  [](void *) { rm_audio_ring_pause(); },
  [](void *) {
    rm_audio_ring_set_volume(rm_audio_ring_volume_for_percent(rm_settings_get("sound.volume")));
    rm_audio_ring_restart();
  },
  nullptr,
};

static void game_task(void *) {


  static int heap_log_count;
  for (;;) {
    if (++heap_log_count >= 1200) {
      heap_log_count = 0;
      Serial.printf("heap game: internal free %u KB (min %u KB), PSRAM free %u KB (min %u KB)\n",
                    (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                    (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
                    (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
                    (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM) / 1024));
    }
    vTaskDelay(rm_game_runner_step() ? 1 : pdMS_TO_TICKS(5));
  }
}




static void choose_bezel() {
  g_s.has_bezel = false;
  rm_bezel_t b;
  if (!rm_bezel_for_game(CARD, g_s.sys.c_str(), g_s.rom.c_str(), &b)) {
    rm_game_set_viewport(0, 0, 0, 0);
    return;
  }
  int r = launcher_bezel_load_into(b.png, g_s.screen);
  if (r == 1) {
    g_s.has_bezel = true;
    rm_game_set_viewport(b.x, b.y, b.w, b.h);
    Serial.printf("bezel: %s, window %ux%u at %u,%u\n", b.png, b.w, b.h, b.x, b.y);
    return;
  }


  char cached[256];
  launcher_bezel_cache_file(b.png, cached, sizeof(cached));
  if (r == 0)
    Serial.printf("bezel: %s isn't prepared: no %s (run launcher_host <card> --prepare on a computer)\n", b.png, cached);
  else Serial.printf("bezel: couldn't read the prepared %s\n", b.png);
  rm_game_set_viewport(0, 0, 0, 0);
}



static lv_obj_t *show_note(lv_obj_t *parent, const char *text) {
  lv_obj_t *note = lv_label_create(parent);
  lv_label_set_text(note, text);
  lv_obj_set_style_text_font(note, &lv_font_montserrat_40, 0);
  lv_obj_set_style_text_color(note, lv_color_white(), 0);
  lv_obj_set_style_bg_color(note, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(note, LV_OPA_70, 0);
  lv_obj_set_style_pad_all(note, 24, 0);
  lv_obj_set_style_radius(note, 12, 0);
  lv_obj_center(note);
  lv_refr_now(nullptr);
  return note;
}

static bool game_start_now(const rm_system_t *sys, const rm_entry_t *entry, char *err, size_t cap) {
  char path[512];
  rm_catalog_entry_path(sys, entry, path, sizeof(path));

  std::string stem = entry->file;
  if (size_t dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
  std::string dir = std::string(CARD) + "/retro_metro/saves/" + sys->info->id;
  mkdir((std::string(CARD) + "/retro_metro").c_str(), 0777);
  mkdir((std::string(CARD) + "/retro_metro/saves").c_str(), 0777);
  mkdir(dir.c_str(), 0777);
  std::string saves = dir + "/" + stem;
  g_s.sys = sys->info->id;
  g_s.rom = entry->file;
  choose_bezel();


  auto psram = [](const char *when) {
    Serial.printf("mem %s: PSRAM %u KB free (largest block %u KB)\n", when,
                  (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
                  (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024));
  };
  psram("in the list");
  lv_image_cache_drop(nullptr);
  psram("without the image cache");



  size_t lent;
  void *block = launcher_release_memory(&lent);
  rm_arena_set(block, lent);
  psram("without the city");
  if (!rm_game_start(&g_game_platform, sys->info->id, path, saves.c_str(), entry->name, err, cap)) {
    rm_arena_set(nullptr, 0);
    launcher_restore_memory();
    return false;
  }



  g_stage = (uint16_t *)rm_arena_alloc(STAGE_CAP);
  g_stage_from_arena = g_stage != nullptr;
  if (!g_stage) g_stage = (uint16_t *)heap_caps_aligned_alloc(128, STAGE_CAP, MALLOC_CAP_SPIRAM);
  g_pbusy = false;
  g_pending_refit = false;
  g_s.frame = nullptr;
  g_s.clear = 2;

  g_s.dsc = {};
  g_s.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  g_s.dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  g_s.dsc.header.w = RM_SCREEN_W;
  g_s.dsc.header.h = RM_SCREEN_H;
  g_s.dsc.header.stride = RM_SCREEN_W * 2;
  g_s.dsc.data = (const uint8_t *)g_s.screen;
  g_s.dsc.data_size = (uint32_t)RM_SCREEN_W * RM_SCREEN_H * 2;
  g_s.layer = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(g_s.layer);
  lv_obj_set_size(g_s.layer, RM_SCREEN_W, RM_SCREEN_H);
  lv_obj_set_style_bg_color(g_s.layer, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(g_s.layer, LV_OPA_COVER, 0);
  g_s.img = lv_image_create(g_s.layer);
  lv_image_set_src(g_s.img, &g_s.dsc);
  const rm_machine_t *m = rm_game_machine();
  Serial.printf("game: %s (%s, %s)\n", path, m->name, m->info());
  printf("free heap: internal %u KB (min %u KB), PSRAM %u KB\n",
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
         (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  g_s.on = true;
  rm_game_runner_begin();
  return true;
}

static bool game_start(const rm_system_t *sys, const rm_entry_t *entry, char *err, size_t cap) {
  rm_scrape_pause(true);
  lv_obj_t *loading = show_note(lv_layer_top(), "Loading...");
  bool ok = game_start_now(sys, entry, err, cap);
  lv_obj_delete(loading);
  if (!ok) rm_scrape_pause(false);
  return ok;
}






static rm_video_rect_t g_still_rect;
static void make_still() {
  if (!g_s.has_bezel) memset(g_s.screen, 0, (size_t)RM_SCREEN_W * RM_SCREEN_H * 2);
  if (g_s.frame) rm_video_blit_rgb565(g_s.frame, g_s.fmt.w, g_s.screen, RM_SCREEN_W, &g_s.rect);
  g_still_rect = g_s.rect;
  if (g_s.img) lv_obj_invalidate(g_s.img);
}



static void wipe_still() {
  if (!g_s.has_bezel) return;
  const rm_video_rect_t &r = g_still_rect;
  for (uint32_t y = r.dst_y; y < (uint32_t)r.dst_y + r.dst_h && y < RM_SCREEN_H; y++)
    memset(&g_s.screen[y * RM_SCREEN_W + r.dst_x], 0, (size_t)r.dst_w * 2);
}

static void game_stop() {
  if (!g_s.on) return;
  present_idle();
  rm_game_stop();
  rm_game_runner_end();
  if (!g_stage_from_arena) free(g_stage);
  g_stage = nullptr;
  g_s.on = false;
  g_s.has_bezel = false;

  show_note(g_s.layer, "Quitting...");
  rm_arena_set(nullptr, 0);
  launcher_restore_memory();
  lv_obj_delete(g_s.layer);
  g_s.layer = g_s.img = nullptr;
  lv_obj_invalidate(lv_screen_active());
  g_have_prev = false;
  g_wait_release = true;
  Serial.println("game: stopped");
  rm_scrape_pause(false);
}

static bool game_action(const char *id) {
  char note[64];
  switch (rm_game_action(id, note, sizeof(note))) {
    case RM_GAME_ACTION_DONE:
      Serial.printf("game: %s\n", note);



      if (!strcmp(id, "game.save") || !strcmp(id, "game.load")) {
        lv_obj_t *n = show_note(lv_layer_top(), note);
        delay(1000);
        lv_obj_delete(n);
      }
      launcher_game_menu_close();
      return true;
    case RM_GAME_ACTION_QUIT:
      launcher_game_menu_close();
      game_stop();
      return true;
    default:
      return false;
  }
}


static void drive(uint32_t held, uint32_t now) {
  if (g_s.on) {
    rm_game_runner_set_input(held);
    if (rm_game_runner_take_menu()) {
      present_idle();
      make_still();
      launcher_game_menu(rm_game_title());
      g_wait_release = true;
      return;
    }
    if (rm_game_runner_playing()) return;
    if (!launcher_game_menu_is_open()) {
      wipe_still();
      rm_game_runner_resume();
      return;
    }
  }
  if (g_wait_release) {
    if (held) {
      launcher_input(0, now);
      return;
    }
    g_wait_release = false;
  }
  launcher_input(held, now);
}



static void on_play(const rm_system_t *sys, const rm_entry_t *game, void *) {
  if (!rm_machine_for(sys->info->id)) {
    launcher_message("Not yet", "There's no emulator for this system yet.");
    return;
  }
  char err[128];
  if (!game_start(sys, game, err, sizeof(err))) launcher_message("Can't start this game", err);
}

static bool on_action(const char *id, void *) {
  if (!strncmp(id, "game.", 5)) return game_action(id);
  if (!strcmp(id, "rescan") || !strcmp(id, "rescan.auto")) {
    launcher_rescan_prepare();
    rm_theme_scan(CARD, log_line);
    rm_settings_set_choices("ui.theme", rm_theme_choices());
    size_t n = rm_catalog_scan(CARD, log_line);
    launcher_art_begin(CARD);
    while (launcher_art_step()) {
    }
    launcher_reload();
    if (id[6]) return true;
    char msg[128];
    snprintf(msg, sizeof(msg), "Found %u systems with games.", (unsigned)n);
    launcher_message("Rescan done", msg);
    return true;
  }
  if (!strcmp(id, "sound.test")) {
    rm_audio_ring_set_volume(rm_audio_ring_volume_for_percent(rm_settings_get("sound.volume")));
    rm_audio_ring_restart();
    static int16_t buf[RM_AUDIO_RING_MAX_FRAME];
    uint32_t n, t0 = millis();
    for (uint32_t f = 0; (n = rm_audio_test_tone_frame(f, RM_GAME_SAMPLE_RATE, buf, RM_AUDIO_RING_MAX_FRAME)); f++) {
      rm_audio_ring_push(buf, n);
      while (millis() - t0 < (f + 1) * 1000 / 60) delay(1);
    }
    delay(80);
    rm_audio_ring_pause();
    return true;
  }
  if (!strcmp(id, "restart")) {
    rm_settings_save();
    delay(100);
    esp_restart();
  }
  return false;
}

static bool on_info(const char *id, char *out, size_t cap, void *) {
  if (!strcmp(id, "game.slot.info")) return rm_game_slot_info(out, cap), true;
  if (!strncmp(id, "pad.", 4)) {
    hal_gamepad_state_t s;
    int slot = atoi(id + 4) - 1;
    if (slot < 0 || slot >= HAL_GAMEPAD_MAX || !hal_gamepad_get(slot, &s)) return snprintf(out, cap, "Not connected"), true;
    return snprintf(out, cap, "%s%s", s.name, s.supported ? "" : " (not supported)"), true;
  }
  if (!strcmp(id, "version")) return snprintf(out, cap, "%s", RETRO_METRO_VERSION), true;
  if (!strcmp(id, "hardware")) return snprintf(out, cap, "Metro ESP32-P4, %s", hal_display_name()), true;
  if (!strcmp(id, "storage")) {
    double total = SD_MMC.totalBytes() / 1e9, used = SD_MMC.usedBytes() / 1e9;
    return snprintf(out, cap, "%.1f GB free of %.1f GB", total - used, total), true;
  }
  return false;
}

static void on_setting(const char *key, int value, void *) {
  if (!strcmp(key, "system.brightness")) hal_display_set_backlight((uint8_t)value);


  if (g_s.on && !strncmp(key, "game.arcade_rotation", 20)) choose_bezel();
}

static const launcher_platform_t g_platform = {on_play, on_action, on_info, on_setting, nullptr};



static void scan_task(void *) {
  rm_catalog_job_run(CARD);
  vTaskDelete(nullptr);
}


static void splash_and_scan() {


  launcher_set_flat_panorama(true);
  launcher_set_jpeg(false);
  launcher_set_splash_sound_delay(0);
  launcher_splash(ART);
  rm_catalog_job_reset();
#if defined(CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY)
  if (xTaskCreatePinnedToCoreWithCaps(scan_task, "rm_scan", SCAN_STACK, nullptr, 2, nullptr, 0,
                                      MALLOC_CAP_SPIRAM) != pdPASS)
#else
  if (xTaskCreatePinnedToCore(scan_task, "rm_scan", SCAN_STACK, nullptr, 2, nullptr, 0) != pdPASS)
#endif
    fatal("scan", "couldn't start the scan task");
  uint32_t t0 = millis();
  size_t n = 0;
  char line[128];
  for (;;) {
    bool done = rm_catalog_job_done(&n);
    if (rm_catalog_job_status(line, sizeof(line))) {
      Serial.println(line);
      char status[96];
      snprintf(status, sizeof(status), "SCANNING  %.80s", line);
      launcher_splash_status(status);
    }
    if (done) break;
    lv_timer_handler();
    delay(5);
  }
  Serial.printf("catalog: %u systems in %lu ms\n", (unsigned)n, (unsigned long)(millis() - t0));
  if (!n) Serial.printf("catalog: %s\n", rm_catalog_error());
  launcher_art_begin(CARD);
  t0 = millis();
  while (launcher_art_step()) lv_timer_handler();
  if (launcher_art_built())
    Serial.printf("art cache: %u pictures in %lu ms\n", (unsigned)launcher_art_built(), (unsigned long)(millis() - t0));
  launcher_splash_status("READY");
  while (!launcher_splash_ready()) {
    lv_timer_handler();
    delay(5);
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 2000) delay(10);
  Serial.setTxTimeoutMs(0);
  Serial.printf("\nRetro_Metro %s\n", RETRO_METRO_VERSION);

  if (!hal_storage_mount(true)) fatal("SD card", hal_storage_last_error());
  rm_theme_scan(CARD, log_line);
  rm_settings_set_choices("ui.theme", rm_theme_choices());
  rm_bezel_scan(CARD);
  rm_settings_set_choices("game.bezel", rm_bezel_choices());
  rm_settings_load((std::string(CARD) + "/retro_metro/settings.json").c_str());

  screen_begin();
  g_s.screen = (uint16_t *)heap_caps_aligned_calloc(128, 1, (size_t)RM_SCREEN_W * RM_SCREEN_H * 2, MALLOC_CAP_SPIRAM);
  if (!g_s.screen) fatal("screen buffer", "out of PSRAM");


  rm_audio_ring_init(RM_AUDIO_RING_TARGET_DEFAULT);
  if (!hal_audio_init(RM_GAME_SAMPLE_RATE)) Serial.printf("audio: %s (playing silently)\n", hal_audio_last_error());
  else Serial.printf("audio: %s\n", hal_audio_last_error());
  if (!hal_gamepad_init(log_line)) Serial.printf("gamepads: %s\n", hal_gamepad_last_error());

#ifdef RM_BOARD_ESP32_P4_EV


  if (!hal_net_init()) Serial.printf("wifi pre-init: %s\n", hal_net_last_error());
#endif



  rm_net_begin(CARD);
  rm_scrape_begin(CARD);
  rm_web_begin(CARD, [](uint64_t *total, uint64_t *free_bytes) {
    *total = SD_MMC.totalBytes();
    *free_bytes = *total - SD_MMC.usedBytes();
    return *total != 0;
  });
  rm_web_set_log([](const char *line) { Serial.println(line); });
  rm_net_web(rm_settings_get("net.web") != 0);
  rm_net_set_log([](const char *line) { Serial.println(line); });
  rm_net_set_clock([](int64_t when) {
    struct timeval tv = {(time_t)when, 0};
    settimeofday(&tv, nullptr);
  });
#if defined(RM_BOARD_ESP32_P4_EV) && defined(CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY)
  BaseType_t net_ok = xTaskCreatePinnedToCoreWithCaps([](void *) { rm_net_run(); }, "rm_net", NET_STACK, nullptr, 1,
                                                      nullptr, 0, MALLOC_CAP_SPIRAM);
#else
  BaseType_t net_ok = xTaskCreatePinnedToCore([](void *) { rm_net_run(); }, "rm_net", NET_STACK, nullptr, 1, nullptr, 0);
#endif
  if (net_ok == pdPASS)
    rm_net_enable(rm_settings_get("net.wifi") != 0);
  else Serial.println("wifi: couldn't start its task");




  if (xTaskCreatePinnedToCore(game_task, "rm_game", GAME_STACK, nullptr, 5, nullptr, 1) != pdPASS)
    fatal("game", "couldn't start the game task");
  g_psem = xSemaphoreCreateBinary();



  if (!g_psem || xTaskCreatePinnedToCore(presenter_task, "rm_present", 4096, nullptr, 4, nullptr, 0) != pdPASS)
    g_psem = nullptr;




  heap_caps_malloc_extmem_enable(0);

  splash_and_scan();
  launcher_create(ART, &g_platform);
  Serial.printf("ready: free internal %u KB, PSRAM %u KB\n",
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}


static void log_memory() {
  static uint32_t last;
  if (millis() - last < 10000) return;
  last = millis();







  printf("mem: internal %u KB free (lowest %u KB), PSRAM %u KB free\n",
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
         (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
         (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  if (uint32_t n = g_gt_frames) {
    uint32_t e = g_gt_emulated;
    printf("game: %.1f frames/s emulated, %.1f shown; per frame shown: %.1f ms presenting\n", e / 10.0,
           n / 10.0, g_gt_present_us / 1000.0 / n);
    g_gt_frames = g_gt_present_us = g_gt_emulated = 0;
  }
  if (rm_game_active() && !strcmp(rm_game_system(), "gba")) {
    uint64_t f, us, rus, ch, cm;
    uint32_t mx;
    gba_perf_stats(&f, &us, &rus, &mx, &ch, &cm);
    if (f) printf("gba: %.2f ms/frame avg (max %.2f, render %.2f), rom cache %lu hit / %lu miss\n",
                  us / 1000.0 / f, mx / 1000.0, rus / 1000.0 / f, (unsigned long)ch, (unsigned long)cm);
  }
  if (g_ft.frames) {
    uint32_t n = g_ft.frames;
    printf("launcher: %.1f fps; per frame: draw %.1f ms, blit %.1f ms, swap wait %.1f ms, redrawn %u%% of the screen\n",
                  n / 10.0, g_ft.draw_us / 1000.0 / n, g_ft.blit_us / 1000.0 / n, g_ft.swap_us / 1000.0 / n,
                  (unsigned)(g_ft.pixels * 100 / n / ((uint64_t)RM_SCREEN_W * RM_SCREEN_H)));
    g_ft.frames = g_ft.draw_us = g_ft.blit_us = g_ft.swap_us = 0;
    g_ft.pixels = 0;
  }
}

void loop() {
  log_memory();
  uint32_t now = millis();
  drive(pads_held() | touch_held(now), now);
  if (rm_game_runner_playing()) {
    delay(4);
    return;
  }
  uint32_t next = lv_timer_handler();
  delay(next < 5 ? next : 5);
}