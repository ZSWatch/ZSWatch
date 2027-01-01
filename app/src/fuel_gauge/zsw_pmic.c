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

#include <errno.h>
#include <math.h>
#include <stdio.h>

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/mfd/npm13xx.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/drivers/sensor/npm13xx_charger.h>
#include <zephyr/logging/log.h>
#include <zephyr/zbus/zbus.h>
#include <events/zsw_periodic_event.h>
#include <events/battery_event.h>
#include "nrf_fuel_gauge.h"
#include "zsw_pmic.h"

LOG_MODULE_REGISTER(zsw_pmic, LOG_LEVEL_WRN);

#define CHARGER_NODE DT_NODELABEL(npm1300_charger)

/* nPM1300 BCHGCHARGESTATUS and VBUSINSTATUS register bits */
#define NPM1300_CHG_STATUS_COMPLETE_MASK BIT(1)
#define NPM1300_CHG_STATUS_TRICKLE_MASK  BIT(2)
#define NPM1300_CHG_STATUS_CC_MASK       BIT(3)
#define NPM1300_CHG_STATUS_CV_MASK       BIT(4)
#define NPM1300_VBUS_PRESENT_MASK        BIT(0)
#define NPM1300_VBUS_CUR_LIMIT_MASK      BIT(1)

static void zbus_periodic_slow_10s_callback(const struct zbus_channel *chan);
static void sample_battery(struct k_work *work);

ZBUS_CHAN_DECLARE(periodic_event_10s_chan);
ZBUS_LISTENER_DEFINE(zsw_pmic_slow_lis, zbus_periodic_slow_10s_callback);
ZBUS_CHAN_DECLARE(battery_sample_data_chan);

static K_WORK_DEFINE(battery_work, sample_battery);
static const struct device *pmic = DEVICE_DT_GET(DT_NODELABEL(npm1300_pmic));
static const struct device *charger = DEVICE_DT_GET(CHARGER_NODE);
static const struct device *regulators = DEVICE_DT_GET(DT_NODELABEL(npm1300_regulators));

static const struct battery_model battery_model = {
#include "ld403533.inc"
};

static enum nrf_fuel_gauge_charge_state charge_state(const struct battery_sample_event *sample)
{
    if (!sample->vbus_connected) {
        return NRF_FUEL_GAUGE_CHARGE_STATE_IDLE;
    }

    int status = sample->status;
    if (status & NPM1300_CHG_STATUS_COMPLETE_MASK) {
        return NRF_FUEL_GAUGE_CHARGE_STATE_COMPLETE;
    } else if (status & NPM1300_CHG_STATUS_TRICKLE_MASK) {
        return NRF_FUEL_GAUGE_CHARGE_STATE_TRICKLE;
    } else if (status & NPM1300_CHG_STATUS_CC_MASK) {
        return sample->vbus_current_limited ? NRF_FUEL_GAUGE_CHARGE_STATE_CC_VBUS_LIMITED : NRF_FUEL_GAUGE_CHARGE_STATE_CC;
    } else if (status & NPM1300_CHG_STATUS_CV_MASK) {
        return NRF_FUEL_GAUGE_CHARGE_STATE_CV;
    }
    return NRF_FUEL_GAUGE_CHARGE_STATE_IDLE;
}

const char *zsw_pmic_charger_status_str(const struct battery_sample_event *sample)
{
    switch (charge_state(sample)) {
        case NRF_FUEL_GAUGE_CHARGE_STATE_COMPLETE:
            return "Done";
        case NRF_FUEL_GAUGE_CHARGE_STATE_TRICKLE:
            return "Trickle";
        case NRF_FUEL_GAUGE_CHARGE_STATE_CC:
            return "C.Current";
        case NRF_FUEL_GAUGE_CHARGE_STATE_CC_VBUS_LIMITED:
            return "CC limit";
        case NRF_FUEL_GAUGE_CHARGE_STATE_CV:
            return "C.Volt";
        default:
            return "Idle";
    }
}

const char *zsw_pmic_charger_error_str(int error)
{
    static char error_buf[128];

    if (error == 0) {
        return "None";
    }

    /* nPM1300 BCHGERRREASON register bit mappings */
    static const struct {
        int bit;
        const char *name;
    } error_map[] = {
        { BIT(0), "NTC" },
        /* BIT(1) is reserved */
        { BIT(2), "VBAT_SNS" },
        { BIT(3), "VBAT_LOW" },
        { BIT(4), "TRKL" },
        { BIT(5), "MEAS_TO" },
        { BIT(6), "CHG_TO" },
        { BIT(7), "TRKL_TO" },
    };

    int pos = 0;

    for (int i = 0; i < ARRAY_SIZE(error_map); i++) {
        if (error & error_map[i].bit) {
            if (pos > 0) {
                pos += snprintf(error_buf + pos, sizeof(error_buf) - pos, "|");
            }
            pos += snprintf(error_buf + pos, sizeof(error_buf) - pos, "%s",
                            error_map[i].name);
        }
    }

    if (pos == 0) {
        return "ERR";
    }

    return error_buf;
}

