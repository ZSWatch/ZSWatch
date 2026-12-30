---
sidebar_position: 6
---

import ZoomableMermaid from '@site/src/components/ZoomableMermaid';

# Architecture Overview

## Overview

ZSWatch is built on an **event-driven architecture** powered by Zephyr's [zbus](https://docs.zephyrproject.org/latest/services/zbus/index.html) publish/subscribe messaging system. Rather than tight coupling between modules, sensors, BLE services, managers, and applications communicate through named **channels**. Each module publishes data to a channel and any number of listeners can subscribe, making the system modular and easy to extend.

The main architectural layers are:

- **Sensors** - read hardware and publish data to zbus channels
- **BLE services** - receive data from the phone and publish to zbus; subscribe to channels to send data back
- **Managers** - orchestrate system behavior (app lifecycle, power states, notifications)
- **Applications** - subscribe to relevant channels and render UI via LVGL

## System Block Diagram

Click the diagram (or open the zoomable view) to pan and zoom.

<ZoomableMermaid
  title="System Block Diagram"
  value={`
graph LR
    subgraph Sensors
        direction TB
        IMU[IMU]
        MAG[Magnetometer]
        PRESS[Pressure]
        ENV[Environment]
        LIGHT[Light]
        BAT[Battery]
        HR[Heart Rate]
    end

    subgraph Phone
        direction TB
        GB[GadgetBridge<br/>Android]
        ANCS[ANCS / AMS<br/>iOS]
    end

    subgraph Bus["Zbus"]
        direction TB
        SENSOR_CH[Sensor channels]
        BLE_CH[ble_comm_data_chan]
        MUSIC_CH[music_control_data_chan]
        ACTIVITY_CH[activity_state_data_chan]
        NOTIF_CH[notification_mgr_chan]
        PERIODIC[Periodic timers<br/>100ms / 1s / 10s]
    end

    subgraph Core["Managers"]
        direction TB
        PM[Power Manager]
        AM[App Manager]
        NM[Notification Manager]
    end

    subgraph UI["Apps"]
        direction TB
        WF[Watchface]
        MUSIC[Music Control]
        COMPASS[Compass]
        HR_APP[Heart Rate]
        OTHER[Other Apps]
    end

    Sensors --> SENSOR_CH
    PERIODIC --> Sensors

    Phone --> BLE_CH
    MUSIC_CH --> Phone

    BLE_CH --> NM
    BLE_CH --> WF
    BLE_CH --> MUSIC
    NM --> NOTIF_CH --> WF

    SENSOR_CH --> WF
    SENSOR_CH --> COMPASS
    SENSOR_CH --> HR_APP
    SENSOR_CH --> OTHER

    PM --> ACTIVITY_CH --> AM
    AM -->|start / stop| UI
`}
/>

## Event System (Zbus)

ZSWatch uses Zephyr's **zbus** for event and measurement distribution. Modules publish typed structs to named channels; listeners run in the publisher's context, while subscribers can process messages asynchronously. Direct APIs express requests for sensor services, with each sensor module owning its configuration and recovery.

Key rules:
- **Listeners run in the publisher's context** (often a BLE or sensor thread with limited stack). Always use `k_work_submit()` for non-trivial processing.
- **Channels are typed**: each carries a specific struct (e.g., `struct accel_data_event`).
- **Decoupled**: publishers don't know who listens; listeners don't know who publishes.

### Channel Reference

| Channel | Data | Direction | Description |
|---------|------|-----------|-------------|
| `accel_data_chan` | Gesture/accel events | Sensor → Apps | IMU interrupt-driven events (tap, tilt, step) |
| `activity_state_data_chan` | Power state enum | Power Mgr → App Mgr | ACTIVE / INACTIVE / NOT_WORN_STATIONARY |
| `altitude_data_chan` | Altitude (m), calibration flag, floors up/down | Altimeter App → Apps | Barometric altitude derived from pressure_data_chan; calibration flag indicates whether altitude uses a network-calibrated reference |
| `battery_sample_data_chan` | mV, %, temp, charging | Sensor → Apps | Battery status updates |
| `ble_comm_data_chan` | Typed BLE payload | BLE → Apps | Notifications, music info, weather, time, etc. |
| `environment_data_chan` | Temp, humidity, pressure, IAQ | Sensor → Apps | Environmental sensor readings |
| `light_data_chan` | Lux value | Sensor → Apps | Ambient light level |
| `magnetometer_data_chan` | x/y/z components | Sensor → Apps | Magnetometer heading data |
| `music_control_data_chan` | Play/pause/next/prev | App → BLE | Music UI commands sent to phone |
| `pressure_data_chan` | Pressure (Pa), temperature (Celsius) | Sensor → Apps | Barometric pressure readings |
| `periodic_event_100ms_chan` | Tick | Timer → Subscribers | 100 ms periodic event |
| `periodic_event_1s_chan` | Tick | Timer → Subscribers | 1-second periodic event |
| `periodic_event_10s_chan` | Tick | Timer → Subscribers | 10-second periodic event |
| `step_count_chan` | Daily step total, reset reason, and optional closed-day sample | Step Counter → Consumers | Restored total and updates derived from raw cumulative IMU step events |
| `zsw_notification_mgr_chan` | Notification | Notif Mgr → Apps | New notification received |
| `zsw_notification_mgr_remove_chan` | Notification ID | Notif Mgr → Apps | Notification dismissed/removed |
| `voice_memo_event_chan` | Voice memo event | Recording Mgr → Apps | Voice memo recorded/deleted/list updated |

