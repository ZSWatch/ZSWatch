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

#include <lvgl.h>

#define ZSW_COLOR_BG            lv_color_hex(0x000000)
#define ZSW_COLOR_SURFACE       lv_color_hex(0x16181D)
#define ZSW_COLOR_SURFACE_HIGH  lv_color_hex(0x262A33)
#define ZSW_COLOR_OUTLINE       lv_color_hex(0x3A3F4B)

#define ZSW_COLOR_TEXT          lv_color_hex(0xFFFFFF)
#define ZSW_COLOR_TEXT_DIM      lv_color_hex(0xA0A6B4)
#define ZSW_COLOR_TEXT_DISABLED lv_color_hex(0x5A606C)

#define ZSW_COLOR_ACCENT        lv_color_hex(0x3B82F6)

#define ZSW_COLOR_GREEN         lv_color_hex(0x30D158)
#define ZSW_COLOR_ORANGE        lv_color_hex(0xFF9500)
#define ZSW_COLOR_RED           lv_color_hex(0xFF453A)
#define ZSW_COLOR_PURPLE        lv_color_hex(0xA855F7)
#define ZSW_COLOR_TEAL          lv_color_hex(0x2DD4BF)
#define ZSW_COLOR_SKY           lv_color_hex(0x2AA7E8)

#define ZSW_COLOR_OK            ZSW_COLOR_GREEN
#define ZSW_COLOR_WARNING       ZSW_COLOR_ORANGE

/* Use ZSW_FONT_TEXT for phone content. It includes Latin-1, Hebrew and emoji. */
LV_FONT_DECLARE(lv_font_montserrat_14_full);
LV_FONT_DECLARE(zsw_font_48);

#define ZSW_FONT_CAPTION        (&lv_font_montserrat_12)
#define ZSW_FONT_TEXT           (&lv_font_montserrat_14_full)
#define ZSW_FONT_BODY           (&lv_font_montserrat_16)
#define ZSW_FONT_TITLE          (&lv_font_montserrat_20)
#define ZSW_FONT_HEADLINE       (&lv_font_montserrat_28)
/* Digits, ':', '.', '%', '+', '-', '/' and '°' only. */
#define ZSW_FONT_NUMBER         (&zsw_font_48)

#define ZSW_RADIUS_CARD         16
#define ZSW_RADIUS_PILL         LV_RADIUS_CIRCLE

#define ZSW_ANIM_TIME           200

/** Installs the theme on the default display. Call once, before any UI is created. */
void zsw_ui_theme_init(void);
