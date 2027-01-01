#pragma once

struct battery_sample_event;

/**
 * @brief Get the charger phase reported to the fuel gauge.
 *
 * @param sample Published PMIC sample including VBUS and charger status.
 * @return Pointer to a static string describing the charger status.
 */
const char *zsw_pmic_charger_status_str(const struct battery_sample_event *sample);

/**
 * @brief Get a human-readable string for the charger error register value.
 *
 * @param error Raw BCHGERRREASON register value.
 * @return Pointer to a static string describing the charger error.
 */
const char *zsw_pmic_charger_error_str(int error);

/**
 * @brief Powers down everything. Enter lowest power mode.
 *
 * This function is used to power down the PMIC and enter it's "ship mode".
 * This consumes the least amount of power possible.
 *
 * To wakeup after this, the SW3 (Bottom right) needs to be held down for 10s.
 *
 * @return 0 if successful, -ENOTSUP if not possible due to charger connected, otherwise an error code.
 */
int zsw_pmic_power_down(void);

/**
 * @brief Power cycle the PMIC, causing a system reset.
 *
 * @return 0 if successful, otherwise an error code.
 */
int zsw_pmic_reset(void);
