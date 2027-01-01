# Copyright (c) 2025 ZSWatch Project
# SPDX-License-Identifier: Apache-2.0

FILE(GLOB ui_sources *.c)
target_sources(app PRIVATE ${ui_sources})

add_subdirectory(watchfaces)
add_subdirectory(overlay)

include_directories(watchfaces)

if(CONFIG_ZSW_XIP)
    # Display startup, foreground info pages and LVGL drawing run with XIP enabled.
    zephyr_code_relocate(FILES ${CMAKE_CURRENT_SOURCE_DIR}/zsw_ui_theme.c
                         FILTER "\\.text\\.zsw_ui_theme_init$" LOCATION EXTFLASH_TEXT NOCOPY)
    zephyr_code_relocate(FILES ${CMAKE_CURRENT_SOURCE_DIR}/zsw_ui_widgets.c
                         FILTER "\\.text\\.(glow_draw_cb|zsw_ui_info_(list|row)_create)$" LOCATION EXTFLASH_TEXT NOCOPY)
    zephyr_code_relocate(FILES ${CMAKE_CURRENT_SOURCE_DIR}/zsw_ui_widgets.c
                         FILTER "\\.rodata\\.zsw_ui_glow_lut$" LOCATION EXTFLASH_RODATA NOCOPY)
endif()
