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

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/logging/log.h>
#include <zephyr/fs/fs.h>
#include <lvgl.h>
#include <lvgl_zephyr.h>
#include <misc/cache/instance/lv_image_cache.h>
#include <zsw_clock.h>
#include <zsw_retained_ram_storage.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/settings/settings.h>

#include "watchface_app.h"
#include "zsw_settings.h"
#include "ui/utils/zsw_ui_utils.h"
#include "events/accel_event.h"
#include "events/battery_event.h"
#include "events/activity_event.h"
#include "events/ble_event.h"
#include "sensors/zsw_imu.h"
#include "sensors/zsw_pressure_sensor.h"
#include "drivers/zsw_display_control.h"
#include "managers/zsw_notification_manager.h"
#include "managers/zsw_xip_manager.h"
#include "filesystem/zsw_custom_bg.h"
#include "ui/watchfaces/zsw_watchface_dropdown_ui.h"

LOG_MODULE_REGISTER(watchface_app, LOG_LEVEL_WRN);

#define MAX_WATCHFACES  15
#define NORMAL_TIME_UPDATE_INTERVAL   K_MSEC(1000)
#define SMOOTH_TIME_UPDATE_INTERVAL   K_MSEC(50)

#define CUSTOM_BG_PATH       "/user/bg.bin"
#define CUSTOM_BG_NEW_PATH   "/user/bg_new.bin"

#define CUSTOM_BG_HEADER_SIZE ((uint32_t)sizeof(lv_image_header_t))

ZSW_LV_IMG_DECLARE(space_blur_bg);
static const void *default_watchface_bg_img = (const void *)ZSW_LV_IMG_USE(space_blur_bg);
static const char custom_bg_file_src[] = CUSTOM_BG_PATH;

static void bg_store_work_handler(struct k_work *work);

// Copies the custom background to flash so it can be drawn from there, see zsw_custom_bg.h.
// It runs in the system work queue, the same thread LVGL draws in, so nothing is drawn
// from the flash while it is erased and written.
static K_WORK_DEFINE(bg_store_work, bg_store_work_handler);
// Held while CUSTOM_BG_PATH is read or replaced.
static K_MUTEX_DEFINE(bg_file_mutex);

static const void *watchface_bg_img = NULL;

static void zbus_ble_comm_data_callback(const struct zbus_channel *chan);
static void zbus_accel_data_callback(const struct zbus_channel *chan);
static void zbus_battery_sample_data_callback(const struct zbus_channel *chan);
static void zbus_activity_event_callback(const struct zbus_channel *chan);
static int settings_load_handler_watchface(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg,
                                           void *param);

ZBUS_CHAN_DECLARE(ble_comm_data_chan);
ZBUS_LISTENER_DEFINE(watchface_ble_comm_lis, zbus_ble_comm_data_callback);

ZBUS_CHAN_DECLARE(accel_data_chan);
ZBUS_LISTENER_DEFINE(watchface_accel_lis, zbus_accel_data_callback);

ZBUS_CHAN_DECLARE(battery_sample_data_chan);
ZBUS_LISTENER_DEFINE(watchface_battery_event, zbus_battery_sample_data_callback);

ZBUS_CHAN_DECLARE(activity_state_data_chan);
ZBUS_LISTENER_DEFINE(watchface_activity_state_event, zbus_activity_event_callback);

#define WORK_STACK_SIZE 3000
#define WORK_PRIORITY   5

#define RENDER_INTERVAL_LVGL    K_MSEC(100)
#define SLOW_UPDATE_INTERVAL    K_MINUTES(1)

typedef enum work_type {
    UPDATE_CLOCK,
    UPDATE_VALUES,
    OPEN_WATCHFACE,
    UPDATE_SLOW_VALUES
} work_type_t;

typedef struct delayed_work_item {
    struct k_work_delayable work;
    work_type_t             type;
} delayed_work_item_t;

typedef struct {
    float latitude;
    float longitude;
} watchface_location_t;

static void general_work(struct k_work *item);
static void open_watchface(void);
static void on_dropdown_shown(bool shown);

