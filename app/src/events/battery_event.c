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

#include "battery_event.h"
#include <limits.h>
#include <math.h>
#include <zephyr/zbus/zbus.h>

ZBUS_CHAN_DEFINE(battery_sample_data_chan,
                 struct battery_sample_event,
                 NULL,
                 NULL,
                 ZBUS_OBSERVERS(watchface_battery_event, zsw_phone_app_publisher_battery_event),
                 ZBUS_MSG_INIT()
                );

int zsw_battery_time_minutes(const struct battery_sample_event *sample)
{
    if (!sample->pmic_data_valid || (sample->vbus_connected && !sample->is_charging)) {
        return -1;
    }

    float seconds = sample->is_charging ? sample->ttf : sample->tte;
    if (!isfinite(seconds) || seconds <= 0.0f || seconds >= (float)INT_MAX) {
        return -1;
    }

    return (int)ceilf(seconds / 60.0f);
}
