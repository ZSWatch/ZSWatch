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

#include "fitness_ui.h"
#include "fitness_hourly.h"
#include "ui/zsw_ui.h"
#include <lvgl.h>
#include <assert.h>
#include <string.h>
#include <zephyr/sys/util.h>

/* LVGL's chart mapping multiplies the value by the display height in int32_t. */
#define MAX_CHART_STEPS (INT32_MAX / 240)
/* Keeps the middle label of the weekly scale on a whole thousand. */
#define WEEKLY_CHART_TICK_STEPS 2000

static lv_obj_t *root_page = NULL;
static lv_obj_t *ui_step_progress_label = NULL;
static lv_obj_t *ui_weekly_chart = NULL;
static lv_obj_t *ui_weekly_scale = NULL;
static lv_obj_t *ui_step_goal_arc = NULL;
static lv_obj_t *ui_today_progress_label = NULL;
static lv_obj_t *ui_today_goal_arc = NULL;
static lv_obj_t *ui_today_chart = NULL;
static lv_chart_series_t *ui_weekly_chart_series_1 = NULL;
static lv_chart_series_t *ui_today_chart_series = NULL;
static const char *const *chart_bar_names;
static bool weekly_valid[7];
static int32_t selected_weekday = LV_CHART_POINT_NONE;
static uint32_t step_goal;
static lv_obj_t *today_tile;
static lv_obj_t *weekly_tile;
static lv_obj_t *today_button;
static lv_obj_t *weekly_button;

static void page_button_cb(lv_event_t *event)
{
    lv_obj_t *tile = lv_event_get_user_data(event);
    lv_tileview_set_tile(lv_obj_get_parent(tile), tile, LV_ANIM_ON);
}

static void page_changed_cb(lv_event_t *event)
{
    lv_obj_t *tileview = lv_event_get_target(event);
    lv_group_t *group = lv_event_get_user_data(event);
    if (group != NULL) {
        lv_obj_t *button = lv_tileview_get_tile_active(tileview) == today_tile ? weekly_button : today_button;
        lv_group_focus_obj(button);
    }
}

static lv_obj_t *create_page_button(lv_obj_t *parent, const char *text, lv_obj_t *target, lv_group_t *group)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, 80, 22);
    lv_obj_align(button, LV_ALIGN_BOTTOM_MID, 0, -9);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x182330), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, 11, 0);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_add_event_cb(button, page_button_cb, LV_EVENT_CLICKED, target);
    if (group != NULL) {
        lv_group_add_obj(group, button);
    }

    lv_obj_t *label = lv_label_create(button);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

static void weekly_point_pos(lv_obj_t *chart, lv_chart_series_t *series, int id, lv_point_t *point)
{
    if (weekly_valid[id]) {
        lv_chart_get_point_pos_by_id(chart, series, id, point);
        return;
    }

    int count = lv_chart_get_point_count(chart);
    int width = lv_obj_get_content_width(chart);
    int gap = lv_obj_get_style_pad_column(chart, LV_PART_MAIN);
    int block_width = (width - (count - 1) * gap) / count;
    point->x = ((width + gap) * id) / count + block_width / 2;
    point->y = lv_obj_get_content_height(chart);
    int border = lv_obj_get_style_border_width(chart, LV_PART_MAIN);
    point->x += lv_obj_get_style_pad_left(chart, LV_PART_MAIN) + border - lv_obj_get_scroll_left(chart);
    point->y += lv_obj_get_style_pad_top(chart, LV_PART_MAIN) + border - lv_obj_get_scroll_top(chart);
}

