---
sidebar_position: 1
---

import Tabs from '@theme/Tabs';
import TabItem from '@theme/TabItem';

# Quick Start

This guide walks you through setting up your **ZSWatch** or **ZSWatch Development Kit (WatchDK)** for the first time, from powering on to having a fully working smartwatch UI with icons and images.

Pick your hardware below. The choice applies to every tab on this page.

<Tabs groupId="hardware" queryString>
  <TabItem value="zswatch" label="ZSWatch" default>

  <img src="/img/zswatch/zswatch_stand.jpg" alt="ZSWatch on a stand" width="400" />

  The watch form factor (`zswatch@1`). If you built the watch yourself, start with the [Assembly guide](./assembly.md).

  </TabItem>
  <TabItem value="watchdk" label="WatchDK">

  ![ZSWatch Development Kit (WatchDK)](../../blog/2025-12-05-dk-and-hr/watchdk.jpg)

  The development kit (`watchdk@1`). It ships assembled and tested, with the display and vibration motor connected.

  </TabItem>
</Tabs>

## Before You Start

<Tabs groupId="hardware" queryString>
  <TabItem value="zswatch" label="ZSWatch" default>

  Make sure the watch is fully assembled and the battery is connected. See the [Assembly guide](./assembly.md).

  </TabItem>
  <TabItem value="watchdk" label="WatchDK">

  :::warning Known Issues from Early Shipments
  - **Back button not working**: On some early DKs the RTC does not work reliably when powered from USB, which can cause the back button to stop responding. Latest firmware detects this at runtime and falls back automatically. See the [Battery & RTC Jumper](#battery--rtc-jumper) section for the required hardware config.
  - **Production test firmware still running (bootloader not flashed):** If your watch does not boot into the normal ZSWatch UI and appears to be running test firmware, the bootloader may not have been programmed during production. If this is the case you need to follow the debugger instructions below.
  - **Missing jumper:** Before starting, check that a jumper is present on the flash chip header (marked by the arrow tip in the image below). If it is missing, place a spare jumper there. If you do not have a spare, you can take the one from the vibration motor header. The vibration motor will stop working, but it is the least essential function.

    ![WatchDK jumper location](/img/watchdk_elecrow_jumper.png)
  :::

  </TabItem>
</Tabs>

**If you have any issue or question, reach out on [Discord](https://discord.gg/8XfNBmDfbY) (preferred) or email [mail@zswatch.dev](mailto:mail@zswatch.dev) and we will help you resolve it.**

## What You Need

<Tabs groupId="hardware" queryString>
  <TabItem value="zswatch" label="ZSWatch" default>

| Item | Required? | Notes |
|------|-----------|-------|
| **USB-C cable** | Yes | For charging and optional USB firmware updates |
| **ZSWatch** (assembled, battery connected) | Yes | See the [Assembly guide](./assembly.md) |
| **Debugger** + **ZSWatch Minimal Dock** or USB-C breakout board | Optional | Only needed to flash via SWD or read UART logs. See [Debugger Setup](#optional-debugger-setup) |

  </TabItem>
  <TabItem value="watchdk" label="WatchDK">

| Item | Required? | Notes |
|------|-----------|-------|
| **USB-C cable** | Yes | For power and optional USB firmware updates |
| **WatchDK** (with display & vibration motor connected) | Yes | Ships assembled and tested with display & motor pre-connected |
| **Debugger** (recommended: Nordic **nRF54L15 DK**, ~**$35**) | Strongly recommended | Needed if you want to develop the FW and flash via SWD instead of USB/BLE. A SEGGER J-Link works too, but is more expensive |
| **10-pin 1.27mm SWD cable** | Optional | Needed to connect the debugger to the WatchDK. Example cables: [Adafruit](https://www.adafruit.com/product/1675), [Amazon](https://www.amazon.com/Treedix-Ribbon-Connector-1-27mm-Connecting/dp/B09JK5HD3X) |
| **Battery** (LiPo) | Optional | The DK runs fine from USB power alone. See more at [Battery & RTC Jumper](#battery--rtc-jumper) section at the end |

  </TabItem>
</Tabs>

## Optional: Debugger Setup

<Tabs groupId="hardware" queryString>
  <TabItem value="zswatch" label="ZSWatch" default>

  The watch routes SWD, reset and UART out through its USB-C connector. To reach them, plug the watch into a small board that breaks out the USB-C pins:

  - **[ZSWatch Minimal Dock](https://github.com/ZSWatch/ZSWatch-Minimal-Dock-HW)** (recommended): has a standard 10-pin SWD header, a UART header, and provides the 1.8 V VTref the debugger needs. A second USB-C port passes USB through to your computer.
  - **Any USB-C breakout board** with a plug and all pins broken out (search for "USB-C test board" or "USB-C breakout"). Connect the pins from the pinout below to the debugger yourself, and give the debugger a **1.8 V VTref**.

  ![ZSWatch Minimal Dock](/img/minimal_dock.jpg)

  <details>
  <summary>USB-C pinout (only needed with a USB-C breakout board)</summary>

  | Signal | USB-C pins |
  |--------|------------|
  | SWDIO | A10, B10 |
  | SWDCLK | A11, B11 |
  | RESET | A8 (SBU1), B8 (SBU2) |
  | UART TX (logs from the watch) | A3, B3 |
  | USB D+ | A6, B6 |
  | USB D- | A7, B7 |
  | GND | A1, A12, B1, B12 |

  </details>

  For wiring the nRF54L15 DK and reading logs, see the **[Debugger Hardware Setup](../development/debugging.md#debugger-hardware-setup-nrf54l15-dk)** section in the Debugging guide.

  </TabItem>
  <TabItem value="watchdk" label="WatchDK">

  If you plan to develop firmware or flash via SWD, connect a Nordic **nRF54L15 DK** as a debugger. For full wiring details (SWD cable, GND, UART log pin connections, and RTT alternative), see the **[Debugger Hardware Setup](../development/debugging.md#debugger-hardware-setup-nrf54l15-dk)** section in the Debugging guide.

  </TabItem>
</Tabs>

## Step 1 - Power On

<Tabs groupId="hardware" queryString>
  <TabItem value="zswatch" label="ZSWatch" default>

  1. Connect the USB-C cable to charge the watch. It also starts if the battery is charged.
  2. The watch should boot into the ZSWatch UI.
  3. Try pressing the top right button to open the application picker.

  </TabItem>
  <TabItem value="watchdk" label="WatchDK">

  1. Connect the USB-C cable to the WatchDK.
  2. The watch should boot into the ZSWatch UI.
  3. Try pressing the top right button to open the application picker.

  :::warning Back button not responding?
  Some DKs have an RTC power issue that can cause the back button to stop working when no battery is connected. See the [Battery & RTC Jumper](#battery--rtc-jumper) section for the fix.
  :::

  </TabItem>
</Tabs>

:::info No icons yet?
The watch ships with firmware but **without image resources**. The UI will work, but icons and graphics will be missing until you upload them in [Step 3](#step-3---upload-image-resources).
:::

## Step 2 - Update Firmware

We recommend updating to the latest firmware as the first thing you do.

### Enable Updates on the Watch

The web updater enables **Bluetooth updates automatically** when connecting.
For your first connection to a computer, open **Settings → Bluetooth** on the
watch, enable **Pairable**, and accept pairing on the computer when connecting.

For **USB updates**, open **Apps → Update** on the watch and turn on **USB**.
Older firmware that does not support automatic Bluetooth setup may require
turning on **BLE** there manually.

### Choose Your Update Method

<Tabs>
  <TabItem value="web" label="Web Update (no debugger needed)" default>

  This method requires no extra hardware.

  1. Prepare USB or first-time Bluetooth pairing as described above.
  2. Go to [zswatch.dev/update](https://zswatch.dev/update).
  3. Follow the on-screen instructions to flash via USB or BLE.

  For details on firmware files and other update methods, see [Firmware Updates](../firmware/firmware_updates.md).

  </TabItem>
  <TabItem value="debugger" label="Debugger (SWD)">

  Use this method if you have a debugger connected and want to flash via SWD.

  See [Firmware Updates](../firmware/firmware_updates.md) for the full SWD flashing steps (pre-built firmware and building from source).

  </TabItem>
</Tabs>

## Step 3 - Upload Image Resources

Many icons and images in the ZSWatch UI are stored in external flash and are **not** included in the firmware binary itself. The image resources file (`lvgl_resources_raw.bin`) is included in the firmware download package. If you used **Update firmware + resources** in the web updater, these resources were uploaded together with the firmware and you can skip this step.

The **easiest method** is the web updater, no debugger required:

1. For USB, enable **USB** in **Apps → Update** on the watch. Bluetooth updates are enabled automatically by the web updater; for a first connection, enable **Pairable** in **Settings → Bluetooth**.
2. Go to [zswatch.dev/update](https://zswatch.dev/update).
3. Follow the on-screen instructions to upload image resources via USB or BLE.

See the full [Image Resources](../development/image_resources.md) guide for more details.


:::tip Alternatively with debugger
If you have a debugger connected, you can upload images from VS Code by pressing `Ctrl+Shift+P` and running the task **Upload Raw FS**, or from the terminal:
```bash
west upload_fs --type raw --ini_file app/boards/zswatch/zswatch/support/qspi_mx25u51245.ini
```
Or directly using `nrfjprog`
```bash
nrfjprog -f nrf53 \
  --program lvgl_resources_raw.hex \
  --qspisectorerase --verify --reset \
  --qspiini app/boards/zswatch/zswatch/support/qspi_mx25u51245.ini \
  --coprocessor CP_APPLICATION
```
The QSPI `.ini` file is the same for the ZSWatch and the WatchDK.
:::

## Step 4 - Connect Your Phone

To get notifications, music control, weather, and more on your watch, pair it with a companion app on your phone:

- **iOS**: Download the [ZSWatch Companion App](https://apps.apple.com/us/app/zswatch/id6759058602) from the App Store.
- **Android**: Download the [ZSWatch Companion App](https://play.google.com/store/apps/details?id=com.zswatch.app) from Google Play (invite required, DevKit buyers with a Google account email are already added; otherwise reach out on [Discord](https://discord.gg/8XfNBmDfbY) or email [mail@zswatch.dev](mailto:mail@zswatch.dev)). If you run into issues (especially with the background BLE connection), use [GadgetBridge](https://gadgetbridge.org/) instead.

See [Phone Setup](./phone_setup.md) for detailed pairing instructions.

## Step 5 - Done!

Your watch should now be running the latest firmware with all icons and images visible.

### Navigation Controls

The watch can be navigated using:

- **Four hardware buttons**:
  - The **top-right button** opens the app picker or selects the focused item. On watches with voice memos enabled, hold it for one second to record a memo and press again to stop.
  - The **top-left button** moves to the previous item.
  - The **bottom-left button** moves to the next item.
  - The **bottom-right button** goes back or exits the app.
  
- **Touchscreen**: Tap to interact, swipe to navigate between apps and watchfaces

- **Swipe gesture** (optional): Enable "Swipe up to go back" in **Settings → General** to use an upward swipe as an alternative to the back button. This is useful for navigating without physical buttons.

If you want to view logs or debug the firmware, see the **[Debugging guide](../development/debugging.md)**, including how to connect the nRF54L15 DK for UART logs or use RTT.

## Battery & RTC Jumper

:::note WatchDK only
This section only applies to the WatchDK. On the ZSWatch the RTC always runs from the battery.
:::

The board has a jumper that selects whether the real-time clock (RTC) is powered from USB (VSYS) or from a battery (VBAT). The two positions are shown below:

![Jumper configuration](/img/images-dk-battery-rtc.png)

On some DKs the RTC does not work reliably in the USB/VSYS position. We believe the pull-up resistors on the RTC level shifter are sized for battery voltage rather than 5V USB, which causes inconsistent behavior across boards. If the back button does not respond, this is likely the cause.

:::tip Runtime fallback included
Current firmware automatically detects whether the RTC is available at runtime and falls back gracefully. A single firmware binary works on all boards regardless of RTC status, **but the jumper has to be placed correctly**.
:::

### Without a Battery

If you do not have a battery and the RTC is not working (back button unresponsive), remove the RTC jumper entirely or move it to the VBAT side. The firmware will automatically disable RTC-dependent features and continue using the software clock.

What you lose without RTC:
- **Timer and Alarm app** is disabled entirely.
- **Time will not advance while powered off** and drift after a power cycle until synced from a phone.
- All other features work normally.

### With a Battery

Connect a battery and move the RTC power jumper to the **VBAT** position. This gives the RTC a stable power source and all features work as expected.

### Suggested Batteries

Search for `JST RC 3.7V 1S` batteries and pick a suitable reseller. Just make sure the connector matches the WatchDK 2-pin battery header:

![Battery connector example](/img/images-dk-battery.png)

:::note Battery percentage and time estimates
The firmware uses measurements from the nPM1300 and a **profiled battery model** to estimate charge level and remaining time. The Battery app shows **Full in** while charging and **Empty in** on battery power. A dash means the estimate is unavailable. After startup on battery or unplugging USB, allow at least a minute for the gauge to measure the discharge rate. When charging finishes, both times show a dash while USB stays connected.

The included profile is for the LD403533 cell. A different LiPo can give inaccurate percentage and time estimates. The measured voltage is independent of the profile. See [battery profiling in nRF Connect Power Manager](https://docs.nordicsemi.com/bundle/nrf-connect-npm/page/profiling_battery.html).
:::


## Next Steps

- **[Phone Setup](./phone_setup.md)** - pair your watch with the companion app or GadgetBridge
- **[Setting up the Development Toolchain](../development/toolchain.md)** - install VS Code, nRF Connect SDK, and build tools
- **[Compiling the Software](../development/compiling.md)** - build custom firmware from source
- **[Firmware Recovery](../firmware/firmware_recovery.md)** - if the watch becomes unresponsive
