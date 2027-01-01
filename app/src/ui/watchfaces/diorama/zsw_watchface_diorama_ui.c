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

#include <lvgl.h>
#include <misc/lv_area_private.h>
#include <draw/lv_draw_private.h>
#include <core/lv_obj_event_private.h>

#include <stdlib.h>
#include <time.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/timeutil.h>

#include "ui/utils/zsw_ui_utils.h"
#include "ui/zsw_ui_theme.h"
#include "ui/zsw_ui_widgets.h"
#include "applications/watchface/watchface_app.h"
#include "managers/zsw_location_manager.h"
#include "sensors/zsw_imu.h"
#include "zsw_weather.h"
#include "diorama_icons.h"
#include "diorama_scene.h"
#include "diorama_sky.h"

#define FRAME_PERIOD_MS         40
#define TILT_EVERY_FRAMES       2
/* Tilting the watch this far sideways from flat moves the layers all the way, of 127 for upright */
#define TILT_FULL               70
/* The tilt has to change by this much, of 127, for the layers to follow */
#define TILT_MIN_CHANGE         4
#define ACCEL_1G                9.81f

/* A double tap runs a whole day, with all kinds of weather, in this time */
#define DEMO_MS                 30000
#define DEMO_WEATHER_STEPS      8

/* When the display turns on the layers rise, and the sky runs through the last hours */
#define WAKE_MS                 900
#define WAKE_REPLAY_MIN         240

#define COLOR_TEXT              0xFFFFFF
#define COLOR_SHADOW            0x000000
#define COLOR_UNREAD            0xFFC460
#define COLOR_DISCONNECTED      0xFF8A7A
#define COLOR_BATTERY_LOW       0xFF6B5E
#define COLOR_CHARGING          0x8CE99A
#define COLOR_BOLT              0x10151D

#define DATE_Y                  16
#define INFO_Y                  186
#define SUN_EVENT_Y             212
#define ICON_GAP                4
#define DATE_GAP                7
#define BATTERY_FILL_X          3
#define BATTERY_FILL_Y          3
#define BATTERY_FILL_WIDTH      12
#define BATTERY_FILL_HEIGHT     4
#define BATTERY_LOW_PERCENT     20
#define MAX_UNREAD_SHOWN        9

ZSW_LV_IMG_DECLARE(face_diorama_preview);

static void reset_cached_values(void);

static lv_obj_t *root_page;
static lv_obj_t *scene_obj;
static diorama_scene_t *scene;
static lv_obj_t *ui_time;
static lv_obj_t *ui_time_shadow;
static lv_obj_t *ui_date;
static lv_obj_t *ui_unread;
static lv_obj_t *ui_temperature;
static lv_obj_t *ui_steps;
static lv_obj_t *ui_battery;
static lv_obj_t *ui_sun_event;
static lv_timer_t *frame_timer;
static bool face_active;
static bool paused;

static diorama_sky_time_t sky;
static diorama_view_t view;
static diorama_sky_events_t sun_events;
static uint32_t wake_time;
static bool waking;
static bool sky_changed;
static uint8_t tilt_frames;
static int16_t tilt_x;
static int8_t tilt_target_x;

static struct {
    bool active;
    uint32_t start;
    int start_minute;
    int minute_of_day;
    diorama_weather_t weather;
    uint8_t intensity;
} demo;

static int last_steps = -1;
static int last_battery = -1;
static int last_temperature = INT32_MIN;
static int unread;
static bool connected = true;
static bool charging;

#if LV_USE_OS != LV_OS_NONE
#error "The Diorama watchface draws into the layer from the event and needs LVGL without a draw thread"
#endif

