# FruitSnack

FruitSnack is an ESP32-S3 hotend controller: NTC100K sensing, 1 kHz LEDC heater PWM, closed-loop PID, thermal safety, a local web dashboard, a UART command console, and a WS2812 status LED.

The firmware is organized around a small, host-testable control core. The web UI is a Vite/TypeScript dashboard served from LittleFS.

## Hardware

### Supported boards

| Board | PlatformIO environment | Flash | PSRAM |
|---|---|---|---|
| ESP32-S3-DevKitC-1-N8R2 | `esp32s3_n8r2` (default) | 8 MB | 2 MB QSPI |
| ESP32-S3-DevKitC-1-N16R8 | `esp32s3_n16r8` | 16 MB | 8 MB OPI |

Both boards share the same pinout and the same 8 MB partition layout. The N16R8's upper 8 MB is intentionally unallocated for now. Flash the environment that matches the board.

| Function | Pin | Notes |
|---|---|---|
| NTC divider node | GPIO2 | 3V3 — 4.7 kΩ — GPIO2 — NTC — GND |
| Heater PWM | GPIO21 | MOSFET gate / PWM-rated SSR |
| UART console + telemetry | GPIO43 TX, GPIO44 RX | 921600 baud, 8N1 |
| USB CDC | native USB | logs and flashing |
| WS2812 status LED | GPIO48 | onboard ESP32-S3-DevKitC-1 RGB LED |

The 4.7 kΩ pull-up puts the NTC node above the ESP32-S3 calibrated ADC range at room temperature. The firmware reports `below-range` and treats the reading as an upper bound. This is expected with the current board. A 22 kΩ pull-up on a future revision would keep room temperature inside the calibrated range.

See [`docs/hardware.md`](docs/hardware.md) for the divider math, safety notes and LED patterns.

## Build and flash

Builds are pinned to pioarduino `55.03.313` (Arduino core 3.3.13, ESP-IDF 5.5.6, Xtensa GCC 14.4.0, esptool 5.6.0) for reproducibility.

The default environment is `esp32s3_n8r2`:

```bash
pio run
pio run -t upload
pio run -t uploadfs
```

For the N16R8, select its environment explicitly:

```bash
pio run -e esp32s3_n16r8
pio run -e esp32s3_n16r8 -t upload
pio run -e esp32s3_n16r8 -t uploadfs
```

Use the same environment for the firmware and filesystem uploads. `uploadfs` writes the built dashboard from `data/` into the LittleFS partition. For a fresh board, upload the firmware first, then the filesystem. The filesystem partition label is `storage`.

Build the dashboard after changing anything under `web/`:

```bash
cd web
npm install
npm run build
```

`npm run build` runs TypeScript checking and writes the compiled dashboard to `data/`.

### Local credentials

Never put WiFi credentials in tracked files. The normal path is to provision the device through the setup AP or console; settings are stored in NVS on the device.

For first-boot defaults on a local device, copy the example header and fill it in:

```bash
cp config/secrets.example.h config/secrets.h
```

`config/secrets.h` is git-ignored. The values are used only when the corresponding NVS setting is empty, so saved settings always win. To fall back to the header after saving credentials, run `wifi clear` and reboot. Run a clean build after creating or editing the header:

```bash
pio run -t clean
pio run
```

The header values are compiled into the firmware image. Do not distribute builds made with real credentials. Run `python tools/check_secrets.py` before committing; it rejects non-empty WiFi credentials and tracked secret files.

### Previewing the dashboard without hardware

The dashboard has a development-only mock controller with realistic telemetry, SSE updates and working controls:

```bash
cd web
npm install
npm run dev:mock
```

Open `http://localhost:5173/#dashboard`. The small **MOCK** control in the header switches between scenarios:

- `heating`, `setpoint`, `manual`, `off`, `cooling`
- `runaway`, `overtemp`, `sensor-open`, `pwm-failure`
- `stale` simulates losing the device link

You can also use a scenario directly in the URL, for example `http://localhost:5173/?scenario=runaway#dashboard`. Add `&mock=0` to hide the mock control for a clean visual capture. The mock runs entirely in the Vite dev server; it is not part of the LittleFS build and never reaches the device.

For a real controller, use `npm run dev` instead. It proxies `/api` to `http://fruitsnack.local`.

## Tests

```bash
pio test -e native
pio test -e native_sim
pio run -e esp32s3_n8r2
python tools/check_webui.py
python tools/check_secrets.py
```

