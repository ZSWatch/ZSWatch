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

#include <stdint.h>
#include <stdbool.h>

struct battery_sample_event {
    int mV;
    int percent;
    float temperature;  /* Celsius, PMIC die when there is no battery thermistor */
    float avg_current;  /* Amperes, positive when charging (Zephyr convention) */
    float tte;          /* Seconds to empty, zero if unavailable */
    float ttf;          /* Seconds to full, zero if unavailable */
    int status;
    int error;
    int vbus_current_limit_ma;
    bool is_charging;
    bool pmic_data_valid;
    bool vbus_connected;
    bool temperature_is_die;
    bool vbus_current_limited;
};

/** Minutes to full while charging or to empty on battery, rounded up. -1 if unknown. */
int zsw_battery_time_minutes(const struct battery_sample_event *sample);
