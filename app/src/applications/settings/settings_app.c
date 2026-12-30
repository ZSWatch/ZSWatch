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

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/bluetooth/gap.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/settings/settings.h>

#include "settings_ui.h"
#include "ble/ble_aoa.h"
#include "ble/ble_comm.h"
#include "ble/ble_log_backend.h"
#include "sensors/zsw_imu.h"
#include "sensors/zsw_step_counter.h"
#include "sensors/zsw_step_goal.h"
#include "sensors/zsw_floor_counter.h"
#include "drivers/zsw_display_control.h"
#include "managers/zsw_app_manager.h"
#include "ui/zsw_ui_controller.h"
#include "zsw_settings.h"
#include <filesystem/zsw_rtt_flash_loader.h>
#include "ui/popup/zsw_popup_window.h"
#include "ui/utils/zsw_ui_utils.h"

LOG_MODULE_REGISTER(settings_app, CONFIG_ZSW_SETTINGS_APP_LOG_LEVEL);

static void settings_app_start(lv_obj_t *root, lv_group_t *group);
static void settings_app_stop(void);
static bool settings_app_back(void);

static void on_close_settings(void);
static void on_brightness_changed(lv_setting_value_t value, bool final);
static void on_display_on_changed(lv_setting_value_t value, bool final);
static void on_display_vib_press_changed(lv_setting_value_t value, bool final);
static void on_relative_battery_press_changed(lv_setting_value_t value, bool final);
static void on_aoa_enable_changed(lv_setting_value_t value, bool final);
static void on_aoa_interval_changed(lv_setting_value_t value, bool final);
static void on_pairing_enable_changed(lv_setting_value_t value, bool final);
static void on_reset_steps_changed(lv_setting_value_t value, bool final);
static void on_reset_step_goal_changed(lv_setting_value_t value, bool final);
static void on_clear_bonded_changed(lv_setting_value_t value, bool final);
static void on_clear_external_flash_changed(lv_setting_value_t value, bool final);
static void on_factory_reset_changed(lv_setting_value_t value, bool final);
static void on_ble_log_changed(lv_setting_value_t value, bool final);
static void on_floor_counter_changed(lv_setting_value_t value, bool final);
static void on_reboot_changed(lv_setting_value_t value, bool final);
static void on_swipe_back_changed(lv_setting_value_t value, bool final);
static void on_watchface_tick_interval_changed(lv_setting_value_t value, bool final);

ZSW_LV_IMG_DECLARE(settings);

typedef struct setting_app {
    zsw_settings_brightness_t           brightness;
    zsw_settings_vib_on_press_t         vibration_on_click;
    zsw_settings_display_always_on_t    display_always_on;
    zsw_settings_swipe_back_t           swipe_back_enabled;
    zsw_settings_ble_log_en_t           ble_log_enabled;
    zsw_settings_ble_aoa_en_t           ble_aoa_enabled;
    zsw_settings_ble_aoa_int_t          ble_aoa_tx_interval;
    zsw_settings_floor_counter_en_t     floor_counter_enabled;
    zsw_settings_watchface_t            watchface;
} setting_app_t;

// Default values.
static setting_app_t settings_app = {
    .brightness = 50,
    .vibration_on_click = true,
    .display_always_on = false,
    .swipe_back_enabled = false,
    .ble_log_enabled = false,
    .ble_aoa_enabled = false,
    .ble_aoa_tx_interval = 100,
    .floor_counter_enabled = true,
    .watchface = {
        .relative_battery = true,
        .watchface_index = 0,
        .smooth_second_hand = false
    },
};

static application_t app = {
    .name = "Settings",
    .icon = ZSW_LV_IMG_USE(settings),
    .start_func = settings_app_start,
    .stop_func = settings_app_stop,
    .back_func = settings_app_back,
    .category = ZSW_APP_CATEGORY_ROOT,
};