Routine checks build only the default `esp32s3_n8r2` environment. Build `esp32s3_n16r8` only when flashing that board (see [Build and flash](#build-and-flash)).

The native environment tests the control core (thermistor conversion/filtering, safety and thermal-runaway latches, telemetry ring behavior, settings validation and UART frame bytes), the heater controller end-to-end against platform driver mocks, the console router's reply vocabulary and side effects against queue, WiFi and settings-store doubles, the WiFi boot fallback state machine against a host WiFi stack, the app composition root's task flow (commands to snapshots, the stale herald, the restart guard) against a captured-task host scheduler, the JSON contracts of the REST API, the status-LED policy against a host NeoPixel stub, and the PID transition semantics against the real QuickPID library. Only the hardware drivers are mocked; everything above them is the firmware's own code.

The `native_sim` environment regenerates the MATLAB replay captures (`tools/sim/out/sim_ascii.txt` and `sim_binary.bin`) through the real `lib/core` frame formatters and sanity-asserts them; see [MATLAB and Simulink](#matlab-and-simulink).

On Windows the native compiler must be on `PATH`; the MSYS2 UCRT64 toolchain is known to work:

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;" + $env:PATH
pio test -e native
```

## Network and UI

At boot the controller loads WiFi credentials from NVS. If none are stored — or if the stored network is unreachable for the first 60 seconds — it starts the open setup AP:

```text
SSID: FruitSnack-Setup
URL:  http://192.168.4.1/
```

Use the Console page to configure a network:

```text
wifi set <ssid> [password]
wifi status
wifi reconnect
wifi clear
```

The setup AP is open. After `wifi set`, the device leaves AP mode and joins the configured network, so the browser will disconnect; reconnect at the new address. The same exit applies to the boot fallback: if the AP started because the stored network was unreachable, `wifi reconnect` (or saving new credentials) tears it down and retries. After a station connection, mDNS publishes `http://<hostname>.local/` (default `fruitsnack.local`).

The dashboard has two views:

- **Dashboard** — large temperature readout, thermal rail, setpoint and mode controls, manual duty, always-visible heater-off action, fault strip, temperature history and telemetry.
- **Console** — live logs, command input, history, quick commands.

The **Advanced** drawer contains PID gains, safety limits, device information, raw state and reboot. PID gains can be applied live for tuning and saved to NVS separately; limit saves keep the active gains. Sensor calibration is set from the console (`config set offset` / `config set pullup`). The WS2812 mirrors the machine state physically; see the LED table in `docs/hardware.md`.

The API is REST for writes and Server-Sent Events for live state, samples and logs. There is no authentication; run the device on a trusted network. See [`docs/api.md`](docs/api.md) for the endpoint and payload reference.

## Safety

- The heater output is driven low before LEDC attach.
- Sensor short/open/range faults force the heater off and refuse heating modes.
- The over-temperature latch clears only after the temperature falls below the limit minus 5 °C.
- The **thermal-runaway supervisor** catches a heater demand with no temperature response:
  - PID: output ≥ 20 %, setpoint at least 5 °C above the reading, 60 s window, minimum 2 °C rise.
  - Manual: output ≥ 50 %, temperature below 100 °C, 300 s window, minimum 5 °C rise.
  - A trip latches until reboot and forces the heater off.
- Both firmware tasks are subscribed to the framework's task watchdog (5 s). If a task hangs, it panics with a backtrace on the console and reboots the device, which cuts the output; the LED and a one-second stale warning precede it. The gate pull-down is the final protection.

See [`docs/architecture.md`](docs/architecture.md) for the task and data-flow design.

## MATLAB and Simulink

The UART telemetry tap serves the MATLAB logger and the Simulink serial source. The tools under `matlab/` are kept in sync with the firmware formats — the 10 Hz stream cadence and the percent duty field — and both replay paths (ASCII and binary) can be checked on the host without hardware, as described in [`matlab/README.md`](matlab/README.md). The exact ASCII and binary formats are documented in [`docs/uart.md`](docs/uart.md).

## Repository layout

```text
config/         build-time configuration and the local credentials template
lib/core/       pure C++17 control algorithms and contracts
src/app/        composition root and command router
src/control/    QuickPID adapter and heater controller
src/platform/   ADC, PWM, NVS, WiFi, status LED policy/driver, UART and logging
src/net/        REST/SSE server and JSON serialization
web/            Vite/TypeScript dashboard source
data/           built dashboard, flashed to LittleFS
test/           native Unity test suites
tools/          web/secret checkers and the UART replay simulator
docs/           architecture, API, hardware and UART notes
matlab/         MATLAB/Simulink tooling for the UART tap (host-replay-checkable)
```

Version 1 of the firmware is preserved on the `v1-working` tag. `dev` is the previous working branch; `rewrite` is this implementation.

## Migrating from v1

Version 1 stored settings in `/config.json` on LittleFS. Version 2 stores them in NVS and does not read the old file. The NVS record carries its own schema version (currently 1), so a future format change can be detected. After flashing v2, configure WiFi through the setup AP or console and re-enter PID gains, calibration and limits. The old file is left untouched on the filesystem but is unused. Delete any remaining `data/config.json` from the repository working tree; it is git-ignored, may contain the old WiFi password, and is not part of the v2 dashboard.