static void check_notifications(void);
static void notify_weather(void);
static void update_ui_from_event(struct k_work *item);
static void display_active_work_handler(struct k_work *item);
static void save_location(struct k_work *work);
static void watchface_gesture_cb(lv_event_t *e);

static void connected(struct bt_conn *conn, uint8_t err);
static void disconnected(struct bt_conn *conn, uint8_t reason);

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected    = connected,
    .disconnected = disconnected,
};

static delayed_work_item_t clock_work =     { .type = UPDATE_CLOCK };
static delayed_work_item_t update_work =      { .type = UPDATE_VALUES };
static delayed_work_item_t date_work =      { .type = UPDATE_SLOW_VALUES };

static delayed_work_item_t general_work_item;
static struct k_work_sync cancel_work_sync;

static K_WORK_DEFINE(update_ui_work, update_ui_from_event);
static K_WORK_DEFINE(display_active_work, display_active_work_handler);
static K_WORK_DEFINE(location_work, save_location);
static bool display_active = true;
static ble_comm_data_type_t last_data_update_type;
static ble_comm_weather_t last_weather_data;
static ble_comm_music_info_t last_music_info;
static ble_comm_music_state_t last_music_state;
static struct battery_sample_event last_batt_evt = {.percent = 100, .mV = 4300};

static struct k_spinlock location_lock;
static watchface_location_t pending_location;
static watchface_location_t location;
static bool has_location;
static bool location_loaded;

static bool running;
static bool is_connected;
static bool is_suspended;
static bool watchface_views_created;
static lv_obj_t *watchface_root_screen;

static watchface_ui_api_t *watchfaces[MAX_WATCHFACES];
static uint8_t num_watchfaces;
static zsw_settings_watchface_t watchface_settings;

static watchface_app_evt_listener watchface_evt_cb;

static int watchface_app_init(void)
{
    k_work_init_delayable(&general_work_item.work, general_work);
    k_work_init_delayable(&clock_work.work, general_work);
    k_work_init_delayable(&update_work.work, general_work);
    k_work_init_delayable(&date_work.work, general_work);
    running = false;
    is_suspended = false;
    watchface_views_created = false;

    return 0;
}

void watchface_app_register_ui(watchface_ui_api_t *ui_api)
{
    __ASSERT(num_watchfaces < MAX_WATCHFACES, "Increase MAX_WATCHFACES, too many.");
    watchfaces[num_watchfaces] = ui_api;
    num_watchfaces++;
}

static bool bg_file_exists(const char *path, uint32_t *size)
{
    struct fs_dirent dirent;
    int rc = fs_stat(path, &dirent);

    if (size != NULL) {
        *size = 0;
    }

    if (rc != 0 || dirent.type != FS_DIR_ENTRY_FILE || dirent.size <= CUSTOM_BG_HEADER_SIZE) {
        return false;
    }

    if (size != NULL) {
        *size = dirent.size;
    }

    return true;
}

static void watchface_app_load_bg(void)
{
    uint32_t size;

    if (bg_file_exists(CUSTOM_BG_PATH, &size)) {
        LOG_INF("Custom watchface background found: %s (%u bytes)",
                CUSTOM_BG_PATH, size);
        // Drawn from the file until the copy in flash is checked or made.
        watchface_bg_img = custom_bg_file_src;
        k_work_submit(&bg_store_work);
    } else {
        watchface_bg_img = default_watchface_bg_img;
    }
}

const void *watchface_app_get_bg(void)
{
    return watchface_bg_img;
}

static void watchface_notify_new_bg(void)
{
    if (running && watchface_views_created) {
        watchface_ui_api_t *wf = watchfaces[watchface_settings.watchface_index];
        if (wf->set_watchface_bg) {
            wf->set_watchface_bg(watchface_bg_img);
        }
    }
}

static void bg_store_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    // Held until the source is switched, so a reload can not replace the file in between.
    k_mutex_lock(&bg_file_mutex, K_FOREVER);
    int rc = zsw_custom_bg_store(CUSTOM_BG_PATH);

    if (rc != 0) {
        k_mutex_unlock(&bg_file_mutex);
        return;
    }

    lvgl_lock();
    // Unless the background was reset meanwhile.
    if (watchface_bg_img == custom_bg_file_src) {
        lv_image_cache_drop(CUSTOM_BG_PATH);
        watchface_bg_img = ZSW_CUSTOM_BG_SRC;
        watchface_notify_new_bg();
    }
    lvgl_unlock();
    k_mutex_unlock(&bg_file_mutex);
}

