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

typedef enum {
    ZSW_STEP_COUNT_REASON_RESTORED,
    ZSW_STEP_COUNT_REASON_UPDATE,
    ZSW_STEP_COUNT_REASON_RESET,
    ZSW_STEP_COUNT_REASON_RESET_DAILY,
} zsw_step_count_reason_t;

typedef struct {
    uint32_t daily_steps;
    zsw_step_count_reason_t reason;
    /* Valid only for ZSW_STEP_COUNT_REASON_RESET_DAILY. */
    uint32_t closed_steps;
    zsw_step_date_t closed_date;
} zsw_step_count_event_t;
