/*
 * This file is part of ZSWatch project <https://github.com/zswatch/>.
 * Copyright (c) 2027 ZSWatch Project.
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

typedef struct {
    float latitude;    /**< Degrees north. */
    float longitude;   /**< Degrees east. */
    int64_t timestamp; /**< Phone fix time in Unix milliseconds, or zero if unknown. */
} zsw_location_t;

/**
 * @brief Copy the last known phone location without requesting a GPS fix.
 *
 * Until a fix arrives, the cache holds the last location saved to flash.
 * The caller can use the timestamp to decide whether the fix is recent enough.
 *
 * @param[out] location Destination for the snapshot.
 * @return true if a location was copied, false if unavailable or location is NULL.
 */
bool zsw_location_manager_get_last_known(zsw_location_t *location);
