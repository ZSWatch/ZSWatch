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
#include <stddef.h>
#include <stdint.h>

#define DIORAMA_SIZE            240

typedef enum {
    DIORAMA_WEATHER_CLEAR,
    DIORAMA_WEATHER_CLOUDS,
    DIORAMA_WEATHER_RAIN,
    DIORAMA_WEATHER_SNOW,
    DIORAMA_WEATHER_FOG,
} diorama_weather_t;

/* No daily arc during polar day or night. */
#define DIORAMA_ARC_NONE        INT16_MIN

typedef struct {
    int16_t sun_elevation;      /* Tenths of a degree, used for palette selection */
    int16_t sun_arc;            /* 0 at sunrise, 256 at sunset, outside that range below the skyline */
    uint8_t sun_height;         /* Noon height relative to the highest arc, 0 to 255 */
    int16_t moon_arc;           /* 0 at sunset, 256 at sunrise */
    uint8_t moon_lit;           /* 0 for new moon, 255 for full moon */
    bool moon_waxing;
    diorama_weather_t weather;
    uint8_t intensity;          /* 1 (light) to 3 (heavy) */
    int8_t tilt_x;              /* -127 to 127, positive when tilted right */
    uint8_t rise;               /* Wake animation progress, 0 to 255 */
} diorama_view_t;

/* Called for every area that changed, with display coordinates (inclusive) */
typedef void (*diorama_dirty_cb_t)(int x1, int y1, int x2, int y2);

typedef struct diorama_scene diorama_scene_t;

size_t diorama_scene_size(void);
void diorama_scene_init(diorama_scene_t *s, uint32_t seed);

/* Returns true and sets first_row to the first changed row if a redraw is needed. */
bool diorama_scene_set_view(diorama_scene_t *s, const diorama_view_t *view, int *first_row);

void diorama_scene_step(diorama_scene_t *s, uint32_t elapsed_ms, diorama_dirty_cb_t dirty);

/*
 * Renders the area x1,y1 to x2,y2 (inclusive) as RGB565 pixels. dst is the pixel at x1,y1
 * and stride the number of bytes from one row to the next.
 */
void diorama_scene_render(const diorama_scene_t *s, int x1, int y1, int x2, int y2, uint16_t *dst, int stride);