static void fill_area(lv_layer_t *layer, const lv_area_t *clip, const lv_area_t *area, uint32_t color,
                      const uint8_t *cover,
                      int cover_stride)
{
    uint32_t r = (color >> 16) & 0xFF;
    uint32_t g = (color >> 8) & 0xFF;
    uint32_t b = color & 0xFF;
    lv_area_t part;

    if (!lv_area_intersect(&part, clip, area)) {
        return;
    }
    for (int32_t y = part.y1; y <= part.y2; y++) {
        uint16_t *dst = lv_draw_layer_go_to_xy(layer, part.x1 - layer->buf_area.x1, y - layer->buf_area.y1);
        const uint8_t *opa = cover ? &cover[(y - area->y1) * cover_stride + (part.x1 - area->x1)] : NULL;

        for (int32_t x = part.x1; x <= part.x2; x++, dst++) {
            uint32_t a = opa ? *opa++ : 255;
            uint32_t bg = *dst;

            if (a == 0) {
                continue;
            }
            *dst = (uint16_t)(((((bg >> 8) & 0xF8) * (255 - a) + r * a) / 255 >> 3 << 11) |
                              ((((bg >> 3) & 0xFC) * (255 - a) + g * a) / 255 >> 2 << 5) |
                              ((((bg << 3) & 0xF8) * (255 - a) + b * a) / 255 >> 3));
        }
    }
}

static void draw_icon(lv_layer_t *layer, const lv_area_t *clip, const diorama_icon_t *icon, int32_t x, int32_t y,
                      uint32_t color)
{
    lv_area_t area;

    lv_obj_get_coords(scene_obj, &area);
    area.x1 += x;
    area.y1 += y;
    area.x2 = area.x1 + icon->width - 1;
    area.y2 = area.y1 + icon->height - 1;
    fill_area(layer, clip, &area, color, icon->cover, icon->width);
}

static void icon_place(const lv_obj_t *label, const diorama_icon_t *icon, int32_t *x, int32_t *y)
{
    lv_area_t coords;
    lv_area_t label_coords;

    lv_obj_get_coords(scene_obj, &coords);
    lv_obj_get_coords(label, &label_coords);
    *x = label_coords.x1 - coords.x1 - ICON_GAP - icon->width;
    *y = label_coords.y1 - coords.y1 + (lv_area_get_height(&label_coords) - icon->height) / 2;
}

static void draw_icons(lv_layer_t *layer, const lv_area_t *clip)
{
    uint32_t battery_color = last_battery >= 0 && last_battery < BATTERY_LOW_PERCENT ? COLOR_BATTERY_LOW :
                             (charging ? COLOR_CHARGING : COLOR_TEXT);
    lv_area_t coords;
    lv_area_t fill;
    int32_t x;
    int32_t y;

    lv_obj_get_coords(scene_obj, &coords);

    icon_place(ui_temperature, &diorama_icon_thermometer, &x, &y);
    draw_icon(layer, clip, &diorama_icon_thermometer, x, y, COLOR_TEXT);
    icon_place(ui_steps, &diorama_icon_steps, &x, &y);
    draw_icon(layer, clip, &diorama_icon_steps, x, y, COLOR_TEXT);

    icon_place(ui_battery, &diorama_icon_battery, &x, &y);
    draw_icon(layer, clip, &diorama_icon_battery, x, y, COLOR_TEXT);
    fill.x1 = coords.x1 + x + BATTERY_FILL_X;
    fill.y1 = coords.y1 + y + BATTERY_FILL_Y;
    fill.x2 = fill.x1 + MAX(2, BATTERY_FILL_WIDTH * CLAMP(last_battery, 0, 100) / 100) - 1;
    fill.y2 = fill.y1 + BATTERY_FILL_HEIGHT - 1;
    fill_area(layer, clip, &fill, battery_color, NULL, 0);
    if (charging) {
        draw_icon(layer, clip, &diorama_icon_bolt, x + BATTERY_FILL_X + (BATTERY_FILL_WIDTH - diorama_icon_bolt.width) / 2,
                  y + 1, COLOR_BOLT);
    }

    if (unread > 0) {
        icon_place(ui_unread, &diorama_icon_bell, &x, &y);
        draw_icon(layer, clip, &diorama_icon_bell, x + 2, y, COLOR_UNREAD);
    }
    if (!connected) {
        icon_place(ui_date, &diorama_icon_phone_off, &x, &y);
        draw_icon(layer, clip, &diorama_icon_phone_off, x, y, COLOR_DISCONNECTED);
    }
}

