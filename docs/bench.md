# Bench validation

Dated record of what has been verified on real hardware, at which commits, so
future changes can be re-checked against it. This is an execution ledger, not a
reference manual — the contracts live in [hardware.md](hardware.md),
[api.md](api.md) and [uart.md](uart.md). Every entry states the property being
proven (why the check exists), then the observed result.

## Session 2026-11-29

| | |
|---|---|
| Board | ESP32-S3-DevKitC-1, `esp32s3_n8r2` build |
| Commits | `f21314c` (NTC divider on GPIO1), reflashed with `0c5979d` for the boot-fallback retest |
| Wiring | NTC on GPIO1 — discrete thermistor, 4.7 kΩ and cap, pull-up on the controller side of the removable connection; heater GPIO21; WS2812 GPIO48; UART TX43/RX44 through the CH343 bridge (COM9 on the bench host); native USB (COM8) console |
| Host | PlatformIO with the pinned pioarduino platform, MATLAB R2022a on Windows |
| Network | "the station network" (name withheld), open setup AP as documented |

## Phase A — remote contracts, no heating

Point of the phase: prove the JSON contract, the write doors and the
persistence story behave on the wire, before any heat is involved.

| Check | Point | Result |
|---|---|---|
| Grouped state and config | The dashboard consumes grouped payloads — the live device must speak exactly that shape | Matches the documented examples |
| Gain doors | Exactly one write path for gains and one for calibration — ambiguity here would fork persistence | `POST /api/config` with `{"kp":5}` and with `{"pid":{...}}` → 400 "use POST /api/pid to change gains"; `{"sensor":{"offset":1}}` → 400 "sensor calibration is set from the console" |
| Gain round-trip with 6 decimals | The API applies gains live and saves them separately — both paths must agree to float precision across a reboot (the historical 4-decimal divergence) | `ki = 0.000123` saved via `POST /api/pid` with `persist`; `state.pid.gains.ki` and `config.pid.ki` both `0.000123` after reboot |
| Output limit round-trip | A stored limit must be the limit that runs — no silent rejection | `{"control":{"outputLimit":0}}` stored and reported 0, restored 100 |
| SSE cadence | The dashboard relies on the fixed push rates — verify the tick split | With `Accept: text/event-stream`: HTTP 200, `hello` frame, then state ~10 Hz and samples ~2 Hz over a quiet window |
| Telemetry ring | The 10 Hz record is the chart's source — verify spacing | Samples `{t,temp,sp,out}` at exactly 100 ms deltas |
| Reboot and persistence | Settings must survive a power loss, and the device must come back safe | Reboot reply `{"ok":true,"text":"rebooting"}`; fresh boot: mode off, fault none, gains `8 / 0.2 / 40`, limit 100, log ring shows "settings restored from NVS" |
| Log vocabulary | stale words from earlier revisions would mislead anyone reading the ring | Current vocabulary only; mode transitions announced as `mode: pid`, `mode: off` |

## Phase B — supervised heating

Point of the phase: prove the closed loop, the live-tuning paths and the
safety limit on real heat — the controller is only as trustworthy as its
behavior under load.

| Check | Point | Result |
|---|---|---|
| Heat-up at full drive | Closed loop must drive hard and hand over at the right moment | 35.6 → 119.2 °C in ~47 s (~1.8 °C/s), phase `heating` → `at-setpoint` at ±1 °C, zero faults |
| Overshoot and hold | The tuning must settle, not oscillate away | Peak 124.66 °C, settled ~123.8 ±0.5 |
| Mid-hold `maxTemperature` 250 → 240 | Editing a limit must not disturb the integrator (bumpless apply) | No sustained dip; output average picked up smoothly, temperature held |
| Gain nudge `ki 0.2 → 0.25` (not saved) | Retuning must keep the output continuous (bumpless gains) | Reply "pid gains applied (not saved)", output continuous, live gains `8 / 0.25 / 40` |
| `outputLimit = 0` mid-hold | The limit must actually cut the drive, immediately | Output pinned 0.0, heater off, every sample; restored after |
| Manual 40 % | Open-loop duty must be exact percent and must not switch mode by itself | Output exactly 40.0 %, heater on, temperature falling 119 → 111 °C; setting duty while in PID does not change mode |
| Off | Off must be total | Output 0, heater off |

## Phase C — physical extremes

Point of the phase: exercise the paths that only exist for bad days — fault
detection, runaway supervision, task death, and an unreachable network.

