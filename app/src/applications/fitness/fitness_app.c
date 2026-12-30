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
#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
#include <zephyr/shell/shell.h>
#endif
#include <stdlib.h>

#include "fitness_hourly.h"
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
#define MAX_SAMPLES                 (7 * 24) // Shared by hourly and closed-day samples
// Out-of-range seconds encode sample types without changing the persisted sample size.
#define RESET_SAMPLE_SECOND_OFFSET  60
#define CLOSED_SAMPLE_SECOND_OFFSET 120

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
static void save_reset_sample_work(struct k_work *work);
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
K_WORK_DEFINE(save_reset_sample_work_item, save_reset_sample_work);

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

static int save_step_sample(const zsw_step_sample_t *sample)
{
    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    zsw_history_add(&fitness_history_context, sample);
    int ret = zsw_history_save(&fitness_history_context);
    if (ret != 0) {
        LOG_ERR("Error during saving of step samples!");
    }
    k_mutex_unlock(&fitness_history_lock);
    return ret;
}

static void step_count_listener(const struct zbus_channel *chan)
{
    const zsw_step_count_event_t *event = zbus_chan_const_msg(chan);
    if (event->reason != ZSW_STEP_COUNT_REASON_RESET &&
        event->reason != ZSW_STEP_COUNT_REASON_RESET_DAILY) {
        return;
    }

    zsw_timeval_t now;
    zsw_step_sample_t sample = {0};
    zsw_clock_get_time(&now);
    timeval_to_minimal_timeval(&now, &sample.time);
    sample.time.tm_sec += RESET_SAMPLE_SECOND_OFFSET;

    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    zsw_history_add(&fitness_history_context, &sample);
    k_mutex_unlock(&fitness_history_lock);
    int ret = k_work_submit(&save_reset_sample_work_item);
    if (ret < 0) {
        LOG_ERR("Failed to queue reset step sample save: %d", ret);
    }

    if (event->reason != ZSW_STEP_COUNT_REASON_RESET_DAILY) {
        return;
    }

    k_spinlock_key_t key = k_spin_lock(&closed_day_lock);
    pending_closed_day = *event;
    k_spin_unlock(&closed_day_lock, key);

    ret = k_work_submit(&save_closed_day_work_item);
    if (ret < 0) {
        LOG_ERR("Failed to queue closed-day step sample: %d", ret);
    }
}

static void save_reset_sample_work(struct k_work *work)
{
    ARG_UNUSED(work);

    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    int ret = zsw_history_save(&fitness_history_context);
    k_mutex_unlock(&fitness_history_lock);
    if (ret != 0) {
        LOG_ERR("Failed to save reset step sample: %d", ret);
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
            .tm_sec = 59 + CLOSED_SAMPLE_SECOND_OFFSET,
            .tm_min = 59,
            .tm_hour = 23,
            .tm_mday = date.day,
            .tm_mon = date.month - 1,
            .tm_year = date.year,
            .tm_wday = time.tm_wday,
            .tm_yday = time.tm_yday,
        },
        .steps = event.closed_steps,
    };
    if (save_step_sample(&sample) == 0) {
        LOG_INF("Saved closed-day step sample: %u on %u-%u-%u",
                sample.steps, date.year, date.month, date.day);
    }
}

static void step_sample_work(struct k_work *work)
{
    zsw_step_sample_t sample;
    zsw_timeval_t time_now;
    int next_sample_seconds;

    zsw_clock_get_time(&time_now);
    next_sample_seconds = 60 * (SAMPLE_INTERVAL_MIN - time_now.tm.tm_min) - time_now.tm.tm_sec;
    int schedule_ret = k_work_reschedule(&sample_step_work, K_SECONDS(next_sample_seconds));
    if (schedule_ret < 0) {
        LOG_ERR("Failed to schedule next step sample: %d", schedule_ret);
    }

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
    LOG_DBG("Next sample in %d:%d", next_sample_seconds / 60, next_sample_seconds % 60);
}

static bool sample_matches_date(const zsw_step_sample_t *sample, const zsw_step_date_t *date)
{
    return sample->time.tm_year == date->year &&
           sample->time.tm_mon + 1 == date->month &&
           sample->time.tm_mday == date->day;
}

#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
static int fitness_test_checkpoint(const struct shell *shell, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);

    zsw_step_count_event_t event;
    int ret = zbus_chan_read(&step_count_chan, &event, K_MSEC(100));
    if (ret != 0) {
        shell_error(shell, "Failed to read current step count: %d", ret);
        return ret;
    }

    zsw_timeval_t now;
    zsw_step_sample_t sample;
    zsw_clock_get_time(&now);
    timeval_to_minimal_timeval(&now, &sample.time);
    sample.steps = event.daily_steps;
    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    zsw_history_add(&fitness_history_context, &sample);
    k_mutex_unlock(&fitness_history_lock);
    shell_print(shell, "Added test Fitness checkpoint");
    return 0;
}

