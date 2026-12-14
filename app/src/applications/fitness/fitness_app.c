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
#include <zephyr/zbus/zbus.h>
#include <stdlib.h>

#include "fitness_ui.h"
#include "events/step_count_event.h"
#include "managers/zsw_app_manager.h"
#include "sensors/zsw_step_counter.h"
#include "zsw_clock.h"
#include "history/zsw_history.h"
#include "ui/zsw_ui.h"

LOG_MODULE_REGISTER(fitness_app, LOG_LEVEL_INF);

#define DAYS_IN_WEEK                    7

#define SETTING_FITNESS_HIST_KEY    "fitness/step/hist"
#define SAMPLE_INTERVAL_MIN         60
#define SAMPLE_INTERVAL_MS          (SAMPLE_INTERVAL_MIN * 60 * 1000)
#define MAX_SAMPLES                 (7 * 24) // One week of hourly samples

typedef struct minimal_zsw_timeval {
    // Same structure as zsw_timeval_t, but with smaller types and without tm_isdst and nanoseconds
    uint8_t  tm_sec;    /**< Seconds [0, 59] */
    uint8_t  tm_min;     /**< Minutes [0, 59] */
    uint8_t  tm_hour;   /**< Hours [0, 23] */
    uint8_t  tm_mday;   /**< Day of the month [1, 31] */
    uint8_t  tm_mon;    /**< Month [0, 11] */
    uint16_t tm_year;   /**< Year */
    uint8_t  tm_wday;   /**< Day of the week [0, 6] (Sunday = 0) (Unknown = -1) */
    uint16_t tm_yday;   /**< Day of the year [0, 365] (Unknown = -1) */
} minimal_zsw_timeval_t;

typedef struct {
    minimal_zsw_timeval_t time;
    uint32_t steps;
} zsw_step_sample_t;

static void fitness_app_start(lv_obj_t *root, lv_group_t *group);
static void fitness_app_stop(void);

static void step_sample_work(struct k_work *work);
static void save_closed_day_work(struct k_work *work);
static void step_count_listener(const struct zbus_channel *chan);

ZSW_LV_IMG_DECLARE(fitness);

static application_t app = {
    .name = "Fitness",
    .start_func = fitness_app_start,
    .stop_func = fitness_app_stop,
    .icon = ZSW_LV_IMG_USE(fitness),
    .category = ZSW_APP_CATEGORY_ROOT
};

static zsw_history_t fitness_history_context;
static zsw_step_sample_t samples[MAX_SAMPLES];
static K_MUTEX_DEFINE(fitness_history_lock);
static struct k_spinlock closed_day_lock;
static zsw_step_count_event_t pending_closed_day;

K_WORK_DELAYABLE_DEFINE(sample_step_work, step_sample_work);
K_WORK_DEFINE(save_closed_day_work_item, save_closed_day_work);

ZBUS_CHAN_DECLARE(step_count_chan);
ZBUS_LISTENER_DEFINE(fitness_step_count_listener, step_count_listener);
ZBUS_CHAN_ADD_OBS(step_count_chan, fitness_step_count_listener, 2);

static void timeval_to_minimal_timeval(zsw_timeval_t *time, minimal_zsw_timeval_t *minimal_time)
{
    minimal_time->tm_sec = time->tm.tm_sec;
    minimal_time->tm_min = time->tm.tm_min;
    minimal_time->tm_hour = time->tm.tm_hour;
    minimal_time->tm_mday = time->tm.tm_mday;
    minimal_time->tm_mon = time->tm.tm_mon;
    minimal_time->tm_year = time->tm.tm_year;
    minimal_time->tm_wday = time->tm.tm_wday;
    minimal_time->tm_yday = time->tm.tm_yday;
}

static void save_step_sample(const zsw_step_sample_t *sample)
{
    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    zsw_history_add(&fitness_history_context, sample);
    if (zsw_history_save(&fitness_history_context)) {
        LOG_ERR("Error during saving of step samples!");
    }
    k_mutex_unlock(&fitness_history_lock);
}

