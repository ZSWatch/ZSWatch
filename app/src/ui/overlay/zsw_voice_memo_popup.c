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

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include <zephyr/kernel.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/logging/log.h>
#include <lvgl.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#include "zsw_voice_memo_popup.h"
#include "events/zsw_voice_memo_event.h"
#include "managers/zsw_recording_manager.h"
#include "ble/gadgetbridge/ble_gadgetbridge.h"
#include "ui/zsw_ui.h"
#include "ui/zsw_overlay_manager.h"
#include "ui/zsw_ui_theme.h"
#include "ui/zsw_ui_widgets.h"

LOG_MODULE_REGISTER(zsw_voice_memo_popup, LOG_LEVEL_INF);

#define DISP_WIDTH   240
#define DISP_HEIGHT  240
#define AUTO_DISMISS_MS 20000

ZBUS_CHAN_DECLARE(voice_memo_result_chan);

static lv_obj_t *popup_container;
static char popup_filename[32];

static struct k_work show_popup_work;
static char pending_title[128];
static char pending_filename[32];
static char pending_action_type[20];
static char pending_datetime[32];

static void popup_show(lv_obj_t *parent, lv_group_t *group);
static void popup_close(void);
static bool popup_back(void);

static zsw_overlay_t overlay = {
    .name = "Voice memo",
    .priority = 20,
    .blocks_input = true,
    .timeout_ms = AUTO_DISMISS_MS,
    .show = popup_show,
    .close = popup_close,
    .back = popup_back,
};

static void popup_close(void)
{
    if (popup_container) {
        lv_obj_del(popup_container);
        popup_container = NULL;
    }
}

/* Back is ignored, so the Undo is not lost by accident. */
static bool popup_back(void)
{
    return true;
}

static void undo_btn_cb(lv_event_t *e)
{
    LV_UNUSED(e);
    LOG_INF("Undo requested for: %s", popup_filename);
    zsw_recording_manager_delete(popup_filename);
    ble_gadgetbridge_send_voice_memo_undo(popup_filename);
    zsw_overlay_close(&overlay);
}

static void popup_show(lv_obj_t *parent, lv_group_t *group)
{
    strncpy(popup_filename, pending_filename, sizeof(popup_filename) - 1);
    popup_filename[sizeof(popup_filename) - 1] = '\0';

    popup_container = lv_obj_create(parent);
    lv_obj_set_size(popup_container, DISP_WIDTH, DISP_HEIGHT);
    lv_obj_set_style_bg_color(popup_container, lv_color_make(0x1a, 0x1a, 0x2e), 0);
    lv_obj_set_style_bg_opa(popup_container, LV_OPA_90, 0);
    lv_obj_set_style_border_width(popup_container, 0, 0);
    lv_obj_set_style_radius(popup_container, 0, 0);
    lv_obj_set_style_pad_all(popup_container, 0, 0);
    lv_obj_center(popup_container);

    const char *type_icon = LV_SYMBOL_OK;
    const char *type_label = "Saved";
    lv_color_t type_color = lv_color_make(0x4c, 0xaf, 0x50); /* green */

    if (strcmp(pending_action_type, "calendar_event") == 0) {
        type_icon = LV_SYMBOL_LIST;
        type_label = "Calendar Event";
        type_color = zsw_color_blue();
    } else if (strcmp(pending_action_type, "task") == 0) {
        type_icon = LV_SYMBOL_OK;
        type_label = "Task";
        type_color = lv_color_make(0xff, 0x98, 0x00); /* orange */
    } else if (strcmp(pending_action_type, "reminder") == 0) {
        type_icon = LV_SYMBOL_BELL;
        type_label = "Reminder";
        type_color = lv_color_make(0xab, 0x47, 0xbc); /* purple */
    }

    lv_obj_t *icon = zsw_ui_label_create(popup_container, type_icon, ZSW_FONT_HEADLINE, type_color);
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 30);

    lv_obj_t *header = zsw_ui_label_create(popup_container, type_label, ZSW_FONT_BODY, type_color);
    lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 65);

    lv_obj_t *title_lbl = zsw_ui_label_create(popup_container, pending_title, ZSW_FONT_TEXT, ZSW_COLOR_TEXT);
    lv_obj_set_width(title_lbl, DISP_WIDTH - 50);
    lv_label_set_long_mode(title_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_align(title_lbl, LV_ALIGN_TOP_MID, 0, 90);

    if (pending_datetime[0] != '\0') {
        char time_buf[64];
        struct tm t = {0};
        if (strptime(pending_datetime, "%Y-%m-%dT%H:%M", &t) != NULL) {
            strftime(time_buf, sizeof(time_buf), "%b %d, %H:%M", &t);
        } else {
            strncpy(time_buf, pending_datetime, sizeof(time_buf) - 1);
            time_buf[sizeof(time_buf) - 1] = '\0';
        }

        lv_obj_t *dt_lbl = zsw_ui_label_create(popup_container, time_buf, ZSW_FONT_BODY, ZSW_COLOR_TEXT_DIM);
        lv_obj_set_width(dt_lbl, DISP_WIDTH - 40);
        lv_obj_align(dt_lbl, LV_ALIGN_CENTER, 0, 20);
    }

    lv_obj_t *undo_btn = lv_btn_create(popup_container);
    lv_obj_set_size(undo_btn, 120, 44);
    lv_obj_set_style_bg_color(undo_btn, zsw_color_red(), 0);
    lv_obj_set_style_radius(undo_btn, 22, 0);
    lv_obj_align(undo_btn, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_obj_add_event_cb(undo_btn, undo_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_group_add_obj(group, undo_btn);
    lv_group_focus_obj(undo_btn);

    lv_obj_t *undo_label = zsw_ui_label_create(undo_btn, "Undo", ZSW_FONT_BODY, ZSW_COLOR_TEXT);
    lv_obj_center(undo_label);
}

static void show_popup_work_fn(struct k_work *work)
{
    ARG_UNUSED(work);
    zsw_overlay_show_async(&overlay);
}

static void on_voice_memo_result(const struct zbus_channel *chan)
{
    const struct zsw_voice_memo_result_event *evt = zbus_chan_const_msg(chan);

    strncpy(pending_title, evt->title, sizeof(pending_title) - 1);
    pending_title[sizeof(pending_title) - 1] = '\0';
    strncpy(pending_filename, evt->filename, sizeof(pending_filename) - 1);
    pending_filename[sizeof(pending_filename) - 1] = '\0';
    strncpy(pending_action_type, evt->action_type, sizeof(pending_action_type) - 1);
    pending_action_type[sizeof(pending_action_type) - 1] = '\0';
    strncpy(pending_datetime, evt->datetime, sizeof(pending_datetime) - 1);
    pending_datetime[sizeof(pending_datetime) - 1] = '\0';

    k_work_submit(&show_popup_work);
}

ZBUS_LISTENER_DEFINE(voice_memo_popup_result_lis, on_voice_memo_result);

void zsw_voice_memo_popup_init(void)
{
    k_work_init(&show_popup_work, show_popup_work_fn);
    LOG_INF("Voice memo popup initialized");
}
