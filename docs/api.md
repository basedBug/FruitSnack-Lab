# API

Base URL: `http://<device>/`. All request and response bodies are JSON. There is no authentication.

## State

`GET /api/state`

```json
{
  "seq": 4123,
  "uptime": 206150,
  "mode": "pid",
  "phase": "heating",
  "fault": "none",
  "setpoint": 200.0,
  "temperature": 187.4,
  "output": 73.2,
  "heaterOn": true,
  "pwmReady": true,
  "maxTemperature": 250.0,
  "loopHz": 20,
  "pid": {
    "gains": { "kp": 8.0, "ki": 0.2, "kd": 40.0 },
    "terms": { "p": 100.8, "i": 2.1, "d": -29.7, "saturated": false }
  },
  "sensor": {
    "status": "ok",
    "valid": true,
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

`output` is the heater drive in percent. The raw LEDC count exists only in the UART telemetry frames (see [uart.md](uart.md)). All timestamps (`uptime`, `t`, `ts`) are milliseconds since boot. `mode` is the control mode you selected; `phase` is the thermal state derived from it. `temperature` includes the `sensorOffset` trim; `sensor.temperatureRaw` is the batch median before it. `sensor.status` is one of `ok`, `below-range`, `short`, `open`, `range`; the last three are faults, and `below-range` is a valid reading railed at the top of the ADC range. `fault` is one of `none`, `sensor-short`, `sensor-open`, `sensor-range`, `overtemp`, `runaway`, `pwm-failure`.

## Config

`GET /api/config`

```json
{
  "hostname": "fruitsnack",
  "wifiSsid": "workshop",
  "wifiConfigured": true,
  "setpoint": 200.0,
  "maxTemperature": 250.0,
  "outputLimit": 100.0,
  "sensorOffset": 0.0,
  "ntcPullupOhms": 4700.0,
  "kp": 8.0,
  "ki": 0.2,
  "kd": 40.0
}
```

The WiFi password is never returned. `kp`, `ki` and `kd` here are the persisted gains; `/api/state` reports the controller's live gains under `pid.gains`.

`POST /api/config` accepts any subset of the same numeric keys plus `hostname`, `wifiSsid` and `wifiPassword`. The merged settings are validated and stored in NVS. A WiFi credential change is applied by the I/O task and may drop the current connection. Gain keys (`kp`, `ki`, `kd`) are rejected here; use `POST /api/pid` to change gains.

## Writes

| Endpoint | Body | Notes |
|---|---|---|
| `POST /api/setpoint` | `{"value": 200}` | Clamped to `0..maxTemperature` |
| `POST /api/mode` | `{"mode": "off"}` | `off`, `pid`, `manual`; refuses heating while faulted |
| `POST /api/manual` | `{"duty": 50}` | 0–100 % |
| `POST /api/pid` | `{"kp": 8, "ki": 0.2, "kd": 40, "persist": false}` | Applies gains live; `persist: true` also writes them to NVS |
| `POST /api/console` | `{"command": "status"}` | Returns `{"ok":true,"text":"..."}` |
| `POST /api/reboot` | `{}` | Switches the heater off first, then restarts |

Errors use the HTTP status and `{"ok":false,"error":"..."}`.

`POST /api/pid` changes only the running PID by default. Use `"persist": true` or the console `save` command to keep the active gains across reboots. Saving safety limits or sensor calibration preserves applied-but-unsaved gains; it does not persist them.

## History

`GET /api/telemetry?since=<ms>&limit=<n>`

```json
{"samples":[{"t":206000,"temp":187.4,"sp":200.0,"out":73.2}]}
```

The device ring holds 1200 samples (300 s at 4 Hz). The HTTP response is capped at 400 samples. `since=0` returns the newest 400 samples (initial chart history); a non-zero `since` returns samples newer than that uptime. The UI fills the longer chart window from the SSE stream.

`GET /api/logs?since=<seq>`

```json
{"lines":[{"seq":812,"ts":205900,"level":"info","text":"mode: pid"}]}
```

At most 60 lines are returned.

## Device info

`GET /api/info` returns firmware, chip, SDK, heap, flash, PSRAM, LittleFS usage, uptime, network state and dashboard presence.

## SSE

`GET /api/events` (`text/event-stream`)

| Event | Data |
|---|---|
| `hello` | `{"fw":"FruitSnack","version":"2.0.0","protocol":1,"clients":1}` |
| `state` | the same object as `GET /api/state`, every 200 ms |
| `samples` | an array of sample objects, once per second |
| `log` | one log object, as new records arrive |

The browser uses `EventSource`, which reconnects automatically. On reconnect the UI fetches state, telemetry since its newest sample, logs since its newest sequence, and config.