static void event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *chart = lv_event_get_target(e);

    if (code == LV_EVENT_VALUE_CHANGED) {
        lv_obj_invalidate(chart);
    } else if (code == LV_EVENT_DRAW_POST_END && chart_bar_names != NULL) {
        lv_layer_t *draw_layer = lv_event_get_layer(e);
        if (!draw_layer) {
            return;
        }

        lv_chart_series_t *ser = lv_chart_get_series_next(chart, NULL);
        if (!ser) {
            return;
        }
        int num_points = lv_chart_get_point_count(chart);

        for (int id = 0; id < num_points; id++) {
            lv_point_t p;
            weekly_point_pos(chart, ser, id, &p);

            // Draw the day of week above each bar
            lv_draw_label_dsc_t draw_label_dsc;
            lv_draw_label_dsc_init(&draw_label_dsc);
            draw_label_dsc.color = zsw_color_red();
            draw_label_dsc.align = LV_TEXT_ALIGN_CENTER;
            draw_label_dsc.text = chart_bar_names[id];
            draw_label_dsc.font = &lv_font_montserrat_12;

            lv_area_t a;
            lv_area_t obj_coords;
            lv_obj_get_coords(chart, &obj_coords);
            a.x1 = obj_coords.x1 + p.x - 15;
            a.x2 = obj_coords.x1 + p.x + 17;
            a.y1 = obj_coords.y1;
            a.y2 = obj_coords.y1 + 20;

            lv_draw_label(draw_layer, &draw_label_dsc, &a);

            // Draw a vertical line to separate the bars
            lv_draw_rect_dsc_t draw_rect_dsc;
            lv_draw_rect_dsc_init(&draw_rect_dsc);
            draw_rect_dsc.bg_opa = LV_OPA_TRANSP;
            draw_rect_dsc.border_color = zsw_color_gray();
            draw_rect_dsc.border_width = 1;
            draw_rect_dsc.border_side = LV_BORDER_SIDE_RIGHT;

            // Note these values are not dynamic, so needs change if graph size changes.
            a.y1 = obj_coords.y1 + 20 - 30;
            a.y2 = obj_coords.y1 + 20 + 99;

            // Don't draw a line after the last bar
            if (id != num_points - 1) {
                lv_draw_rect(draw_layer, &draw_rect_dsc, &a);
            }
        }

        if (lv_chart_get_pressed_point(chart) != LV_CHART_POINT_NONE) {
            selected_weekday = lv_chart_get_pressed_point(chart);
        }
        if (selected_weekday != LV_CHART_POINT_NONE && selected_weekday < num_points &&
            weekly_valid[selected_weekday]) {
            // Draw a rectangle with the value of the point
            // Keep point value drawn until another bar is clicked.
            lv_point_t p;
            weekly_point_pos(chart, ser, selected_weekday, &p);

            lv_coord_t *y_array = lv_chart_get_y_array(chart, ser);
            lv_coord_t value = y_array[selected_weekday];

            char buf[16];
            lv_snprintf(buf, sizeof(buf), LV_SYMBOL_DUMMY"%d", value);

            lv_draw_rect_dsc_t draw_rect_dsc;
            lv_draw_rect_dsc_init(&draw_rect_dsc);
            draw_rect_dsc.bg_color = lv_color_white();
            draw_rect_dsc.bg_opa = LV_OPA_70;
            draw_rect_dsc.radius = 5;
            draw_rect_dsc.bg_image_src = buf;
            draw_rect_dsc.bg_image_recolor = lv_color_black();

            lv_area_t a;
            lv_area_t obj_coords;
            lv_obj_get_coords(chart, &obj_coords);
            a.x1 = obj_coords.x1 + p.x - 20;
            a.x2 = obj_coords.x1 + p.x + 20;
            a.y1 = obj_coords.y1 + p.y - 30;
            a.y2 = obj_coords.y1 + p.y - 10;

            lv_draw_rect(draw_layer, &draw_rect_dsc, &a);
        }
    }
}

