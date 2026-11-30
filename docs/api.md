# API

Base URL: `http://<device>/`. All request and response bodies are JSON. There is no authentication.

## State

`GET /api/state`

```json
{
  "seq": 4123,
  "uptime": 206150,
  "control": {
    "mode": "pid",
    "phase": "heating",
    "fault": "none",
    "setpoint": 200.0,
    "output": 73.2,
    "heaterOn": true,
    "pwmReady": true,
    "maxTemperature": 250.0,
    "loopHz": 20
  },
  "pid": {
    "gains": { "kp": 8.0, "ki": 0.2, "kd": 40.0 },
    "terms": { "p": 100.8, "i": 2.1, "d": -29.7, "saturated": false }
  },
  "sensor": {
    "status": "ok",
    "valid": true,
    "temperature": 187.4,
    "temperatureRaw": 187.1,
    "adcMv": 985.0,
    "adcCounts": 1222,
    "resistance": 2000.0
  },
  "system": {
    "freeHeap": 182000,
    "minFreeHeap": 170000,
    "heapFragmentation": 3,
    "wifi": "connected",
    "rssi": -54,
    "ip": "192.168.1.42",
    "hostname": "fruitsnack"
  }
}
```

`control.output` is the heater drive in percent. The UART telemetry frames report the same value in their `duty` field; the raw LEDC count never leaves the driver. All timestamps (`uptime`, `t`, `ts`) are milliseconds since boot. `control.mode` is the control mode you selected; `control.phase` is the thermal state derived from it. `sensor.temperature` includes the `sensor.offset` trim; `sensor.temperatureRaw` is the batch median before it. `sensor.status` is one of `ok`, `below-range`, `short`, `open`, `range`; the last three are faults, and `below-range` is a valid reading railed at the top of the ADC range. `control.fault` is one of `none`, `sensor-short`, `sensor-open`, `sensor-range`, `overtemp`, `runaway`, `pwm-failure`. `system.wifi` is one of `connected`, `connecting`, `disconnected`, `ap`; `ap` means the setup AP is being served at `192.168.4.1` (also reachable as `fruitsnack.local`) - no credentials are stored, or the stored network was unreachable for the first 30 seconds after boot.

## Config

`GET /api/config`

```json
{
  "hostname": "fruitsnack",
  "wifi": { "ssid": "workshop", "configured": true },
  "control": {
    "setpoint": 200.0,
    "maxTemperature": 250.0,
    "outputLimit": 100.0
  },
  "pid": { "kp": 8.0, "ki": 0.2, "kd": 40.0 },
  "sensor": { "offset": 0.0, "pullupOhms": 4700.0 }
}
```

The WiFi password is never returned. `pid` holds the persisted gains; `GET /api/state` reports the controller's live gains under `pid.gains`. `control.setpoint` here is the boot default; the live setpoint is in `control` of `GET /api/state`.

`POST /api/config` accepts any subset of the same document: `hostname`, `wifi.ssid`, `wifi.password`, and any of the `control` numbers. The merged settings are validated and stored in NVS. A WiFi credential change is applied by the I/O task and may drop the current connection. The `pid` group and flat gain keys (`kp`, `ki`, `kd`) are rejected here; use `POST /api/pid` to change gains. The `sensor` group is rejected too — sensor calibration is set from the console (`config set offset` / `config set pullup`).

## Writes

| Endpoint | Body | Notes |
|---|---|---|
| `POST /api/setpoint` | `{"value": 200}` | Clamped to `0..maxTemperature` |
| `POST /api/mode` | `{"mode": "off"}` | `off`, `pid`, `manual`; refuses heating while faulted |
| `POST /api/manual` | `{"duty": 50}` | 0–100 % |
| `POST /api/pid` | `{"kp": 8, "ki": 0.2, "kd": 40, "persist": false}` | Applies gains live; `persist: true` also writes them to NVS |
| `POST /api/console` | `{"command": "status"}` | Returns `{"ok":true,"text":"..."}` |
| `POST /api/reboot` | `{}` | Restarts the controller after a 400 ms grace so the reply can flush; the reset itself cuts the heater via the gate pull-down |

Errors use the HTTP status and `{"ok":false,"error":"..."}`.

`POST /api/pid` changes only the running PID by default. Use `"persist": true` or the console `save` command to keep the active gains across reboots. Saving safety limits preserves applied-but-unsaved gains; it does not persist them.

## History

`GET /api/telemetry?since=<ms>&limit=<n>`

```json
{"samples":[{"t":206000,"temp":187.4,"sp":200.0,"out":73.2}]}
```

The device ring holds 1200 samples (120 s at 10 Hz). The HTTP response is capped at 600 samples. `since=0` returns the newest 600 samples (initial chart history); a non-zero `since` returns samples newer than that uptime. The UI fills the longer chart window from the SSE stream. The UART telemetry stream for MATLAB shares the same 10 Hz cadence (`kTelemetryPeriodMs`).

`GET /api/logs?since=<seq>`

```json
{"lines":[{"seq":812,"ts":205900,"level":"info","text":"mode: pid"}]}
```

At most 60 lines are returned.

## Device info

`GET /api/info` groups its fields by concern; `uptime` stays at the top level.

```json
{
  "uptime": 228900,
  "device": { "firmware": "FruitSnack", "version": "2.0.0", "chip": "ESP32-S3", "sdk": "v5.5.6", "core": "3.3.13" },
  "memory": { "heapSize": 327680, "freeHeap": 181574, "minFreeHeap": 170048, "psramSize": 2097152 },
  "storage": { "flashSize": 8388608, "dashboard": true, "littlefsTotal": 2031616, "littlefsUsed": 292377 },
  "network": { "wifi": "connected", "rssi": -52, "ip": "192.168.1.42", "hostname": "fruitsnack" }
}
```

## SSE

`GET /api/events` (`text/event-stream`)

| Event | Data |
|---|---|
| `hello` | `{"fw":"FruitSnack","version":"2.0.0","protocol":1,"clients":1}` |
| `state` | the same object as `GET /api/state`, every 100 ms |
| `samples` | an array of sample objects, twice per second |
| `log` | one log object, as new records arrive |

The browser uses `EventSource`, which reconnects automatically. On reconnect the UI fetches state, telemetry since its newest sample, logs since its newest sequence, and config.
