import type { IncomingMessage, ServerResponse } from 'node:http';
import type { Plugin, ViteDevServer } from 'vite';

import type { Config, ConfigPatch, Info, LogEntry, Mode, Sample, SensorConfig, State } from '../src/types';

type Scenario =
  | 'heating'
  | 'setpoint'
  | 'manual'
  | 'off'
  | 'cooling'
  | 'runaway'
  | 'overtemp'
  | 'sensor-open'
  | 'pwm-failure'
  | 'stale';

const SCENARIOS: Scenario[] = [
  'heating',
  'setpoint',
  'manual',
  'off',
  'cooling',
  'runaway',
  'overtemp',
  'sensor-open',
  'pwm-failure',
  'stale',
];

const SCENARIO_LABELS: Record<Scenario, string> = {
  heating: 'Heating',
  setpoint: 'At setpoint',
  manual: 'Manual 42%',
  off: 'Off',
  cooling: 'Cooling',
  runaway: 'Runaway fault',
  overtemp: 'Overtemp fault',
  'sensor-open': 'Sensor open',
  'pwm-failure': 'PWM failure',
  stale: 'Stale link',
};

const TICK_MS = 100;
const HISTORY_MS = 60_000;
const MAX_SAMPLES = 2_400;
const MAX_LOGS = 120;

function isScenario(value: string | null): value is Scenario {
  return value !== null && (SCENARIOS as string[]).includes(value);
}

function round(value: number, digits = 1): number {
  const factor = 10 ** digits;
  return Math.round(value * factor) / factor;
}

function clamp(value: number, low: number, high: number): number {
  return Math.min(high, Math.max(low, value));
}

function json(res: ServerResponse, status: number, payload: unknown): void {
  const body = JSON.stringify(payload);
  res.statusCode = status;
  res.setHeader('Content-Type', 'application/json; charset=utf-8');
  res.setHeader('Cache-Control', 'no-store');
  res.setHeader('Content-Length', Buffer.byteLength(body));
  res.end(body);
}

function readBody(req: IncomingMessage): Promise<string> {
  return new Promise((resolve, reject) => {
    let body = '';
    req.on('data', (chunk: Buffer) => {
      body += chunk.toString();
      if (body.length > 64 * 1024) {
        reject(new Error('body too large'));
        req.destroy();
      }
    });
    req.on('end', () => resolve(body));
    req.on('error', reject);
  });
}

interface ScenarioSeed {
  mode: Mode;
  temperature: number | null;
  output: number;
  setpoint: number;
  fault: string;
  phase: State['phase'];
  pwmReady: boolean;
  sensorStatus: string;
  sensorValid: boolean;
  manualDuty: number;
}