static void scene_draw_cb(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t coords;
    lv_area_t clip;

    lv_obj_get_coords(scene_obj, &coords);
    if (!lv_area_intersect(&clip, &layer->_clip_area, &coords)) {
        return;
    }
    if (layer->color_format != LV_COLOR_FORMAT_RGB565) {
        LV_LOG_WARN("Can't draw the landscape into this layer");
        return;
    }

    diorama_scene_render(scene, clip.x1 - coords.x1, clip.y1 - coords.y1, clip.x2 - coords.x1, clip.y2 - coords.y1,
                         lv_draw_layer_go_to_xy(layer, clip.x1 - layer->buf_area.x1, clip.y1 - layer->buf_area.y1),
                         layer->draw_buf->header.stride);
    draw_icons(layer, &clip);
}

/* The landscape fills its object: nothing behind it needs to be drawn */
static void scene_cover_cb(lv_event_t *e)
{
    lv_cover_check_info_t *info = lv_event_get_param(e);
    lv_area_t coords;

    lv_obj_get_coords(scene_obj, &coords);
    if (info->res != LV_COVER_RES_MASKED && lv_area_is_in(info->area, &coords, 0)) {
        info->res = LV_COVER_RES_COVER;
    }
}

static void scene_dirty(int x1, int y1, int x2, int y2)
{
    lv_area_t coords;
    lv_area_t area;

    lv_obj_get_coords(scene_obj, &coords);
    area.x1 = coords.x1 + x1;
    area.y1 = coords.y1 + y1;
    area.x2 = coords.x1 + x2;
    area.y2 = coords.y1 + y2;
    lv_obj_invalidate_area(scene_obj, &area);
}

static void compute_sky(int minutes_ago, diorama_sky_events_t *events)
{
    if (sky.minute_of_day < 0) {
        return;
    }
    diorama_sky_time_t when = sky;
    int now = demo.active ? demo.minute_of_day : sky.minute_of_day;
    when.minute_of_day = (now - minutes_ago + 1440) % 1440;
    diorama_sky_compute(&when, &view, events);
}

static void show_sun_event(void)
{
    if (!sky.has_place || sky.minute_of_day < 0) {
        lv_label_set_text(ui_sun_event, "");
        return;
    }
    if (sun_events.sunrise < 0) {
        lv_label_set_text(ui_sun_event, sun_events.polar_day ? "MIDNIGHT SUN" : "POLAR NIGHT");
        return;
    }
    int now = demo.active ? demo.minute_of_day : sky.minute_of_day;
    int sunrise = sun_events.sunrise;
    int sunset = sun_events.sunset;
    bool day = sunrise < sunset ? now >= sunrise && now < sunset : now >= sunrise || now < sunset;
    int next = day ? sunset : sunrise;
    lv_label_set_text_fmt(ui_sun_event, "%s %02d:%02d", day ? "SUNSET" : "SUNRISE", next / 60, next % 60);
}

static void update_sky(void)
{
    compute_sky(0, &sun_events);
    show_sun_event();
}

static void apply_view(void)
{
    int first_row;

    view.tilt_x = (int8_t)(tilt_x / 16);
    if (diorama_scene_set_view(scene, &view, &first_row)) {
        scene_dirty(0, first_row, DIORAMA_SIZE - 1, DIORAMA_SIZE - 1);
    }
}

static void start_wake(void)
{
    waking = true;
    wake_time = lv_tick_get();
    view.rise = 0;
}