## Periodic Events

The system provides three shared periodic timer channels: **100 ms**, **1 s**, and **10 s**. These drive most recurring work: sensor polling, UI refresh, battery sampling, etc.

Periodic channels use a **lazy start/stop** mechanism: the timer only runs when at least one observer is registered. Apps subscribe when they start and unsubscribe when they stop, so idle apps don't waste power.

```c
// Subscribe to 1-second ticks (e.g., in app start_func)
zsw_periodic_chan_add_obs(&periodic_event_1s_chan, &my_listener);

// Unsubscribe (e.g., in app stop_func)
zsw_periodic_chan_rm_obs(&periodic_event_1s_chan, &my_listener);
```

Typical usage: a watchface subscribes to `periodic_event_1s_chan` to update the clock, and to `periodic_event_10s_chan` for refreshing weather or battery status.

## Sensor Data Flow

The sensor data pipeline is straightforward:

1. A **periodic event** (1 s or 10 s) fires
2. Sensor drivers **read hardware** and **publish** to their zbus channel
3. Apps/watchfaces that have **subscribed** receive the data in their listener callback
4. The listener schedules a **work item** to update the UI on the main thread

```
Periodic Timer → Sensor Driver → zbus channel → App Listener → k_work → UI Update
```

Sensor modules (IMU, magnetometer, pressure, environment, light) are abstracted behind simple APIs in `app/src/sensors/`. The IMU is an exception: it is primarily **interrupt-driven** (gestures, step events) rather than polled. The **Heart Rate (HR) driver** (`app/src/drivers/zsw_hr.c/h`) provides periodic or continuous heart rate measurements via callback, supporting modes for real-time biometric monitoring.

### Floor Counter

`app/src/sensors/zsw_floor_counter.c/h` owns pressure/step fusion and the episode
FSM, ending tracking after 30 seconds without steps. Events are queued for processing
on the system workqueue. Daily totals reset on date changes and are published on
`floor_count_chan`, independently of the Altimeter UI.

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> WAIT_BASELINE: WALK/RUN activity or new non-snapshot steps
    WAIT_BASELINE --> TRACKING: Valid pressure and known step count after 1.5 s settling
    WAIT_BASELINE --> WAIT_BASELINE: Step-count progress refreshes inactivity timeout
    TRACKING --> TRACKING: Step-count progress validates and commits height
    WAIT_BASELINE --> IDLE: 30 s without step-count progress
    TRACKING --> IDLE: 30 s without step-count progress

    IDLE: IDLE - Release floor-owned sensor requests
    WAIT_BASELINE: WAIT_BASELINE - Request fast pressure and one-second step snapshots
    TRACKING: TRACKING - Accumulate accepted height. one floor is 2.8 m
