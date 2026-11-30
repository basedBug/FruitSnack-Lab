# Architecture

## Layers

```text
web/                     browser dashboard
  api.ts / sse.ts        REST + Server-Sent Events client
  views/                 Dashboard, Console and Advanced
  components/            chart, thermal rail, toasts
  mock/                  development-only API simulator (not built into LittleFS)
        |
        | HTTP + SSE
        v
src/net/                 AsyncWebServer, REST routes, SSE, JSON
src/app/                 composition root, command router, task creation
src/control/             heater controller, QuickPID adapter
src/platform/            ADC, LEDC, NVS, WiFi, UART, status LED policy/driver, logging
src/core/ (lib/core)     pure types and algorithms
```

`lib/core` has no Arduino dependency. It contains the command contract, thermistor math, safety supervisor, telemetry ring, UART frame formatting and settings validation. The status-LED state machine lives in `src/platform/status_led.cpp` and is native-tested against a host NeoPixel stub. `src/platform` is the only layer that touches hardware or ESP-IDF services. `src/net` depends on the core types and platform services; the core never depends on the network layer.

## Tasks

| Task | Core | Priority | Period | Responsibility |
|---|---|---|---|---|
| `control` | 1 | 3 | 50 ms | NTC acquisition, safety, PID/manual output, telemetry, state snapshot |
| `io` | 0 | 2 | 10 ms | UART console/telemetry, WS2812, log drain, SSE pushes, NVS debounce, WiFi loop |
| AsyncTCP | 1 | 10 | event-driven | HTTP routes and SSE client handling |

The control task is the only writer of control state. It publishes a complete `core::State` snapshot through a one-slot FreeRTOS queue using `xQueueOverwrite`. Readers use `xQueuePeek`; there are no getter locks and no `last_known_*` fallbacks.

Commands from the web and console go through a separate `Command` queue. The control task drains it at the start of each cycle. Commands are small tagged values: mode, setpoint, manual duty, gains, full settings, clear telemetry.

The telemetry ring is a fixed 1200-sample buffer (120 s at 10 Hz). A short `portMUX` critical section protects it; the ring itself is a pure core class.

## Boot sequence

1. USB CDC, UART1 at 921600 baud, logger.
2. Mount NVS settings namespace and load the versioned settings blob.
3. Apply compile-time WiFi/hostname defaults from the optional, git-ignored `config/secrets.h` when nothing is stored.
4. Create command and state queues.
5. Initialize the NTC ADC, LEDC heater, PID, telemetry ring, status LED and WiFi.
6. Start the HTTP/SSE server and mount LittleFS for the dashboard.
7. Start the control and I/O tasks.

The heater pin is driven low before LEDC attach. The initial mode is always `off`.

If the stored network stays unreachable for the first 30 seconds after boot, the WiFi service takes over with the setup AP (published on mDNS as `fruitsnack.local` as well) so the controller stays usable; `wifi reconnect` or new credentials tear it down and retry.

## Control cycle

1. Drain command queue.
2. Sample the NTC five times; convert each sample, reject outliers, take the median, apply the EMA and calibration offset.
3. Evaluate safety in order: runaway latch, over-temperature latch, sensor fault, PWM readiness.
4. If a fault is active, force output 0, reset the PID and enter `fault`.
5. Otherwise run the selected mode:
   - `off`: output 0.
   - `pid`: QuickPID, output limited by `outputLimit`.
   - `manual`: open-loop duty.
6. Apply LEDC duty, derive `heating` / `at-setpoint` / `cooling`, and publish a snapshot.
7. Push a telemetry sample every 100 ms.

`state.seq` increments once per control cycle. The I/O task uses it to detect a stalled control loop, to fold the LED into the red fault breath and to log a stale warning; both firmware tasks are subscribed to the framework's 5 s task watchdog, so a hung task panics, reboots the device and cuts the output.

## Safety supervisor

`core::Safety` owns the latches and is evaluated every cycle:

- **Sensor short/open/range** — immediate fault, heater off, heating modes refused.
- **Over-temperature** — latches above `maxTemperature`; clears only 5 °C below the limit.
- **Thermal runaway** — detects a sustained heating demand with no temperature response:
  - PID: output ≥ 20 %, `setpoint - temperature ≥ 5 °C`, 60 s window, minimum 2 °C rise.
  - Manual: output ≥ 50 %, temperature below 100 °C, 300 s window, minimum 5 °C rise.
  - A trip latches until reboot.

The supervisor is intentionally conservative. If a real hotend has a very slow thermal response, tune the constants in `lib/core/include/core/constants.h` and re-run the native safety tests.

## Web data flow

- `GET /api/state` returns the latest snapshot with WiFi/heap diagnostics filled in.
- `GET /api/telemetry?since=` copies samples from the ring.
- `GET /api/logs?since=` copies log records from the logger ring.
- `GET /api/events` is an SSE stream of `hello`, `state`, `samples` and `log` events.
- Writes are normal REST POSTs. The web API converts them into console commands or a full settings apply, so there is one write path.
- `/api/config` stores the versioned settings blob in NVS. There is no `config.json` on LittleFS.

The I/O task is the only SSE producer. The control task never calls into the web server. The logger is a ring buffer; the I/O task drains it and sends new records.

## Settings

`SettingsStore` uses the Arduino `Preferences` NVS API under the `fruitsnack` namespace and a single `settings` blob. The blob begins with a version field. Missing or invalid data falls back to `core::defaultSettings()`. Changes are debounced by 2 s before writing; `save` forces an immediate write. PID gains are applied to the running controller without touching NVS until an explicit `persist` gains save or the console `save` command.

Persisted values: hostname, WiFi credentials, setpoint, max temperature, output limit, sensor offset, NTC pull-up and PID gains. Mode is not persisted; the device boots off.

## Status LED

`StatusLed::update` maps the control state, WiFi state and boot flag to a color and pattern; the same class writes it through Adafruit NeoPixel. The vocabulary is deliberately small — fault, at-setpoint, driving, network status, idle — and every dynamic state is a breath whose tempo tracks urgency; only boot is solid. The LED is updated by the I/O task, never by the control task. The color table is in `docs/hardware.md`.

## UART tap

`platform::UartService` handles the UART console and the MATLAB/Simulink telemetry tap. It switches between ASCII telemetry and packed binary frames on `STX`/`ETX`. The frame formatting lives in `lib/core` and is byte-tested natively. See `docs/uart.md`.
