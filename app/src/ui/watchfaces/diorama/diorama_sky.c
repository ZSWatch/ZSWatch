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

#include <math.h>

#include "diorama_sky.h"

#define PI_F                    3.14159265f
#define DEG                     (PI_F / 180.0f)
#define SYNODIC_MONTH           29.530588f
/* New moon on 6 January 2000. */
#define NEW_MOON_JDN            2451550
#define NEW_MOON_DAY_FRACTION   0.76f
/* Solar elevation at apparent sunrise, including refraction. */
#define SUNRISE_HEIGHT          (-0.833f * DEG)
/* Noon elevation in degrees for the highest arc. */
#define HIGH_NOON               45.0f
#define DAY_MINUTES             1440.0f

static int julian_day(int year, int month, int day)
{
    int a = (14 - month) / 12;
    int y = year + 4800 - a;
    int m = month + 12 * a - 3;

    return day + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
}

static float wrap_minutes(float minute)
{
    minute = fmodf(minute, DAY_MINUTES);
    if (minute < 0.0f) {
        minute += DAY_MINUTES;
    }
    return minute < DAY_MINUTES ? minute : 0.0f;
}

static int16_t orbit_arc(float elapsed, float duration)
{
    /* Keep the travel below the horizon, but avoid overflow on very short days or nights. */
    float arc = elapsed * 256.0f / duration;

    return (int16_t)fminf(INT16_MAX, fmaxf(INT16_MIN + 1, arc));
}

void diorama_sky_compute(const diorama_sky_time_t *when, diorama_view_t *view, diorama_sky_events_t *events)
{
    int jdn = julian_day(when->year, when->month, when->day);
    int day_of_year = jdn - julian_day(when->year, 1, 1) + 1;
    float latitude = 0.0f;
    float declination = 0.0f;
    float ahead = 0.0f;
    float solar_minutes;
    float hour_angle;
    float center;
    float amplitude;
    float elevation;
    float horizon;
    float noon;
    float age;
    float phase;

    if (when->has_place) {
        float b = 2.0f * PI_F * (float)(day_of_year - 81) / 364.0f;

        latitude = when->latitude * DEG;
        declination = -23.44f * DEG * cosf(2.0f * PI_F * (float)(day_of_year + 10) / 365.0f);
        /* Equation of time plus the longitude correction, in minutes. */
        ahead = 9.87f * sinf(2.0f * b) - 7.53f * cosf(b) - 1.5f * sinf(b) +
                4.0f * when->longitude - (float)when->utc_offset_min;
    }

    solar_minutes = wrap_minutes((float)when->minute_of_day + ahead);
    hour_angle = (solar_minutes / 4.0f - 180.0f) * DEG;
    center = sinf(latitude) * sinf(declination);
    /* At either pole cosf can round slightly below zero. */
    amplitude = fmaxf(0.0f, cosf(latitude) * cosf(declination));
    elevation = center + amplitude * cosf(hour_angle);
    view->sun_elevation = (int16_t)(asinf(fminf(1.0f, fmaxf(-1.0f, elevation))) / DEG * 10.0f);
    noon = (90.0f - fabsf(latitude - declination) / DEG) / HIGH_NOON;
    view->sun_height = (uint8_t)(noon < 0.0f ? 0.0f : (noon > 1.0f ? 255.0f : noon * 255.0f));

    horizon = sinf(SUNRISE_HEIGHT) - center;
    if (fabsf(horizon) >= amplitude) {
        bool polar_day = horizon < 0.0f;

        view->sun_arc = polar_day ? orbit_arc(solar_minutes, DAY_MINUTES) : DIORAMA_ARC_NONE;
        view->moon_arc = polar_day ? DIORAMA_ARC_NONE : orbit_arc(wrap_minutes(solar_minutes + DAY_MINUTES / 2.0f),
                                                                  DAY_MINUTES);
        if (events) {
            events->sunrise = -1;
            events->sunset = -1;
            events->polar_day = polar_day;
        }
    } else {
        /* Sunrise and sunset are symmetric about solar noon. */
        float half = acosf(horizon / amplitude) / DEG * 4.0f;
        float sunrise = DAY_MINUTES / 2.0f - half;
        float sunset = DAY_MINUTES / 2.0f + half;

        view->sun_arc = orbit_arc(solar_minutes - sunrise, 2.0f * half);
        view->moon_arc = orbit_arc(wrap_minutes(solar_minutes - sunset), DAY_MINUTES - 2.0f * half);
        if (events) {
            events->sunrise = (int)wrap_minutes(sunrise - ahead);
            events->sunset = (int)wrap_minutes(sunset - ahead);
            events->polar_day = false;
        }
    }

    age = fmodf((float)(jdn - NEW_MOON_JDN) + (float)(when->minute_of_day - when->utc_offset_min) / DAY_MINUTES + 0.5f -
                NEW_MOON_DAY_FRACTION, SYNODIC_MONTH);
    if (age < 0.0f) {
        age += SYNODIC_MONTH;
    }
    phase = 2.0f * PI_F * age / SYNODIC_MONTH;
    view->moon_lit = (uint8_t)((1.0f - cosf(phase)) * 127.5f);
    view->moon_waxing = age < SYNODIC_MONTH / 2.0f;
}