static void read_tilt(void)
{
    float x, y, z;

    if (zsw_imu_fetch_accel_f(&x, &y, &z) == 0) {
        // Gravity pulls opposite the measured acceleration.
        int new_x = CLAMP((int)(-x * 127.0f * 127.0f / (ACCEL_1G * TILT_FULL)), -127, 127);
        if (abs(new_x - tilt_target_x) >= TILT_MIN_CHANGE) {
            tilt_target_x = (int8_t)new_x;
        }
    }
}

static void show_time(int minute_of_day)
{
    lv_label_set_text_fmt(ui_time, "%02d:%02d", minute_of_day / 60, minute_of_day % 60);
    lv_label_set_text_fmt(ui_time_shadow, "%02d:%02d", minute_of_day / 60, minute_of_day % 60);
}

static void demo_stop(void)
{
    if (!demo.active) {
        return;
    }
    demo.active = false;
    view.weather = demo.weather;
    view.intensity = demo.intensity;
    if (sky.minute_of_day >= 0) {
        show_time(sky.minute_of_day);
    }
    sky_changed = true;
}

static void demo_start(void)
{
    demo.active = true;
    demo.start = lv_tick_get();
    demo.start_minute = sky.minute_of_day >= 0 ? sky.minute_of_day : 0;
    demo.minute_of_day = demo.start_minute;
    demo.weather = view.weather;
    demo.intensity = view.intensity;
    waking = false;
    view.rise = 255;
}

static void demo_step(void)
{
    static const diorama_weather_t weathers[DEMO_WEATHER_STEPS] = {
        DIORAMA_WEATHER_CLEAR, DIORAMA_WEATHER_CLOUDS, DIORAMA_WEATHER_RAIN, DIORAMA_WEATHER_CLEAR,
        DIORAMA_WEATHER_FOG, DIORAMA_WEATHER_CLEAR, DIORAMA_WEATHER_SNOW, DIORAMA_WEATHER_CLEAR,
    };
    uint32_t elapsed = lv_tick_elaps(demo.start);
    int minute;

    if (elapsed >= DEMO_MS) {
        demo_stop();
        return;
    }

    minute = (demo.start_minute + (int)((uint64_t)elapsed * 24 * 60 / DEMO_MS)) % (24 * 60);
    if (minute != demo.minute_of_day) {
        demo.minute_of_day = minute;
        show_time(minute);
    }
    view.weather = weathers[elapsed * DEMO_WEATHER_STEPS / DEMO_MS];
    view.intensity = 2;
    sky_changed = true;
}

static void root_double_clicked_cb(lv_event_t *e)
{
    ARG_UNUSED(e);

    if (demo.active) {
        demo_stop();
    } else {
        demo_start();
    }
}

static void frame_timer_cb(lv_timer_t *timer)
{
    ARG_UNUSED(timer);

    if (++tilt_frames >= TILT_EVERY_FRAMES) {
        tilt_frames = 0;
        read_tilt();
    }
    /* The layers follow the hand softly. Kept in 1/16 steps so that they come all the way. */
    tilt_x += (tilt_target_x * 16 - tilt_x) / 4;

    if (demo.active) {
        demo_step();
    }
    if (sky_changed) {
        sky_changed = false;
        update_sky();
    }
    if (waking) {
        uint32_t elapsed = lv_tick_elaps(wake_time);

        if (elapsed >= WAKE_MS) {
            waking = false;
            view.rise = 255;
            compute_sky(0, NULL);
        } else {
            int32_t left = 256 - (int32_t)(elapsed * 256 / WAKE_MS);
            int32_t eased = 256 - ((left * left >> 8) * left >> 8);

            view.rise = (uint8_t)CLAMP(eased, 0, 255);
            compute_sky(WAKE_REPLAY_MIN * (256 - eased) / 256, NULL);
        }
    }

    apply_view();
    diorama_scene_step(scene, FRAME_PERIOD_MS, scene_dirty);
}

static void update_timer_state(void)
{
    if (!frame_timer) {
        return;
    }

    if (face_active && !paused) {
        lv_timer_resume(frame_timer);
        lv_timer_ready(frame_timer);
    } else {
        lv_timer_pause(frame_timer);
    }
}

