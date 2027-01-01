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

#pragma once

#include <lvgl.h>
#include <zephyr/init.h>
#include "../../zsw_settings.h"

// UI need to be initialized after watchface_app
#define WATCHFACE_UI_INIT_PRIO 99

typedef enum watchface_app_evt_type_t {
    WATCHFACE_APP_EVENT_OPEN_APP,
    WATCHFACE_APP_EVENT_SET_BRIGHTNESS,
    WATCHFACE_APP_EVENT_RESTART,
    WATCHFACE_APP_EVENT_SHUTDOWN,
    WATCHFACE_APP_EVENT_GESTURE
} watchface_app_evt_type_t;

typedef enum watchface_app_evt_open_app_t {
    WATCHFACE_APP_EVT_CLICK_BATT,
    WATCHFACE_APP_EVT_CLICK_STEP,
    WATCHFACE_APP_EVT_CLICK_WEATHER,
    WATCHFACE_APP_EVT_CLICK_MUSIC,
    WATCHFACE_APP_EVT_CLICK_SETTINGS,
    WATCHFACE_APP_EVT_CLICK_FLASHLIGHT
} watchface_app_evt_open_app_t;

typedef struct watchface_app_evt_t {
    watchface_app_evt_type_t type;
    union watchface_app_evt_data_t {
        watchface_app_evt_open_app_t app;
        struct {
            uint16_t brightness;
            bool store_brightness;
        };
        lv_dir_t gesture_direction;
    } data;
} watchface_app_evt_t;

typedef void(*watchface_app_evt_listener)(watchface_app_evt_t);

typedef struct watchface_weather_t {
    int8_t temperature_c;
    uint16_t humidity;
    uint16_t wind;              // As reported by the phone (Gadgetbridge: km/h)
    uint16_t wind_direction;    // Degrees, direction the wind comes from (0 = north)
    uint16_t weather_code;      // OpenWeatherMap condition code
} watchface_weather_t;

// Most callbacks are optional
typedef struct watchface_ui_api_t {
    void (*show)(lv_obj_t *root_screen, watchface_app_evt_listener, zsw_settings_watchface_t *settings);
    void (*remove)(void);
    void (*set_battery_percent)(int32_t percent, int32_t battery);
    void (*set_hrm)(int32_t bpm, int32_t oxygen);
    void (*set_step)(int32_t steps, int32_t distance, int32_t kcal);
    void (*set_ble_connected)(bool connected);
    void (*set_num_notifcations)(int32_t number);
    void (*set_weather)(int8_t temperature, int weather_code, uint16_t humidity);
    // Optional. Called in addition to set_weather, with all weather fields (wind etc.).
    void (*set_weather_detailed)(const watchface_weather_t *weather);
    // Optional. Face shown/display on (true), or display off (false).
    void (*set_display_active)(bool active);
    // Optional. Pause continuous animations while the dropdown covers the face (true).
    void (*set_paused)(bool paused);
    void (*set_datetime)(int day_of_week, int date, int day, int month, int year, int weekday, int32_t hour, int32_t minute,
                         int32_t second, uint32_t usec, bool am, bool mode);
    void (*set_watch_env_sensors)(int pressure);
    void (*set_music)(const char *track, const char *artist); /* NULL/NULL to hide */
    void (*set_charging)(bool is_charging);
    void (*ui_invalidate_cached)(void);
    void (*set_watchface_bg)(const void *bg_img);
    const void *(*get_preview_img)(void);
    const char *name;
} watchface_ui_api_t;

void watchface_app_start(lv_obj_t *root_screen, lv_group_t *group, watchface_app_evt_listener evt_cb);
void watchface_app_stop(void);
void watchface_change(int index);
int watchface_app_get_current_face(void);

/**
 * @brief Get the last phone location in degrees.
 *
 * Call from the system workqueue, which also updates the location cache.
 *
 * @return true if a location is available.
 */
bool watchface_app_get_location(float *latitude, float *longitude);

void watchface_app_register_ui(watchface_ui_api_t *ui);

int watchface_app_get_num_faces(void);
int watchface_app_get_face_info(int index, const lv_img_dsc_t **preview,  const char **name);

/**
 * @brief Get the current watchface background source.
 */
const void *watchface_app_get_bg(void);

/**
 * @brief Let the watchface app know that a new background image is available and should be loaded.
 */
int watchface_app_reload_bg(void);

/**
 * @brief Remove the custom background and switch back to the default built in.
 *
 * This function may block until LVGL has finished any rendering work.
 */
int watchface_app_reset_bg(void);
