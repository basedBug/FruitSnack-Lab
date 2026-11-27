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
| NTC divider | GPIO2 | ADC1; 3V3 — 4.7 kΩ — GPIO2 — NTC — GND |
| Heater PWM | GPIO21 | 1 kHz, 8-bit LEDC; MOSFET gate or PWM-rated SSR |
| UART console/telemetry | GPIO43 TX, GPIO44 RX | 921600 baud, 8N1 |
| USB CDC | native USB | logs, flashing |
| WS2812 | GPIO48 | onboard RGB LED on the DevKitC-1 |

`PIN_NTC`, `PIN_HEATER_PWM` and `PIN_STATUS_LED` live in `src/app/config.h` and are compile-time overridable with `-D` build flags.

## NTC divider

The NTC is on the low side:

```text
3V3 --- 4.7 kΩ ---+--- GPIO2
                  |
                 NTC100K B3950
                  |
                 GND
```

With a 4.7 kΩ pull-up, room temperature sits near 3.15 V. The ESP32-S3 calibrated ADC is specified to about 2.9 V, so the raw converter rails at cold temperatures. The firmware clamps the node to 3.1 V, reports `below-range`, and treats the result as an upper bound (about 32 °C at the rail). This is a hardware limitation of the current board, not a firmware bug.

The `ntcPullupOhms` setting and `sensorOffsetC` calibration trim are available in the Advanced drawer and the `config set` console command. Changing the pull-up on a future board revision to 22 kΩ would keep room temperature inside the calibrated range.

An open NTC and a cold NTC both rail the ADC with the 4.7 kΩ divider. The thermal-runaway supervisor is the software protection for that case; a hardware thermal fuse is still recommended.

## Heater output

- 1 kHz LEDC, 8-bit resolution, GPIO21.
- The pin is driven low before `ledcAttach`.
- If LEDC attach fails, the output is permanently disabled and the state reports `pwm-failure`.
- A 1 kHz PWM SSR must be PWM-rated; a zero-cross SSR needs time-proportioning instead.
- Fit a gate pull-down and an independent thermal fuse in series with the heater.

## WS2812 status LED

The onboard WS2812 is driven at low brightness (32/255). Its state machine and driver live in `src/platform/status_led.cpp`; the I/O task supplies `StatusLed::Inputs`. The control task never touches the LED. Idle uses a breathing pattern so the LED is visibly on without being distracting. The boot white flash also serves as a self-test.

| Priority | Condition | Color | Pattern |
|---|---|---|---|
| 1 | Control loop stale | White | Fast blink |
| 2 | Thermal runaway | Red | 5 Hz fast blink |
| 2 | Over-temperature | Red / amber | Alternating 2 Hz |
| 2 | Sensor fault | Red | 2 Hz blink |
| 2 | PWM failure | Magenta | 1 Hz blink |
| 3 | Boot | White | Solid, first 600 ms |
| 4 | Command/API activity | Cyan | 200 ms decaying flash |
| 5 | Setup AP | Purple | Breathing |
| 5 | WiFi connecting | Amber | 1 Hz pulse |
| 6 | PID heating | Amber | Pulse, speed follows output |
| 6 | PID at setpoint | Green | Solid |
| 6 | Cooling | Cyan | Solid |
| 6 | Manual mode | Yellow | Solid |
| 7 | Idle, dashboard connected | Blue | Breathing |
| 7 | Idle, no dashboard client | Green | Breathing |

WiFi lost while running is an overlay: the thermal or idle color continues, with a 100 ms blue pulse every 3 s. Faults override boot, activity, network and thermal state. The stale pattern has the highest priority because it means the state snapshot is no longer updating. Activity overrides network and thermal state for 200 ms. Dashboard presence is the number of connected SSE clients.

If an external 5 V WS2812 strip is used later, add a 330 Ω series resistor, a 100 µF bulk capacitor, a common ground and a 3.3 V → 5 V level shifter.

## Safety limitations

- There is no task watchdog. If the control task hangs while the LEDC output is non-zero, the PWM peripheral can continue driving the gate. The status LED shows the stale pattern, but it does not cut the output. A hardware fuse and gate pull-down are the final protection.
- The 4.7 kΩ divider cannot distinguish an open NTC from a cold NTC. The thermal-runaway supervisor covers this in PID and Manual modes, but it is not a substitute for a hardware thermal fuse.
- The setup AP is open and the API has no authentication. Run the device on a trusted network.
