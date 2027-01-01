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
#include <zephyr/logging/log.h>
#include <zephyr/init.h>
#include <zephyr/zbus/zbus.h>
#include <zephyr/settings/settings.h>
#include <zephyr/drivers/regulator.h>

#include "history/zsw_history.h"
#include "events/battery_event.h"
#include "managers/zsw_app_manager.h"
#include "ui/utils/zsw_ui_utils.h"
#include "fuel_gauge/zsw_pmic.h"
#include "battery_ui.h"

#define SETTING_BATTERY_HIST    "battery/hist"
#define SAMPLE_INTERVAL_MS      (BATTERY_APP_SAMPLE_INTERVAL_MIN * 60 * 1000)
#define MAX_SAMPLES             (7 * 24 * (60 / BATTERY_APP_SAMPLE_INTERVAL_MIN)) // One week

static void battery_app_start(lv_obj_t *root, lv_group_t *group);
static void battery_app_stop(void);
static void battery_app_ui_available(void);

static void zbus_battery_sample_data_callback(const struct zbus_channel *chan);
static void on_battery_hist_clear_cb(void);

static uint8_t compresse_voltage_in_byte(int mV);
static int decompress_voltage_from_byte(uint8_t voltage_byte);

ZBUS_CHAN_DECLARE(battery_sample_data_chan);
ZBUS_LISTENER_DEFINE(battery_app_battery_event, zbus_battery_sample_data_callback);
ZBUS_CHAN_ADD_OBS(battery_sample_data_chan, battery_app_battery_event, 1);

ZSW_LV_IMG_DECLARE(app_icon_battery);

LOG_MODULE_REGISTER(pmic_app, LOG_LEVEL_WRN);

typedef struct {
    uint8_t mv_with_decimals;
    uint8_t percent;
} zsw_battery_sample_t;

#if CONFIG_DT_HAS_NORDIC_NPM1300_ENABLED
#define POWER_RAIL(node) { .name = DT_NODE_FULL_NAME(node), .dev = DEVICE_DT_GET(node) },

static const struct {
    const char *name;
    const struct device *dev;
} power_rails[] = {
    DT_FOREACH_CHILD_STATUS_OKAY(DT_NODELABEL(npm1300_regulators), POWER_RAIL)
};

static void update_power_rails(void)
{
    for (int i = 0; i < ARRAY_SIZE(power_rails) && i < BATTERY_UI_MAX_RAILS; i++) {
        const struct device *dev = power_rails[i].dev;
        int32_t microvolt = 0;
        bool enabled = device_is_ready(dev) && regulator_is_enabled(dev);

        if (enabled && regulator_get_voltage(dev, &microvolt) != 0) {
            microvolt = 0;
        }
        battery_ui_set_rail(i, power_rails[i].name, microvolt / 1000, enabled);
    }
}
#endif

static zsw_battery_sample_t samples[MAX_SAMPLES];
static zsw_history_t battery_context;
static uint64_t last_battery_sample_time = 0;
static bool history_changed;

static application_t app = {
    .name = "Battery",
    .icon = ZSW_LV_IMG_USE(app_icon_battery),
    .start_func = battery_app_start,
    .stop_func = battery_app_stop,
    .ui_available_func = battery_app_ui_available,
    .category = ZSW_APP_CATEGORY_TOOLS,
};

static void battery_app_load_chart(void)
{
    uint32_t count = zsw_history_samples(&battery_context);
    battery_ui_set_history_size(count);
    for (uint32_t i = 0; i < count; i++) {
        zsw_battery_sample_t point;
        zsw_history_get(&battery_context, &point, i);
        battery_ui_set_measurement(i, point.percent, decompress_voltage_from_byte(point.mv_with_decimals));
    }
    history_changed = false;
}

static void battery_app_update(const struct battery_sample_event *sample)
{
    const char *status = "-";
    const char *error = "-";

    if (history_changed) {
        battery_app_load_chart();
    }

#if CONFIG_DT_HAS_NORDIC_NPM1300_ENABLED
    if (sample->pmic_data_valid) {
        status = zsw_pmic_charger_status_str(sample);
        error = zsw_pmic_charger_error_str(sample->error);
    }
#endif
    battery_ui_update(sample, status, error);
}

static void battery_app_ui_available(void)
{
    struct battery_sample_event sample;

    if (zbus_chan_read(&battery_sample_data_chan, &sample, K_MSEC(100)) == 0 && sample.mV > 0) {
        battery_app_update(&sample);
    }
}

static void battery_app_start(lv_obj_t *root, lv_group_t *group)
{
#if CONFIG_DT_HAS_NORDIC_NPM1300_ENABLED
    battery_ui_show(root, on_battery_hist_clear_cb, update_power_rails);
#else
    battery_ui_show(root, on_battery_hist_clear_cb, NULL);
#endif
    battery_app_load_chart();
    battery_app_ui_available();
}

static void battery_app_stop(void)
{
    battery_ui_remove();
}

static void zbus_battery_sample_data_callback(const struct zbus_channel *chan)
{
    const struct battery_sample_event *event = zbus_chan_const_msg(chan);

    if ((k_uptime_get() - last_battery_sample_time) >= SAMPLE_INTERVAL_MS) {
        zsw_battery_sample_t sample;
        sample.mv_with_decimals = compresse_voltage_in_byte(event->mV);
        sample.percent = event->percent;

        zsw_history_add(&battery_context, &sample);
        if (zsw_history_save(&battery_context)) {
            LOG_ERR("Error during saving of battery samples!");
        }

        last_battery_sample_time = k_uptime_get();
        history_changed = true;
    }
    if (app.current_state == ZSW_APP_STATE_UI_VISIBLE) {
        battery_app_update(event);
    }
}

static void on_battery_hist_clear_cb(void)
{
    zsw_history_del(&battery_context);
    battery_app_load_chart();
    battery_app_ui_available();
    if (settings_delete(SETTING_BATTERY_HIST) != 0) {
        LOG_ERR("Error during settings_delete!");
    }
}

static uint8_t compresse_voltage_in_byte(int mV)
{
    uint8_t voltage_byte = 0;

    // Only support 3V to 5V
    if (mV < 3000) {
        mV = 3000;
    } else if (mV >= 5000) {
        mV = 5000;
    }

    // Voltage is always above 3000 mV and below 5000 mV
    // Store first digit in the byte and the rest is decimals in 10mV resolution
    voltage_byte = (mV / 1000); // Gives a 3 or a 4
    voltage_byte -= 3; // Gives a 0 or 1 representing 3V or 4V
    voltage_byte *= 100; // Shifts the value to the left by 2 digits
    voltage_byte += (mV / 10) % 100; // Adds the decimals
    return voltage_byte;
}

static int decompress_voltage_from_byte(uint8_t voltage_byte)
{
    return (voltage_byte * 10) + 3000;
}

static int battery_app_add(void)
{
    zsw_app_manager_add_application(&app);

    if (settings_subsys_init()) {
        LOG_ERR("Error during settings_subsys_init!");
        return -EFAULT;
    }

    zsw_history_init(&battery_context, MAX_SAMPLES, sizeof(zsw_battery_sample_t), samples, SETTING_BATTERY_HIST);

    if (zsw_history_load(&battery_context)) {
        LOG_ERR("Error during settings_load_subtree!");
        return -EFAULT;
    }

    return 0;
}

SYS_INIT(battery_app_add, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
