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

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "events/step_count_event.h"

typedef struct {
    uint32_t goal;
    /* Last handled daily close, all zero when none. */
    zsw_step_date_t last_close;
    /* Close that will adapt the goal if nothing resets the counter first, all zero when none. */
    zsw_step_date_t adapt_on;
    /* False when the stored goal could not be read, so it is kept and never overwritten. */
    bool storage_ok;
} zsw_step_goal_status_t;

/**
 * @brief Restore today's step total before zsw_step_counter_init().
 *
 * The date uses a full year and a one-based month. A sample from another date
 * is ignored and clears the service offset.
 *
 * @return 0 on success, or a negative errno code.
 */
int zsw_step_counter_restore(uint32_t steps, zsw_step_date_t sample_date);

#ifdef CONFIG_ZSW_TEST_STEP_RESTORE
/**
 * @brief Re-evaluate and publish a restore result for native tests.
 *
 * This test-only hook restarts service initialization with the supplied sample.
 */
int zsw_step_counter_test_restore(uint32_t steps, zsw_step_date_t sample_date);

/** @brief Simulate a successful reset whose IMU notification was not delivered. */
int zsw_step_counter_test_sync_reset(void);

/**
 * @brief Simulate a successful daily reset for native tests.
 *
 * @param closed_date Date of the closed day, or NULL for today.
 */
int zsw_step_counter_test_daily_reset(const zsw_step_date_t *closed_date);

/** @brief Save and apply a goal without changing the handled close dates. */
int zsw_step_counter_test_set_goal(uint32_t goal);

/** @brief Make goal saves fail until called again with false. */
void zsw_step_counter_test_fail_goal_save(bool fail);

/** @brief Store a malformed goal record. It is read on the next init. */
int zsw_step_counter_test_corrupt_goal(void);
#endif

/** @brief Subscribe to raw IMU step events and publish the restored total. */
int zsw_step_counter_init(void);

/**
 * @brief Queue a hardware step counter reset on the system work queue.
 *
 * @return 0 when the reset work was queued, or a negative errno code.
 */
int zsw_step_counter_reset(void);

/**
 * @brief Today's adaptive step goal.
 *
 * The goal changes only when a fully tracked day is closed by the daily reset.
 * Never blocks, so it is safe from step count listeners.
 */
uint32_t zsw_step_counter_get_goal(void);

/** @brief Read the goal state for diagnostics. */
void zsw_step_counter_get_goal_status(zsw_step_goal_status_t *status);

/**
 * @brief Save the default goal and use it from now on.
 *
 * Also replaces a stored goal that could not be read. Blocks while the goal is saved.
 *
 * @return 0 on success, or a negative errno code and the goal is unchanged.
 */
int zsw_step_counter_reset_goal(void);