```

Daily reset clears totals and partial heights without changing the FSM state.

During tracking, the counter uses caller-owned requests through
`zsw_pressure_sensor_request_fast()` and `zsw_imu_request_step_snapshots()`.
These APIs are idempotent and asynchronous: success means accepted, not applied.
Each sensor aggregates requests and retries failed updates; releasing one request
does not cancel another caller's demand. Measurements still use zbus.

The pressure service owns these BMP581 configuration profiles:

| Setting | IDLE (`PROFILE_10S`) | FAST (`PROFILE_1S`) |
|---------|----------------------|---------------------|
| Power mode (`mode`) | NORMAL | NORMAL |
| Output data rate (`odr`) | 0.25 Hz | 10 Hz |
| Pressure oversampling (`osr_p`) | 4x | 4x |
| Temperature oversampling (`osr_t`) | 64x | 1x |
| Pressure IIR (`iir_p`) | 63 | 3 |
| Temperature IIR (`iir_t`) | 63 | Bypass |
| FIFO (`fifo_enabled`) | Disabled | Disabled |
| Publication interval (software) | 10 s | 1 s |

The IMU owns step/activity detection and one-second cumulative step snapshots.
Snapshots read the existing count, not additional steps, and cannot start an episode
by themselves.

The step counter service owns the daily total: it combines raw cumulative IMU
step events with the same-day total restored from Fitness history, and publishes
`RESTORED`, `UPDATE`, `RESET`, and `RESET_DAILY` events. Consumers read the
service channel rather than fetching step counts from the IMU. Fitness owns
persistence and restores the total before the service starts. Manual and nightly
resets are queued by the service on the system work queue; the nightly reset uses
a re-arming RTC alarm. Its event includes the last published total and the
alarm's scheduled calendar date, even if the reset runs after midnight. Fitness
saves that total as the day's final history sample. When opened, Fitness shows
today's step count and a snapshot of hourly intervals, including the current hour
when its starting checkpoint is available. The snapshot updates when Fitness is
reopened. Swipe horizontally to see the previous six calendar days and today's
count. Missing hourly checkpoints and days without samples are shown as unknown,
not zero. Resets are saved in Fitness history; hourly intervals crossing a reset
are shown as unknown because their full step count cannot be reconstructed.

The service also owns the daily step goal that Fitness, Tiles and the digital
watchfaces show. The goal starts at 5000 steps and changes only when the nightly
reset closes a fully tracked day:

| Day's steps | Next goal |
| --- | --- |
| Under 500 | Unchanged |
| At or above the goal | +5% |
| 80% of the goal up to the goal | Unchanged |
| Under 80% of the goal | −5% |

The result is rounded to the nearest 100 steps and limited to 3000–20000. A day
is fully tracked only when the previous nightly reset succeeded, the watch has
not rebooted since, and the counter has not been reset during the day. Otherwise,
and when a day was skipped, the goal stays the same. A close for the same or an
earlier date is ignored, for example after the clock moved back. The goal and its
close dates are saved in settings under `step/goal`. **Settings → General →
Reset step goal** (or `steps goal reset`) saves 5000 again and keeps the close
dates, so the next nightly reset still adapts it. "Reset step counter" only
zeros today's steps and leaves the goal as is. If the `step/goal` record can't be
read, the watch uses 5000 and doesn't overwrite the record by itself, so the
goal stays at 5000 until you reset the goal or do a factory reset.

The Altimeter retains calibration, altitude calculation, charts, and UI. It supplies
ambient temperature to the counter; sea-level calibration does not count as a climb.

Diagnostics: `steps`, `steps reset`, `steps goal`, `steps goal reset`, `floors`,
`event pressure <hPa>`, `event step <count> [snapshot]`, and `event step reset`. Test builds using
`boards/test_mode.conf` also enable `steps restore <steps> today` or
`steps restore <steps> <yyyy> <mm> <dd>` to exercise restore-date handling,
`steps test-daily-reset [<yyyy> <mm> <dd>]` to close a day, and
`steps goal test-set <goal>`, `steps goal test-save-fail on|off` and
`steps goal test-corrupt` to exercise goal storage.
Add `boards/step_debug.conf` for BMI270 IRQ diagnostics and tracking logs.

### Heart Rate Manager

The **HR Manager** (`app/src/managers/zsw_hr_manager.c/h`) orchestrates heart rate measurements with three configurable modes to balance power consumption and monitoring capabilities:

| Mode | Behavior | Use Case | Power |
|------|----------|----------|-------|
| **Off** | No automatic measurements; manual UI requests only | Power saving | ~0 µA |
| **Background** | Measures every 5 minutes while moving; stops after reading or 45-second timeout | Periodic monitoring | ~541 µA avg (on cycle) |
| **Continuous** | Continuous measurement while moving; stops when stationary | Real-time monitoring | Variable based on activity |

Key features:
- **Mode control**: `zsw_hr_manager_set_mode()` to switch between Off/Background/Continuous
- **Manual measurements**: `zsw_hr_manager_measure_now()` for on-demand readings
- **History tracking**: Up to 32 historical HR readings accessible via `zsw_hr_manager_get_history()`
- **State snapshot**: `zsw_hr_manager_get_snapshot()` provides current measurement status, latest sample, and next measurement time
- **Motion-aware**: Background mode respects accelerometer data to avoid unnecessary measurements when stationary

The HR app UI displays the current mode, status, latest reading, and historical trend via the HR Overview component.

## BLE Communication

ZSWatch supports two phone platforms through different BLE profiles:

| Platform | Protocol | Services |
|----------|----------|----------|
| **Android** | GadgetBridge JSON | Notifications, music, weather, time, calls, navigation, custom watchface backgrounds |
| **iOS** | Apple ANCS + AMS + CTS | Notifications (ANCS), media control (AMS), time (CTS) |

Incoming BLE data is parsed and published to `ble_comm_data_chan` with a **type field**. Consumers filter by type:

- **Notification Manager** - handles notification types, stores up to 10
- **Music app** - handles music info/state types
- **Watchface** - handles weather, time types, and custom background management
- **File transfers** - MCUmgr/SMP protocol for firmware updates, file upload/download, and watchface backgrounds

Outbound commands (e.g., music play/pause) flow in reverse: the app publishes to `music_control_data_chan`, and the BLE module picks it up and sends it to the phone.

After the MTU exchange, discovery, sensor streaming and SMP transfers request a 15 ms BLE connection interval while their short-interval reasons are active. When no reason is active, the watch requests the idle interval configured by `CONFIG_BT_PERIPHERAL_PREF_MIN_INT` and `CONFIG_BT_PERIPHERAL_PREF_MAX_INT` (currently 400–500 ms). Both modes use `CONFIG_BT_PERIPHERAL_PREF_LATENCY`. The central decides whether to accept these parameters.

:::tip Custom Watchface Backgrounds
Custom watchface backgrounds can be uploaded via BLE. See the [Watch Tools background guide](../getting-started/watch-tools.md#background) for instructions.
:::

## Audio System

### Audio Playback

The **Speaker Manager** (`zsw_speaker_manager`) provides audio playback through the DA7212 audio codec via I2S. It supports three playback modes:

- **Callback mode** (`ZSW_SPEAKER_SOURCE_CALLBACK`) - Real-time audio generation; a fill callback is invoked to produce interleaved stereo 16-bit PCM samples at 48 kHz
- **Buffer mode** (`ZSW_SPEAKER_SOURCE_BUFFER`) - Play a pre-loaded PCM buffer
- **File mode** (`ZSW_SPEAKER_SOURCE_FILE`) - Stream audio from a file (not yet implemented)

Key API functions:
- `zsw_speaker_manager_start()` - Start playback with a given configuration
- `zsw_speaker_manager_stop()` - Stop playback and shut down hardware
- `zsw_speaker_manager_is_playing()` - Query playback status

The speaker manager handles codec configuration, I2S setup, and runs a dedicated streaming thread to feed audio data to the hardware.

### Audio Recording

The **Recording Manager** (`zsw_recording_manager`) handles voice memo recording and storage. Audio is captured via the microphone driver, encoded using the **Opus codec** (`app/src/codec/`), and stored in the filesystem as `.opus` files.

The **SMP Manager** (`zsw_smp_manager`) provides MCUmgr file system access, allowing the companion app to download recorded voice memos from the watch using standard MCUmgr FS commands. The SMP service is always registered and only accepts encrypted (bonded) links. MCUmgr code, including callbacks it calls, must stay in internal flash so SMP works while XIP is off.

Key features:
- Opus audio codec for efficient compression
- Configurable microphone gain and sample rate
- File storage in `/lfs1/voice_memos/`
- BLE notification to companion app when new memo is available
- Companion app downloads via MCUmgr, transcribes, and classifies content

## Power Management

The power manager tracks user activity and drives the display and app lifecycle through three states:

```mermaid
stateDiagram-v2
    [*] --> ACTIVE
    ACTIVE --> INACTIVE : Idle timeout
    INACTIVE --> ACTIVE : Wrist gesture / button
    INACTIVE --> NOT_WORN_STATIONARY : Extended inactivity
    NOT_WORN_STATIONARY --> ACTIVE : Motion detected
    NOT_WORN_STATIONARY --> INACTIVE : Slight motion
```

| State | Display | Apps | Description |
|-------|---------|------|-------------|
| **ACTIVE** | On | `UI_VISIBLE` | User is interacting with the watch |
| **INACTIVE** | Off | `UI_HIDDEN` | Idle timeout elapsed; screen off to save power |
| **NOT_WORN_STATIONARY** | Off | `UI_HIDDEN` | Watch not being worn; deeper power saving |

State changes are published to `activity_state_data_chan`. The **App Manager** reacts by calling each app's `ui_unavailable_func` / `ui_available_func` callbacks, so apps can pause UI updates when the screen is off.

:::tip
Always guard UI updates with a state check:
```c
if (app.current_state == ZSW_APP_STATE_UI_VISIBLE) {
    // Safe to update LVGL objects
}
```
:::

---

For details on building apps that use this architecture, see the [Writing Apps](./writing_apps.md) guide.