| Check | Point | Result |
|---|---|---|
| Gate pull-down (DMM) | Every reset-based protection acts through the gate pull-down — prove it is real and that the drive follows | Fresh boot: gate–source 0 V; manual 20 %: 0.64 V average (≈0.66 V expected for 20 % of 3.3 V) |
| Sensor fault announcements | Each fault must trip and clear with the documented vocabulary | GND jumper → `warn fault: sensor-short`, release → `info fault cleared: sensor-short`; 3V3 jumper → sensor-open path; both directions observed |
| Runaway latch | Sustained demand with no temperature rise must latch within the window and refuse further heating | Block heated to ~120 °C first, heater power cut, setpoint 200: steady 100 % drive, flat temperature, `warn fault: runaway` at 61.7 s; `mode pid`/`mode manual` → 400 "mode refused: runaway"; `mode off` allowed; reboot cleared the latch |
| Task watchdog (stall injection) | A hung control task must not leave the LEDC at its last duty — the loop-death path must end in a reset, bounded | Throwaway local build with a console command that spins the control task (never committed): `warn control: snapshot stalled` at 1.23 s, API dropped at 6.12 s (5 s watchdog + panic/reboot overhead), fresh boot mode off |
| Boot fallback and AP mDNS | An unreachable network must never brick the controller, and the AP must be reachable by name, not by memorized IP | Bad SSID -> power-cycle -> ~30 s blue breath -> purple takeover as `FruitSnack-Setup`; joining it, `fruitsnack.local` resolved and served the dashboard; credentials restored from the AP console, device rejoined the station network |

## Phase D — MATLAB live serial

Point of the phase: the UART tap is a frozen external contract — prove the
real scripts consume it unchanged at the new rate.

| Check | Point | Result |
|---|---|---|
| Live capture on the CH343 bridge | The 10 Hz ASCII frames must stream and parse as documented | `fruitsnack_log("COM9", "Duration", 30)`: 326 rows at ~10 Hz, `ms,temp,sp,duty` with duty in percent |
| Duty column meaning | The frame speaks percent (0–100), same value as `control.output` | Duty 0 at fresh boot (mode off), 30 at t = 16.9 s after manual 30 %; temperature 35 → 42.7 °C under that drive |
| Saved artifacts | The capture must be analyzable later | `.csv` with header; `.mat` with `meta` = serial, COM9, 921600, `sample_period_ms` 100, `duty_units` "percent 0-100", time in seconds |
| Port-open reset | Opening the bridge resets the controller — the capture workflow must account for it, not fight it | First frame after open carries ~129 ms uptime; capture starts in mode off and streaming begins after boot (see matlab/README.md) |

## Known observations

- **Hold oscillation with `kd = 40`.** At 20 Hz the derivative term is
  `800 × ΔT` per °C of measurement noise, so the output swings 0 ↔ 100 while
  the temperature holds within ±0.5 °C. This is tuning behavior, not a logic
  defect; a calmer hold wants a lower `kd` or a stronger filter.
- **Divider boundary noise near 32.6 °C.** The 4.7 kΩ divider rails the ADC at
  room temperature (documented below-range upper bound). Readings flip between
  railed and real values across that boundary, which the derivative term turns
  into output swings. This is why the runaway test must start with the block
  hot: a steady drive is required for the 60 s arming window to complete.
- **A floating sensor reads as a plausible temperature.** If the 4.7 kΩ
  pull-up leaves the ADC pin with the removable connection, an unplugged
  sensor floats and the ADC reports a believable resistance instead of a
  fault. The pull-up must stay on the controller side of the removable
  connection — see the wiring requirement in [hardware.md](hardware.md).
- **Opening the UART bridge resets the controller.** The CH343 DTR/RTS lines
  drive the ESP32-S3 auto-reset circuit, and MATLAB's `serialport` exposes no
  control over them. The capture workflow (start the logger, wait for boot,
  then re-enable the mode) is documented in
  [matlab/README.md](../matlab/README.md).
- **A stuck-on drive is not detectable in software.** Accepted by ruling: no
  fuse, no detector; the visible signature is an overtemp latch while the
  temperature keeps climbing. See the safety section of
  [hardware.md](hardware.md).

## Reproducing

1. Flash the current build (`pio run -e esp32s3_n8r2 -t upload`; on Windows,
   `chcp 65001` with `PYTHONIOENCODING=utf-8` avoids esptool's Unicode echo
   crash).
2. Phases A and B: drive the device through the dashboard or the API; the
   tables above state the expected values.
3. Phase C: the sensor checks need a jumper to GND or 3V3; the runaway test
   needs the block hot and the heater power disconnected; the watchdog test
   needs a throwaway build with a stall command that is never committed.
4. Phase D: `fruitsnack_log("COM9", "Duration", 30)` with the bridge attached,
   then set a mode after the reboot completes.
