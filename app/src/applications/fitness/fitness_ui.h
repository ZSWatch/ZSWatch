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

#pragma once

#include <stdbool.h>
#include <inttypes.h>
#include <lvgl.h>

void fitness_ui_show(lv_obj_t *root, lv_group_t *group, uint16_t max_samples, uint32_t goal);

void fitness_ui_set_step_history(const uint32_t *samples, const bool *valid,
                                 const char *const *weekday_names, uint16_t num_samples);

void fitness_ui_set_hourly_history(const uint32_t *samples, const bool *valid);

void fitness_ui_set_daily_steps(uint32_t steps);

void fitness_ui_remove(void);