int watchface_app_reload_bg(void)
{
    if (!bg_file_exists(CUSTOM_BG_NEW_PATH, NULL)) {
        return -ENOENT;
    }

    // Waits for a copy of the old background to finish.
    k_mutex_lock(&bg_file_mutex, K_FOREVER);
    lvgl_lock();
    lv_image_cache_drop(CUSTOM_BG_PATH);
    lv_image_cache_drop(ZSW_CUSTOM_BG_SRC);

    int rc = fs_unlink(CUSTOM_BG_PATH);
    if (rc == 0 || rc == -ENOENT) {
        rc = fs_rename(CUSTOM_BG_NEW_PATH, CUSTOM_BG_PATH);
    }

    if (rc == 0) {
        // Stops drawing the old copy before it is overwritten.
        watchface_app_load_bg();
    } else {
        watchface_bg_img = default_watchface_bg_img;
        LOG_ERR("Failed to update custom background: %d", rc);
    }

    watchface_notify_new_bg();
    lvgl_unlock();
    k_mutex_unlock(&bg_file_mutex);

    return rc;
}

int watchface_app_reset_bg(void)
{
    lvgl_lock();
    watchface_bg_img = default_watchface_bg_img;
    watchface_notify_new_bg();
    lv_image_cache_drop(CUSTOM_BG_PATH);
    lv_image_cache_drop(ZSW_CUSTOM_BG_SRC);
    lvgl_unlock();

    k_mutex_lock(&bg_file_mutex, K_FOREVER);
    int rc = fs_unlink(CUSTOM_BG_PATH);
    k_mutex_unlock(&bg_file_mutex);
    if (rc != 0 && rc != -ENOENT) {
        return rc;
    }

    return 0;
}

void watchface_app_start(lv_obj_t *root_screen, lv_group_t *group, watchface_app_evt_listener evt_cb)
{
    __ASSERT(num_watchfaces > 0, "Must enable at least one watchface.");
    watchface_app_load_bg();
    int err = settings_load_subtree_direct(ZSW_SETTINGS_WATCHFACE, settings_load_handler_watchface, &watchface_settings);
    if (err != 0) {
        LOG_ERR("Failed loading watchface settings");
    }

    if (watchface_settings.watchface_index >= num_watchfaces) {
        watchface_settings.watchface_index = 0;
    }

    watchface_root_screen = root_screen;
    watchface_evt_cb = evt_cb;
    watchface_views_created = false;

    lv_obj_add_event_cb(watchface_root_screen, watchface_gesture_cb, LV_EVENT_GESTURE, NULL);

    // Create the watchface now, so the screen is never rendered empty (black) before it.
    open_watchface();
}

void watchface_app_stop(void)
{
    running = false;
    is_suspended = false;
    k_work_cancel_delayable_sync(&clock_work.work, &cancel_work_sync);
    k_work_cancel_delayable_sync(&update_work.work, &cancel_work_sync);
    k_work_cancel_delayable_sync(&date_work.work, &cancel_work_sync);
    k_work_cancel_delayable_sync(&general_work_item.work, &cancel_work_sync);

    if (watchface_views_created) {
        watchfaces[watchface_settings.watchface_index]->remove();
        zsw_watchface_dropdown_ui_remove();
    }

    if (watchface_root_screen != NULL && lv_obj_is_valid(watchface_root_screen)) {
        lv_obj_remove_event_cb(watchface_root_screen, watchface_gesture_cb);
    }

    watchface_views_created = false;
    watchface_root_screen = NULL;
}

