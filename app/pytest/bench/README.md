# Bench helpers

Shared building blocks for testing on a real watch, used by pytest and by
one-off investigation scripts. Run from `app/pytest` with the test venv, or
set `PYTHONPATH=app/pytest` for a script elsewhere.

Devices come from `../devices.yaml`. Desk setups are `bench_only` entries,
which pytest skips unless one is selected with `--board`. The tools pick a
device with `--device NAME` or `ZSW_DEVICE`.

| Module | What it does |
| --- | --- |
| `bench.ble` | One BLE connection with SMP (shell) and NUS (companion protocol) |
| `bench.ppk` | PPK2 as the battery: a long-running session plus measurements |
| `bench.swd` | Read firmware variables by name from the ELF over J-Link |
| `bench.toolchain` | Run `west`, `nrfjprog` etc. with the environment from `.nrf_env.sh` (or `ZSW_NCS_TOOLCHAIN`) |

```bash
export ZSW_DEVICE=bench-watchdk

python -m bench.ble shell "power status" "hr status"
python -m bench.ble gb '{"t":"voice_memo","action":"list"}'

python -m bench.ppk serve &          # keep running; supply stays on
python -m bench.ppk measure --seconds 60 --label idle --out results/
python -m bench.ppk cycle --off-seconds 3

python -m bench.swd --elf ../build/app/zephyr/zephyr.elf is_stationary motion_state

python -m bench.toolchain west build -b watchdk@1/nrf5340/cpuapp .. -d ../build
```

In a script:

```python
from bench.ble import WatchLink
from bench.devices import get_device

device = get_device()
async with WatchLink(device["mac"], disable_smp_on_exit=True) as watch:
    print(await watch.shell("battery"))
```

Things to keep in mind for power measurements:

- SMP keeps a fast connection interval. Disable it (`disable_smp_on_exit` or
  `bench.ble smp off`) and disconnect before a capture.
- Opening the PPK2 toggles the supply and reboots the watch. Keep `serve`
  running between captures instead.
- An SWD read powers the nRF53 debug domain until the next power cycle. Read
  after a capture, then `bench.ppk cycle` before the next one.

## Check battery estimates on hardware

Use the actual battery for a charge cycle. Record the board, firmware commit,
cell and battery profile. Select the matching device in `devices_local.yaml`
or `devices.yaml`. Use a computer already paired with the watch and let the BLE
helper open the connection. USB power changes the state being measured. The
hardware pytest fixtures reset J-Link targets even with `--skip-flash`, so use
the bench helper during a cycle.

Run this example from `app/pytest` with the test virtual environment active.

```bash
python -m bench.ble --device bench-zswatch shell battery
```

The command reads the last published sample. Allow at least 10 seconds between
samples. Record the timestamp, voltage, level, current, temperature, VBUS,
charging flag, charger status, error register and both estimates. The PMIC
temperature is the chip temperature on boards without a battery thermistor.
On a WatchDK with a separate FTDI adapter you can also capture timestamped
UART logs. The adapter only receives logs. To diagnose a missing estimate,
temporarily log the gauge inputs, the return codes of initialization and
external state updates, and the raw TTF and TTE in seconds in the PMIC worker.
Use the existing measurements so the log does not change the sample rate.

| Condition | Expected result |
|---|---|
| Running on battery | VBUS disconnected. Current is negative during discharge. Only time to empty can appear. |
| Charging at constant current and then constant voltage | VBUS connected. Current is positive during charge. Only time to full can appear. |
| Charge complete, cable attached | VBUS connected, charging off, both estimates show a dash. |
| Cable removed | The charging indicator and time to full disappear. The first minute on battery and isolated TTE readings between invalid samples should show no estimate. |

Check startup both on battery and with the cable attached. Compare the Battery
app, watchface dropdown and battery tile against the same shell sample, including
after waking the display. Voltage and level should refresh on new samples while
the chart records history every 15 minutes. A missing estimate should never
appear as zero minutes. Compare the predicted completion time with the actual
transition to `Done`. Use the charger status to identify completion even if
the gauge reports less than 100%. For a profile comparison, repeat with the
same board, cell, charge settings, initial voltage, temperature and load.
Keep the debugger, display and BLE activity comparable. Compare time to empty
against elapsed time to the normal cutoff. Do not mix the results of different
cells when assessing the effect of a model change.