static int read_sensors(struct battery_sample_event *sample)
{
    struct sensor_value value;
    int ret = sensor_sample_fetch(charger);
    if (ret < 0) {
        return ret;
    }

    ret = sensor_channel_get(charger, SENSOR_CHAN_GAUGE_VOLTAGE, &value);
    if (ret < 0) {
        return ret;
    }
    sample->mV = sensor_value_to_milli(&value);

    /* With the thermistor disabled, GAUGE_TEMP returns -ENOTSUP. */
    sample->temperature_is_die = DT_PROP(CHARGER_NODE, thermistor_ohms) == 0;
    enum sensor_channel temp_channel = sample->temperature_is_die ? SENSOR_CHAN_DIE_TEMP : SENSOR_CHAN_GAUGE_TEMP;
    ret = sensor_channel_get(charger, temp_channel, &value);
    if (ret < 0) {
        return ret;
    }
    sample->temperature = sensor_value_to_float(&value);

    ret = sensor_channel_get(charger, SENSOR_CHAN_GAUGE_AVG_CURRENT, &value);
    if (ret < 0) {
        return ret;
    }
    sample->avg_current = sensor_value_to_float(&value);

    ret = sensor_channel_get(charger, SENSOR_CHAN_NPM13XX_CHARGER_STATUS, &value);
    if (ret < 0) {
        return ret;
    }
    sample->status = value.val1;

    ret = sensor_channel_get(charger, SENSOR_CHAN_NPM13XX_CHARGER_ERROR, &value);
    if (ret < 0) {
        return ret;
    }
    sample->error = value.val1;

    ret = sensor_channel_get(charger, SENSOR_CHAN_NPM13XX_CHARGER_VBUS_STATUS, &value);
    if (ret < 0) {
        return ret;
    }
    sample->vbus_connected = (value.val1 & NPM1300_VBUS_PRESENT_MASK) != 0;
    sample->vbus_current_limited = (value.val1 & NPM1300_VBUS_CUR_LIMIT_MASK) != 0;

    /* USB-C current capability is optional and does not indicate VBUS presence. */
    if (sample->vbus_connected &&
        sensor_attr_get(charger, SENSOR_CHAN_CURRENT, SENSOR_ATTR_UPPER_THRESH, &value) == 0) {
        sample->vbus_current_limit_ma = sensor_value_to_milli(&value);
    }
    return 0;
}

static int fuel_gauge_init(float voltage, float current, float temperature)
{
    struct nrf_fuel_gauge_init_parameters parameters = {
        .model = &battery_model,
        .v0 = voltage,
        .i0 = current,
        .t0 = temperature,
    };
    int ret = nrf_fuel_gauge_init(&parameters, NULL);
    if (ret < 0) {
        return ret;
    }

    /* TTF needs the configured charge and termination currents in amperes. */
    const float limit = DT_PROP(CHARGER_NODE, current_microamp) / 1000000.0f;
    union nrf_fuel_gauge_ext_state_info_data info = { .charge_current_limit = limit };
    ret = nrf_fuel_gauge_ext_state_update(NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_CURRENT_LIMIT, &info);
    if (ret < 0) {
        return ret;
    }

    info.charge_term_current = limit * DT_PROP(CHARGER_NODE, term_current_percent) / 100.0f;
    return nrf_fuel_gauge_ext_state_update(NRF_FUEL_GAUGE_EXT_STATE_INFO_TERM_CURRENT, &info);
}

