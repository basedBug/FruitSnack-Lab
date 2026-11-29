# UART contract

The UART tap serves the MATLAB logger and Simulink serial source; those tools are kept in sync with these formats.

UART1 is on GPIO43 (TX) / GPIO44 (RX), 921600 baud, 8N1.

## ASCII mode (default)

Every 100 ms:

```text
184250,203.84,205.00,73.17
```

| Column | Meaning |
|---|---|
| `ms` | `millis()` since boot |
| `temp_c` | filtered hotend temperature |
| `setpoint_c` | target temperature |
| `duty` | commanded heater output in percent (0–100), the same value as `control.output` in the REST state |

Lines are emitted only when the console input line is empty. Console logs share the same UART; the MATLAB reader ignores anything that is not exactly four comma-separated numbers.

## Binary mode

Send `STX` (`0x02`) to switch to binary telemetry. Send `ETX` (`0x03`) to return to ASCII.

Each frame is 18 bytes:

```text
0xAA 0x55
float32 uptime_seconds
float32 temperature_c
float32 setpoint_c
float32 duty (percent, 0-100)
```

The floats are little-endian, matching the ESP32-S3 and the MATLAB/Simulink `typecast` readers. While binary mode is active, firmware log text is suppressed on the UART so it cannot corrupt frames. The console ignores all other input until `ETX`.

## Console

The console is line-oriented. Commands are the same ones exposed by the web Console page; see the help text or `README.md`. The prompt is `fruitsnack> `.

The UART service sends ASCII telemetry only when no partial command is being typed. In binary mode it sends frames regardless of console input.
