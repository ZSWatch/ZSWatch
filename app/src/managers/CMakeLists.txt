# Copyright (c) 2025 ZSWatch Project
# SPDX-License-Identifier: Apache-2.0

target_sources(app PRIVATE zsw_app_manager.c)
target_sources(app PRIVATE zsw_location_manager.c)
target_sources(app PRIVATE zsw_notification_manager.c)
target_sources(app PRIVATE zsw_phone_app_publisher.c)
target_sources(app PRIVATE zsw_power_manager.c)
target_sources(app PRIVATE zsw_usb_manager.c)

target_sources_ifdef(CONFIG_ZSW_MIC app PRIVATE zsw_microphone_manager.c)
target_sources_ifdef(CONFIG_DT_HAS_DLG_DA7212_ENABLED app PRIVATE zsw_speaker_manager.c)
target_sources_ifdef(CONFIG_APPLICATIONS_USE_VOICE_MEMO app PRIVATE zsw_recording_manager.c)
target_sources_ifdef(CONFIG_APPLICATIONS_USE_VOICE_MEMO app PRIVATE zsw_recording_manager_store.c)
target_sources_ifdef(CONFIG_ZSW_XIP app PRIVATE zsw_xip_manager.c)
target_sources_ifdef(CONFIG_MCUMGR app PRIVATE zsw_smp_manager.c)

target_sources_ifdef(CONFIG_ZSW_HR_MANAGER app PRIVATE zsw_hr_manager.c)
