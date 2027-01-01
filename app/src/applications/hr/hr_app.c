/*
 * This file is part of ZSWatch project <https://github.com/zswatch/>.
 * Copyright (c) 2025 ZSWatch Project.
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

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/logging/log.h>
#include <lvgl.h>
#include <zephyr/random/random.h>

#include "lvgl_editor_gen.h"
#include "hr_overview_ui.h"
#include "hr_app_debug_gen.h"
#include "hr_app_graph_gen.h"
#include "managers/zsw_app_manager.h"
#include "ui/utils/zsw_ui_utils.h"
#include "ui/zsw_ui_widgets.h"
#include "ui/zsw_ui_theme.h"
#include "managers/zsw_hr_manager.h"

LOG_MODULE_REGISTER(hr_app, LOG_LEVEL_DBG);

/* LVGL switches to vertical bars when the point count reaches the chart width. */
#define GRAPH_MAX_POINTS  96
#define GRAPH_MIN_MINUTES 10

static const char *const activity_labels[] = {"Rest", "Other", "Walk", "Run", "Bike"};
static const char *const skin_contact_labels[] = {"Unknown", "Off Skin", "On Subject", "On Skin"};

static lv_obj_t *root_page;
static lv_obj_t *tv;
static lv_obj_t *tile_graph;
static lv_obj_t *tile_debug;
static lv_obj_t *page_dots;
static lv_obj_t *hr_chart;
static lv_chart_series_t *hr_series;
static lv_obj_t *graph_span_label;
static lv_timer_t *update_timer;

static void hr_app_start(lv_obj_t *root, lv_group_t *group);
static void hr_app_stop(void);

ZSW_LV_IMG_DECLARE(app_icon_hr);

static application_t app = {
    .name = "HR",
    .icon = ZSW_LV_IMG_USE(app_icon_hr),
    .start_func = hr_app_start,
    .stop_func = hr_app_stop,
    .category = ZSW_APP_CATEGORY_ROOT,
};

