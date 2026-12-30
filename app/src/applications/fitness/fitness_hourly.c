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

#include "fitness_hourly.h"

#include <stddef.h>

#define CHECKPOINT_DELAY_MINUTES 2

void fitness_hourly_add(fitness_hourly_history_t *history, uint8_t hour, uint8_t minute,
                        uint8_t second, uint32_t steps)
{
    if (hour >= FITNESS_HOURS_PER_DAY || minute >= CHECKPOINT_DELAY_MINUTES || second >= 60) {
        return;
    }

    uint32_t mask = UINT32_C(1) << hour;
    if (history->valid & mask) {
        history->ambiguous |= mask;
    } else {
        history->checkpoints[hour] = steps;
        history->valid |= mask;
    }
}

void fitness_hourly_add_reset(fitness_hourly_history_t *history, uint8_t hour, uint8_t minute)
{
    if (hour >= FITNESS_HOURS_PER_DAY || minute >= 60) {
        return;
    }

    history->reset_intervals |= UINT32_C(1) << hour;
    if (hour > 0 && minute < CHECKPOINT_DELAY_MINUTES) {
        history->reset_intervals |= UINT32_C(1) << (hour - 1);
    }
}

void fitness_hourly_get(const fitness_hourly_history_t *history, uint8_t current_hour,
                        const uint32_t *current_total,
                        uint32_t steps[FITNESS_HOURS_PER_DAY], bool valid[FITNESS_HOURS_PER_DAY])
{
    uint32_t available = history->valid & ~history->ambiguous;

    for (uint8_t hour = 0; hour < FITNESS_HOURS_PER_DAY; hour++) {
        valid[hour] = false;
        steps[hour] = 0;
        if (hour + 1 >= FITNESS_HOURS_PER_DAY || hour + 1 > current_hour) {
            continue;
        }

        uint32_t mask = (UINT32_C(3) << hour);
        if (!(history->reset_intervals & (UINT32_C(1) << hour)) &&
            (available & mask) == mask && history->checkpoints[hour + 1] >= history->checkpoints[hour]) {
            steps[hour] = history->checkpoints[hour + 1] - history->checkpoints[hour];
            valid[hour] = true;
        }
    }

    if (current_total != NULL && current_hour < FITNESS_HOURS_PER_DAY &&
        (available & (UINT32_C(1) << current_hour)) &&
        !(history->reset_intervals & (UINT32_C(1) << current_hour)) &&
        *current_total >= history->checkpoints[current_hour]) {
        steps[current_hour] = *current_total - history->checkpoints[current_hour];
        valid[current_hour] = true;
    }
}
