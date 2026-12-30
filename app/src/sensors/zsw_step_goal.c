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

/* No Zephyr dependencies, so host tests can build this file on its own. */

#include "zsw_step_goal.h"

#define GOAL_RATE_UP   105U
#define GOAL_RATE_DOWN 95U

static uint8_t days_in_month(uint16_t year, uint8_t month)
{
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) {
        return 29;
    }
    return days[month - 1];
}

static int date_compare(zsw_step_date_t a, zsw_step_date_t b)
{
    if (a.year != b.year) {
        return a.year < b.year ? -1 : 1;
    }
    if (a.month != b.month) {
        return a.month < b.month ? -1 : 1;
    }
    if (a.day != b.day) {
        return a.day < b.day ? -1 : 1;
    }
    return 0;
}

static zsw_step_date_t date_next(zsw_step_date_t date)
{
    if (date.day < days_in_month(date.year, date.month)) {
        date.day++;
    } else if (date.month < 12) {
        date.month++;
        date.day = 1;
    } else {
        // Wraps to the invalid year 0 after year 65535.
        date.year++;
        date.month = 1;
        date.day = 1;
    }
    return date;
}

bool zsw_step_goal_is_valid(uint32_t goal)
{
    return goal >= ZSW_STEP_GOAL_MIN && goal <= ZSW_STEP_GOAL_MAX && goal % ZSW_STEP_GOAL_RESOLUTION == 0;
}

bool zsw_step_goal_date_is_valid(zsw_step_date_t date)
{
    return date.year > 0 && date.month >= 1 && date.month <= 12 && date.day >= 1 &&
           date.day <= days_in_month(date.year, date.month);
}

uint32_t zsw_step_goal_next(uint32_t goal, uint32_t steps)
{
    uint32_t rate;

    if (!zsw_step_goal_is_valid(goal)) {
        return ZSW_STEP_GOAL_DEFAULT;
    }
    if (steps < ZSW_STEP_GOAL_MIN_ACTIVE_STEPS) {
        return goal;
    }
    // Compare with 80% of the goal so the unbounded step count is never multiplied.
    if (steps >= goal) {
        rate = GOAL_RATE_UP;
    } else if (steps < goal * 4U / 5U) {
        rate = GOAL_RATE_DOWN;
    } else {
        return goal;
    }

    // goal * rate / 100, rounded to the nearest 100 with ties up.
    uint32_t next = ((goal * rate + 5000U) / 10000U) * 100U;
    if (next < ZSW_STEP_GOAL_MIN) {
        return ZSW_STEP_GOAL_MIN;
    }
    if (next > ZSW_STEP_GOAL_MAX) {
        return ZSW_STEP_GOAL_MAX;
    }
    return next;
}

zsw_step_goal_close_t zsw_step_goal_close(const zsw_step_goal_state_t *state, uint32_t steps,
                                          zsw_step_date_t date, bool clean_start,
                                          zsw_step_goal_state_t *next)
{
    *next = *state;
    if (!zsw_step_goal_date_is_valid(date) ||
        (zsw_step_goal_date_is_valid(state->last_close) && date_compare(date, state->last_close) <= 0)) {
        // The clock moved back or the date is broken, so the next day is ambiguous.
        next->next_close = (zsw_step_date_t) {
            0
        };
        return ZSW_STEP_GOAL_CLOSE_IGNORED;
    }

    next->last_close = date;
    next->next_close = date_next(date);
    if (!clean_start || date_compare(state->next_close, date) != 0) {
        return ZSW_STEP_GOAL_CLOSE_HELD;
    }

    next->goal = zsw_step_goal_next(state->goal, steps);
    return ZSW_STEP_GOAL_CLOSE_EVALUATED;
}
