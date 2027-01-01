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

/** Maximum value accepted by zsw_ui_ring_set_value(). */
#define ZSW_UI_RING_MAX         1000
#define ZSW_UI_RING_WIDTH       8

/**
 * Create a full-size, non-scrollable app screen with a black background
 * and a soft glow in the app color at the top.
 */
lv_obj_t *zsw_ui_screen_create(lv_obj_t *parent, lv_color_t color);

/**
 * Create a full-size, transparent page with scrolling disabled.
 * Place the tileview on a zsw_ui_screen_create() background so the glow
 * stays in place while the user swipes between pages.
 */
lv_obj_t *zsw_ui_page_create(lv_obj_t *parent);

/** Create a label that copies the text and centers it within the label, including wrapped lines. */
lv_obj_t *zsw_ui_label_create(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color);

/** Creates a small title at the top of the screen. The text is not copied. */
lv_obj_t *zsw_ui_title_create(lv_obj_t *parent, const char *text, lv_color_t color);

/** Create a ring along the edge of the display. The ring does not take input. */
lv_obj_t *zsw_ui_ring_create(lv_obj_t *parent, lv_color_t color);

/** Change the indicator color, for example when the level crosses a threshold. */
void zsw_ui_ring_set_color(lv_obj_t *ring, lv_color_t color);

/**
 * Set the fill level, clamped to 0..ZSW_UI_RING_MAX.
 * Only the changed part of the ring is redrawn, including during animation.
 */
void zsw_ui_ring_set_value(lv_obj_t *ring, int32_t value, bool animate);

/** Start or restart a thin countdown ring on a timed popup. */
void zsw_ui_ring_countdown(lv_obj_t *ring, uint32_t duration_ms);

/** Create a round button containing an LV_SYMBOL_* glyph. */
lv_obj_t *zsw_ui_round_button_create(lv_obj_t *parent, const char *symbol, int32_t size, lv_color_t color);

/** Change the symbol of a button created by zsw_ui_round_button_create(). */
void zsw_ui_round_button_set_symbol(lv_obj_t *button, const char *symbol);

/**
 * Slide the object up a few pixels after delay_ms.
 * Use this on small objects only, as the whole object is redrawn on every frame.
 */
void zsw_ui_slide_in(lv_obj_t *obj, uint32_t delay_ms);

/** Create page indicators at the bottom of the screen with the first page selected. */
lv_obj_t *zsw_ui_page_dots_create(lv_obj_t *parent, uint8_t num_pages);

/** Highlight the dot for the current page, starting at page zero. */
void zsw_ui_page_dots_set_page(lv_obj_t *dots, uint8_t page);

/** Create a centered column for key/value rows added with zsw_ui_info_row_create(). */
lv_obj_t *zsw_ui_info_list_create(lv_obj_t *parent, int32_t width);

/**
 * Add a dim key on the left and a right-aligned value that ends in dots if it is too long.
 *
 * @param list Column created by zsw_ui_info_list_create().
 * @param key Text to display on the left.
 * @param pill Use a rounded card when true, a compact row otherwise.
 * @return The value label. Its parent is the row.
 */
lv_obj_t *zsw_ui_info_row_create(lv_obj_t *list, const char *key, bool pill);
