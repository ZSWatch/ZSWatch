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

#include <inttypes.h>
#include <stdbool.h>
#include <lvgl.h>
#include "events/battery_event.h"

#define BATTERY_UI_MAX_RAILS                    4
#define BATTERY_APP_SAMPLE_INTERVAL_MIN         15

typedef void(*on_clear_history)(void);
typedef void(*on_show_rails)(void);

void battery_ui_show(lv_obj_t *root, on_clear_history clear_hist_cb, on_show_rails show_rails_cb);

void battery_ui_remove(void);

void battery_ui_set_history_size(uint32_t count);

void battery_ui_set_measurement(uint32_t index, int percent, int voltage);

void battery_ui_update(const struct battery_sample_event *sample, const char *status_text, const char *error_text);

void battery_ui_set_rail(int index, const char *name, int millivolt, bool enabled);
