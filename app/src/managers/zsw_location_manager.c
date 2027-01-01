/*
 * This file is part of ZSWatch project <https://github.com/zswatch/>.
 * Copyright (c) 2027 ZSWatch Project.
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
#include <math.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/zbus/zbus.h>

#include "events/ble_event.h"
#include "zsw_location_manager.h"
#include "zsw_settings.h"

LOG_MODULE_REGISTER(zsw_location_manager, LOG_LEVEL_INF);

#define SAVE_THRESHOLD_DEG 0.5f

static void save_location(struct k_work *work);
static void on_ble_data(const struct zbus_channel *chan);

static struct k_spinlock location_lock;
static zsw_location_t last_known;
static bool has_location;

// Settings restore and writes run on the system workqueue.
static zsw_location_t last_saved;
static bool has_saved;
static K_WORK_DEFINE(save_work, save_location);

ZBUS_CHAN_DECLARE(ble_comm_data_chan);
ZBUS_LISTENER_DEFINE(location_ble_lis, on_ble_data);
ZBUS_CHAN_ADD_OBS(ble_comm_data_chan, location_ble_lis, 1);

bool zsw_location_manager_get_last_known(zsw_location_t *location)
{
    if (!location) {
        return false;
    }

    k_spinlock_key_t key = k_spin_lock(&location_lock);
    bool available = has_location;
    if (available) {
        *location = last_known;
    }
    k_spin_unlock(&location_lock, key);
    return available;
}

static bool valid_location(const zsw_location_t *location)
{
    return fabsf(location->latitude) <= 90 && fabsf(location->longitude) <= 180 && location->timestamp >= 0;
}

static void update_cache(const zsw_location_t *location)
{
    k_spinlock_key_t key = k_spin_lock(&location_lock);
    last_known = *location;
    has_location = true;
    k_spin_unlock(&location_lock, key);
}

static void on_ble_data(const struct zbus_channel *chan)
{
    const struct ble_data_event *event = zbus_chan_const_msg(chan);
    if (event->data.type != BLE_COMM_DATA_TYPE_GPS) {
        return;
    }

    const ble_comm_gps_t *gps = &event->data.data.gps;
    zsw_location_t location = {
        .latitude = gps->lat,
        .longitude = gps->lon,
        .timestamp = gps->time <= INT64_MAX ? (int64_t)gps->time : 0,
    };
    if (valid_location(&location)) {
        update_cache(&location);
        k_work_submit(&save_work);
    }
}

static void save_location(struct k_work *work)
{
    ARG_UNUSED(work);
    zsw_location_t location;

    if (!zsw_location_manager_get_last_known(&location)) {
        return;
    }
    if (has_saved && fabsf(location.latitude - last_saved.latitude) < SAVE_THRESHOLD_DEG &&
        fabsf(location.longitude - last_saved.longitude) < SAVE_THRESHOLD_DEG) {
        return;
    }

    int err = settings_save_one(ZSW_SETTINGS_LAST_LOCATION, &location, sizeof(location));
    if (err) {
        LOG_WRN("Failed to save location: %d", err);
        return;
    }
    last_saved = location;
    has_saved = true;
}

static int load_location(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg)
{
    zsw_location_t location;

    if (key) {
        return -ENOENT;
    }
    if (len != sizeof(location) || read_cb(cb_arg, &location, len) != sizeof(location) || !valid_location(&location)) {
        return -EINVAL;
    }
    last_saved = location;
    has_saved = true;
    update_cache(&location);
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(location, ZSW_SETTINGS_LAST_LOCATION, NULL, load_location, NULL, NULL);
