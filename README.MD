<div align="center" markdown="1">
  <img src=".github/LilyGo_logo.png" alt="LilyGo logo" width="100"/>
</div>

<h1 align="center">T-BatV2</h1>

## **English | [中文](README_CN.MD)**

## Overview

- T-BatV2 is a multifunction power management board with two 21700 battery
  holders, USB PD, BMS protection, automatic solar MPPT tracking, a 5 V boost
  output, 5 A charging, and a fuel gauge. This repository provides a simple
  T-BatV2 usage example and related hardware documentation.

## 1️⃣ Examples preview

```text
examples
└─AXP517Power                         # AXP517 charger, ADC, MPPT, and IRQ test
  └─AXP517Power.ino
```

## 2️⃣ Quick Start

The supplied build targets an ESP32-S3 host with the example wiring below.
Match these pins to the host connected to T-BatV2:

| Function | GPIO |
| -------- | ---- |
| AXP517 SDA | 40 |
| AXP517 SCL | 41 |
| AXP517 PMIC IRQ | 42 |

If a board revision uses different pins, change `TBATV2_PMIC_SDA`,
`TBATV2_PMIC_SCL`, and `TBATV2_PMIC_IRQ` at the top of
`examples/AXP517Power/AXP517Power.ino`, or override them with PlatformIO build
flags. `PMIC_IRQ` is active low and must be connected to the AXP517 interrupt
output.

The example configures the following at startup:

1. AXP517 input VINDPM to `4700 mV`, as the first PMIC configuration write.
   This is the input voltage regulation threshold: AXP517 reduces the load
   and charging current when VBUS drops to this value. It does not clamp the
   external input voltage to 4.7 V. If this threshold is not configured, the
   charging indicator may remain lit and the VBUS ADC may still report a
   voltage after the USB-C adapter is disconnected.
2. Single-cell Li-ion charge voltage to `4200 mV`.
3. Fast charge current to `1024 mA`.
4. MPPT software enable.
5. Battery voltage/current, VBUS voltage/current, VSYS voltage, and die
   temperature ADC channels.
6. PWRON short/long press and edge interrupts, plus VBUS, battery, and charger
   fault/status interrupts.

#### PlatformIO

1. Install [Visual Studio Code](https://code.visualstudio.com/) and [Python](https://www.python.org/).
2. Install the `PlatformIO IDE` extension in Visual Studio Code.
3. Restart Visual Studio Code after the extension installation finishes.
4. Select `File` -> `Open Folder`, then open the `T-BatV2` directory.
5. The default environment uses an ESP32-S3 DevKitC-1 compatible target:

```ini
board = esp32-s3-devkitc-1
```

6. Click the check mark in the status bar to compile.
7. Connect the board via USB and click the upload arrow.
8. Open the serial monitor at `115200` baud.

Command-line build:

```bash
pio run -e t_batv2
```

#### Arduino IDE

1. Install [Arduino IDE](https://www.arduino.cc/en/software).
2. Install the ESP32 Arduino board package.
3. Open `examples/AXP517Power/AXP517Power.ino`.
4. Select the ESP32-S3 board variant that matches the target hardware.
5. Use the board defaults for flash/PSRAM. `Serial` uses UART0 by default;
   to monitor through native USB, enable `USB CDC On Boot` in the board
   options (PlatformIO: add `-DARDUINO_USB_CDC_ON_BOOT=1` to `build_flags`).
6. Connect the board and click Upload.

Expected startup output:

```text
=== T-BatV2 AXP517 power example ===
AXP517 I2C probe: OK
Input voltage limit: 4700 mV
MPPT: enabled
Charge voltage: 4200 mV
Charge current: 1024 mA
Waiting for PWRON button and PMIC events...
```

Every two seconds the serial monitor prints AXP517 status and ADC readings.
Pressing the T-BatV2 power button produces messages such as
`[IRQ] PWRON short press` or `[IRQ] PWRON long press`.

## 3️⃣ Notes

1. The AXP517 uses I2C address `0x34`.
2. The charging parameters in this example are intended for lithium-ion
   batteries with a full-charge voltage of 4.2 V per cell.
3. Set the input VINDPM to `4700 mV`. This is the input voltage regulation
   threshold: AXP517 reduces the load and charging current when VBUS drops
   to this value. It does not clamp the external input voltage to 4.7 V.
   If this threshold is not configured, the charging indicator may remain
   lit and the VBUS ADC may still report a voltage after the USB-C adapter
   is disconnected.
4. AXP517 ADC voltage values are reported in mV, current values in mA, and die
   temperature in degrees Celsius.
5. The battery TS protection input is disabled in this example so a floating
   TS pin cannot inhibit charging. Enable it in `configurePmic()` when an NTC
   is connected and configured.
6. If the I2C probe fails, check power, the three PMIC pins, and I2C pull-ups.

### Registers used by the example

| Address | Name | Purpose |
| ------- | ---- | ------- |
| `0x00`–`0x01` | BMU status | VBUS, battery, VINDPM, and charge state |
| `0x16` | Input voltage limit | VINDPM threshold |
| `0x19` | Module enable 1 | Buck and charger enable |
| `0x22` | MPPT configure | MPPT software enable/status |
| `0x62`, `0x64` | Charger settings | Fast current and charge voltage |
| `0x40`–`0x4B` | IRQ enable/status | Button and PMIC events |
| `0x90`–`0x9D` | ADC | Battery, VBUS, VSYS, current, and die temperature |

- For more register information, see the [datasheet](./datasheet/AXP517_Datasheet_V1.0_en.pdf).

## `4` Interface Description

| Silkscreen label | Connector type | Function |
| ---------------- | -------------- | -------- |
| SOL IN | Screw terminal | Solar panel voltage input |
| SOL IN | PH 2.0 mm connector | Solar panel voltage input |
| VMID | Screw terminal | Boost output |
| VSYS | Screw terminal | System power path voltage |
| BAT | Screw terminal | External battery connection, without BMS protection |
| 21700 battery holders | Battery holders | 21700 battery holders with BMS protection |
| Communication interface | SH 1.0 mm, 6-pin connector | Communication interface |
| Communication interface | 2.54 mm, 6-pin connector | Communication interface |

- The 21700 battery holders are connected in parallel to the AXP517. You can
  use either one or two cells. When using two cells, choose batteries of the
  same brand and model.
- Each battery holder has its own BMS chip with overcharge and
  overdischarge protection.
- The **BAT screw terminal** does not have a BMS chip. When connecting an
  external battery to the **BAT screw terminal**, remove the cells from the
  21700 battery holders, or use cells of the same brand and model as the
  external battery.

### DIP Switch

| Silkscreen label | Setting |
| ---------------- | ------- |
| MPPT | ON: enable MPPT; OFF: GPIO function |
| SOL/USB | Select either USB-C or solar input |

- Select either solar or USB input; only one input can be used at a time.
- To enable automatic solar MPPT tracking, set the MPPT DIP switch to the
  MPPT position and enable MPPT in software.
- The GPIO function is unavailable when MPPT is enabled.