static void step_count_listener(const struct zbus_channel *chan)
{
    const zsw_step_count_event_t *event = zbus_chan_const_msg(chan);
    if (event->reason != ZSW_STEP_COUNT_REASON_RESET_DAILY) {
        return;
    }

    k_spinlock_key_t key = k_spin_lock(&closed_day_lock);
    pending_closed_day = *event;
    k_spin_unlock(&closed_day_lock, key);

    int ret = k_work_submit(&save_closed_day_work_item);
    if (ret < 0) {
        LOG_ERR("Failed to queue closed-day step sample: %d", ret);
    }
}

static void save_closed_day_work(struct k_work *work)
{
    ARG_UNUSED(work);

    zsw_step_count_event_t event;
    k_spinlock_key_t key = k_spin_lock(&closed_day_lock);
    event = pending_closed_day;
    k_spin_unlock(&closed_day_lock, key);

    zsw_step_date_t date = event.closed_date;
    if (event.reason != ZSW_STEP_COUNT_REASON_RESET_DAILY ||
        date.year < 1900 || date.month < 1 || date.month > 12 ||
        date.day < 1 || date.day > 31) {
        LOG_ERR("Invalid closed-day step sample");
        return;
    }

    struct tm time = {
        .tm_hour = 12,
        .tm_mday = date.day,
        .tm_mon = date.month - 1,
        .tm_year = date.year - 1900,
        .tm_isdst = -1,
    };
    if (mktime(&time) == (time_t) -1 ||
        time.tm_mday != date.day || time.tm_mon != date.month - 1 ||
        time.tm_year != date.year - 1900) {
        LOG_ERR("Invalid date in closed-day step sample: %u-%u-%u",
                date.year, date.month, date.day);
        return;
    }

    zsw_step_sample_t sample = {
        .time = {
            .tm_sec = 0,
            .tm_min = 0,
            .tm_hour = 23,
            .tm_mday = date.day,
            .tm_mon = date.month - 1,
            .tm_year = date.year,
            .tm_wday = time.tm_wday,
            .tm_yday = time.tm_yday,
        },
        .steps = event.closed_steps,
    };
    save_step_sample(&sample);
    LOG_INF("Saved closed-day step sample: %u on %u-%u-%u",
            sample.steps, date.year, date.month, date.day);
}

static void step_sample_work(struct k_work *work)
{
    zsw_step_sample_t sample;
    zsw_timeval_t time_now;
    int next_sample_seconds;

#ifdef CONFIG_ARCH_POSIX
    sample.steps = rand() % 1000;
#else
    zsw_step_count_event_t step_count;
    int ret = zbus_chan_read(&step_count_chan, &step_count, K_MSEC(100));
    if (ret != 0) {
        LOG_WRN("Error during fetching of steps!");
        return;
    }
    sample.steps = step_count.daily_steps;
#endif
    zsw_clock_get_time(&time_now);
    timeval_to_minimal_timeval(&time_now, &sample.time);

    save_step_sample(&sample);
    LOG_DBG("Step sample hist add: %d", sample.steps);
    LOG_DBG("Time: %d:%d:%d", sample.time.tm_hour, sample.time.tm_min, sample.time.tm_sec);
    next_sample_seconds = 60 * (SAMPLE_INTERVAL_MIN - sample.time.tm_min) - sample.time.tm_sec;
    LOG_DBG("Next sample in %d:%d", next_sample_seconds / 60, next_sample_seconds % 60);
    k_work_reschedule(&sample_step_work, K_SECONDS(next_sample_seconds));
}

static void get_steps_per_day(uint16_t weekdays[DAYS_IN_WEEK])
{
    int day;
    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    int num_samples = zsw_history_samples(&fitness_history_context);

    for (int i = 0; i < num_samples; i++) {
        zsw_step_sample_t sample;
        zsw_history_get(&fitness_history_context, &sample, i);
        day = sample.time.tm_wday;
        LOG_DBG("Day: %d, HH: %d, Steps: %d", day, sample.time.tm_hour, sample.steps);
        weekdays[day] = MAX(sample.steps, weekdays[day]);
    }
    k_mutex_unlock(&fitness_history_lock);
}

