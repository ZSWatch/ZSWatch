/*
 * This file is part of ZSWatch project <https://github.com/zswatch/>.
 * Copyright (c) 2026 ZSWatch Project.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include <errno.h>
#include <lvgl.h>
#include <zephyr/input/input.h>
#include <zephyr/logging/log.h>

#include "zsw_recording_overlay.h"
#include "managers/zsw_recording_manager.h"
#include "ui/zsw_ui.h"
#include "ui/zsw_overlay_manager.h"
#include "ui/zsw_ui_theme.h"

LOG_MODULE_REGISTER(zsw_recording_overlay, LOG_LEVEL_INF);

#define OVERLAY_UPDATE_MS  200
#define DISP_SIZE          240

static lv_obj_t *overlay_container;
static lv_obj_t *red_dot;
static lv_obj_t *time_label;
static lv_obj_t *level_bar;
static lv_timer_t *update_timer;
static uint32_t recording_start_ms;
static bool dot_visible;
static uint32_t blink_counter;

static void overlay_show(lv_obj_t *parent, lv_group_t *group);
static void overlay_close(void);

static zsw_overlay_t overlay = {
    .name = "Recording",
    .priority = 30,
    .blocks_input = true,
    .show = overlay_show,
    .close = overlay_close,
};

static void stop_btn_cb(lv_event_t *e)
{
    LV_UNUSED(e);
    zsw_overlay_close(&overlay);
}

static bool owns_recording(void)
{
    return zsw_recording_manager_is_recording() && recording_start_ms == zsw_recording_manager_get_start_time_ms();
}

static void overlay_timer_cb(lv_timer_t *timer)
{
    LV_UNUSED(timer);

    if (!owns_recording()) {
        zsw_overlay_close(&overlay);
        return;
    }

    blink_counter++;
    if (blink_counter >= 2) {
        blink_counter = 0;
        dot_visible = !dot_visible;
        lv_obj_set_style_opa(red_dot, dot_visible ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }

    uint32_t elapsed = zsw_recording_manager_get_elapsed_ms();
    uint32_t secs = elapsed / 1000;
    uint32_t mins = secs / 60;
    secs %= 60;
    lv_label_set_text_fmt(time_label, "%02u:%02u", mins, secs);

    uint8_t level = zsw_recording_manager_get_audio_level();
    lv_bar_set_value(level_bar, level, LV_ANIM_ON);
}

bool zsw_recording_overlay_handle_key(uint16_t code)
{
    if (code != INPUT_KEY_1 && code != INPUT_KEY_F1) {
        return false;
    }
    if (zsw_overlay_is_shown(&overlay)) {
        // Auto-stop can run while the display sleeps and the overlay timer is paused.
        bool was_recording = zsw_recording_manager_is_recording();
        zsw_overlay_close(&overlay);
        if (was_recording || code == INPUT_KEY_1) {
            return true;
        }
    } else if (code == INPUT_KEY_1) {
        return false;
    }

    int ret = zsw_recording_manager_start();
    if (ret == 0) {
        recording_start_ms = zsw_recording_manager_get_start_time_ms();
        zsw_overlay_show(&overlay);
    } else if (ret != -EALREADY) {
        LOG_WRN("Quick record failed: %d", ret);
    }
    return true;
}

static void overlay_show(lv_obj_t *parent, lv_group_t *group)
{
    overlay_container = lv_obj_create(parent);
    lv_obj_set_size(overlay_container, DISP_SIZE, DISP_SIZE);
    lv_obj_center(overlay_container);
    lv_obj_set_style_bg_color(overlay_container, lv_color_make(0x1a, 0x1a, 0x2e), 0);
    lv_obj_set_style_bg_opa(overlay_container, LV_OPA_90, 0);
    lv_obj_set_style_border_width(overlay_container, 0, 0);
    lv_obj_set_style_radius(overlay_container, 0, 0);
    lv_obj_set_style_pad_all(overlay_container, 0, 0);
    lv_obj_remove_flag(overlay_container, LV_OBJ_FLAG_SCROLLABLE);

    red_dot = lv_obj_create(overlay_container);
    lv_obj_set_size(red_dot, 18, 18);
    lv_obj_set_style_radius(red_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(red_dot, zsw_color_red(), 0);
    lv_obj_set_style_bg_opa(red_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(red_dot, 0, 0);
    lv_obj_set_style_pad_all(red_dot, 0, 0);
    lv_obj_remove_flag(red_dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(red_dot, LV_ALIGN_TOP_MID, 0, 50);

    dot_visible = true;
    blink_counter = 0;

    lv_obj_t *rec_label = lv_label_create(overlay_container);
    lv_label_set_text(rec_label, "Recording");
    lv_obj_set_style_text_font(rec_label, ZSW_FONT_BODY, 0);
    lv_obj_set_style_text_color(rec_label, zsw_color_red(), 0);
    lv_obj_align(rec_label, LV_ALIGN_TOP_MID, 0, 75);

    time_label = lv_label_create(overlay_container);
    lv_label_set_text(time_label, "00:00");
    lv_obj_set_style_text_font(time_label, ZSW_FONT_HEADLINE, 0);
    lv_obj_set_style_text_color(time_label, lv_color_white(), 0);
    lv_obj_align(time_label, LV_ALIGN_CENTER, 0, -10);

    level_bar = lv_bar_create(overlay_container);
    lv_obj_set_size(level_bar, 120, 8);
    lv_bar_set_range(level_bar, 0, 100);
    lv_bar_set_value(level_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(level_bar, zsw_color_dark_gray(), 0);
    lv_obj_set_style_bg_color(level_bar, zsw_color_blue(), LV_PART_INDICATOR);
    lv_obj_set_style_radius(level_bar, 4, 0);
    lv_obj_set_style_radius(level_bar, 4, LV_PART_INDICATOR);
    lv_obj_align(level_bar, LV_ALIGN_CENTER, 0, 20);

    lv_obj_t *stop_btn = lv_btn_create(overlay_container);
    lv_obj_set_size(stop_btn, 120, 44);
    lv_obj_set_style_bg_color(stop_btn, zsw_color_red(), 0);
    lv_obj_set_style_radius(stop_btn, 22, 0);
    lv_obj_align(stop_btn, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_add_event_cb(stop_btn, stop_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *stop_label = lv_label_create(stop_btn);
    lv_label_set_text(stop_label, LV_SYMBOL_STOP " Stop");
    lv_obj_set_style_text_font(stop_label, ZSW_FONT_BODY, 0);
    lv_obj_set_style_text_color(stop_label, lv_color_white(), 0);
    lv_obj_center(stop_label);

    lv_group_add_obj(group, stop_btn);
    lv_group_focus_obj(stop_btn);

    update_timer = lv_timer_create(overlay_timer_cb, OVERLAY_UPDATE_MS, NULL);

    LOG_INF("Recording overlay shown");
}

static void overlay_close(void)
{
    if (owns_recording()) {
        zsw_recording_manager_stop();
    }

    if (update_timer) {
        lv_timer_delete(update_timer);
        update_timer = NULL;
    }

    if (overlay_container) {
        lv_obj_del(overlay_container);
        overlay_container = NULL;
        red_dot = NULL;
        time_label = NULL;
        level_bar = NULL;
    }

    LOG_INF("Recording overlay hidden");
}
