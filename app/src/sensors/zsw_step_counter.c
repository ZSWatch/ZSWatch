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
#include <zephyr/settings/settings.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/zbus/zbus.h>
#ifdef CONFIG_RTC_ALARM
#include <zephyr/drivers/rtc.h>
#endif

#include "events/accel_event.h"
#include "events/step_count_event.h"
#include "sensors/zsw_imu.h"
#include "sensors/zsw_step_counter.h"
#include "sensors/zsw_step_goal.h"
#include "zsw_alarm.h"
#include "zsw_clock.h"
#include "zsw_settings.h"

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
/* The current day began at a successful daily reset and was not reset or restored since. */
static bool day_start_clean;

#define STEP_GOAL_RECORD_VERSION 1

typedef struct {
    uint8_t version;
    uint8_t last_close_month;
    uint8_t last_close_day;
    uint8_t reserved;
    uint16_t last_close_year;
    uint16_t goal;
} step_goal_record_t;
BUILD_ASSERT(sizeof(step_goal_record_t) == 8, "Stored step goal layout changed");

typedef struct {
    step_goal_record_t record;
    bool found;
    int error;
} step_goal_load_t;

/* Lock order: step_counter_lock before step_goal_lock. */
static K_MUTEX_DEFINE(step_goal_lock);
static atomic_t step_goal = ATOMIC_INIT(ZSW_STEP_GOAL_DEFAULT);
static zsw_step_goal_state_t goal_state = {
    .goal = ZSW_STEP_GOAL_DEFAULT,
};
static bool goal_storage_ok;
#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
static bool goal_save_fails;
#endif

static int publish_event(const zsw_step_count_event_t *event)
{
    int ret = zbus_chan_pub(&step_count_chan, event, K_MSEC(100));
    if (ret == 0) {
        last_published_steps = event->daily_steps;
    }

    return ret;
}

static int load_goal_record(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg, void *param)
{
    step_goal_load_t *load = param;

    if (key != NULL) {
        return 0;
    }
    if (len == 0) {
        // Deleted record.
        return 0;
    }
    load->found = true;
    if (len != sizeof(load->record) ||
        read_cb(cb_arg, &load->record, sizeof(load->record)) != sizeof(load->record)) {
        load->error = -EINVAL;
        return load->error;
    }
    return 0;
}

static int goal_state_from_record(const step_goal_record_t *record, zsw_step_goal_state_t *state)
{
    const zsw_step_date_t last_close = {
        .year = record->last_close_year,
        .month = record->last_close_month,
        .day = record->last_close_day,
    };
    bool no_close = last_close.year == 0 && last_close.month == 0 && last_close.day == 0;

    if (record->version != STEP_GOAL_RECORD_VERSION || record->reserved != 0 ||
        !zsw_step_goal_is_valid(record->goal) || (!no_close && !zsw_step_goal_date_is_valid(last_close))) {
        return -EINVAL;
    }

    *state = (zsw_step_goal_state_t) {
        .goal = record->goal,
        .last_close = last_close,
    };
    return 0;
}

static void load_goal(void)
{
    step_goal_load_t load = {0};
    zsw_step_goal_state_t state = {
        .goal = ZSW_STEP_GOAL_DEFAULT,
    };

    int ret = settings_subsys_init();
    if (ret == 0) {
        // Load errors are reported through the callback, not the return value.
        (void)settings_load_subtree_direct(ZSW_SETTINGS_STEP_GOAL, load_goal_record, &load);
        ret = load.error;
    }
    if (ret == 0 && load.found) {
        ret = goal_state_from_record(&load.record, &state);
        if (ret != 0) {
            state.goal = ZSW_STEP_GOAL_DEFAULT;
        }
    }

    // A restart never proves that the current day was fully tracked, so next_close stays empty.
    k_mutex_lock(&step_goal_lock, K_FOREVER);
    goal_state = state;
    goal_storage_ok = ret == 0;
    atomic_set(&step_goal, (atomic_val_t)state.goal);
    k_mutex_unlock(&step_goal_lock);

    if (ret != 0) {
        LOG_ERR("Unreadable step goal kept in storage, using %u: %d", state.goal, ret);
    } else {
        LOG_INF("Step goal %u", state.goal);
    }
}

