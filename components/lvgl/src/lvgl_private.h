/**
 * @file lvgl_private.h
 */

#ifndef LVGL_PRIVATE_SRC_H
#define LVGL_PRIVATE_SRC_H

/*********************
 *      INCLUDES
 *********************/

/* Give access to the public API from the private API */
#include "lvgl_public.h"

#include "core/lv_global.h"
#include "core/lv_group_private.h"
#include "core/lv_obj_class_private.h"
#include "core/lv_obj_draw_private.h"
#include "core/lv_obj_event_private.h"
#include "core/lv_obj_private.h"
#include "core/lv_obj_scroll_private.h"
#include "core/lv_obj_style_private.h"
#include "core/lv_observer_private.h"
#include "core/lv_refr_private.h"
#include "core/lv_obj_style_internal.h"
#include "core/lv_obj_style_internal_gen.h"
#include "display/lv_display_private.h"
#include "draw/convert/lv_draw_buf_convert.h"
#include "draw/espressif/ppa/lv_draw_ppa.h"
#include "draw/espressif/ppa/lv_draw_ppa_private.h"
#include "draw/lv_draw_buf_private.h"
#include "draw/lv_draw_image_private.h"
#include "draw/lv_draw_label_private.h"
#include "draw/lv_draw_private.h"
#include "draw/lv_draw_vector_private.h"
#include "draw/sw/blend/lv_draw_sw_blend.h"
#include "draw/sw/blend/lv_draw_sw_blend_private.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_a8.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_al88.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_argb8888.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_argb8888_premultiplied.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_i1.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_l8.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_rgb565.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_rgb565_swapped.h"
#include "draw/sw/blend/lv_draw_sw_blend_to_rgb888.h"
#include "draw/sw/lv_draw_sw.h"
#include "draw/sw/lv_draw_sw_grad.h"
#include "draw/sw/lv_draw_sw_mask.h"
#include "draw/sw/lv_draw_sw_mask_private.h"
#include "draw/sw/lv_draw_sw_private.h"
#include "font/lv_font_private.h"
#include "fs/lv_fs_private.h"
#include "image/lv_image_decoder_private.h"
#include "indev/lv_indev_gesture_private.h"
#include "indev/lv_indev_private.h"
#include "indev/lv_indev_scroll.h"
#include "layouts/lv_layout_private.h"
#include "libs/rle/lv_rle_private.h"
#include "misc/lv_style_private.h"
#include "misc/cache/class/lv_cache_class.h"
#include "misc/cache/class/lv_cache_lru_ll.h"
#include "misc/cache/class/lv_cache_lru_rb.h"
#include "misc/cache/class/lv_cache_sc_da.h"
#include "misc/cache/instance/lv_cache_instance.h"
#include "misc/cache/instance/lv_image_cache.h"
#include "misc/cache/instance/lv_image_header_cache.h"
#include "misc/cache/lv_cache.h"
#include "misc/cache/lv_cache_entry.h"
#include "misc/cache/lv_cache_entry_private.h"
#include "misc/lv_anim_private.h"
#include "misc/lv_anim_timeline_private.h"
#include "misc/lv_area_private.h"
#include "misc/lv_array.h"
#include "misc/lv_bidi_private.h"
#include "misc/lv_circle_buf_private.h"
#include "misc/lv_event_private.h"
#include "misc/lv_iter_private.h"
#include "misc/lv_lru.h"
#include "misc/lv_pending.h"
#include "misc/lv_rb_private.h"
#include "misc/lv_text_ap.h"
#include "misc/lv_text_private.h"
#include "misc/lv_timer_private.h"
#include "misc/lv_tree.h"
#include "misc/lv_utils.h"
#include "osal/lv_cmsis_rtos2.h"
#include "osal/lv_freertos.h"
#include "osal/lv_linux.h"
#include "osal/lv_mqx.h"
#include "osal/lv_os_none.h"
#include "osal/lv_os_private.h"
#include "osal/lv_pthread.h"
#include "osal/lv_rtthread.h"
#include "osal/lv_sdl2.h"
#include "osal/lv_windows.h"
#include "stdlib/builtin/lv_tlsf.h"
#include "stdlib/builtin/lv_tlsf_private.h"
#include "themes/lv_theme_private.h"
#include "tick/lv_tick_private.h"
#include "widgets/animimage/lv_animimage_private.h"
#include "widgets/arc/lv_arc_private.h"
#include "widgets/arclabel/lv_arclabel_private.h"
#include "widgets/bar/lv_bar_private.h"
#include "widgets/button/lv_button_private.h"
#include "widgets/buttonmatrix/lv_buttonmatrix_private.h"
#include "widgets/calendar/lv_calendar_private.h"
#include "widgets/canvas/lv_canvas_private.h"
#include "widgets/chart/lv_chart_private.h"
#include "widgets/checkbox/lv_checkbox_private.h"
#include "widgets/dropdown/lv_dropdown_private.h"
#include "widgets/image/lv_image_private.h"
#include "widgets/imagebutton/lv_imagebutton_private.h"
#include "widgets/keyboard/lv_keyboard_private.h"
#include "widgets/label/lv_label_private.h"
#include "widgets/led/lv_led_private.h"
#include "widgets/line/lv_line_private.h"
#include "widgets/menu/lv_menu_private.h"
#include "widgets/msgbox/lv_msgbox_private.h"
#include "widgets/roller/lv_roller_private.h"
#include "widgets/scale/lv_scale_private.h"
#include "widgets/slider/lv_slider_private.h"
#include "widgets/span/lv_span_private.h"
#include "widgets/spinbox/lv_spinbox_private.h"
#include "widgets/spinner/lv_spinner_private.h"
#include "widgets/switch/lv_switch_private.h"
#include "widgets/table/lv_table_private.h"
#include "widgets/tabview/lv_tabview_private.h"
#include "widgets/textarea/lv_textarea_private.h"
#include "widgets/tileview/lv_tileview_private.h"
#include "widgets/win/lv_win_private.h"

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**********************
 *      MACROS
 **********************/

#endif /* LVGL_PRIVATE_SRC_H */
