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
#include <zephyr/zbus/zbus.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/rtc.h>

#define ZSW_MAX_ALARMS 32 // MUST BE A POWER OF 2
#define ZSW_ALARM_INVALID_ID UINT16_MAX

/*
 * Enabled alarms due at dispatch time are one-shot and run sequentially on
 * the system work queue. Keep callbacks short and submit longer work to
 * another work queue. Once collected, a callback cannot be canceled; its
 * user_data must remain valid until it returns. A callback for an already-due
 * alarm may run before the registration function returns.
 */
typedef void(*alarm_cb)(void *user_data);

typedef struct {
    struct rtc_time expiry_time;
    bool used;
    bool enabled;
    uint16_t id;
    alarm_cb cb;
    void *user_data;
} zsw_alarm_t;

/* Adds a new one shot alarm.
 *
 * Parameters:
 * - expiry_time: The time at which the alarm should expire. Passing only HH:MM:SS will cause alarm to trigger same or next day,
 *                depending if expiry_time is before or after the current time.
 * - callback: The function to be called when the alarm expires.
 * - user_data: A pointer to user-defined data to be passed to the callback function.
 *
 * Returns:
 * - A non-negative alarm handle on success, or a negative error code on failure.
 *
 * Handles identify a registration, not a slot. Do not use a handle after the
 * alarm expires or is removed. Generations eventually wrap and may reuse IDs.
 * RTC scheduling failures are returned to the caller.
 */
int zsw_alarm_add(struct rtc_time expiry_time, alarm_cb callback, void *user_data);

/* Like zsw_alarm_add(), but returns the resolved RTC expiry time in scheduled_time, if non-NULL.
 * Register on the system work queue if the callback needs to read this output.
 */
int zsw_alarm_add_with_expiry(struct rtc_time expiry_time, alarm_cb callback, void *user_data,
                              struct rtc_time *scheduled_time);

/* Adds a new timer alarm.
 *
 * Parameters:
 * - hour: The number of hours for the timer.
 * - min: The number of minutes for the timer.
 * - sec: The number of seconds for the timer.
 * - callback: The function to be called when the timer expires.
 * - user_data: A pointer to user-defined data to be passed to the callback function.
 *
 * Returns:
 * - A non-negative alarm handle on success, or a negative error code on failure.
 *   Handle lifetime and RTC error behavior are the same as zsw_alarm_add().
 */
int zsw_alarm_add_timer(uint16_t hour, uint16_t min, uint16_t sec, alarm_cb callback, void *user_data);

/* Gets the remaining time for the specified alarm.
 *
 * Parameters:
 * - alarm_id: The ID of the alarm.
 * - hour: A pointer to store the remaining hours.
 * - min: A pointer to store the remaining minutes.
 * - sec: A pointer to store the remaining seconds.
 *
 * Returns:
 * - 0 on success, or a negative error code on failure.
 */
int zsw_alarm_get_remaining(uint32_t alarm_id, uint32_t *hour, uint32_t *min, uint32_t *sec);

/* Sets the enabled status of the specified alarm.
 *
 * Parameters:
 * - alarm_id: The ID of the alarm.
 * - enabled: The new enabled status of the alarm.
 *
 * Returns:
 * - 0 on success, or a negative error code on failure.
 */
int zsw_alarm_set_enabled(uint32_t alarm_id, bool enabled);

/* Gets the enabled status of the specified alarm.
 *
 * Parameters:
 * - alarm_id: The ID of the alarm.
 * - enabled: A pointer to store the enabled status of the alarm.
 *
 * Returns:
 * - 0 on success, or a negative error code on failure.
 */
int zsw_alarm_get_enabled(uint32_t alarm_id, bool *enabled);

/* Removes the specified alarm.
 *
 * Parameters:
 * - alarm_id: The ID of the alarm to be removed.
 *
 * A callback already collected for dispatch is not canceled by removal.
 * A stale handle is rejected unless its generation has wrapped and been reused.
 *
 * Returns:
 * - 0 on success, or a negative error code on failure.
 */
int zsw_alarm_remove(uint32_t alarm_id);