SHELL_CMD_ARG_REGISTER(fitness_test_checkpoint, NULL, "Add an in-memory Fitness checkpoint",
                       fitness_test_checkpoint, 1, 0);

static int fitness_test_reload(const struct shell *shell, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);

    struct k_work_sync sync;
    k_work_flush(&save_reset_sample_work_item, &sync);
    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    int ret = zsw_history_load(&fitness_history_context);
    k_mutex_unlock(&fitness_history_lock);
    if (ret != 0) {
        shell_error(shell, "Failed to reload Fitness history: %d", ret);
        return ret;
    }
    shell_print(shell, "Reloaded Fitness history");
    return 0;
}

SHELL_CMD_ARG_REGISTER(fitness_test_reload, NULL, "Reload Fitness history",
                       fitness_test_reload, 1, 0);
#endif

static int get_step_week(const zsw_timeval_t *now, uint32_t steps[DAYS_IN_WEEK - 1],
                         bool valid[DAYS_IN_WEEK - 1],
                         const char *names[DAYS_IN_WEEK])
{
    static const char *const weekday_names[] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    zsw_step_date_t dates[DAYS_IN_WEEK - 1];

    for (int i = 0; i < DAYS_IN_WEEK; i++) {
        // Normalize calendar days at noon, rather than subtracting 24-hour intervals across DST.
        struct tm day = {
            .tm_hour = 12,
            .tm_mday = now->tm.tm_mday - (DAYS_IN_WEEK - 1 - i),
            .tm_mon = now->tm.tm_mon,
            .tm_year = now->tm.tm_year - 1900,
            .tm_isdst = -1,
        };
        if (mktime(&day) == (time_t) -1) {
            LOG_ERR("Failed to calculate Fitness chart dates");
            return -EINVAL;
        }

        names[i] = weekday_names[day.tm_wday];
        if (i < DAYS_IN_WEEK - 1) {
            dates[i] = (zsw_step_date_t) {
                .year = day.tm_year + 1900,
                .month = day.tm_mon + 1,
                .day = day.tm_mday,
            };
        }
    }

    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    int num_samples = zsw_history_samples(&fitness_history_context);

    // History is oldest first: a closing sample supersedes that day's hourly checkpoints.
    for (int i = 0; i < num_samples; i++) {
        zsw_step_sample_t sample;
        zsw_history_get(&fitness_history_context, &sample, i);
        for (int day = 0; day < DAYS_IN_WEEK - 1; day++) {
            if (sample_matches_date(&sample, &dates[day])) {
                steps[day] = sample.steps;
                valid[day] = true;
                break;
            }
        }
    }
    k_mutex_unlock(&fitness_history_lock);
    return 0;
}

static void get_step_today(const zsw_timeval_t *now, const uint32_t *current_total,
                           uint32_t steps[FITNESS_HOURS_PER_DAY],
                           bool valid[FITNESS_HOURS_PER_DAY])
{
    const zsw_step_date_t today = {
        .year = now->tm.tm_year,
        .month = now->tm.tm_mon + 1,
        .day = now->tm.tm_mday,
    };
    fitness_hourly_history_t history = {0};

    k_mutex_lock(&fitness_history_lock, K_FOREVER);
    int num_samples = zsw_history_samples(&fitness_history_context);
    for (int i = 0; i < num_samples; i++) {
        zsw_step_sample_t sample;
        zsw_history_get(&fitness_history_context, &sample, i);
        if (sample.time.tm_sec >= CLOSED_SAMPLE_SECOND_OFFSET) {
            continue;
        }
        bool reset = sample.time.tm_sec >= RESET_SAMPLE_SECOND_OFFSET;
        uint8_t second = reset ? sample.time.tm_sec - RESET_SAMPLE_SECOND_OFFSET : sample.time.tm_sec;
        if (sample_matches_date(&sample, &today) &&
            (sample.time.tm_hour < now->tm.tm_hour ||
             (sample.time.tm_hour == now->tm.tm_hour &&
              (sample.time.tm_min < now->tm.tm_min ||
               (sample.time.tm_min == now->tm.tm_min && second <= now->tm.tm_sec))))) {
            if (reset) {
                fitness_hourly_add_reset(&history, sample.time.tm_hour, sample.time.tm_min);
            } else {
                fitness_hourly_add(&history, sample.time.tm_hour, sample.time.tm_min, second, sample.steps);
            }
        }
    }
    k_mutex_unlock(&fitness_history_lock);

    fitness_hourly_get(&history, now->tm.tm_hour, current_total, steps, valid);
}