static int update_fuel_gauge(struct battery_sample_event *sample, int64_t conversion_start)
{
    static int64_t ref_time;
    static int64_t tte_ready_at;
    static bool previous_tte_valid;
    static bool initialized;
    static bool last_vbus;
    static enum nrf_fuel_gauge_charge_state last_state;
    float voltage = sample->mV / 1000.0f;
    /* Zephyr reports positive charge current. The fuel gauge expects negative. */
    float current = -sample->avg_current;
    enum nrf_fuel_gauge_charge_state state = charge_state(sample);
    int ret;

    if (!initialized) {
        ret = fuel_gauge_init(voltage, current, sample->temperature);
        if (ret < 0) {
            return ret;
        }
        ref_time = conversion_start;
    }

    if (!initialized || last_vbus != sample->vbus_connected) {
        ret = nrf_fuel_gauge_ext_state_update(sample->vbus_connected ?
                                              NRF_FUEL_GAUGE_EXT_STATE_INFO_VBUS_CONNECTED :
                                              NRF_FUEL_GAUGE_EXT_STATE_INFO_VBUS_DISCONNECTED, NULL);
        if (ret < 0) {
            return ret;
        }
        last_vbus = sample->vbus_connected;
        if (!last_vbus) {
            /* The gauge can retain a finite TTE learned at zero current on VBUS.
             * Require its minimum observation interval on battery before publishing TTE.
             */
            struct nrf_fuel_gauge_config_parameters defaults;
            nrf_fuel_gauge_opt_params_default_get(&defaults);
            tte_ready_at = conversion_start + (int64_t)(defaults.tte_min_time * 1000.0f);
            previous_tte_valid = false;
        }
    }

    if (!initialized || last_state != state) {
        union nrf_fuel_gauge_ext_state_info_data info = { .charge_state = state };
        ret = nrf_fuel_gauge_ext_state_update(NRF_FUEL_GAUGE_EXT_STATE_INFO_CHARGE_STATE_CHANGE, &info);
        if (ret < 0) {
            return ret;
        }
        last_state = state;
    }
    initialized = true;

    float delta = (float)k_uptime_delta(&ref_time) / 1000.0f;
    float soc = nrf_fuel_gauge_process(voltage, current, sample->temperature, delta, NULL);
    if (!isfinite(soc)) {
        initialized = false;
        return -ERANGE;
    }
    sample->percent = (int)CLAMP(soc, 0.0f, 100.0f);
    sample->is_charging = state != NRF_FUEL_GAUGE_CHARGE_STATE_IDLE && state != NRF_FUEL_GAUGE_CHARGE_STATE_COMPLETE;
    sample->pmic_data_valid = true;

    /* The library may return NaN while it learns the rate, or retain an old estimate. */
    if (sample->is_charging) {
        float ttf = nrf_fuel_gauge_ttf_get();
        sample->ttf = isfinite(ttf) && ttf > 0.0f ? ttf : 0.0f;
    } else if (!sample->vbus_connected && conversion_start >= tte_ready_at) {
        /* Isolated finite readings between NaNs can still reflect the old rate. */
        float tte = nrf_fuel_gauge_tte_get();
        bool valid = isfinite(tte) && tte > 0.0f;
        sample->tte = valid && previous_tte_valid ? tte : 0.0f;
        previous_tte_valid = valid;
    }

    LOG_DBG("SoC: %.2f, TTE: %.0f, TTF: %.0f", soc, sample->tte, sample->ttf);
    return 0;
}

static void sample_battery(struct k_work *work)
{
    ARG_UNUSED(work);
    struct battery_sample_event sample = {0};

    int64_t conversion_start = k_uptime_get();
    int ret = read_sensors(&sample);
    if (ret < 0) {
        LOG_ERR("Could not read charger: %d", ret);
        return;
    }

    ret = update_fuel_gauge(&sample, conversion_start);
    if (ret == 0) {
        ret = zbus_chan_pub(&battery_sample_data_chan, &sample, K_MSEC(50));
        if (ret < 0) {
            LOG_ERR("Could not publish battery sample: %d", ret);
        }
    } else {
        LOG_ERR("Could not update fuel gauge: %d", ret);
    }

    if (!sample.vbus_connected && sample.mV <= CONFIG_ZSW_PMIC_BATTERY_CUTOFF_VOLTAGE_MV) {
        LOG_WRN("Battery voltage below cutoff, entering power down mode");
        zsw_pmic_power_down();
    }
}

static void zbus_periodic_slow_10s_callback(const struct zbus_channel *chan)
{
    ARG_UNUSED(chan);
    k_work_submit(&battery_work);
}

static void event_callback(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    if (pins & BIT(NPM13XX_EVENT_CHG_ERROR)) {
        LOG_ERR("Charging error");
    }
    k_work_submit(&battery_work);
}

int zsw_pmic_power_down(void)
{
    if (!device_is_ready(charger)) {
        return -ENODEV;
    }
    /* Check again at the point of shutdown, even between scheduled samples. */
    struct sensor_value value;
    int ret = sensor_attr_get(charger, SENSOR_CHAN_NPM13XX_CHARGER_VBUS_STATUS,
                              SENSOR_ATTR_NPM13XX_CHARGER_VBUS_PRESENT, &value);
    if (ret < 0) {
        return ret;
    }
    if (value.val1) {
        LOG_WRN("Can't enter power down/shipping mode while VBUS is connected");
        return -ENOTSUP;
    }
    return regulator_parent_ship_mode(regulators);
}

int zsw_pmic_reset(void)
{
    return mfd_npm13xx_reset(pmic);
}

static int zsw_pmic_init(void)
{
    static struct gpio_callback event_cb;

    if (!device_is_ready(charger)) {
        LOG_ERR("Charger device not ready");
        return -ENODEV;
    }

    /* Publish the initial sample before enabling workqueue updates. Retry on the next tick on error. */
    sample_battery(NULL);

    gpio_init_callback(&event_cb, event_callback,
                       BIT(NPM13XX_EVENT_CHG_COMPLETED) | BIT(NPM13XX_EVENT_CHG_ERROR) |
                       BIT(NPM13XX_EVENT_VBUS_DETECTED) | BIT(NPM13XX_EVENT_VBUS_REMOVED));
    int ret = mfd_npm13xx_add_callback(pmic, &event_cb);
    if (ret < 0) {
        LOG_WRN("Charger events unavailable: %d", ret);
    }

    ret = zsw_periodic_chan_add_obs(&periodic_event_10s_chan, &zsw_pmic_slow_lis);
    if (ret < 0) {
        LOG_ERR("Could not schedule battery updates: %d", ret);
        return ret;
    }
    return 0;
}

SYS_INIT(zsw_pmic_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
