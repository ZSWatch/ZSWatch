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
#ifdef CONFIG_RTC_ALARM
#include <zephyr/drivers/rtc.h>
#endif

#include "events/accel_event.h"
#include "events/step_count_event.h"
#include "sensors/zsw_imu.h"
#include "sensors/zsw_step_counter.h"
#include "zsw_alarm.h"
#include "zsw_clock.h"

LOG_MODULE_REGISTER(zsw_step_counter, CONFIG_ZSW_SENSORS_LOG_LEVEL);

BUILD_ASSERT(!IS_ENABLED(CONFIG_ZSW_BMI270_TRIGGER_OWN_THREAD),
             "Step reset must serialize with BMI270 samples on the system work queue");

ZBUS_CHAN_DECLARE(accel_data_chan);
ZBUS_CHAN_DECLARE(step_count_chan);

static void on_accel_event(const struct zbus_channel *chan);
static void reset_work_handler(struct k_work *work);
static void reset_step_count(zsw_step_count_reason_t reason, zsw_step_date_t closed_date);
#ifdef CONFIG_RTC_ALARM
static void daily_reset_work_handler(struct k_work *work);
static void daily_reset_alarm_callback(void *user_data);
static void daily_reset_schedule_retry_handler(struct k_work *work);
#endif

ZBUS_LISTENER_DEFINE(step_counter_accel_listener, on_accel_event);
ZBUS_CHAN_ADD_OBS(accel_data_chan, step_counter_accel_listener, 2);

static K_MUTEX_DEFINE(step_counter_lock);
K_WORK_DEFINE(step_counter_reset_work, reset_work_handler);
#ifdef CONFIG_RTC_ALARM
K_WORK_DEFINE(step_counter_daily_reset_work, daily_reset_work_handler);
K_WORK_DELAYABLE_DEFINE(step_counter_daily_reset_schedule_retry_work, daily_reset_schedule_retry_handler);
static int daily_reset_alarm_id = -1;
static struct rtc_time daily_reset_expiry;
static zsw_step_date_t daily_reset_closed_date;
#endif
static int32_t step_offset;
static uint32_t last_published_steps;
static bool reset_work_active;
static bool reset_event_applied;
static zsw_step_count_reason_t pending_reset_reason;
static uint32_t pending_closed_steps;
static zsw_step_date_t pending_closed_date;
static bool initialized;

static int publish_event(const zsw_step_count_event_t *event)
{
    int ret = zbus_chan_pub(&step_count_chan, event, K_MSEC(100));
    if (ret == 0) {
        last_published_steps = event->daily_steps;
    }

    return ret;
}

static int get_restore_offset(uint32_t steps, zsw_step_date_t sample_date, int32_t *offset)
{
    zsw_timeval_t now;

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
        *offset = (int32_t)steps;
    } else {
        *offset = 0;
    }

    return 0;
}

int zsw_step_counter_restore(uint32_t steps, zsw_step_date_t sample_date)
{
    int32_t offset;
    int ret = get_restore_offset(steps, sample_date, &offset);
    if (ret != 0) {
        return ret;
    }

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (initialized) {
        k_mutex_unlock(&step_counter_lock);
        return -EALREADY;
    }

    step_offset = offset;
    k_mutex_unlock(&step_counter_lock);

    return 0;
}

#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
int zsw_step_counter_test_restore(uint32_t steps, zsw_step_date_t sample_date)
{
    int32_t offset;
    int ret = get_restore_offset(steps, sample_date, &offset);
    if (ret != 0) {
        return ret;
    }

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    step_offset = offset;
    initialized = false;
    k_mutex_unlock(&step_counter_lock);

    return zsw_step_counter_init();
}
#endif

static int apply_reset_locked(zsw_step_count_reason_t reason, uint32_t closed_steps,
                              zsw_step_date_t closed_date)
{
    step_offset = 0;
    if (!initialized) {
        return 0;
    }

    const zsw_step_count_event_t event = {
        .daily_steps = 0,
        .reason = reason,
        .closed_steps = closed_steps,
        .closed_date = closed_date,
    };
    return publish_event(&event);
}

#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
static int apply_test_reset(zsw_step_count_reason_t reason)
{
    zsw_step_date_t closed_date = {0};
    uint32_t closed_steps = 0;

    if (reason == ZSW_STEP_COUNT_REASON_RESET_DAILY) {
        zsw_timeval_t now;
        zsw_clock_get_time(&now);
        closed_date = (zsw_step_date_t) {
            .year = (uint16_t)now.tm.tm_year,
            .month = (uint8_t)(now.tm.tm_mon + 1),
            .day = (uint8_t)now.tm.tm_mday,
        };
    }

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (reason == ZSW_STEP_COUNT_REASON_RESET_DAILY) {
        closed_steps = last_published_steps;
    }
    int ret = apply_reset_locked(reason, closed_steps, closed_date);
    k_mutex_unlock(&step_counter_lock);

    if (ret != 0) {
        LOG_ERR("Failed to publish test step reset: %d", ret);
    }
    return ret;
}

int zsw_step_counter_test_sync_reset(void)
{
    return apply_test_reset(ZSW_STEP_COUNT_REASON_RESET);
}

int zsw_step_counter_test_daily_reset(void)
{
    return apply_test_reset(ZSW_STEP_COUNT_REASON_RESET_DAILY);
}
#endif