static void shift_array_n_left(uint16_t *arr, int n, int size)
{
    for (int i = 0; i < n; i++) {
        int first = arr[0];
        for (int j = 0; j < size - 1; j++) {
            arr[j] = arr[j + 1];
        }
        arr[size - 1] = first;
    }
}

static void shift_char_array_n_left(char **arr, int n, int size)
{
    for (int i = 0; i < n; i++) {
        char *first = arr[0];
        for (int j = 0; j < size - 1; j++) {
            arr[j] = arr[j + 1];
        }
        arr[size - 1] = first;
    }
}

static void fitness_app_start(lv_obj_t *root, lv_group_t *group)
{
    zsw_timeval_t time;
    zsw_step_count_event_t steps;
    int step_read_ret;
    uint16_t step_weekdays[DAYS_IN_WEEK] = {0};
    static char *weekday_names[] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    zsw_clock_get_time(&time);
    get_steps_per_day(step_weekdays);

    // Data is in the order of the days of the week, starting from Sunday (index 0)
    // Rotate the array (left/counter-clockwise) so the last element is the current day
    // As we want the last bar in the chart to be "Today".
    int shifts = time.tm.tm_wday + 1;
    shift_array_n_left(step_weekdays, shifts, DAYS_IN_WEEK);
    shift_char_array_n_left(weekday_names, shifts, DAYS_IN_WEEK);

    for (int i = 0; i < DAYS_IN_WEEK; i++) {
        LOG_DBG("%s %d: %d\n", weekday_names[i], i, step_weekdays[i]);
    }

    fitness_ui_show(root, DAYS_IN_WEEK);
    fitness_ui_set_weekly_steps(step_weekdays, weekday_names, DAYS_IN_WEEK);

    step_read_ret = zbus_chan_read(&step_count_chan, &steps, K_MSEC(10));
    if (step_read_ret == 0) {
        fitness_ui_set_daily_steps(steps.daily_steps);
    } else {
        LOG_WRN("Failed to read current step count: %d", step_read_ret);
    }
}

static void fitness_app_stop(void)
{
    fitness_ui_remove();
}

static int fitness_app_add(void)
{
    int num_hist_samples;
    zsw_timeval_t time;
    int next_sample_seconds = 0;
    zsw_app_manager_add_application(&app);

    zsw_history_init(&fitness_history_context, MAX_SAMPLES, sizeof(zsw_step_sample_t), samples, SETTING_FITNESS_HIST_KEY);

    if (zsw_history_load(&fitness_history_context)) {
        LOG_ERR("Error during settings_load_subtree!");
        return -EFAULT;
    }

    num_hist_samples = zsw_history_samples(&fitness_history_context);

    zsw_clock_get_time(&time);

    if (num_hist_samples > 0) {
        const zsw_step_date_t sample_date = {
            .year = samples[num_hist_samples - 1].time.tm_year,
            .month = samples[num_hist_samples - 1].time.tm_mon + 1,
            .day = samples[num_hist_samples - 1].time.tm_mday,
        };
        int ret = zsw_step_counter_restore(samples[num_hist_samples - 1].steps, sample_date);
        if (ret != 0) {
            LOG_ERR("Failed to restore step count: %d", ret);
        }
    }

    // Try to sample about every full hour
    next_sample_seconds = 60 * (SAMPLE_INTERVAL_MIN - time.tm.tm_min) - time.tm.tm_sec;

    LOG_DBG("Next sample in %d:%d", next_sample_seconds / 60, next_sample_seconds % 60);
    k_work_reschedule(&sample_step_work, K_SECONDS(next_sample_seconds));

    return 0;
}

SYS_INIT(fitness_app_add, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