static int write_goal_record_locked(const zsw_step_goal_state_t *state)
{
#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
    if (goal_save_fails) {
        return -EIO;
    }
#endif

    const step_goal_record_t record = {
        .version = STEP_GOAL_RECORD_VERSION,
        .last_close_month = state->last_close.month,
        .last_close_day = state->last_close.day,
        .last_close_year = state->last_close.year,
        .goal = (uint16_t)state->goal,
    };
    return settings_save_one(ZSW_SETTINGS_STEP_GOAL, &record, sizeof(record));
}

static int save_goal_locked(const zsw_step_goal_state_t *state)
{
    if (!goal_storage_ok) {
        // Do not overwrite a record that this firmware cannot read.
        return -EACCES;
    }
    return write_goal_record_locked(state);
}

static void finish_daily_close(uint32_t closed_steps, zsw_step_date_t closed_date, bool clean_start)
{
    zsw_step_goal_state_t next;

    k_mutex_lock(&step_goal_lock, K_FOREVER);
    uint32_t previous = goal_state.goal;
    zsw_step_goal_close_t result = zsw_step_goal_close(&goal_state, closed_steps, closed_date, clean_start,
                                                       &next);
    int ret = 0;
    if (result != ZSW_STEP_GOAL_CLOSE_IGNORED) {
        // Save the goal before anyone can see it. On failure keep the old goal but
        // still remember the close so it is not handled twice.
        ret = save_goal_locked(&next);
        if (ret != 0) {
            next.goal = previous;
        }
    }
    goal_state = next;
    atomic_set(&step_goal, (atomic_val_t)next.goal);
    k_mutex_unlock(&step_goal_lock);

    if (result == ZSW_STEP_GOAL_CLOSE_IGNORED) {
        LOG_WRN("Step goal ignored close of %04u-%02u-%02u", (unsigned int)closed_date.year,
                (unsigned int)closed_date.month, (unsigned int)closed_date.day);
    } else if (ret != 0) {
        LOG_ERR("Failed to save step goal, keeping %u: %d", previous, ret);
    } else {
        LOG_INF("Step goal %u -> %u after %u steps on %04u-%02u-%02u%s", previous, next.goal, closed_steps,
                (unsigned int)closed_date.year, (unsigned int)closed_date.month,
                (unsigned int)closed_date.day, result == ZSW_STEP_GOAL_CLOSE_HELD ? " (not fully tracked)" : "");
    }
}

/* Must be called after every reset attempt. Returns whether the closed day started clean. */
static bool end_reset_locked(bool daily_closed)
{
    bool clean_start = daily_closed && day_start_clean;

    day_start_clean = daily_closed;
    return clean_start;
}

uint32_t zsw_step_counter_get_goal(void)
{
    return (uint32_t)atomic_get(&step_goal);
}

void zsw_step_counter_get_goal_status(zsw_step_goal_status_t *status)
{
    k_mutex_lock(&step_counter_lock, K_FOREVER);
    bool clean = day_start_clean;
    k_mutex_unlock(&step_counter_lock);

    k_mutex_lock(&step_goal_lock, K_FOREVER);
    *status = (zsw_step_goal_status_t) {
        .goal = goal_state.goal,
        .last_close = goal_state.last_close,
        .storage_ok = goal_storage_ok,
    };
    if (clean) {
        status->adapt_on = goal_state.next_close;
    }
    k_mutex_unlock(&step_goal_lock);
}