static lv_obj_tree_walk_res_t configure_chart(lv_obj_t *obj, void *user_data)
{
    LV_UNUSED(user_data);
    if (!lv_obj_check_type(obj, &lv_chart_class)) {
        return LV_OBJ_TREE_WALK_NEXT;
    }

    hr_chart = obj;
    hr_series = lv_chart_get_series_next(hr_chart, NULL);
    lv_chart_set_type(hr_chart, LV_CHART_TYPE_LINE);
    lv_obj_set_style_size(hr_chart, 3, 3, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(hr_chart, 2, LV_PART_ITEMS);

    lv_obj_t *scale = lv_obj_get_child_by_type(hr_chart, 0, &lv_scale_class);
    if (scale) {
        lv_scale_set_range(scale, 40, 130);
        lv_scale_set_total_tick_count(scale, 5);
        lv_scale_set_major_tick_every(scale, 1);
        lv_obj_set_style_line_width(scale, 0, LV_PART_INDICATOR);
        lv_obj_set_style_line_width(scale, 0, LV_PART_MAIN);
    }
    return LV_OBJ_TREE_WALK_END;
}

#ifndef CONFIG_ARCH_POSIX
static void update_graph(void)
{
    uint8_t *bpm = lv_malloc(ZSW_HR_MINUTES);
    if (!bpm) {
        return;
    }
    size_t count = zsw_hr_manager_get_minutes(bpm, ZSW_HR_MINUTES);
    size_t first = 0;
    while (first < count && !bpm[first]) {
        first++;
    }
    if (first == count) {
        lv_chart_set_all_values(hr_chart, hr_series, LV_CHART_POINT_NONE);
        lv_label_set_text(graph_span_label, "No history yet");
        lv_free(bpm);
        return;
    }

    size_t span = MIN(count, MAX(count - first, GRAPH_MIN_MINUTES));
    size_t per_point = DIV_ROUND_UP(span, GRAPH_MAX_POINTS);
    size_t points = DIV_ROUND_UP(span, per_point);

    lv_chart_set_point_count(hr_chart, points);
    int32_t *values = lv_chart_get_series_y_array(hr_chart, hr_series);
    /* Anchor the last bucket at the current minute. Empty buckets remain gaps. */
    size_t start = count - span;
    size_t latest = 0;
    for (size_t p = 0; p < points; p++) {
        size_t end = count - (points - 1 - p) * per_point;
        uint32_t sum = 0;
        uint32_t n = 0;
        for (size_t i = start; i < end; i++) {
            if (bpm[i]) {
                sum += bpm[i];
                n++;
                latest = i;
            }
        }
        values[p] = n ? (int32_t)(sum / n) : LV_CHART_POINT_NONE;
        start = end;
    }
    lv_free(bpm);
    lv_chart_refresh(hr_chart);

    unsigned age = count - 1 - latest;
    lv_label_set_text_fmt(graph_span_label, "%u %s - latest %u %s ago",
                          (unsigned)(span < 60 ? span : span / 60), span < 60 ? "min" : "h",
                          age < 60 ? age : age / 60, age < 60 ? "min" : "h");
}
#endif

static void update_ui_from_sample(const struct zsw_hr_sample *sample)
{
    char buf[32];
    int activity = sample->activity_class;
    int skin = sample->skin_contact_state;

    lv_subject_set_int(&hr_bpm, sample->heart_rate_bpm);
    lv_subject_set_int(&hr_confidence, sample->heart_rate_confidence);
    lv_subject_set_int(&hr_spo2, sample->spo2_percent);
    lv_subject_set_int(&hr_spo2_confidence, sample->spo2_confidence);
    lv_subject_set_int(&hr_rr_interval, sample->respiration_rate);
    lv_subject_set_int(&hr_rr_confidence, sample->respiration_confidence);
    lv_subject_set_int(&hr_skin_contact, skin);
    lv_subject_set_int(&hr_activity, activity);

    snprintf(buf, sizeof(buf), "%d", sample->heart_rate_bpm);
    lv_subject_copy_string(&hr_bpm_text, buf);
    snprintf(buf, sizeof(buf), "%d%%", sample->heart_rate_confidence);
    lv_subject_copy_string(&hr_confidence_text, buf);
    snprintf(buf, sizeof(buf), "%d%%", sample->spo2_percent);
    lv_subject_copy_string(&hr_spo2_text, buf);
    snprintf(buf, sizeof(buf), "%d", sample->respiration_rate);
    lv_subject_copy_string(&hr_rr_text, buf);
    lv_subject_copy_string(&hr_activity_text, (unsigned)activity < ARRAY_SIZE(activity_labels) ?
                           activity_labels[activity] : "Unknown");
    lv_subject_copy_string(&hr_skin_text, (unsigned)skin < ARRAY_SIZE(skin_contact_labels) ?
                           skin_contact_labels[skin] : "Unknown");
}

#ifdef CONFIG_ARCH_POSIX
static uint32_t fake_counter;

static void update_simulated_sample(void)
{
    fake_counter++;
    int hr = 60 + fake_counter % 20 + sys_rand32_get() % 5;
    const struct zsw_hr_sample sample = {
        .heart_rate_bpm = hr,
        .heart_rate_confidence = fake_counter < 10 ? 30 + fake_counter * 5 : 70 + sys_rand32_get() % 10,
        .spo2_percent = 97 + sys_rand32_get() % 3,
        .spo2_confidence = 80 + sys_rand32_get() % 15,
        .respiration_rate = 60000 / hr + sys_rand32_get() % 50 - 25,
        .respiration_confidence = 65 + sys_rand32_get() % 20,
        .skin_contact_state = sys_rand32_get() % 10 < 8 ? 3 : 2,
        .activity_class = (fake_counter / 30) % ARRAY_SIZE(activity_labels),
    };
    update_ui_from_sample(&sample);
}
#endif

static void update_timer_cb(lv_timer_t *timer)
{
    if (app.current_state != ZSW_APP_STATE_UI_VISIBLE) {
        return;
    }
#ifdef CONFIG_ARCH_POSIX
    LV_UNUSED(timer);
    update_simulated_sample();
#else
    static uint32_t last_graph_sequence;
    static int64_t last_graph_update_ms;
    struct zsw_hr_manager_snapshot snapshot;
    int64_t now = k_uptime_get();
    lv_obj_t *active = lv_tileview_get_tile_active(tv);

    zsw_hr_manager_get_snapshot(&snapshot);
    hr_overview_ui_update(&snapshot, now);
    bool show_report = active == tile_debug && snapshot.has_report;
    update_ui_from_sample(show_report ? &snapshot.report : &snapshot.sample);
    if (!show_report && !snapshot.has_sample) {
        lv_subject_copy_string(&hr_bpm_text, "--");
        lv_subject_copy_string(&hr_confidence_text, "--");
    }
    if (active == tile_graph && hr_series &&
        (!timer || snapshot.sequence != last_graph_sequence || now - last_graph_update_ms >= 60000)) {
        last_graph_sequence = snapshot.sequence;
        last_graph_update_ms = now;
        update_graph();
    }
#endif
}

static void on_tileview_change(lv_event_t *e)
{
    LV_UNUSED(e);
    lv_obj_t *active = lv_tileview_get_tile_active(tv);
    if (!active) {
        return;
    }
    zsw_ui_page_dots_set_page(page_dots, lv_obj_get_index(active));
    update_timer_cb(NULL);
}

static void hr_app_start(lv_obj_t *root, lv_group_t *group)
{
    root_page = zsw_ui_page_create(root);
    tv = lv_tileview_create(root_page);
    lv_obj_set_style_pad_all(tv, 0, LV_PART_MAIN);
    lv_obj_set_size(tv, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *tile_overview = lv_tileview_add_tile(tv, 0, 0, LV_DIR_HOR);
    tile_graph = lv_tileview_add_tile(tv, 1, 0, LV_DIR_HOR);
    tile_debug = lv_tileview_add_tile(tv, 2, 0, LV_DIR_HOR);

    hr_overview_ui_create(tile_overview, group);
    hr_app_debug_create(tile_debug);
    lv_obj_t *graph = hr_app_graph_create(tile_graph);
    graph_span_label = zsw_ui_label_create(graph, "No history yet", montserrat_10, ZSW_COLOR_TEXT_DIM);
    lv_obj_add_flag(graph_span_label, LV_OBJ_FLAG_FLOATING);
    lv_obj_align(graph_span_label, LV_ALIGN_TOP_MID, 0, 199);
    lv_obj_tree_walk(graph, configure_chart, NULL);

    page_dots = zsw_ui_page_dots_create(root_page, 3);
    lv_obj_add_event_cb(tv, on_tileview_change, LV_EVENT_VALUE_CHANGED, NULL);
    update_timer_cb(NULL);
    update_timer = lv_timer_create(update_timer_cb, 1000, NULL);
    LOG_INF("HR App started");
}

static void hr_app_stop(void)
{
    if (update_timer) {
        lv_timer_delete(update_timer);
        update_timer = NULL;
    }
    lv_obj_delete(root_page);
    root_page = NULL;
    tv = NULL;
    tile_debug = NULL;
    tile_graph = NULL;
    hr_chart = NULL;
    graph_span_label = NULL;
    hr_series = NULL;
    page_dots = NULL;
#ifdef CONFIG_ARCH_POSIX
    fake_counter = 0;
#endif
    LOG_INF("HR App stopped");
}

static int hr_app_init(void)
{
    zsw_app_manager_add_application(&app);
    return 0;
}

SYS_INIT(hr_app_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