const SEEDS: Record<Scenario, ScenarioSeed> = {
  heating: {
    mode: 'pid',
    temperature: 187.4,
    output: 73.2,
    setpoint: 200,
    fault: 'none',
    phase: 'heating',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  setpoint: {
    mode: 'pid',
    temperature: 199.8,
    output: 18.4,
    setpoint: 200,
    fault: 'none',
    phase: 'at-setpoint',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  manual: {
    mode: 'manual',
    temperature: 156.2,
    output: 42,
    setpoint: 200,
    fault: 'none',
    phase: 'heating',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  off: {
    mode: 'off',
    temperature: 46.2,
    output: 0,
    setpoint: 200,
    fault: 'none',
    phase: 'off',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  cooling: {
    mode: 'off',
    temperature: 168.4,
    output: 0,
    setpoint: 200,
    fault: 'none',
    phase: 'cooling',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  runaway: {
    mode: 'pid',
    temperature: 111.8,
    output: 0,
    setpoint: 200,
    fault: 'runaway',
    phase: 'fault',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  overtemp: {
    mode: 'pid',
    temperature: 262.4,
    output: 0,
    setpoint: 200,
    fault: 'overtemp',
    phase: 'fault',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  'sensor-open': {
    mode: 'pid',
    temperature: null,
    output: 0,
    setpoint: 200,
    fault: 'sensor-open',
    phase: 'fault',
    pwmReady: true,
    sensorStatus: 'open',
    sensorValid: false,
    manualDuty: 42,
  },
  'pwm-failure': {
    mode: 'pid',
    temperature: 92.6,
    output: 0,
    setpoint: 200,
    fault: 'pwm-failure',
    phase: 'fault',
    pwmReady: false,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
  stale: {
    mode: 'pid',
    temperature: 187.4,
    output: 73.2,
    setpoint: 200,
    fault: 'none',
    phase: 'heating',
    pwmReady: true,
    sensorStatus: 'ok',
    sensorValid: true,
    manualDuty: 42,
  },
};

class Simulator {
  scenario: Scenario = 'heating';
  uptime = 206_150;
  seq = 4123;

  mode: Mode = 'pid';
  fault = 'none';
  setpoint = 200;
  maxTemperature = 250;
  outputLimit = 100;
  sensorOffset = 0;
  ntcPullupOhms = 4700;
  kp = 8;
  ki = 0.2;
  kd = 40;
  savedKp = 8;
  savedKi = 0.2;
  savedKd = 40;
  manualDuty = 42;

  temperature: number | null = 187.4;
  baseTemperature = 187.4;
  baseOutput = 73.2;
  output = 73.2;
  phase: State['phase'] = 'heating';
  pwmReady = true;
  sensorStatus = 'ok';
  sensorValid = true;

  samples: Sample[] = [];
  logs: LogEntry[] = [];
  logSeq = 800;

  private clients = new Set<ServerResponse>();
  private staleAt = 0;
  private staleTripped = false;

  constructor() {
    this.seed();
  }

  useScenario(scenario: Scenario | null): void {
    if (!scenario || scenario === this.scenario) return;
    this.scenario = scenario;
    this.seed();
  }

  private seed(): void {
    const seed = SEEDS[this.scenario];
    this.mode = seed.mode;
    this.fault = seed.fault;
    this.setpoint = seed.setpoint;
    this.temperature = seed.temperature;
    this.baseTemperature = seed.temperature ?? 25;
    this.output = seed.output;
    this.baseOutput = seed.output;
    this.phase = seed.phase;
    this.pwmReady = seed.pwmReady;
    this.sensorStatus = seed.sensorStatus;
    this.sensorValid = seed.sensorValid;
    this.manualDuty = seed.manualDuty;
    this.staleAt = Date.now() + 3_000;
    this.staleTripped = false;
    this.seedSamples();
    this.seedLogs();
  }

  private seedSamples(): void {
    this.samples = [];
    const count = Math.floor(HISTORY_MS / TICK_MS);
    const end = this.uptime;
    const start = end - HISTORY_MS;
    const base = this.baseTemperature;
    const startOffset =
      this.scenario === 'heating'
        ? 24
        : this.scenario === 'manual'
          ? 18
          : this.scenario === 'setpoint'
            ? 3.4
            : this.scenario === 'cooling'
              ? 22
              : this.scenario === 'off'
                ? 14
                : 6;
    const startOutput =
      this.scenario === 'heating'
        ? 96
        : this.scenario === 'manual'
          ? this.baseOutput
          : this.scenario === 'setpoint'
            ? 31
            : this.scenario === 'cooling' || this.scenario === 'off'
              ? 0
              : this.baseOutput;
    for (let i = 0; i < count; i += 1) {
      const t = start + i * TICK_MS;
      const progress = i / Math.max(1, count - 1);
      const eased = 1 - (1 - progress) ** 2;
      const temp = base - startOffset * (1 - eased) + Math.sin(t / 4_200) * 0.08;
      const output = startOutput + (this.baseOutput - startOutput) * eased;
      this.samples.push({
        t,
        temp: round(temp, 2),
        sp: this.setpoint,
        out: round(this.phase === 'fault' ? 0 : output, 1),
      });
    }
  }

  private seedLogs(): void {
    const messages: Array<[string, string]> = [
      ['info', 'mock controller online'],
      ['info', 'NVS settings loaded'],
      ['info', 'wifi connected · 192.168.1.42'],
      ['info', 'control loop started at 20 Hz'],
      ['info', `mode: ${this.mode}`],
    ];
    if (this.fault !== 'none') {
      messages.push(['error', `latched fault: ${this.fault}`]);
      messages.push(['warn', 'heating disabled until reboot']);
    }
    this.logSeq = 800;
    this.logs = messages.map(([level, text], index) => ({
      seq: this.logSeq++,
      ts: this.uptime - (messages.length - index) * 900,
      level,
      text,
    }));
  }

  tick(): void {
    this.uptime += TICK_MS;
    this.seq += 1;

    if (this.scenario === 'stale' && Date.now() >= this.staleAt && !this.staleTripped) {
      this.staleTripped = true;
      for (const client of this.clients) client.end();
      this.clients.clear();
    }

    if (!this.staleTripped) {
      this.step();
      const state = this.state();
      const sample = this.sample();
      this.samples.push(sample);
      if (this.samples.length > MAX_SAMPLES) this.samples.splice(0, this.samples.length - MAX_SAMPLES);
      this.broadcast('state', state);
      this.broadcast('samples', [sample]);
      if (this.seq % 20 === 0) {
        this.addLog('info', `t ${round(this.temperature ?? 0, 1)} °C · sp ${round(this.setpoint, 0)} °C · out ${round(this.output, 1)} %`);
      }
    }
  }

  private step(): void {
    const wave = Math.sin(this.uptime / 4_800);
    if (this.sensorValid && this.temperature !== null) {
      this.temperature = this.baseTemperature + wave * 0.18;
    }
    this.output = round(clamp(this.baseOutput + Math.sin(this.uptime / 3_700) * 0.25, 0, this.outputLimit), 1);
    if (this.mode === 'manual' && this.fault === 'none') {
      this.output = clamp(this.manualDuty, 0, this.outputLimit);
    }
    if (this.mode === 'off' || this.fault !== 'none' || !this.pwmReady) {
      this.output = 0;
    }
    if (this.fault === 'none' && this.pwmReady && this.sensorValid) {
      const error = this.setpoint - (this.temperature ?? this.setpoint);
      this.phase = this.mode === 'off'
        ? this.temperature !== null && this.temperature > 50
          ? 'cooling'
          : 'off'
        : Math.abs(error) < 1
          ? 'at-setpoint'
          : this.temperature !== null && this.temperature < this.setpoint
            ? 'heating'
            : 'cooling';
    } else {
      this.phase = 'fault';
    }
  }

  private sample(): Sample {
    return {
      t: this.uptime,
      temp: this.temperature === null ? null : round(this.temperature, 2),
      sp: round(this.setpoint, 2),
      out: round(this.output, 1),
    };
  }

  state(): State {
    const error = this.temperature === null ? 0 : this.setpoint - this.temperature;
    const p = round(this.kp * error, 2);
    const i = round(this.ki * error * 0.7, 2);
    const d = round(-this.kd * 0.74 + Math.sin(this.uptime / 2_100) * 1.4, 2);
    const saturated = this.output >= this.outputLimit - 0.05;
    return {
      seq: this.seq,
      uptime: this.uptime,
      control: {
        mode: this.mode,
        phase: this.phase,
        fault: this.fault,
        setpoint: round(this.setpoint, 1),
        output: round(this.output, 1),
        heaterOn: this.mode !== 'off' && this.output > 0 && this.fault === 'none' && this.pwmReady,
        pwmReady: this.pwmReady,
        maxTemperature: this.maxTemperature,
        loopHz: 20,
      },
      pid: {
        gains: { kp: this.kp, ki: this.ki, kd: this.kd },
        terms: { p, i, d, saturated },
      },
      sensor: {
        status: this.sensorStatus,
        valid: this.sensorValid,
        temperature: this.temperature === null ? null : round(this.temperature, 2),
        temperatureRaw: this.temperature === null ? null : round(this.temperature - 0.3, 2),
        adcMv: this.sensorValid ? 985 : 3300,
        adcCounts: this.sensorValid ? 1222 : 4095,
        resistance: this.sensorValid ? 2000 : null,
      },
      system: {
        freeHeap: 181_500 + (this.seq % 9) * 37,
        minFreeHeap: 170_048,
        heapFragmentation: 3,
        wifi: 'connected',
        rssi: -54 + (this.seq % 5) - 2,
        ip: '192.168.1.42',
        hostname: 'fruitsnack',
      },
    };
  }

  config(): Config {
    return {
      hostname: 'fruitsnack',
      wifi: { ssid: 'workshop', configured: true },
      control: {
        setpoint: round(this.setpoint, 1),
        maxTemperature: this.maxTemperature,
        outputLimit: this.outputLimit,
      },
      pid: { kp: this.savedKp, ki: this.savedKi, kd: this.savedKd },
      sensor: {
        offset: this.sensorOffset,
        pullupOhms: this.ntcPullupOhms,
      },
    };
  }

  info(): Info {
    return {
      uptime: this.uptime,
      device: {
        firmware: 'FruitSnack',
        version: '2.0.0',
        chip: 'ESP32-S3',
        sdk: 'v5.5.6',
        core: '3.3.13',
      },
      memory: {
        heapSize: 327_680,
        freeHeap: 181_948,
        minFreeHeap: 170_048,
        psramSize: 2_097_152,
      },
      storage: {
        flashSize: 8_388_608,
        dashboard: true,
        littlefsTotal: 2_031_616,
        littlefsUsed: 188_837,
      },
      network: {
        ip: '192.168.1.42',
        rssi: -54,
        hostname: 'fruitsnack',
        wifi: 'connected',
      },
    };
  }

  telemetry(since: number, limit: number): Sample[] {
    return this.samples.filter((sample) => sample.t > since).slice(-limit);
  }

  logsSince(since: number): LogEntry[] {
    return this.logs.filter((line) => line.seq > since);
  }

  setSetpoint(value: number): number {
    this.setpoint = clamp(value, 0, this.maxTemperature);
    if (this.mode === 'pid') {
      this.baseTemperature = clamp(this.setpoint - 12.6, 20, this.maxTemperature);
      this.baseOutput = clamp((this.setpoint - this.baseTemperature) * 5.8, 0, this.outputLimit);
    }
    return this.setpoint;
  }

  setMode(mode: Mode): void {
    this.mode = mode;
    if (mode === 'off') {
      this.baseOutput = 0;
      this.baseTemperature = clamp(this.temperature ?? 25, 20, 90);
    } else if (mode === 'manual') {
      this.baseOutput = this.manualDuty;
      this.baseTemperature = clamp(25 + this.manualDuty * 1.4, 25, this.maxTemperature - 10);
    } else {
      this.baseTemperature = clamp(this.setpoint - 12.6, 20, this.maxTemperature);
      this.baseOutput = clamp((this.setpoint - this.baseTemperature) * 5.8, 0, this.outputLimit);
    }
    this.addLog('info', `mode: ${mode}`);
  }

  setManual(value: number): number {
    this.manualDuty = clamp(value, 0, 100);
    if (this.mode === 'manual') {
      this.baseOutput = this.manualDuty;
      this.baseTemperature = clamp(25 + this.manualDuty * 1.4, 25, this.maxTemperature - 10);
    }
    return this.manualDuty;
  }

  setPid(kp: number, ki: number, kd: number, persist = false): void {
    this.kp = kp;
    this.ki = ki;
    this.kd = kd;
    if (persist) {
      this.savedKp = kp;
      this.savedKi = ki;
      this.savedKd = kd;
    }
  }

  save(): void {
    this.savedKp = this.kp;
    this.savedKi = this.ki;
    this.savedKd = this.kd;
    this.addLog('info', 'settings saved');
  }

  clearTelemetry(): void {
    this.samples = [];
  }

  patchConfig(patch: ConfigPatch & { sensor?: Partial<SensorConfig> }): void {
    if (typeof patch.control?.setpoint === 'number') this.setpoint = patch.control.setpoint;
    if (typeof patch.control?.maxTemperature === 'number') this.maxTemperature = patch.control.maxTemperature;
    if (typeof patch.control?.outputLimit === 'number') this.outputLimit = patch.control.outputLimit;
    if (typeof patch.sensor?.offset === 'number') this.sensorOffset = patch.sensor.offset;
    if (typeof patch.sensor?.pullupOhms === 'number') this.ntcPullupOhms = patch.sensor.pullupOhms;
    this.addLog('info', 'settings saved');
  }

  reboot(): void {
    this.uptime = 0;
    this.seq = 0;
    this.baseTemperature = 24;
    this.temperature = 24;
    this.output = 0;
    this.baseOutput = 0;
    this.mode = 'off';
    this.fault = 'none';
    this.phase = 'off';
    this.kp = this.savedKp;
    this.ki = this.savedKi;
    this.kd = this.savedKd;
    this.samples = [];
    this.seedLogs();
    this.broadcast('state', this.state());
  }

  addLog(level: string, text: string): void {
    const entry: LogEntry = {
      seq: this.logSeq++,
      ts: this.uptime,
      level,
      text,
    };
    this.logs.push(entry);
    if (this.logs.length > MAX_LOGS) this.logs.splice(0, this.logs.length - MAX_LOGS);
    this.broadcast('log', entry);
  }

  isStale(): boolean {
    return this.scenario === 'stale' && Date.now() >= this.staleAt;
  }

  attach(res: ServerResponse): void {
    res.statusCode = 200;
    res.setHeader('Content-Type', 'text/event-stream; charset=utf-8');
    res.setHeader('Cache-Control', 'no-cache, no-transform');
    res.setHeader('Connection', 'keep-alive');
    res.setHeader('X-Accel-Buffering', 'no');
    res.flushHeaders?.();
    res.write(': mock event stream\n\n');
    this.send(res, 'hello', { mock: true, scenario: this.scenario });
    this.send(res, 'state', this.state());
    this.send(res, 'samples', this.samples.slice(-600));
    this.send(res, 'log', this.logs[this.logs.length - 1]);
    this.clients.add(res);
  }

  detach(res: ServerResponse): void {
    this.clients.delete(res);
  }

  private send(res: ServerResponse, event: string, payload: unknown): void {
    res.write(`event: ${event}\ndata: ${JSON.stringify(payload)}\n\n`);
  }

  broadcast(event: string, payload: unknown): void {
    if (this.clients.size === 0) return;
    const frame = `event: ${event}\ndata: ${JSON.stringify(payload)}\n\n`;
    for (const client of this.clients) {
      try {
        client.write(frame);
      } catch {
        this.clients.delete(client);
      }
    }
  }
}

function scenarioFromRequest(req: IncomingMessage, url: URL): Scenario | null {
  const direct = url.searchParams.get('scenario');
  if (isScenario(direct)) return direct;
  const referer = req.headers.referer;
  if (!referer) return null;
  try {
    const scenario = new URL(referer).searchParams.get('scenario');
    return isScenario(scenario) ? scenario : null;
  } catch {
    return null;
  }
}

async function handleApi(
  sim: Simulator,
  req: IncomingMessage,
  res: ServerResponse,
  url: URL,
): Promise<void> {
  const scenario = scenarioFromRequest(req, url);
  sim.useScenario(scenario);

  if (sim.isStale()) {
    if (url.pathname === '/api/events') {
      res.statusCode = 503;
      res.end();
      return;
    }
    json(res, 503, { error: 'mock link is stale' });
    return;
  }

  if (req.method === 'GET' && url.pathname === '/api/state') {
    json(res, 200, sim.state());
    return;
  }
  if (req.method === 'GET' && url.pathname === '/api/config') {
    json(res, 200, sim.config());
    return;
  }
  if (req.method === 'GET' && url.pathname === '/api/info') {
    json(res, 200, sim.info());
    return;
  }
  if (req.method === 'GET' && url.pathname === '/api/telemetry') {
    const since = Number(url.searchParams.get('since') ?? 0);
    const rawLimit = Number(url.searchParams.get('limit') ?? 600);
    const limit = Number.isFinite(rawLimit) && rawLimit >= 1 && rawLimit <= 600 ? rawLimit : 600;
    json(res, 200, { samples: sim.telemetry(Number.isFinite(since) ? since : 0, limit) });
    return;
  }
  if (req.method === 'GET' && url.pathname === '/api/logs') {
    const since = Number(url.searchParams.get('since') ?? 0);
    json(res, 200, { lines: sim.logsSince(Number.isFinite(since) ? since : 0) });
    return;
  }
  if (req.method === 'GET' && url.pathname === '/api/events') {
    sim.attach(res);
    req.on('close', () => sim.detach(res));
    return;
  }

  if (req.method === 'POST') {
    const raw = await readBody(req);
    let body: Record<string, unknown> = {};
    try {
      body = raw.length > 0 ? (JSON.parse(raw) as Record<string, unknown>) : {};
    } catch {
      json(res, 400, { error: 'invalid JSON' });
      return;
    }

    if (url.pathname === '/api/setpoint') {
      const value = Number(body.value);
      if (!Number.isFinite(value)) {
        json(res, 400, { error: 'value required' });
        return;
      }
      const setpoint = sim.setSetpoint(value);
      json(res, 200, { ok: true, text: `setpoint = ${round(setpoint, 1)} °C` });
      return;
    }
    if (url.pathname === '/api/mode') {
      const mode = body.mode;
      if (mode !== 'off' && mode !== 'pid' && mode !== 'manual') {
        json(res, 400, { error: 'mode must be off, pid or manual' });
        return;
      }
      if (sim.fault !== 'none' && mode !== 'off') {
        json(res, 400, { ok: false, error: `mode refused: ${sim.fault}` });
        return;
      }
      sim.setMode(mode);
      json(res, 200, { ok: true, text: `mode = ${mode}` });
      return;
    }
    if (url.pathname === '/api/manual') {
      const duty = Number(body.duty);
      if (!Number.isFinite(duty)) {
        json(res, 400, { error: 'duty required' });
        return;
      }
      const applied = sim.setManual(duty);
      json(res, 200, { ok: true, text: `manual duty = ${round(applied, 1)} %` });
      return;
    }
    if (url.pathname === '/api/pid') {
      const kp = Number(body.kp);
      const ki = Number(body.ki);
      const kd = Number(body.kd);
      if (!Number.isFinite(kp) || !Number.isFinite(ki) || !Number.isFinite(kd)) {
        json(res, 400, { error: 'kp, ki and kd required' });
        return;
      }
      const persist = body.persist === true;
      sim.setPid(kp, ki, kd, persist);
      json(res, 200, {
        ok: true,
        text: persist ? 'pid gains saved' : 'pid gains applied (not saved)',
      });
      return;
    }
    if (url.pathname === '/api/config') {
      if (body.kp !== undefined || body.ki !== undefined || body.kd !== undefined || body.pid !== undefined) {
        json(res, 400, { error: 'use POST /api/pid to change gains' });
        return;
      }
      if (body.sensor !== undefined) {
        json(res, 400, { error: 'sensor calibration is set from the console' });
        return;
      }
      sim.patchConfig(body as ConfigPatch);
      json(res, 200, { ok: true });
      return;
    }
    if (url.pathname === '/api/console') {
      const command = String(body.command ?? '').trim();
      const reply = consoleReply(command, sim);
      json(res, 200, reply);
      return;
    }
    if (url.pathname === '/api/reboot') {
      sim.reboot();
      json(res, 200, { ok: true, text: 'rebooting' });
      return;
    }
  }

  json(res, 404, { error: 'not found' });
}

// Mirrors the firmware console (src/app/command_router.cpp) reply vocabulary.
function consoleReply(command: string, sim: Simulator): { ok: boolean; text: string } {
  const args = command.trim().split(/\s+/).filter(Boolean);
  const cmd = args[0] ?? '';
  const ok = (text: string): { ok: boolean; text: string } => ({ ok: true, text });
  const fail = (text: string): { ok: boolean; text: string } => ({ ok: false, text });
  const num = (text: string | undefined): number | null => {
    if (text === undefined) return null;
    const value = Number(text);
    return Number.isFinite(value) ? value : null;
  };

  if (cmd === 'status') {
    const state = sim.state();
    const temp = state.sensor.temperature === null ? '--' : round(state.sensor.temperature, 1).toFixed(1);
    return {
      ok: true,
      text:
        `mode=${state.control.mode} temp=${temp} ` +
        `setpoint=${round(state.control.setpoint ?? 0, 1)} output=${round(state.control.output ?? 0, 1)}% ` +
        `fault=${state.control.fault} wifi=${state.system.wifi}`,
    };
  }
  if (cmd === 'help') {
    return {
      ok: true,
      text:
        'commands: status, sensor, info, help, wifi status, set <C> | sp <C>, ' +
        'mode off|pid|manual, manual <pct> | duty <pct>, pid [kp ki kd], ' +
        'config [set <key> <value>], graph [n], clear, save, reboot',
    };
  }
  if (cmd === 'info') {
    return {
      ok: true,
      text: 'FruitSnack 2.0.0 · ESP32-S3 · heap 178 KiB · wifi connected · 192.168.1.42',
    };
  }
  if (cmd === 'wifi') {
    return { ok: true, text: 'wifi connected · ssid=workshop · rssi=-54 dBm · ip=192.168.1.42' };
  }
  if (cmd === 'set' || cmd === 'sp') {
    if (args.length < 2) return fail('usage: set <celsius>');
    const value = num(args[1]);
    if (value === null) return fail('invalid temperature');
    return ok(`setpoint = ${sim.setSetpoint(value).toFixed(2)} C`);
  }
  if (cmd === 'mode') {
    if (args.length < 2) return fail('usage: mode off|pid|manual');
    const mode = args[1];
    if (mode !== 'off' && mode !== 'pid' && mode !== 'manual') return fail('unknown mode');
    if (mode !== 'off' && sim.fault !== 'none') return fail(`mode refused: ${sim.fault}`);
    if (mode !== 'off' && !sim.pwmReady) return fail('mode refused: pwm output is not ready');
    sim.setMode(mode);
    return ok(`mode = ${mode}`);
  }
  if (cmd === 'manual' || cmd === 'duty') {
    if (args.length < 2) return fail('usage: manual <0..100>');
    const value = num(args[1]);
    if (value === null) return fail('invalid duty');
    return ok(`manual duty = ${sim.setManual(value).toFixed(1)} %`);
  }
  if (cmd === 'pid') {
    const saved = sim.config().pid;
    if (args.length === 1) {
      return ok(`kp=${saved.kp.toFixed(4)} ki=${saved.ki.toFixed(4)} kd=${saved.kd.toFixed(4)}`);
    }
    if (args.length < 4) return fail('usage: pid <kp> <ki> <kd>');
    const kp = num(args[1]);
    const ki = num(args[2]);
    const kd = num(args[3]);
    if (kp === null || ki === null || kd === null || kp < 0 || ki < 0 || kd < 0) {
      return fail('invalid gains');
    }
    sim.setPid(kp, ki, kd);
    return ok('pid gains applied (not saved)');
  }
  if (cmd === 'config') {
    if (args.length === 1) {
      const config = sim.config();
      return ok(
        `hostname=${config.hostname} wifiSsid=${config.wifi.ssid} ` +
          `setpoint=${config.control.setpoint.toFixed(2)} max=${config.control.maxTemperature.toFixed(2)} ` +
          `limit=${config.control.outputLimit.toFixed(1)}\n` +
          `offset=${config.sensor.offset.toFixed(2)} pullup=${config.sensor.pullupOhms.toFixed(0)} ` +
          `kp=${config.pid.kp.toFixed(4)} ki=${config.pid.ki.toFixed(4)} kd=${config.pid.kd.toFixed(4)}`,
      );
    }
    if (args.length < 4 || args[1] !== 'set') return fail('usage: config set <key> <value>');
    const key = args[2].toLowerCase();
    const value = args[3];
    if (key === 'kp' || key === 'ki' || key === 'kd') {
      return fail("use 'pid <kp> <ki> <kd>' and 'save' to change gains");
    }
    if (key === 'hostname') {
      sim.patchConfig({ hostname: value });
    } else {
      const numeric = num(value);
      if (numeric === null) return fail('invalid number');
      if (key === 'setpoint') sim.patchConfig({ control: { setpoint: numeric } });
      else if (key === 'max') sim.patchConfig({ control: { maxTemperature: numeric } });
      else if (key === 'limit') sim.patchConfig({ control: { outputLimit: numeric } });
      else if (key === 'offset') sim.patchConfig({ sensor: { offset: numeric } });
      else if (key === 'pullup') sim.patchConfig({ sensor: { pullupOhms: numeric } });
      else return fail('unknown config key');
    }
    return ok('config updated');
  }
  if (cmd === 'sensor') {
    const state = sim.state();
    const temp = (value: number | null) => (value === null ? '--' : value.toFixed(2));
    return ok(
      `status=${state.sensor.status} temp=${temp(state.sensor.temperature)} ` +
        `raw=${temp(state.sensor.temperatureRaw)} adc=${state.sensor.adcMv.toFixed(0)} mV ` +
        `counts=${state.sensor.adcCounts} ` +
        `resistance=${state.sensor.resistance === null ? '--' : state.sensor.resistance.toFixed(0)} ohm\n` +
        `fault=${state.control.fault} pwm=${state.control.pwmReady ? 'ready' : 'detached'}`,
    );
  }
  if (cmd === 'graph') {
    let limit = 20;
    if (args.length >= 2) {
      const value = num(args[1]);
      if (value !== null && value > 0) limit = value;
    }
    limit = Math.min(limit, 60);
    const samples = sim.telemetry(0, limit);
    if (samples.length === 0) return ok('no samples');
    return ok(
      samples
        .map(
          (sample) =>
            `${sample.t},${sample.temp === null ? '--' : sample.temp.toFixed(2)},` +
            `${sample.sp.toFixed(2)},${sample.out.toFixed(1)}`,
        )
        .join('\n'),
    );
  }
  if (cmd === 'clear') {
    sim.clearTelemetry();
    return ok('telemetry cleared');
  }
  if (cmd === 'save') {
    sim.save();
    return ok('settings saved');
  }
  if (cmd === 'reboot') {
    sim.reboot();
    return ok('rebooting');
  }
  return fail(`unknown command: ${command}`);
}

const MOCK_STYLE = `
<style id="mock-dock-style">
  #mock-dock {
    position: relative;
    z-index: 120;
    margin-left: 2px;
    color: #c8ced8;
    font: 9px/1.3 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  }
  #mock-dock .mock-toggle {
    display: inline-flex;
    height: 30px;
    align-items: center;
    gap: 6px;
    padding: 0 9px;
    border: 1px solid #2a3039;
    border-radius: 8px;
    background: rgba(255, 255, 255, 0.02);
    color: #9aa3af;
    cursor: pointer;
    font: inherit;
    letter-spacing: 0.05em;
    text-transform: uppercase;
    white-space: nowrap;
  }
  #mock-dock .mock-toggle:hover { border-color: #3b4350; background: rgba(255, 255, 255, 0.045); color: #d5dbe4; }
  #mock-dock .mock-dot {
    width: 6px;
    height: 6px;
    border-radius: 50%;
    background: #f5a524;
    box-shadow: 0 0 8px rgba(245, 165, 36, 0.55);
  }
  #mock-dock .mock-menu {
    position: absolute;
    top: calc(100% + 8px);
    right: 0;
    display: grid;
    gap: 1px;
    width: 176px;
    padding: 5px;
    border: 1px solid #2a3039;
    border-radius: 10px;
    background: #0d0f13;
    box-shadow: 0 16px 40px rgba(0, 0, 0, 0.5);
  }
  #mock-dock .mock-menu[hidden] { display: none; }
  #mock-dock .mock-menu button {
    padding: 7px 8px;
    border: 0;
    border-radius: 6px;
    background: transparent;
    color: #9aa3af;
    text-align: left;
    cursor: pointer;
    font: inherit;
  }
  #mock-dock .mock-menu button:hover { background: #171b21; color: #f2f4f7; }
  #mock-dock .mock-menu button[data-active="true"] { background: #1d222a; color: #f5a524; }
  #mock-dock .mock-note {
    padding: 4px 8px 5px;
    color: #616a76;
    font-size: 9px;
    letter-spacing: 0.08em;
    text-transform: uppercase;
  }
  @media (max-width: 900px) {
    #mock-dock .mock-label { display: none; }
    #mock-dock .mock-toggle { width: 34px; justify-content: center; padding: 0; }
  }
</style>`;

const MOCK_HTML = `
<div id="mock-dock">
  <button type="button" class="mock-toggle"><span class="mock-dot"></span><span class="mock-label">MOCK</span> ▾</button>
  <div class="mock-menu" hidden>
    <span class="mock-note">Scenario</span>
    ${(Object.keys(SCENARIO_LABELS) as Scenario[])
      .map((scenario) => `<button type="button" data-scenario="${scenario}">${SCENARIO_LABELS[scenario]}</button>`)
      .join('')}
  </div>
</div>`;

const MOCK_SCRIPT = `
<script>
  (() => {
    const params = new URLSearchParams(location.search);
    const dock = document.getElementById('mock-dock');
    if (!dock) return;
    if (params.get('mock') === '0') {
      dock.hidden = true;
      return;
    }
    const actions = document.querySelector('.topbar-actions');
    if (actions) actions.appendChild(dock);
    const current = params.get('scenario') || 'heating';
    const toggle = dock.querySelector('.mock-toggle');
    const menu = dock.querySelector('.mock-menu');
    const label = dock.querySelector('.mock-label');
    dock.title = 'Mock data scenario';
    toggle.setAttribute('aria-label', 'Mock scenario: ' + current);
    if (label) label.textContent = 'MOCK · ' + current;
    dock.querySelectorAll('[data-scenario]').forEach((button) => {
      if (button.dataset.scenario === current) button.dataset.active = 'true';
      button.addEventListener('click', () => {
        const next = new URL(location.href);
        next.searchParams.set('scenario', button.dataset.scenario);
        location.href = next.toString();
      });
    });
    toggle.addEventListener('click', () => { menu.hidden = !menu.hidden; });
    document.addEventListener('click', (event) => {
      if (!dock.contains(event.target)) menu.hidden = true;
    });
  })();
</script>`;

export function mockApiPlugin(): Plugin {
  const sim = new Simulator();
  let timer: ReturnType<typeof setInterval> | undefined;

  const install = (server: ViteDevServer): void => {
    timer = setInterval(() => sim.tick(), TICK_MS);
    server.httpServer?.on('close', () => {
      if (timer) clearInterval(timer);
      timer = undefined;
    });
    server.middlewares.use((req, res, next) => {
      let url: URL;
      try {
        url = new URL(req.url ?? '/', 'http://localhost');
      } catch {
        next();
        return;
      }
      if (!url.pathname.startsWith('/api/')) {
        next();
        return;
      }
      handleApi(sim, req, res, url).catch((error: unknown) => {
        if (!res.headersSent) {
          json(res, 500, { error: error instanceof Error ? error.message : String(error) });
        } else {
          res.end();
        }
      });
    });
  };

  return {
    name: 'fruitsnack-mock-api',
    apply: 'serve',
    configureServer(server) {
      install(server);
    },
    transformIndexHtml(html) {
      return html.replace('</body>', `${MOCK_STYLE}${MOCK_HTML}${MOCK_SCRIPT}</body>`);
    },
  };
}
