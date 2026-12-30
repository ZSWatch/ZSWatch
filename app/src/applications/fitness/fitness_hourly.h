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

#define FITNESS_HOURS_PER_DAY 24

typedef struct {
    uint32_t checkpoints[FITNESS_HOURS_PER_DAY];
    uint32_t valid;
    uint32_t ambiguous;
    uint32_t reset_intervals;
} fitness_hourly_history_t;

void fitness_hourly_add(fitness_hourly_history_t *history, uint8_t hour, uint8_t minute,
                        uint8_t second, uint32_t steps);
void fitness_hourly_add_reset(fitness_hourly_history_t *history, uint8_t hour, uint8_t minute);
void fitness_hourly_get(const fitness_hourly_history_t *history, uint8_t current_hour,
                        const uint32_t *current_total,
                        uint32_t steps[FITNESS_HOURS_PER_DAY], bool valid[FITNESS_HOURS_PER_DAY]);
