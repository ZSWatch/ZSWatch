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

#include <stdint.h>

typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;
} zsw_step_date_t;

/**
 * @brief Restore today's step total before zsw_step_counter_init().
 *
 * The date uses a full year and a one-based month. A sample from another date
 * is ignored and clears the mirrored IMU offset.
 *
 * @return 0 on success, or a negative errno code.
 */
int zsw_step_counter_restore(uint32_t steps, zsw_step_date_t sample_date);

/** @brief Subscribe to raw IMU step events and publish the restored total. */
int zsw_step_counter_init(void);

/**
 * @brief Synchronize service state after a legacy caller resets the IMU.
 *
 * This bridge remains until reset ownership moves to the step counter service.
 */
int zsw_step_counter_legacy_reset(void);
