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
#include <limits.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/zbus/zbus.h>

#include "events/accel_event.h"
#include "events/step_count_event.h"
#include "sensors/zsw_imu.h"
#include "sensors/zsw_step_counter.h"
#include "zsw_clock.h"

LOG_MODULE_REGISTER(zsw_step_counter, CONFIG_ZSW_SENSORS_LOG_LEVEL);

BUILD_ASSERT(!IS_ENABLED(CONFIG_ZSW_BMI270_TRIGGER_OWN_THREAD),
             "Step reset must serialize with BMI270 samples on the system work queue");

ZBUS_CHAN_DECLARE(accel_data_chan);
ZBUS_CHAN_DECLARE(step_count_chan);

static void on_accel_event(const struct zbus_channel *chan);
static void reset_work_handler(struct k_work *work);

ZBUS_LISTENER_DEFINE(step_counter_accel_listener, on_accel_event);
ZBUS_CHAN_ADD_OBS(accel_data_chan, step_counter_accel_listener, 2);

static K_MUTEX_DEFINE(step_counter_lock);
K_WORK_DEFINE(reset_work, reset_work_handler);
static int32_t step_offset;
static bool initialized;

static int publish_steps(uint32_t steps, zsw_step_count_reason_t reason)
{
    const zsw_step_count_event_t event = {
        .daily_steps = steps,
        .reason = reason,
    };

    return zbus_chan_pub(&step_count_chan, &event, K_MSEC(100));
}

int zsw_step_counter_restore(uint32_t steps, zsw_step_date_t sample_date)
{
    zsw_timeval_t now;
    int32_t offset = 0;

    if (sample_date.year < 1900 || sample_date.month < 1 || sample_date.month > 12 ||
        sample_date.day < 1 || sample_date.day > 31) {
        return -EINVAL;
    }

    zsw_clock_get_time(&now);
    if (sample_date.year == (uint16_t)now.tm.tm_year &&
        sample_date.month == (uint8_t)(now.tm.tm_mon + 1) &&
        sample_date.day == (uint8_t)now.tm.tm_mday) {
        if (steps > (uint32_t)INT_MAX) {
            return -ERANGE;
        }
        offset = (int32_t)steps;
    }

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (initialized) {
        k_mutex_unlock(&step_counter_lock);
        return -EALREADY;
    }

    int ret = zsw_imu_set_step_offset(offset);
    if (ret == 0) {
        step_offset = offset;
    }
    k_mutex_unlock(&step_counter_lock);

    return ret;
}

int zsw_step_counter_init(void)
{
    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (initialized) {
        k_mutex_unlock(&step_counter_lock);
        return -EALREADY;
    }

    uint32_t restored_steps = (uint32_t)step_offset;
    int ret = publish_steps(restored_steps, ZSW_STEP_COUNT_REASON_RESTORED);
    if (ret == 0) {
        initialized = true;
    }
    k_mutex_unlock(&step_counter_lock);

    if (ret != 0) {
        LOG_ERR("Failed to publish restored step count: %d", ret);
        return ret;
    }

    LOG_INF("Step counter initialized at %u", restored_steps);
    return 0;
}

int zsw_step_counter_reset(void)
{
    int ret = k_work_submit(&reset_work);
    if (ret < 0) {
        LOG_ERR("Failed to queue step counter reset: %d", ret);
        return ret;
    }

    return 0;
}

static void reset_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    int ret = zsw_imu_reset_step_count();
    if (ret != 0) {
        LOG_ERR("IMU step counter reset failed: %d", ret);
    }
}

static void on_step_reset(void)
{
    k_mutex_lock(&step_counter_lock, K_FOREVER);
    step_offset = 0;
    zsw_imu_set_step_offset(0);
    int ret = 0;
    if (initialized) {
        ret = publish_steps(0, ZSW_STEP_COUNT_REASON_RESET);
    }
    k_mutex_unlock(&step_counter_lock);

    if (ret != 0) {
        LOG_ERR("Failed to publish step reset: %d", ret);
    }
}

static void on_accel_event(const struct zbus_channel *chan)
{
    const struct accel_event *event = zbus_chan_const_msg(chan);

    if (event->data.type == ZSW_IMU_EVT_TYPE_STEP_RESET) {
        on_step_reset();
        return;
    }
    if (event->data.type != ZSW_IMU_EVT_TYPE_STEP &&
        event->data.type != ZSW_IMU_EVT_TYPE_STEP_SNAPSHOT) {
        return;
    }

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (!initialized) {
        k_mutex_unlock(&step_counter_lock);
        return;
    }

    int32_t offset = step_offset;
    int64_t daily_steps = (int64_t)event->data.data.step.count + offset;
    if (daily_steps < 0 || daily_steps > UINT32_MAX) {
        k_mutex_unlock(&step_counter_lock);
        LOG_ERR("Invalid daily step count from raw=%u offset=%d",
                event->data.data.step.count, offset);
        return;
    }

    int ret = publish_steps((uint32_t)daily_steps, ZSW_STEP_COUNT_REASON_UPDATE);
    if (ret != 0) {
        LOG_ERR("Failed to publish step count: %d", ret);
    }
    k_mutex_unlock(&step_counter_lock);
}