static void create_today_chart(lv_obj_t *page)
{
    ui_today_progress_label = lv_label_create(page);
    lv_obj_align(ui_today_progress_label, LV_ALIGN_TOP_MID, 0, 29);
    lv_obj_set_style_text_color(ui_today_progress_label, zsw_color_blue(), 0);
    lv_obj_set_style_text_font(ui_today_progress_label, &lv_font_montserrat_18, 0);
    lv_label_set_text_fmt(ui_today_progress_label, "- / %" PRIu32, step_goal);

    ui_today_chart = lv_chart_create(page);
    lv_obj_set_size(ui_today_chart, 180, 90);
    lv_obj_align(ui_today_chart, LV_ALIGN_CENTER, 0, -5);
    lv_obj_remove_flag(ui_today_chart, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(ui_today_chart, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(ui_today_chart, 1, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ui_today_chart, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(ui_today_chart, 0, LV_PART_MAIN);
    lv_chart_set_type(ui_today_chart, LV_CHART_TYPE_BAR);
    lv_chart_set_point_count(ui_today_chart, FITNESS_HOURS_PER_DAY);
    lv_chart_set_range(ui_today_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 1);
    lv_chart_set_div_line_count(ui_today_chart, 3, 0);
    ui_today_chart_series = lv_chart_add_series(ui_today_chart, zsw_color_blue(), LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_values(ui_today_chart, ui_today_chart_series, LV_CHART_POINT_NONE);

    static const char *const labels[] = {"00", "06", "12", "18", "00"};
    for (int i = 0; i < 5; i++) {
        lv_obj_t *label = lv_label_create(page);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
        lv_label_set_text(label, labels[i]);
        lv_obj_align(label, LV_ALIGN_CENTER, -90 + i * 45, 50);
    }

    lv_obj_t *title = lv_label_create(page);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
    lv_obj_align(title, LV_ALIGN_BOTTOM_MID, 0, -39);
    lv_label_set_text(title, "TODAY");

    ui_today_goal_arc = lv_arc_create(page);
    lv_obj_set_size(ui_today_goal_arc, lv_pct(100), lv_pct(100));
    lv_obj_center(ui_today_goal_arc);
    lv_obj_clear_flag(ui_today_goal_arc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK |
                      LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_arc_set_range(ui_today_goal_arc, 0, step_goal);
    lv_arc_set_value(ui_today_goal_arc, 0);
    lv_arc_set_bg_angles(ui_today_goal_arc, 0, 359);
    lv_arc_set_rotation(ui_today_goal_arc, 270);
    lv_obj_set_style_pad_all(ui_today_goal_arc, 0, LV_PART_MAIN);
    lv_obj_set_style_arc_color(ui_today_goal_arc, lv_color_hex(0x5F6571), LV_PART_MAIN);
    lv_obj_set_style_arc_width(ui_today_goal_arc, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_color(ui_today_goal_arc, lv_color_hex(0xffd147), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(ui_today_goal_arc, 4, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(ui_today_goal_arc, LV_OPA_TRANSP, LV_PART_KNOB);
}

static void create_step_chart(lv_obj_t *ui_root_container, uint16_t max_samples)
{
    ui_step_progress_label = lv_label_create(ui_root_container);
    lv_obj_set_width(ui_step_progress_label, LV_SIZE_CONTENT);   /// 1
    lv_obj_set_height(ui_step_progress_label, LV_SIZE_CONTENT);    /// 1
    lv_obj_set_x(ui_step_progress_label, 0);
    lv_obj_set_y(ui_step_progress_label, -90);
    lv_obj_set_align(ui_step_progress_label, LV_ALIGN_CENTER);
    lv_obj_set_style_text_color(ui_step_progress_label, zsw_color_blue(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ui_step_progress_label, &lv_font_montserrat_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text_fmt(ui_step_progress_label, "- / %" PRIu32, step_goal);

    ui_weekly_chart = lv_chart_create(ui_root_container);
    lv_obj_set_width(ui_weekly_chart, 231);
    lv_obj_set_height(ui_weekly_chart, 120);
    lv_obj_set_x(ui_weekly_chart, 0);
    lv_obj_set_y(ui_weekly_chart, 0);
    lv_obj_set_align(ui_weekly_chart, LV_ALIGN_CENTER);
    lv_chart_set_type(ui_weekly_chart, LV_CHART_TYPE_BAR);
    lv_chart_set_point_count(ui_weekly_chart, max_samples);
    lv_chart_set_range(ui_weekly_chart, LV_CHART_AXIS_SECONDARY_Y, 0, 0);
    lv_chart_set_div_line_count(ui_weekly_chart, 0, 0);

    // Create a scale for the Y axis (steps)
    ui_weekly_scale = lv_scale_create(ui_root_container);
    lv_scale_set_mode(ui_weekly_scale, LV_SCALE_MODE_VERTICAL_LEFT);
    lv_scale_set_label_show(ui_weekly_scale, true);
    lv_obj_set_height(ui_weekly_scale, 120);
    lv_obj_align_to(ui_weekly_scale, ui_weekly_chart, LV_ALIGN_OUT_LEFT_MID, -4, 0);

    ui_weekly_chart_series_1 = lv_chart_add_series(ui_weekly_chart, zsw_color_blue(),
                                                   LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_values(ui_weekly_chart, ui_weekly_chart_series_1, LV_CHART_POINT_NONE);

    lv_obj_set_style_bg_color(ui_weekly_chart, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_weekly_chart, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(ui_weekly_chart, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(ui_weekly_chart, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(ui_weekly_chart, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    ui_step_goal_arc = lv_arc_create(ui_root_container);
    lv_obj_set_width(ui_step_goal_arc, lv_pct(100));
    lv_obj_set_height(ui_step_goal_arc, lv_pct(100));
    lv_obj_set_align(ui_step_goal_arc, LV_ALIGN_CENTER);
    lv_obj_clear_flag(ui_step_goal_arc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK |
                      LV_OBJ_FLAG_CLICK_FOCUSABLE);      /// Flags
    lv_arc_set_range(ui_step_goal_arc, 0, step_goal);
    lv_arc_set_value(ui_step_goal_arc, 0);
    lv_arc_set_bg_angles(ui_step_goal_arc, 0, 359);
    lv_arc_set_rotation(ui_step_goal_arc, 270);
    lv_obj_set_style_pad_left(ui_step_goal_arc, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui_step_goal_arc, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui_step_goal_arc, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui_step_goal_arc, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_row(ui_step_goal_arc, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_column(ui_step_goal_arc, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_color(ui_step_goal_arc, lv_color_hex(0x5F6571), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_opa(ui_step_goal_arc, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_width(ui_step_goal_arc, 4, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_set_style_pad_left(ui_step_goal_arc, 0, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(ui_step_goal_arc, 0, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_top(ui_step_goal_arc, 0, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(ui_step_goal_arc, 0, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_row(ui_step_goal_arc, 0, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_column(ui_step_goal_arc, 0, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_color(ui_step_goal_arc, lv_color_hex(0xffd147), LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_opa(ui_step_goal_arc, 255, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_width(ui_step_goal_arc, 4, LV_PART_INDICATOR | LV_STATE_DEFAULT);

    lv_obj_set_style_bg_color(ui_step_goal_arc, lv_color_hex(0xFFFFFF), LV_PART_KNOB | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_step_goal_arc, 0, LV_PART_KNOB | LV_STATE_DEFAULT);

    lv_obj_t *ui_last_7_days_title_label = lv_label_create(ui_root_container);
    lv_obj_set_width(ui_last_7_days_title_label, LV_SIZE_CONTENT);   /// 1
    lv_obj_set_height(ui_last_7_days_title_label, LV_SIZE_CONTENT);    /// 1
    lv_obj_set_x(ui_last_7_days_title_label, 0);
    lv_obj_set_y(ui_last_7_days_title_label, -39);
    lv_obj_set_style_text_font(ui_last_7_days_title_label, &lv_font_montserrat_14, 0);
    lv_obj_set_align(ui_last_7_days_title_label, LV_ALIGN_BOTTOM_MID);
    lv_label_set_text(ui_last_7_days_title_label, "Steps per day");

    lv_obj_add_flag(ui_weekly_chart, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
    lv_obj_add_event_cb(ui_weekly_chart, event_cb, LV_EVENT_ALL, NULL);
}

/* LVGL does not clip bars, so the range must cover the goal and every shown day. */
static void update_weekly_range(void)
{
    uint32_t max_steps = MIN(step_goal, MAX_CHART_STEPS);
    int32_t *values = lv_chart_get_y_array(ui_weekly_chart, ui_weekly_chart_series_1);

    for (uint32_t i = 0; i < lv_chart_get_point_count(ui_weekly_chart); i++) {
        if (weekly_valid[i]) {
            max_steps = MAX(max_steps, (uint32_t)values[i]);
        }
    }
    max_steps = ROUND_UP(max_steps, WEEKLY_CHART_TICK_STEPS);
    lv_chart_set_range(ui_weekly_chart, LV_CHART_AXIS_PRIMARY_Y, 0, max_steps);
    lv_scale_set_range(ui_weekly_scale, 0, max_steps);
}

void fitness_ui_show(lv_obj_t *root, lv_group_t *group, uint16_t max_samples, uint32_t goal)
{
    assert(root_page == NULL);
    assert(max_samples > 0 && max_samples <= ARRAY_SIZE(weekly_valid));
    assert(goal > 0);

    step_goal = goal;
    root_page = lv_obj_create(root);
    lv_obj_set_style_border_width(root_page, 0, LV_PART_MAIN);
    lv_obj_set_size(root_page, LV_PCT(100), LV_PCT(100));

    lv_obj_set_width(root_page, lv_pct(100));
    lv_obj_set_height(root_page, lv_pct(100));
    lv_obj_set_align(root_page, LV_ALIGN_CENTER);
    lv_obj_set_style_pad_all(root_page, 0, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(root_page, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *tileview = lv_tileview_create(root_page);
    lv_obj_set_size(tileview, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_all(tileview, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(tileview, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(tileview, LV_SCROLLBAR_MODE_OFF);
    today_tile = lv_tileview_add_tile(tileview, 0, 0, LV_DIR_HOR);
    weekly_tile = lv_tileview_add_tile(tileview, 1, 0, LV_DIR_HOR);
    create_today_chart(today_tile);
    create_step_chart(weekly_tile, max_samples);
    update_weekly_range();
    weekly_button = create_page_button(today_tile, "Weekly " LV_SYMBOL_RIGHT, weekly_tile, group);
    today_button = create_page_button(weekly_tile, LV_SYMBOL_LEFT " Today", today_tile, group);
    lv_obj_add_event_cb(tileview, page_changed_cb, LV_EVENT_VALUE_CHANGED, group);
    if (group != NULL) {
        lv_group_focus_obj(weekly_button);
    }
}

void fitness_ui_set_step_history(const uint32_t *samples, const bool *valid,
                                 const char *const *weekday_names, uint16_t num_samples)
{
    assert(ui_weekly_chart_series_1 != NULL);

    chart_bar_names = weekday_names;

    for (int i = 0; i < num_samples; i++) {
        weekly_valid[i] = valid[i];
        lv_chart_set_value_by_id(ui_weekly_chart, ui_weekly_chart_series_1, i,
                                 valid[i] ? MIN(samples[i], MAX_CHART_STEPS) : LV_CHART_POINT_NONE);
    }
    update_weekly_range();
}

void fitness_ui_set_hourly_history(const uint32_t *samples, const bool *valid)
{
    uint32_t max_steps = 1;
    for (int i = 0; i < FITNESS_HOURS_PER_DAY; i++) {
        if (valid[i]) {
            max_steps = MAX(max_steps, MIN(samples[i], MAX_CHART_STEPS));
        }
    }
    lv_chart_set_range(ui_today_chart, LV_CHART_AXIS_PRIMARY_Y, 0, max_steps);
    for (int i = 0; i < FITNESS_HOURS_PER_DAY; i++) {
        lv_chart_set_value_by_id(ui_today_chart, ui_today_chart_series, i,
                                 valid[i] ? MIN(samples[i], MAX_CHART_STEPS) : LV_CHART_POINT_NONE);
    }
}

void fitness_ui_set_daily_steps(uint32_t steps)
{
    uint32_t today = lv_chart_get_point_count(ui_weekly_chart) - 1;
    weekly_valid[today] = true;
    lv_chart_set_value_by_id(ui_weekly_chart, ui_weekly_chart_series_1, today, MIN(steps, MAX_CHART_STEPS));
    update_weekly_range();
    lv_label_set_text_fmt(ui_step_progress_label, "%" PRIu32 " / %" PRIu32, steps, step_goal);
    lv_label_set_text_fmt(ui_today_progress_label, "%" PRIu32 " / %" PRIu32, steps, step_goal);
    lv_obj_set_style_text_align(ui_step_progress_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_arc_set_value(ui_step_goal_arc, MIN(steps, step_goal));
    lv_arc_set_value(ui_today_goal_arc, MIN(steps, step_goal));
}

void fitness_ui_remove(void)
{
    lv_obj_del(root_page);
    root_page = NULL;
    ui_weekly_scale = NULL;
    chart_bar_names = NULL;
    today_tile = NULL;
    weekly_tile = NULL;
    today_button = NULL;
    weekly_button = NULL;
    selected_weekday = LV_CHART_POINT_NONE;
    memset(weekly_valid, 0, sizeof(weekly_valid));
}