#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
static int fitness_test_hourly(const struct shell *shell, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);

    zsw_timeval_t now;
    zsw_step_count_event_t event;
    uint32_t steps[FITNESS_HOURS_PER_DAY];
    bool valid[FITNESS_HOURS_PER_DAY];
    int ret = zbus_chan_read(&step_count_chan, &event, K_MSEC(100));
    if (ret != 0) {
        shell_error(shell, "Failed to read current step count: %d", ret);
        return ret;
    }

    zsw_clock_get_time(&now);
    get_step_today(&now, &event.daily_steps, steps, valid);
    for (int hour = 0; hour < FITNESS_HOURS_PER_DAY; hour++) {
        if (valid[hour]) {
            shell_print(shell, "Hour %d: %u", hour, steps[hour]);
        } else {
            shell_print(shell, "Hour %d: unknown", hour);
        }
    }
    return 0;
}

SHELL_CMD_ARG_REGISTER(fitness_test_hourly, NULL, "Show Fitness hourly history",
                       fitness_test_hourly, 1, 0);
#endif

static void fitness_app_start(lv_obj_t *root, lv_group_t *group)
{
    zsw_timeval_t time;
    zsw_timeval_t time_after_read;
    zsw_step_count_event_t steps;
    uint32_t daily_history[DAYS_IN_WEEK - 1] = {0};
    bool daily_valid[DAYS_IN_WEEK - 1] = {0};
    uint32_t hourly_history[FITNESS_HOURS_PER_DAY];
    bool hourly_valid[FITNESS_HOURS_PER_DAY];
    static const char *weekday_names[DAYS_IN_WEEK];
    zsw_clock_get_time(&time);
    int ret = zbus_chan_read(&step_count_chan, &steps, K_MSEC(10));
    zsw_clock_get_time(&time_after_read);

    bool same_day = time.tm.tm_year == time_after_read.tm.tm_year &&
                    time.tm.tm_mon == time_after_read.tm.tm_mon &&
                    time.tm.tm_mday == time_after_read.tm.tm_mday;
    const uint32_t *current_total = NULL;
    if (ret == 0 && same_day && time.tm.tm_hour == time_after_read.tm.tm_hour) {
        current_total = &steps.daily_steps;
    }

    fitness_ui_show(root, group, DAYS_IN_WEEK, zsw_step_counter_get_goal());
    get_step_today(&time_after_read, current_total, hourly_history, hourly_valid);
    fitness_ui_set_hourly_history(hourly_history, hourly_valid);
    if (get_step_week(&time_after_read, daily_history, daily_valid, weekday_names) == 0) {
        fitness_ui_set_step_history(daily_history, daily_valid, weekday_names, ARRAY_SIZE(daily_history));
    }

    if (ret == 0 && same_day) {
        fitness_ui_set_daily_steps(steps.daily_steps);
    } else if (ret != 0) {
        LOG_WRN("Failed to read current step count: %d", ret);
    } else {
        LOG_WRN("Day changed while reading steps; reopen Fitness");
    }
}

static void fitness_app_stop(void)
{
    fitness_ui_remove();
}

static int fitness_app_add(void)
{
    zsw_timeval_t time;
    int next_sample_seconds = 0;
    zsw_app_manager_add_application(&app);

    zsw_history_init(&fitness_history_context, MAX_SAMPLES, sizeof(zsw_step_sample_t), samples, SETTING_FITNESS_HIST_KEY);

    if (zsw_history_load(&fitness_history_context)) {
        LOG_ERR("Error during settings_load_subtree!");
        return -EFAULT;
    }

    zsw_clock_get_time(&time);

    const zsw_step_date_t today = {
        .year = time.tm.tm_year,
        .month = time.tm.tm_mon + 1,
        .day = time.tm.tm_mday,
    };
    for (int i = zsw_history_samples(&fitness_history_context); i > 0; i--) {
        zsw_step_sample_t sample;
        zsw_history_get(&fitness_history_context, &sample, i - 1);
        if (sample.time.tm_sec < CLOSED_SAMPLE_SECOND_OFFSET && sample_matches_date(&sample, &today)) {
            int ret = zsw_step_counter_restore(sample.steps, today);
            if (ret != 0) {
                LOG_ERR("Failed to restore step count: %d", ret);
            }
            break;
        }
    }

    // Try to sample about every full hour
    next_sample_seconds = 60 * (SAMPLE_INTERVAL_MIN - time.tm.tm_min) - time.tm.tm_sec;

    LOG_DBG("Next sample in %d:%d", next_sample_seconds / 60, next_sample_seconds % 60);
    k_work_reschedule(&sample_step_work, K_SECONDS(next_sample_seconds));

    return 0;
}

SYS_INIT(fitness_app_add, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