void watchface_change(int index)
{
    if (num_watchfaces == 1) {
        return;
    }

    if ((index < 0) || (index >= num_watchfaces)) {
        return;
    }

    watchfaces[watchface_settings.watchface_index]->remove();
    if (watchface_views_created) {
        // Changed while the watchface is shown, OPEN_WATCHFACE below adds the dropdown again.
        zsw_watchface_dropdown_ui_remove();
        watchface_views_created = false;
    }

    // Make sure we have the latest settings
    int err = settings_load_subtree_direct(ZSW_SETTINGS_WATCHFACE, settings_load_handler_watchface, &watchface_settings);
    if (err != 0) {
        LOG_ERR("Failed loading watchface settings");
    }

    watchface_settings.watchface_index = index;

    err = settings_save_one(ZSW_SETTINGS_WATCHFACE, &watchface_settings, sizeof(watchface_settings));
    if (err != 0) {
        LOG_ERR("Failed saving watchface settings");
    }
    if (running) {
        general_work_item.type = OPEN_WATCHFACE;
        __ASSERT(0 <= k_work_schedule(&general_work_item.work, K_MSEC(100)), "FAIL schedule");
    }
}

int watchface_app_get_current_face(void)
{
    return watchface_settings.watchface_index;
}

int watchface_app_get_num_faces(void)
{
    return num_watchfaces;

}

int watchface_app_get_face_info(int index, const lv_img_dsc_t **preview,  const char **name)
{
    if (index >= num_watchfaces) {
        return -EEXIST;
    }

    *name = watchfaces[index]->name;
    *preview = watchfaces[index]->get_preview_img();

    return 0;
}

static void refresh_ui(void)
{
    uint32_t steps;
    watchfaces[watchface_settings.watchface_index]->set_ble_connected(is_connected);
    watchfaces[watchface_settings.watchface_index]->set_battery_percent(last_batt_evt.percent, last_batt_evt.mV);
    if (watchfaces[watchface_settings.watchface_index]->set_charging) {
        watchfaces[watchface_settings.watchface_index]->set_charging(last_batt_evt.is_charging);
    }
    zsw_watchface_dropdown_ui_set_battery_info(&last_batt_evt);
    if (strlen(last_weather_data.report_text) > 0) {
        notify_weather();
    }
    if (zsw_imu_fetch_num_steps(&steps) == 0) {
        // TODO: Add calculation for distance and kcal
        watchfaces[watchface_settings.watchface_index]->set_step(steps, 0, 0);
    }
    if (strlen(last_music_info.track_name) > 0 && last_music_state.playing) {
        zsw_watchface_dropdown_ui_set_music_info(last_music_info.track_name, last_music_info.artist);
        if (watchfaces[watchface_settings.watchface_index]->set_music) {
            watchfaces[watchface_settings.watchface_index]->set_music(last_music_info.track_name,
                                                                      last_music_info.artist);
        }
    } else {
        zsw_watchface_dropdown_ui_set_music_info(NULL, NULL);
        if (watchfaces[watchface_settings.watchface_index]->set_music) {
            watchfaces[watchface_settings.watchface_index]->set_music(NULL, NULL);
        }
    }
}

static void open_watchface(void)
{
    running = true;
    is_suspended = false;
    // The show functions and the dropdown add are placed in external flash (see
    // ui/watchfaces/CMakeLists.txt). This can run from a delayed work item after the
    // display has turned XIP off, so hold it on while they run.
    zsw_xip_enable();
    watchfaces[watchface_settings.watchface_index]->show(watchface_root_screen, watchface_evt_cb, &watchface_settings);
    zsw_watchface_dropdown_ui_add(watchface_root_screen, watchface_evt_cb, zsw_display_control_get_brightness(),
                                  on_dropdown_shown);
    zsw_xip_disable();
    watchface_views_created = true;
    display_active = true;
    display_active_work_handler(NULL);
    refresh_ui();

    __ASSERT(0 <= k_work_schedule(&clock_work.work, K_NO_WAIT), "FAIL clock_work");
    __ASSERT(0 <= k_work_schedule(&update_work.work, K_SECONDS(1)), "FAIL update_work");
    __ASSERT(0 <= k_work_schedule(&date_work.work, K_SECONDS(1)), "FAIL date_work");
    general_work_item.type = UPDATE_SLOW_VALUES;
    __ASSERT(0 <= k_work_schedule(&general_work_item.work, K_MSEC(100)), "FAIL schedule");
}