static lv_obj_t *info_label_create(const diorama_icon_t *icon, int32_t x)
{
    /* Until the value is known */
    lv_obj_t *label = zsw_ui_label_create(root_page, "--", ZSW_FONT_TEXT, lv_color_hex(COLOR_TEXT));

    lv_obj_align(label, LV_ALIGN_TOP_MID, x + (icon->width + ICON_GAP) / 2, INFO_Y);

    return label;
}

/* The icons are drawn with the landscape, so that is what has to be drawn again when they change */
static void invalidate_row(int32_t y)
{
    scene_dirty(0, y - 4, DIORAMA_SIZE - 1, y + 22);
}

static void layout_date(void)
{
    int32_t date_width;
    int32_t before = connected ? 0 : diorama_icon_phone_off.width + ICON_GAP;
    int32_t after = 0;
    int32_t x;

    if (unread > 0) {
        lv_label_set_text_fmt(ui_unread, unread > MAX_UNREAD_SHOWN ? "%d+" : "%d", (int)MIN(unread, MAX_UNREAD_SHOWN));
        lv_obj_remove_flag(ui_unread, LV_OBJ_FLAG_HIDDEN);
        lv_obj_update_layout(ui_unread);
        after = DATE_GAP + diorama_icon_bell.width + ICON_GAP - 2 + lv_obj_get_width(ui_unread);
    } else {
        lv_obj_add_flag(ui_unread, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_update_layout(ui_date);
    date_width = lv_obj_get_width(ui_date);
    x = (DIORAMA_SIZE - (before + date_width + after)) / 2 + before;
    lv_obj_set_pos(ui_date, x, DATE_Y);
    lv_obj_set_pos(ui_unread, x + date_width + after - lv_obj_get_width(ui_unread), DATE_Y);
    invalidate_row(DATE_Y);
}

static void watchface_show(lv_obj_t *parent, watchface_app_evt_listener evt_cb, zsw_settings_watchface_t *settings)
{
    ARG_UNUSED(evt_cb);
    ARG_UNUSED(settings);

    lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
    root_page = lv_obj_create(parent);
    lv_obj_remove_style_all(root_page);
    lv_obj_set_size(root_page, DIORAMA_SIZE, DIORAMA_SIZE);
    lv_obj_center(root_page);
    lv_obj_remove_flag(root_page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_page, LV_OBJ_FLAG_CLICKABLE);

    reset_cached_values();
    face_active = true;
    paused = false;
    tilt_frames = 0;
    tilt_x = 0;
    demo.active = false;

    scene_obj = lv_obj_create(root_page);
    lv_obj_remove_style_all(scene_obj);
    lv_obj_set_size(scene_obj, DIORAMA_SIZE, DIORAMA_SIZE);
    lv_obj_center(scene_obj);
    lv_obj_remove_flag(scene_obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ui_date = zsw_ui_label_create(root_page, "", ZSW_FONT_TEXT, lv_color_hex(COLOR_TEXT));
    lv_obj_set_style_text_letter_space(ui_date, 1, LV_PART_MAIN);
    ui_unread = zsw_ui_label_create(root_page, "", ZSW_FONT_TEXT, lv_color_hex(COLOR_UNREAD));
    layout_date();

    ui_time_shadow = zsw_ui_label_create(root_page, "", ZSW_FONT_NUMBER, lv_color_hex(COLOR_SHADOW));
    lv_obj_set_style_text_opa(ui_time_shadow, LV_OPA_30, LV_PART_MAIN);
    lv_obj_align(ui_time_shadow, LV_ALIGN_TOP_MID, 1, 36);
    ui_time = zsw_ui_label_create(root_page, "", ZSW_FONT_NUMBER, lv_color_hex(COLOR_TEXT));
    lv_obj_align(ui_time, LV_ALIGN_TOP_MID, 0, 34);

    ui_temperature = info_label_create(&diorama_icon_thermometer, -61);
    ui_steps = info_label_create(&diorama_icon_steps, 0);
    ui_battery = info_label_create(&diorama_icon_battery, 61);
    ui_sun_event = zsw_ui_label_create(root_page, "", ZSW_FONT_CAPTION, lv_color_hex(COLOR_TEXT));
    lv_obj_set_style_text_opa(ui_sun_event, LV_OPA_80, LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(ui_sun_event, 1, LV_PART_MAIN);
    lv_obj_align(ui_sun_event, LV_ALIGN_TOP_MID, 0, SUN_EVENT_Y);

    scene = lv_malloc(diorama_scene_size());
    frame_timer = scene ? lv_timer_create(frame_timer_cb, FRAME_PERIOD_MS, NULL) : NULL;
    if (!frame_timer) {
        lv_free(scene);
        scene = NULL;
        LV_LOG_WARN("Not enough memory for the Diorama background");
        return;
    }
    diorama_scene_init(scene, k_cycle_get_32());
    lv_obj_add_event_cb(root_page, root_double_clicked_cb, LV_EVENT_DOUBLE_CLICKED, NULL);
    lv_obj_add_event_cb(scene_obj, scene_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(scene_obj, scene_cover_cb, LV_EVENT_COVER_CHECK, NULL);

    view.weather = DIORAMA_WEATHER_CLEAR;
    view.intensity = 1;
    start_wake();
    apply_view();
}

static void watchface_remove(void)
{
    if (!root_page) {
        return;
    }

    face_active = false;
    if (frame_timer) {
        lv_timer_delete(frame_timer);
        frame_timer = NULL;
    }
    lv_obj_delete(root_page);
    root_page = NULL;
    scene_obj = NULL;
    lv_free(scene);
    scene = NULL;
}

static void watchface_set_display_active(bool active)
{
    if (!root_page) {
        return;
    }

    face_active = active;
    update_timer_state();
    if (active) {
        start_wake();
    } else {
        demo_stop();
    }
}

static void watchface_set_paused(bool pause)
{
    paused = pause;
    update_timer_state();
}

static void watchface_set_datetime(int day_of_week, int date, int day, int month, int year, int weekday, int32_t hour,
                                   int32_t minute, int32_t second, uint32_t usec, bool am, bool mode)
{
    ARG_UNUSED(day);
    ARG_UNUSED(weekday);
    ARG_UNUSED(second);
    ARG_UNUSED(usec);
    ARG_UNUSED(am);
    ARG_UNUSED(mode);

    if (!root_page) {
        return;
    }
    bool date_changed = sky.day != date || sky.month != month + 1 || sky.year != year;
    if (!date_changed && sky.minute_of_day == hour * 60 + minute) {
        return;
    }
    if (date_changed) {
        lv_label_set_text_fmt(ui_date, "%s %d %s", zsw_ui_utils_day_name(day_of_week), date,
                              zsw_ui_utils_month_name(month));
        layout_date();
    }

    struct tm local = {
        .tm_year = year - 1900, .tm_mon = month, .tm_mday = date,
        .tm_hour = hour, .tm_min = minute, .tm_isdst = -1,
    };
    time_t epoch = mktime(&local);
    sky.year = year;
    sky.month = month + 1;
    sky.day = date;
    sky.minute_of_day = hour * 60 + minute;
    sky.utc_offset_min = (timeutil_timegm(&local) - epoch) / 60;

    zsw_location_t location;
    sky.has_place = zsw_location_manager_get_last_known(&location);
    if (sky.has_place) {
        sky.latitude = location.latitude;
        sky.longitude = location.longitude;
    }

    if (!demo.active) {
        show_time(sky.minute_of_day);
        sky_changed = true;
    }
}

static void watchface_set_battery_percent(int32_t percent, int32_t battery)
{
    ARG_UNUSED(battery);

    if (root_page && percent != last_battery) {
        last_battery = percent;
        lv_label_set_text_fmt(ui_battery, "%d%%", (int)percent);
        invalidate_row(INFO_Y);
    }
}

static void watchface_set_step(int32_t steps, int32_t distance, int32_t kcal)
{
    ARG_UNUSED(distance);
    ARG_UNUSED(kcal);

    if (root_page && steps != last_steps) {
        last_steps = steps;
        lv_label_set_text_fmt(ui_steps, "%d", (int)steps);
        invalidate_row(INFO_Y);
    }
}

static void watchface_set_ble_connected(bool is_connected)
{
    if (is_connected != connected) {
        connected = is_connected;
        if (root_page) {
            layout_date();
        }
    }
}

static void watchface_set_num_notifcations(int32_t number)
{
    if (number != unread) {
        unread = number;
        if (root_page) {
            layout_date();
        }
    }
}

static void watchface_set_charging(bool is_charging)
{
    if (is_charging != charging) {
        charging = is_charging;
        if (root_page) {
            invalidate_row(INFO_Y);
        }
    }
}

static void set_weather(diorama_weather_t weather, int intensity)
{
    if (demo.active) {
        demo.weather = weather;
        demo.intensity = (uint8_t)intensity;
        return;
    }
    view.weather = weather;
    view.intensity = (uint8_t)intensity;
}

static void watchface_set_weather(int8_t temperature, int weather_code, uint16_t humidity)
{
    zsw_weather_condition_t condition = zsw_weather_classify(weather_code);

    ARG_UNUSED(humidity);

    if (!root_page) {
        return;
    }

    if (temperature != last_temperature) {
        last_temperature = temperature;
        lv_label_set_text_fmt(ui_temperature, "%d°", temperature);
        invalidate_row(INFO_Y);
    }

    switch (condition.type) {
        case ZSW_WEATHER_CLOUDS:
            set_weather(DIORAMA_WEATHER_CLOUDS, condition.intensity);
            break;
        case ZSW_WEATHER_DRIZZLE:
            set_weather(DIORAMA_WEATHER_RAIN, 1);
            break;
        case ZSW_WEATHER_RAIN:
            set_weather(DIORAMA_WEATHER_RAIN, condition.intensity);
            break;
        case ZSW_WEATHER_THUNDER:
            set_weather(DIORAMA_WEATHER_RAIN, 3);
            break;
        case ZSW_WEATHER_SNOW:
            set_weather(DIORAMA_WEATHER_SNOW, condition.intensity);
            break;
        case ZSW_WEATHER_FOG:
            set_weather(DIORAMA_WEATHER_FOG, condition.intensity);
            break;
        default:
            set_weather(DIORAMA_WEATHER_CLEAR, 1);
            break;
    }
}

static void reset_cached_values(void)
{
    sky.minute_of_day = -1;
    sky.day = -1;
    last_steps = -1;
    last_battery = -1;
    last_temperature = INT32_MIN;
}

static const void *watchface_get_preview_img(void)
{
    return ZSW_LV_IMG_USE(face_diorama_preview);
}

static watchface_ui_api_t ui_api = {
    .show = watchface_show,
    .remove = watchface_remove,
    .set_battery_percent = watchface_set_battery_percent,
    .set_step = watchface_set_step,
    .set_ble_connected = watchface_set_ble_connected,
    .set_num_notifcations = watchface_set_num_notifcations,
    .set_weather = watchface_set_weather,
    .set_charging = watchface_set_charging,
    .set_display_active = watchface_set_display_active,
    .set_paused = watchface_set_paused,
    .set_datetime = watchface_set_datetime,
    .ui_invalidate_cached = reset_cached_values,
    .get_preview_img = watchface_get_preview_img,
    .name = "Diorama",
};

static int watchface_init(void)
{
    watchface_app_register_ui(&ui_api);

    return 0;
}

SYS_INIT(watchface_init, APPLICATION, WATCHFACE_UI_INIT_PRIO);