int zsw_step_counter_init(void)
{
    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (initialized) {
        k_mutex_unlock(&step_counter_lock);
        return -EALREADY;
    }

    uint32_t restored_steps = (uint32_t)step_offset;
    const zsw_step_count_event_t event = {
        .daily_steps = restored_steps,
        .reason = ZSW_STEP_COUNT_REASON_RESTORED,
    };
    int ret = publish_event(&event);
    if (ret == 0) {
        initialized = true;
    }
    k_mutex_unlock(&step_counter_lock);

    if (ret != 0) {
        LOG_ERR("Failed to publish restored step count: %d", ret);
        return ret;
    }

#ifdef CONFIG_RTC_ALARM
    if (zsw_clock_rtc_available()) {
        ret = k_work_schedule(&step_counter_daily_reset_schedule_retry_work, K_NO_WAIT);
        if (ret < 0) {
            LOG_ERR("Failed to queue daily step reset scheduling: %d", ret);
        }
    } else {
        LOG_WRN("RTC unavailable; daily step reset alarm not scheduled");
    }
#else
    LOG_WRN("RTC alarm support disabled; daily step reset alarm not scheduled");
#endif

    LOG_INF("Step counter initialized at %u", restored_steps);
    return 0;
}

int zsw_step_counter_reset(void)
{
    int ret = k_work_submit(&step_counter_reset_work);
    if (ret < 0) {
        LOG_ERR("Failed to queue step counter reset: %d", ret);
        return ret;
    }

    return 0;
}

static void reset_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    reset_step_count(ZSW_STEP_COUNT_REASON_RESET, (zsw_step_date_t) {
        0
    });
}

static void reset_step_count(zsw_step_count_reason_t reason, zsw_step_date_t closed_date)
{
    uint32_t closed_steps;

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    reset_work_active = true;
    reset_event_applied = false;
    pending_reset_reason = reason;
    pending_closed_steps = last_published_steps;
    pending_closed_date = closed_date;
    closed_steps = pending_closed_steps;
    k_mutex_unlock(&step_counter_lock);

    int ret = zsw_imu_reset_step_count();
    if (ret != 0) {
        LOG_ERR("IMU step counter reset failed: %d", ret);
    }

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (ret == 0 && !reset_event_applied) {
        int publish_ret = apply_reset_locked(reason, closed_steps, closed_date);
        if (publish_ret != 0) {
            LOG_ERR("Failed to synchronize step counter reset: %d", publish_ret);
        } else {
            reset_event_applied = true;
        }
    }
    reset_work_active = false;
    k_mutex_unlock(&step_counter_lock);
}

#ifdef CONFIG_RTC_ALARM
static void daily_reset_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);
    reset_step_count(ZSW_STEP_COUNT_REASON_RESET_DAILY, daily_reset_closed_date);
}

static void daily_reset_schedule_retry_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    if (daily_reset_alarm_id >= 0) {
        return;
    }

    const struct rtc_time expiry_time = {
        .tm_hour = 23,
        .tm_min = 59,
        .tm_sec = 59,
    };

    int alarm_id = zsw_alarm_add_with_expiry(expiry_time, daily_reset_alarm_callback, NULL, &daily_reset_expiry);
    if (alarm_id >= 0) {
        daily_reset_alarm_id = alarm_id;
        k_work_cancel_delayable(&step_counter_daily_reset_schedule_retry_work);
        return;
    }

    LOG_WRN("Failed to schedule daily step reset: %d", alarm_id);
    int retry_ret = k_work_reschedule(&step_counter_daily_reset_schedule_retry_work, K_MINUTES(1));
    if (retry_ret < 0) {
        LOG_ERR("Failed to schedule daily step reset retry: %d", retry_ret);
    }
}

static void daily_reset_alarm_callback(void *user_data)
{
    ARG_UNUSED(user_data);
    daily_reset_alarm_id = -1;
    daily_reset_closed_date = (zsw_step_date_t) {
        .year = daily_reset_expiry.tm_year + 1900,
        .month = daily_reset_expiry.tm_mon + 1,
        .day = daily_reset_expiry.tm_mday,
    };

    LOG_INF("Daily step reset alarm triggered");
    int ret = k_work_submit(&step_counter_daily_reset_work);
    if (ret < 0) {
        LOG_ERR("Failed to queue daily step reset: %d", ret);
    }

    ret = k_work_reschedule(&step_counter_daily_reset_schedule_retry_work, K_SECONDS(4));
    if (ret < 0) {
        LOG_ERR("Failed to schedule daily step reset re-registration: %d", ret);
    }
}

#endif

static void on_step_reset(void)
{
    k_mutex_lock(&step_counter_lock, K_FOREVER);
    zsw_step_count_reason_t reason = ZSW_STEP_COUNT_REASON_RESET;
    uint32_t closed_steps = 0;
    zsw_step_date_t closed_date = {0};
    if (reset_work_active) {
        reason = pending_reset_reason;
        closed_steps = pending_closed_steps;
        closed_date = pending_closed_date;
    }

    int ret = apply_reset_locked(reason, closed_steps, closed_date);
    if (ret == 0 && reset_work_active) {
        reset_event_applied = true;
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

    const zsw_step_count_event_t update = {
        .daily_steps = (uint32_t)daily_steps,
        .reason = ZSW_STEP_COUNT_REASON_UPDATE,
    };
    int ret = publish_event(&update);
    if (ret != 0) {
        LOG_ERR("Failed to publish step count: %d", ret);
    }
    k_mutex_unlock(&step_counter_lock);
}