static void general_work(struct k_work *item)
{
    struct k_work_delayable *delayable_work = CONTAINER_OF(item, struct k_work_delayable, work);

    delayed_work_item_t *the_work = CONTAINER_OF(delayable_work, delayed_work_item_t, work);
    uint32_t steps;

    switch (the_work->type) {
        case OPEN_WATCHFACE: {
            open_watchface();
            break;
        }
        case UPDATE_VALUES: {
            check_notifications();

            // Realtime update of steps
            if (zsw_imu_fetch_num_steps(&steps) == 0) {
                // TODO: Add calculation for distance and kcal
                watchfaces[watchface_settings.watchface_index]->set_step(steps, 0, 0);
            }
            __ASSERT(0 <= k_work_schedule(&update_work.work, K_SECONDS(1)), "FAIL update_work");
            break;
        }
        case UPDATE_CLOCK: {
            zsw_timeval_t time;
            zsw_clock_get_time(&time);

            if (watchfaces[watchface_settings.watchface_index]->set_datetime) {
                // TODO: Add support for AM and 12/24 h mode
                watchfaces[watchface_settings.watchface_index]->set_datetime(time.tm.tm_wday, time.tm.tm_mday, time.tm.tm_mday,
                                                                             time.tm.tm_mon,
                                                                             time.tm.tm_year, time.tm.tm_wday, time.tm.tm_hour, time.tm.tm_min, time.tm.tm_sec, time.tv_usec, false, false);
            }

            __ASSERT(0 <= k_work_schedule(&clock_work.work,
                                          watchface_settings.smooth_second_hand ? SMOOTH_TIME_UPDATE_INTERVAL : NORMAL_TIME_UPDATE_INTERVAL), "FAIL clock_work");
            break;
        }
        case UPDATE_SLOW_VALUES: {
            const watchface_ui_api_t *face = watchfaces[watchface_settings.watchface_index];
            if (face->set_watch_env_sensors) {
                float pressure = 0.0;
                zsw_pressure_sensor_get_pressure(&pressure);
                face->set_watch_env_sensors((int)pressure);
            }

            __ASSERT(0 <= k_work_schedule(&date_work.work, SLOW_UPDATE_INTERVAL), "FAIL date_work");
        }
    }
}

static void notify_weather(void)
{
    watchface_ui_api_t *wf = watchfaces[watchface_settings.watchface_index];

    if (wf->set_weather) {
        wf->set_weather(last_weather_data.temperature_c, last_weather_data.weather_code, last_weather_data.humidity);
    }

    if (wf->set_weather_detailed) {
        const watchface_weather_t weather = {
            .temperature_c = last_weather_data.temperature_c,
            .humidity = last_weather_data.humidity,
            .wind = last_weather_data.wind,
            .wind_direction = last_weather_data.wind_direction,
            .weather_code = last_weather_data.weather_code,
        };
        wf->set_weather_detailed(&weather);
    }
}

// Called from the dropdown's LVGL event handlers.
static void on_dropdown_shown(bool shown)
{
    if (running && watchface_views_created && watchfaces[watchface_settings.watchface_index]->set_paused) {
        watchfaces[watchface_settings.watchface_index]->set_paused(shown);
    }
}

// Runs on the system workqueue, same as LVGL rendering, so the face may touch LVGL here.
static void display_active_work_handler(struct k_work *item)
{
    ARG_UNUSED(item);

    if (running && watchface_views_created && watchfaces[watchface_settings.watchface_index]->set_display_active) {
        watchfaces[watchface_settings.watchface_index]->set_display_active(display_active);
    }
}

static void check_notifications(void)
{
    uint32_t num_unread = zsw_notification_manager_get_num();
    watchfaces[watchface_settings.watchface_index]->set_num_notifcations(num_unread);
}

static void connected(struct bt_conn *conn, uint8_t err)
{
    is_connected = true;
    if (!running || is_suspended) {
        return;
    }
    if (err) {
        LOG_ERR("Connection failed (err %u)", err);
        return;
    }
    watchfaces[watchface_settings.watchface_index]->set_ble_connected(true);
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
    is_connected = false;
    if (!running || is_suspended) {
        return;
    }
    watchfaces[watchface_settings.watchface_index]->set_ble_connected(false);
}