static lv_settings_item_t display_page_items[] = {
    {
        .type = LV_SETTINGS_TYPE_SLIDER,
        .icon = LV_SYMBOL_SETTINGS,
        .change_callback = on_brightness_changed,
        .item = {
            .slider = {
                .name = "Brightness",
                .inital_val = &settings_app.brightness,
                .min_val = 1,
                .max_val = 100,
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_TINT,
        .change_callback = on_display_on_changed,
        .item = {
            .sw = {
                .name = "Display always on",
                .inital_val = &settings_app.display_always_on
            }
        }
    },
};

static lv_settings_item_t bluetooth_page_items[] = {
    {
        .type = LV_SETTINGS_TYPE_BTN,
        .icon = LV_SYMBOL_BLUETOOTH,
        .change_callback = on_pairing_enable_changed,
        .item = {
            .btn = {
                .name = "Pairable",
                .text = "Enable"
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_BTN,
        .icon = LV_SYMBOL_BACKSPACE,
        .change_callback = on_clear_bonded_changed,
        .item = {
            .btn = {
                .name = "Delete all bonded peers",
                .text = LV_SYMBOL_TRASH
            }
        }
    },
};

static lv_settings_item_t general_page_items[] = {
    {
        .type = LV_SETTINGS_TYPE_BTN,
        .icon = LV_SYMBOL_POWER,
        .change_callback = on_reboot_changed,
        .item = {
            .btn = {
                .name = "Reboot",
                .text = LV_SYMBOL_REFRESH
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_BTN,
        .icon = LV_SYMBOL_WARNING,
        .change_callback = on_factory_reset_changed,
        .item = {
            .btn = {
                .name = "Factory reset",
                .text = LV_SYMBOL_TRASH
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_SETTINGS,
        .change_callback = on_floor_counter_changed,
        .item = {
            .sw = {
                .name = "Floor counter",
                .inital_val = &settings_app.floor_counter_enabled,
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_AUDIO,
        .change_callback = on_display_vib_press_changed,
        .item = {
            .sw = {
                .name = "Vibrate on click",
                .inital_val = &settings_app.vibration_on_click,
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_LEFT,
        .change_callback = on_swipe_back_changed,
        .item = {
            .sw = {
                .name = "Swipe up to go back",
                .inital_val = &settings_app.swipe_back_enabled,
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_BTN,
        .icon = LV_SYMBOL_REFRESH,
        .change_callback = on_reset_steps_changed,
        .item = {
            .btn = {
                .name = "Reset step counter",
                .text = LV_SYMBOL_REFRESH
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_BTN,
        .icon = LV_SYMBOL_REFRESH,
        .change_callback = on_reset_step_goal_changed,
        .item = {
            .btn = {
                .name = "Reset step goal",
                .text = LV_SYMBOL_REFRESH
            }
        }
    },
};

static lv_settings_item_t developer_page_items[] = {
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_GPS,
        .change_callback = on_aoa_enable_changed,
        .item = {
            .sw = {
                .name = "AoA",
                .inital_val = &settings_app.ble_aoa_enabled
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_SLIDER,
        .icon = LV_SYMBOL_SHUFFLE,
        .change_callback = on_aoa_interval_changed,
        .item = {
            .slider = {
                .name = "CTE Tx interval",
                .inital_val = &settings_app.ble_aoa_tx_interval,
                .min_val = 10,
                .max_val = 5000
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_BLUETOOTH,
        .change_callback = on_ble_log_changed,
        .item = {
            .sw = {
                .name = "BLE logging",
                .inital_val = &settings_app.ble_log_enabled,
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_BTN,
        .icon = LV_SYMBOL_BACKSPACE,
        .change_callback = on_clear_external_flash_changed,
        .item = {
            .btn = {
                .name = "Erase external flash",
                .text = LV_SYMBOL_TRASH
            }
        }
    },
};

static lv_settings_item_t ui_page_items[] = {
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_SETTINGS,
        .change_callback = on_watchface_tick_interval_changed,
        .item = {
            .sw = {
                .name = "Smooth watchface second hand",
                .inital_val = &settings_app.watchface.smooth_second_hand,
            }
        }
    },
    {
        .type = LV_SETTINGS_TYPE_SWITCH,
        .icon = LV_SYMBOL_BATTERY_3,
        .change_callback = on_relative_battery_press_changed,
        .item = {
            .sw = {
                .name = "Battery percent",
                .inital_val = &settings_app.watchface.relative_battery,
            }
        }
    },
};

static lv_settings_item_t controls_page_items[] = {
    {
        .type = LV_SETTINGS_TYPE_LABEL,
        .item.label.name = "From the watch face:\n"
        LV_SYMBOL_UP " Swipe up: Apps\n"
        LV_SYMBOL_DOWN " Swipe down: Quick panel\n"
        LV_SYMBOL_LEFT " Swipe left: Notifications\n"
#ifdef CONFIG_APPLICATIONS_USE_TILES
        LV_SYMBOL_RIGHT " Swipe right: Tiles\n"
        LV_SYMBOL_IMAGE " Long press: Watch faces",
#else
        LV_SYMBOL_RIGHT " Swipe right: Watch faces\n"
        LV_SYMBOL_IMAGE " Long press: Watch faces",
#endif
    },
};

static lv_settings_page_t settings_menu[] = {
    {
        .name = "Display",
        .num_items = ARRAY_SIZE(display_page_items),
        .items = display_page_items
    },
    {
        .name = "Bluetooth",
        .num_items = ARRAY_SIZE(bluetooth_page_items),
        .items = bluetooth_page_items
    },
    {
        .name = "Watchface",
        .num_items = ARRAY_SIZE(ui_page_items),
        .items = ui_page_items
    },
    {
        .name = "General",
        .num_items = ARRAY_SIZE(general_page_items),
        .items = general_page_items
    },
    {
        .name = "Controls",
        .num_items = ARRAY_SIZE(controls_page_items),
        .items = controls_page_items
    },
    {
        .name = "Developer",
        .num_items = ARRAY_SIZE(developer_page_items),
        .items = developer_page_items
    },
};

static void settings_app_start(lv_obj_t *root, lv_group_t *group)
{
    settings_load_subtree(ZSW_SETTINGS_PATH); // Update any values that may have changed outside of the settings app.
    settings_app.floor_counter_enabled = zsw_floor_counter_is_enabled();
    lv_settings_create(root, settings_menu, ARRAY_SIZE(settings_menu), "N/A", group, on_close_settings);
}

static void settings_app_stop(void)
{
    settings_ui_remove();
}

static bool settings_app_back(void)
{
    return settings_ui_back();
}

static void on_close_settings(void)
{
    zsw_app_manager_app_close_request(&app);
}

static void on_brightness_changed(lv_setting_value_t value, bool final)
{
    settings_app.brightness = value.item.slider;
    zsw_display_control_set_brightness(settings_app.brightness);
    if (final) {
        settings_save_one(ZSW_SETTINGS_BRIGHTNESS, &settings_app.brightness, sizeof(settings_app.brightness));
    }
}

static void on_display_on_changed(lv_setting_value_t value, bool final)
{
    settings_app.display_always_on = value.item.sw;
    settings_save_one(ZSW_SETTINGS_DISPLAY_ALWAYS_ON, &settings_app.display_always_on,
                      sizeof(settings_app.display_always_on));
}

static void on_display_vib_press_changed(lv_setting_value_t value, bool final)
{
    settings_app.vibration_on_click = value.item.sw;
    settings_save_one(ZSW_SETTINGS_VIBRATE_ON_PRESS, &settings_app.vibration_on_click,
                      sizeof(settings_app.vibration_on_click));
}

static void on_swipe_back_changed(lv_setting_value_t value, bool final)
{
    settings_app.swipe_back_enabled = value.item.sw;
    LOG_INF("Swipe-back setting changed: %d final=%d", settings_app.swipe_back_enabled, final);
    zsw_ui_controller_set_swipe_back_enabled(settings_app.swipe_back_enabled);
    settings_save_one(ZSW_SETTINGS_SWIPE_BACK, &settings_app.swipe_back_enabled,
                      sizeof(settings_app.swipe_back_enabled));
}

static void on_ble_log_changed(lv_setting_value_t value, bool final)
{
    settings_app.ble_log_enabled = value.item.sw;
    ble_log_backend_set_enabled(settings_app.ble_log_enabled);
    settings_save_one(ZSW_SETTINGS_BLE_LOG_EN, &settings_app.ble_log_enabled,
                      sizeof(settings_app.ble_log_enabled));
}

static void on_floor_counter_changed(lv_setting_value_t value, bool final)
{
    ARG_UNUSED(final);

    int rc = zsw_floor_counter_set_enabled(value.item.sw);
    settings_app.floor_counter_enabled = zsw_floor_counter_is_enabled();
    if (rc != 0) {
        LOG_ERR("Failed to change floor counter setting: %d", rc);
        zsw_popup_show("Floor counter", "Unable to apply setting.", NULL, 5, false);
    }
}

static void on_relative_battery_press_changed(lv_setting_value_t value, bool final)
{
    settings_app.watchface.relative_battery = value.item.sw;
    settings_save_one(ZSW_SETTINGS_WATCHFACE, &settings_app.watchface, sizeof(settings_app.watchface));
}

static void on_aoa_enable_changed(lv_setting_value_t value, bool final)
{
    settings_app.ble_aoa_enabled = value.item.sw;
    bleAoaAdvertise(settings_app.ble_aoa_tx_interval, settings_app.ble_aoa_tx_interval, settings_app.ble_aoa_enabled);
    settings_save_one(ZSW_SETTINGS_BLE_AOA_EN, &settings_app.ble_aoa_enabled, sizeof(settings_app.ble_aoa_enabled));
}

static void on_aoa_interval_changed(lv_setting_value_t value, bool final)
{
    settings_app.ble_aoa_tx_interval = value.item.slider;
    if (final) {
        settings_save_one(ZSW_SETTINGS_BLE_AOA_INT, &settings_app.ble_aoa_tx_interval,
                          sizeof(settings_app.ble_aoa_tx_interval));
    }
}

static void on_pairing_enable_changed(lv_setting_value_t value, bool final)
{
    if (final) {
        ble_comm_set_pairable(true);
    } else {
        ble_comm_set_pairable(false);
    }
}

static void on_clear_bonded_confirm(bool confirmed)
{
    if (!confirmed) {
        return;
    }

    LOG_INF("Removing all paired devices");
    int err = bt_unpair(BT_ID_DEFAULT, NULL);
    if (err) {
        LOG_ERR("Cannot unpair for default ID");
    }
}

static void on_clear_bonded_changed(lv_setting_value_t value, bool final)
{
    if (final) {
        zsw_popup_show("Forget all devices?",
                       "All paired devices will be removed.\nPair again to reconnect.",
                       on_clear_bonded_confirm, 0, true);
    }
}

static void on_reset_steps_changed(lv_setting_value_t value, bool final)
{
    if (final) {
        int ret = zsw_step_counter_reset();
        if (ret != 0) {
            LOG_ERR("Failed to queue step counter reset: %d", ret);
        }
    }
}

static void on_reset_step_goal_confirm(bool yes_pressed)
{
    if (!yes_pressed) {
        return;
    }

    if (zsw_step_counter_reset_goal() != 0) {
        zsw_popup_show("Step goal", "Unable to reset the goal.", NULL, 5, false);
    }
}

static void on_reset_step_goal_changed(lv_setting_value_t value, bool final)
{
    char body[64];

    if (final) {
        snprintk(body, sizeof(body), "The step goal goes\nback to %u steps.", ZSW_STEP_GOAL_DEFAULT);
        zsw_popup_show("Reset step goal?", body, on_reset_step_goal_confirm, 10, true);
    }
}

static void on_clear_storage_confirm(bool yes_pressed)
{
    if (yes_pressed) {
#ifdef CONFIG_SPI_FLASH_LOADER
        zsw_rtt_flash_loader_reboot_and_erase_flash();
#endif
    }
}

static void on_factory_reset_confirm(bool yes_pressed)
{
    if (!yes_pressed) {
        return;
    }

    int ret = zsw_settings_erase_all();
    if (ret != 0) {
        LOG_ERR("Failed to erase settings: %d", ret);
        return;
    }

    sys_reboot(SYS_REBOOT_COLD);
}

static void on_clear_external_flash_changed(lv_setting_value_t value, bool final)
{
    if (final) {
        zsw_popup_show("Erase external flash?",
                       "Are you sure?\nThis can take up to 5 minutes.\nThe watch will restart once done.",
                       on_clear_storage_confirm, 10, true);
    }
}

static void on_factory_reset_changed(lv_setting_value_t value, bool final)
{
    if (final) {
        zsw_popup_show("Factory reset?",
                       "This will erase all stored settings\nand reboot the watch.",
                       on_factory_reset_confirm, 10, true);
    }
}

static void on_watchface_tick_interval_changed(lv_setting_value_t value, bool final)
{
    settings_app.watchface.smooth_second_hand = value.item.sw;
    settings_save_one(ZSW_SETTINGS_WATCHFACE, &settings_app.watchface, sizeof(settings_app.watchface));
}

static void on_reboot_changed(lv_setting_value_t value, bool final)
{
    if (final) {
        sys_reboot(SYS_REBOOT_COLD);
    }
}

static int settings_load_cb(const char *name, size_t len,
                            settings_read_cb read_cb, void *cb_arg)
{
    const char *next;
    int rc;

    if (settings_name_steq(name, ZSW_SETTINGS_KEY_BRIGHTNESS, &next) && !next) {

        if (len != sizeof(settings_app.brightness)) {
            return -EINVAL;
        }

        zsw_settings_brightness_t brightness;
        rc = read_cb(cb_arg, &brightness, sizeof(brightness));
        if (rc >= 0) {
            if (brightness >= 1 && brightness <= 100) {
                settings_app.brightness = brightness;
            }
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_KEY_VIBRATION_ON_PRESS, &next) && !next) {
        if (len != sizeof(settings_app.vibration_on_click)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.vibration_on_click, sizeof(settings_app.vibration_on_click));
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_WATCHFACE, &next) && !next) {
        if (len != sizeof(settings_app.watchface)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.watchface, sizeof(settings_app.watchface));
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_KEY_DISPLAY_ALWAYS_ON, &next) && !next) {
        if (len != sizeof(settings_app.display_always_on)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.display_always_on, sizeof(settings_app.display_always_on));
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_KEY_SWIPE_BACK, &next) && !next) {
        if (len != sizeof(settings_app.swipe_back_enabled)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.swipe_back_enabled, sizeof(settings_app.swipe_back_enabled));
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_KEY_BLE_LOG_EN, &next) && !next) {
        if (len != sizeof(settings_app.ble_log_enabled)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.ble_log_enabled, sizeof(settings_app.ble_log_enabled));
        ble_log_backend_set_enabled(settings_app.ble_log_enabled);
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_KEY_BLE_AOA_EN, &next) && !next) {
        if (len != sizeof(settings_app.ble_aoa_enabled)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.ble_aoa_enabled, sizeof(settings_app.ble_aoa_enabled));
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_KEY_BLE_AOA_INT, &next) && !next) {
        if (len != sizeof(settings_app.ble_aoa_tx_interval)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.ble_aoa_tx_interval, sizeof(settings_app.ble_aoa_tx_interval));
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }
    if (settings_name_steq(name, ZSW_SETTINGS_KEY_WATCHFACE, &next) && !next) {
        if (len != sizeof(settings_app.watchface)) {
            return -EINVAL;
        }

        rc = read_cb(cb_arg, &settings_app.watchface, sizeof(settings_app.watchface));
        if (rc >= 0) {
            return 0;
        }
        return rc;
    }

    return 0;
}

static int settings_commit_cb(void)
{
    zsw_display_control_set_brightness(settings_app.brightness);
    return 0;
}

static int settings_app_add(void)
{
    zsw_app_manager_add_application(&app);

    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(settings_app_handler, ZSW_SETTINGS_PATH, NULL,
                               settings_load_cb, settings_commit_cb, NULL);

SYS_INIT(settings_app_add, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
