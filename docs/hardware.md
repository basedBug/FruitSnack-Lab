# Hardware

## Supported boards

| Board | PlatformIO environment | Flash | PSRAM |
|---|---|---|---|
| ESP32-S3-DevKitC-1-N8R2 | `esp32s3_n8r2` (default) | 8 MB | 2 MB QSPI |
| ESP32-S3-DevKitC-1-N16R8 | `esp32s3_n16r8` | 16 MB | 8 MB OPI |

Both DevKitC-1 variants use the same pin map. They are built separately because flash size and PSRAM mode are compile-time settings. Both use the shared 8 MB partition layout in `partitions.csv`; the N16R8's upper 8 MB is intentionally unallocated.

Keep USB CDC enabled on both boards. With USB CDC disabled, `Serial` maps to UART0 on GPIO43/44 and conflicts with the UART1 console/telemetry pins.

## Pin map

| Function | ESP32-S3 pin | Notes |
|---|---|---|
| NTC divider | GPIO1 | ADC1; 3V3 — 4.7 kΩ — GPIO1 — NTC — GND |
| Heater PWM | GPIO21 | 1 kHz, 8-bit LEDC; MOSFET gate or PWM-rated SSR |
| UART console/telemetry | GPIO43 TX, GPIO44 RX | 921600 baud, 8N1 |
| USB CDC | native USB | logs, flashing |
| WS2812 | GPIO48 | onboard RGB LED on the DevKitC-1 |

`PIN_NTC`, `PIN_HEATER_PWM` and `PIN_STATUS_LED` live in `config/config.h` and are compile-time overridable with `-D` build flags.

## NTC divider

The NTC is on the low side:

```text
3V3 --- 4.7 kΩ ---+--- GPIO1
                  |
                 NTC100K B3950
                  |
                 GND
```

With a 4.7 kΩ pull-up, room temperature sits near 3.15 V. The ESP32-S3 calibrated ADC is specified to about 2.9 V, so the raw converter rails at cold temperatures. The firmware clamps the node to 3.1 V, reports `below-range`, and treats the result as an upper bound (about 32 °C at the rail). This is a hardware limitation of the current board, not a firmware bug.

The `ntcPullupOhms` setting and `sensorOffsetC` calibration trim are set through the `config set` console command. Changing the pull-up on a future board revision to 22 kΩ would keep room temperature inside the calibrated range.

An open NTC and a cold NTC both rail the ADC with the 4.7 kΩ divider. The thermal-runaway supervisor is the software protection for that case.

The 4.7 kΩ pull-up must stay connected to the ADC pin when the thermistor is unplugged. If the pull-up is removed with the sensor, the pin floats and the ADC reports a plausible temperature instead of a fault - an undetectable sensor loss. With the pull-up in place, an unplugged thermistor rails the ADC and reports `sensor-open`.

## Heater output

- 1 kHz LEDC, 8-bit resolution, GPIO21.
- The pin is driven low before `ledcAttach`.
- If LEDC attach fails, the output is permanently disabled and the state reports `pwm-failure`.
- A 1 kHz PWM SSR must be PWM-rated; a zero-cross SSR needs time-proportioning instead.
- Fit a gate pull-down on the heater MOSFET gate: it is the final protection, and every reset-based cutoff acts through it.

## WS2812 status LED

The onboard WS2812 is driven at low brightness (32/255). Its state machine and driver live in `src/platform/status_led.cpp`; the I/O task supplies `StatusLed::Inputs`. The control task never touches the LED. The boot white flash also serves as a self-test. Every dynamic state is a breath at the same gentle floor; the tempo tracks urgency, boot is the only solid, and the LED never hard-blinks.

| Priority | Condition | Color | Pattern |
|---|---|---|---|
| 1 | Fault, or control loop stale | Red | Breath, ~1.2 s |
| 2 | Boot | White | Solid, first 600 ms |
| 3 | At setpoint (±1 °C) | Green | Breath, ~2.4 s |
| 4 | Heater driving (output > 0) | Amber | Breath, ~2 s |
| 5 | WiFi connecting | Blue | Breath, ~2 s |
| 6 | No network (setup AP or retrying) | Purple | Breath, ~1.6 s |
| 7 | Idle, network up | Cyan | Breath, ~3 s |

The ladder answers only "is anything wrong, is it doing something, is it ready, is the network up" - the dashboard and console carry the details. A stalled control loop shares the fault breath; `state.seq` in the API tells them apart. Startup reads: white boot flash, blue breath while connecting, then green (connected) or purple (still retrying, or the setup AP - no stored credentials, or a stored network unreachable for the first 30 seconds of boot). Idle is cyan - a cool color for a cool, dormant device - and the heater's life runs cyan → amber → green (idle, heating, at target).

If an external 5 V WS2812 strip is used later, add a 330 Ω series resistor, a 100 µF bulk capacitor, a common ground and a 3.3 V → 5 V level shifter.

## Safety limitations

- Both firmware tasks are subscribed to the task watchdog (5 s, `CONFIG_ESP_TASK_WDT_TIMEOUT_S`). A hung control task used to leave the LEDC output at its last duty with no supervision at all; now the hang is bounded to about 5 s plus the reboot gap before the gate pull-down takes over. The status LED and a one-second stale warning precede the reset. The gate pull-down is the final protection.
- The 4.7 kΩ divider cannot distinguish an open NTC from a cold NTC. The thermal-runaway supervisor covers this in PID and Manual modes; the gate pull-down is the final protection. A thermistor unplugged while its pull-up leaves with it would instead float the ADC input and read as a plausible temperature, so the pull-up must stay on the controller side of the removable connection.
- The setup AP is open and the API has no authentication. Run the device on a trusted network.

Faults are announced on the console and the log ring (dashboard console, `GET /api/logs`) as they trip and clear. Runaway and PWM failure announce once and latch until reboot; overtemp announces its trip and, later, its clear around the 5 °C hysteresis; sensor faults announce each transition. Because the sensor-fault kind is recomputed every cycle, one failing sensor can swap directly between short, open and range — the log then names the new fault without a clearing line for the old one.
