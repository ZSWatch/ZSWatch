# Copyright (c) 2026 ZSWatch Project
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_WATCHFACE_DIORAMA)
    set(renderer ${CMAKE_CURRENT_SOURCE_DIR}/diorama_scene.c ${CMAKE_CURRENT_SOURCE_DIR}/diorama_sky.c)
    target_sources(app PRIVATE ${renderer} zsw_watchface_diorama_ui.c)

    set_source_files_properties(diorama_scene.c TARGET_DIRECTORY app PROPERTIES COMPILE_OPTIONS "-O2")

    # open_watchface holds XIP during show. The display holds it for LVGL frames.
    # Setters and teardown can also run while the display is asleep.
    if(CONFIG_ZSW_XIP)
        zephyr_code_relocate(FILES ${renderer} LOCATION EXTFLASH_TEXT NOCOPY)
        zephyr_code_relocate(FILES ${renderer} LOCATION EXTFLASH_RODATA NOCOPY)
        zephyr_code_relocate(FILES ${CMAKE_CURRENT_SOURCE_DIR}/zsw_watchface_diorama_ui.c
                             FILTER "\\.text\\.(frame_timer_cb|scene_draw_cb|draw_icon|icon_place|fill_area)$"
                             LOCATION EXTFLASH_TEXT NOCOPY)
        zephyr_code_relocate(FILES ${CMAKE_CURRENT_SOURCE_DIR}/zsw_watchface_diorama_ui.c
                             FILTER "\\.rodata\\.diorama_icon_.*_cover$" LOCATION EXTFLASH_RODATA NOCOPY)
    endif()
endif()