static void update_ui_from_event(struct k_work *item)
{
    if (running && !is_suspended) {
        if (last_data_update_type == BLE_COMM_DATA_TYPE_WEATHER) {
            LOG_DBG("Weather: %s t: %d hum: %d code: %d wind: %d dir: %d", last_weather_data.report_text,
                    last_weather_data.temperature_c, last_weather_data.humidity,
                    last_weather_data.weather_code,
                    last_weather_data.wind,
                    last_weather_data.wind_direction);
            notify_weather();
        } else if (last_data_update_type == BLE_COMM_DATA_TYPE_SET_TIME) {
            k_work_reschedule(&date_work.work, K_NO_WAIT);
        } else if (last_data_update_type == BLE_COMM_DATA_TYPE_MUSIC_INFO) {
            if (last_music_state.playing && strlen(last_music_info.track_name) > 0) {
                zsw_watchface_dropdown_ui_set_music_info(last_music_info.track_name, last_music_info.artist);
            } else {
                zsw_watchface_dropdown_ui_set_music_info(NULL, NULL);
            }

            if (watchfaces[watchface_settings.watchface_index]->set_music &&
                last_music_state.playing && strlen(last_music_info.track_name) > 0) {
                watchfaces[watchface_settings.watchface_index]->set_music(last_music_info.track_name,
                                                                          last_music_info.artist);
            } else if (watchfaces[watchface_settings.watchface_index]->set_music) {
                watchfaces[watchface_settings.watchface_index]->set_music(NULL, NULL);
            }
        } else if (last_data_update_type == BLE_COMM_DATA_TYPE_MUSIC_STATE) {
            if (last_music_state.playing && strlen(last_music_info.track_name) > 0) {
                zsw_watchface_dropdown_ui_set_music_info(last_music_info.track_name, last_music_info.artist);
            } else {
                zsw_watchface_dropdown_ui_set_music_info(NULL, NULL);
            }
            if (watchfaces[watchface_settings.watchface_index]->set_music) {
                if (last_music_state.playing && strlen(last_music_info.track_name) > 0) {
                    watchfaces[watchface_settings.watchface_index]->set_music(last_music_info.track_name,
                                                                              last_music_info.artist);
                } else {
                    watchfaces[watchface_settings.watchface_index]->set_music(NULL, NULL);
                }
            }
        }
        return;
    }
}

static void watchface_gesture_cb(lv_event_t *e)
{
    lv_dir_t  dir;
    lv_event_code_t event = lv_event_get_code(e);
    if (event == LV_EVENT_GESTURE) {
        dir = lv_indev_get_gesture_dir(lv_indev_get_act());
        watchface_evt_cb((watchface_app_evt_t) {
            .type = WATCHFACE_APP_EVENT_GESTURE,
            .data.gesture_direction = dir
        });
    }
}

/* Both the clock update and the settings write run on the system workqueue. */
bool watchface_app_get_location(float *latitude, float *longitude)
{
    if (!location_loaded && !has_location) {
        location_loaded = true;
        has_location = settings_load_one(ZSW_SETTINGS_WATCHFACE_LOCATION, &location, sizeof(location)) == sizeof(location)
                       && fabsf(location.latitude) <= 90 && fabsf(location.longitude) <= 180;
    }
    *latitude = location.latitude;
    *longitude = location.longitude;
    return has_location;
}

static void save_location(struct k_work *work)
{
    ARG_UNUSED(work);
    k_spinlock_key_t key = k_spin_lock(&location_lock);
    watchface_location_t next = pending_location;
    k_spin_unlock(&location_lock, key);

    // Half a degree is enough precision for sunrise and sunset.
    if (has_location && fabsf(next.latitude - location.latitude) < 0.5f &&
        fabsf(next.longitude - location.longitude) < 0.5f) {
        return;
    }
    location = next;
    has_location = true;
    if (settings_save_one(ZSW_SETTINGS_WATCHFACE_LOCATION, &location, sizeof(location)) != 0) {
        LOG_WRN("Failed to save watchface location");
    }
}