int zsw_step_counter_reset_goal(void)
{
    k_mutex_lock(&step_goal_lock, K_FOREVER);
    uint32_t previous = goal_state.goal;
    zsw_step_goal_state_t next = goal_state;
    next.goal = ZSW_STEP_GOAL_DEFAULT;
    // The user asked for this, so it may replace a record this firmware cannot read.
    // The close dates stay, so tonight's close still adapts the goal from the default.
    int ret = write_goal_record_locked(&next);
    if (ret == 0) {
        goal_state = next;
        goal_storage_ok = true;
        atomic_set(&step_goal, (atomic_val_t)next.goal);
    }
    k_mutex_unlock(&step_goal_lock);

    if (ret != 0) {
        LOG_ERR("Failed to reset step goal, keeping %u: %d", previous, ret);
    } else {
        LOG_INF("Step goal reset %u -> %u", previous, next.goal);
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
static int apply_test_reset(zsw_step_count_reason_t reason, zsw_step_date_t closed_date)
{
    uint32_t closed_steps = 0;

    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (reason == ZSW_STEP_COUNT_REASON_RESET_DAILY) {
        closed_steps = last_published_steps;
    }
    int ret = apply_reset_locked(reason, closed_steps, closed_date);
    bool daily_closed = reason == ZSW_STEP_COUNT_REASON_RESET_DAILY && ret == 0;
    bool clean_start = end_reset_locked(daily_closed);
    k_mutex_unlock(&step_counter_lock);

    if (ret != 0) {
        LOG_ERR("Failed to publish test step reset: %d", ret);
        return ret;
    }
    if (daily_closed) {
        finish_daily_close(closed_steps, closed_date, clean_start);
    }
    return 0;
}

int zsw_step_counter_test_sync_reset(void)
{
    return apply_test_reset(ZSW_STEP_COUNT_REASON_RESET, (zsw_step_date_t) {
        0
    });
}

int zsw_step_counter_test_daily_reset(const zsw_step_date_t *closed_date)
{
    zsw_step_date_t date;

    if (closed_date != NULL) {
        date = *closed_date;
    } else {
        zsw_timeval_t now;
        zsw_clock_get_time(&now);
        date = (zsw_step_date_t) {
            .year = (uint16_t)now.tm.tm_year,
            .month = (uint8_t)(now.tm.tm_mon + 1),
            .day = (uint8_t)now.tm.tm_mday,
        };
    }
    return apply_test_reset(ZSW_STEP_COUNT_REASON_RESET_DAILY, date);
}

int zsw_step_counter_test_set_goal(uint32_t goal)
{
    if (!zsw_step_goal_is_valid(goal)) {
        return -EINVAL;
    }

    k_mutex_lock(&step_goal_lock, K_FOREVER);
    zsw_step_goal_state_t next = goal_state;
    next.goal = goal;
    int ret = save_goal_locked(&next);
    if (ret == 0) {
        goal_state.goal = goal;
        atomic_set(&step_goal, (atomic_val_t)goal);
    }
    k_mutex_unlock(&step_goal_lock);
    return ret;
}

void zsw_step_counter_test_fail_goal_save(bool fail)
{
    k_mutex_lock(&step_goal_lock, K_FOREVER);
    goal_save_fails = fail;
    k_mutex_unlock(&step_goal_lock);
}

int zsw_step_counter_test_corrupt_goal(void)
{
    // Valid layout and version, but the goal is not a multiple of 100.
    const step_goal_record_t record = {
        .version = STEP_GOAL_RECORD_VERSION,
        .goal = ZSW_STEP_GOAL_DEFAULT + 50,
    };
    return settings_save_one(ZSW_SETTINGS_STEP_GOAL, &record, sizeof(record));
}
#endif

int zsw_step_counter_init(void)
{
    k_mutex_lock(&step_counter_lock, K_FOREVER);
    if (initialized) {
        k_mutex_unlock(&step_counter_lock);
        return -EALREADY;
    }

    // Load before RESTORED so the first step event already sees the stored goal.
    load_goal();
    day_start_clean = false;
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
    bool daily_closed = reason == ZSW_STEP_COUNT_REASON_RESET_DAILY && ret == 0 && reset_event_applied;
    bool clean_start = end_reset_locked(daily_closed);
    reset_work_active = false;
    k_mutex_unlock(&step_counter_lock);

    if (daily_closed) {
        finish_daily_close(closed_steps, closed_date, clean_start);
    }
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
    if (!reset_work_active) {
        // Reset by someone other than the step service, so the day is incomplete.
        day_start_clean = false;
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
