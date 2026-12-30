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

#define ZSW_STEP_GOAL_DEFAULT          5000U
#define ZSW_STEP_GOAL_MIN              3000U
#define ZSW_STEP_GOAL_MAX              20000U
#define ZSW_STEP_GOAL_RESOLUTION       100U
/* Days with fewer completed steps never change the goal. */
#define ZSW_STEP_GOAL_MIN_ACTIVE_STEPS 500U

typedef struct {
    uint32_t goal;
    /* Last handled daily close, all zero when none. */
    zsw_step_date_t last_close;
    /* Day whose close may change the goal, all zero when none. */
    zsw_step_date_t next_close;
} zsw_step_goal_state_t;

typedef enum {
    /* Invalid, repeated or older date. Only next_close is cleared. */
    ZSW_STEP_GOAL_CLOSE_IGNORED,
    /* The day was not fully tracked, so the goal is kept. */
    ZSW_STEP_GOAL_CLOSE_HELD,
    /* The goal was evaluated from the day's steps; it may still be unchanged. */
    ZSW_STEP_GOAL_CLOSE_EVALUATED,
} zsw_step_goal_close_t;

/** @brief Check that a goal is in range and a multiple of the goal resolution. */
bool zsw_step_goal_is_valid(uint32_t goal);

/** @brief Check a full-year, one-based Gregorian date. */
bool zsw_step_goal_date_is_valid(zsw_step_date_t date);

/**
 * @brief Goal for the next day from the completed steps of a fully tracked day.
 *
 * Reaching the goal raises it by 5%, ending below 80% of it lowers it by 5%,
 * and anything else keeps it. Returns the default for an invalid goal.
 */
uint32_t zsw_step_goal_next(uint32_t goal, uint32_t steps);

/**
 * @brief Evaluate a daily close.
 *
 * The close adapts the goal only when @p clean_start is true and @p date is the
 * day after the previous handled close.
 *
 * @param state Current state.
 * @param steps Completed steps of the closed day.
 * @param date Date of the closed day.
 * @param clean_start True if the day began at a successful daily reset and the
 *                    counter was not reset or restored since.
 * @param next State after the close.
 */
zsw_step_goal_close_t zsw_step_goal_close(const zsw_step_goal_state_t *state, uint32_t steps,
                                          zsw_step_date_t date, bool clean_start,
                                          zsw_step_goal_state_t *next);