static void zbus_ble_comm_data_callback(const struct zbus_channel *chan)
{
    const struct ble_data_event *event = zbus_chan_const_msg(chan);
    if (event->data.type == BLE_COMM_DATA_TYPE_GPS) {
        k_spinlock_key_t key = k_spin_lock(&location_lock);
        pending_location.latitude = event->data.data.gps.lat;
        pending_location.longitude = event->data.data.gps.lon;
        k_spin_unlock(&location_lock, key);
        k_work_submit(&location_work);
        return;
    }
    last_data_update_type = event->data.type;
    if (event->data.type == BLE_COMM_DATA_TYPE_WEATHER) {
        memcpy(&last_weather_data, &event->data.data.weather, sizeof(event->data.data.weather));
    }
    if (event->data.type == BLE_COMM_DATA_TYPE_MUSIC_INFO) {
        memcpy(&last_music_info, &event->data.data.music_info, sizeof(event->data.data.music_info));
    }
    if (event->data.type == BLE_COMM_DATA_TYPE_MUSIC_STATE) {
        memcpy(&last_music_state, &event->data.data.music_state, sizeof(event->data.data.music_state));
    }
    if (running && !is_suspended) {
        k_work_submit(&update_ui_work);
    }
}

static void zbus_accel_data_callback(const struct zbus_channel *chan)
{
    if (running && !is_suspended) {
        const struct accel_event *event = zbus_chan_const_msg(chan);
        if (event->data.type == ZSW_IMU_EVT_TYPE_STEP) {
            // TODO: Add calculation for distance and kcal
            watchfaces[watchface_settings.watchface_index]->set_step(event->data.data.step.count, 0, 0);
        }
    }
}

static void zbus_battery_sample_data_callback(const struct zbus_channel *chan)
{
    const struct battery_sample_event *event = zbus_chan_const_msg(chan);
    memcpy(&last_batt_evt, event, sizeof(struct battery_sample_event));

    if (running && !is_suspended) {
        watchfaces[watchface_settings.watchface_index]->set_battery_percent(event->percent, event->mV);
        if (watchfaces[watchface_settings.watchface_index]->set_charging) {
            watchfaces[watchface_settings.watchface_index]->set_charging(event->is_charging);
        }
        zsw_watchface_dropdown_ui_set_battery_info(event);
    }
}

static void zbus_activity_event_callback(const struct zbus_channel *chan)
{
    if (running) {
        const struct activity_state_event *event = zbus_chan_const_msg(chan);
        if (event->state == ZSW_ACTIVITY_STATE_INACTIVE) {
            is_suspended = true;
            k_work_cancel_delayable_sync(&clock_work.work, &cancel_work_sync);
            k_work_cancel_delayable_sync(&date_work.work, &cancel_work_sync);
            k_work_cancel_delayable_sync(&update_work.work, &cancel_work_sync);
            display_active = false;
            k_work_submit(&display_active_work);
        } else if (event->state == ZSW_ACTIVITY_STATE_ACTIVE && is_suspended) {
            is_suspended = false;
            watchfaces[watchface_settings.watchface_index]->ui_invalidate_cached();
            display_active = true;
            k_work_submit(&display_active_work);
            refresh_ui();
            __ASSERT(0 <= k_work_schedule(&clock_work.work, K_NO_WAIT), "FAIL clock_work");
            __ASSERT(0 <= k_work_schedule(&date_work.work, K_SECONDS(1)), "FAIL clock_work");
            __ASSERT(0 <= k_work_schedule(&update_work.work, K_SECONDS(1)), "FAIL clock_work");
        }
    }
}

static int settings_load_handler_watchface(const char *key, size_t len,
                                           settings_read_cb read_cb, void *cb_arg, void *param)
{
    int rc;
    zsw_settings_watchface_t *settings = (zsw_settings_watchface_t *)param;
    if (len != sizeof(zsw_settings_watchface_t)) {
        return -EINVAL;
    }

    rc = read_cb(cb_arg, settings, sizeof(zsw_settings_watchface_t));
    if (rc >= 0) {
        return 0;
    }

    return -ENODATA;
}

SYS_INIT(watchface_app_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
