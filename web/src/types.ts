export type Mode = 'off' | 'pid' | 'manual';
export type Phase = 'off' | 'heating' | 'at-setpoint' | 'cooling' | 'fault';
export type Fault =
  | 'none'
  | 'sensor-short'
  | 'sensor-open'
  | 'sensor-range'
  | 'overtemp'
  | 'runaway'
  | 'pwm-failure'
  | string;

export interface PidGains {
  kp: number | null;
  ki: number | null;
  kd: number | null;
}

export interface PidTerms {
  p: number | null;
  i: number | null;
  d: number | null;
  saturated: boolean;
}

export interface PidState {
  gains: PidGains;
  terms: PidTerms;
}

export interface ControlState {
  mode: Mode;
  phase: Phase;
  fault: Fault;
  setpoint: number | null;
  output: number | null;
  heaterOn: boolean;
  pwmReady: boolean;
  maxTemperature: number | null;
  loopHz: number;
}

export interface SensorState {
  status: string;
  valid: boolean;
  temperature: number | null;
  temperatureRaw: number | null;
  adcMv: number | null;
  adcCounts: number;
  resistance: number | null;
}

export interface SystemState {
  freeHeap: number;
  minFreeHeap: number;
  heapFragmentation: number;
  wifi: string;
  rssi: number;
  ip: string;
  hostname: string;
}

export interface State {
  seq: number;
  uptime: number;
  control: ControlState;
  pid: PidState;
  sensor: SensorState;
  system: SystemState;
}

export interface WifiConfig {
  ssid: string;
  configured: boolean;
}

export interface ControlConfig {
  setpoint: number | null;
  maxTemperature: number | null;
  outputLimit: number | null;
}

export interface SensorConfig {
  offset: number | null;
  pullupOhms: number | null;
}

export interface Config {
  hostname: string;
  wifi: WifiConfig;
  control: ControlConfig;
  pid: PidGains;
  sensor: SensorConfig;
}

/// Subset of `Config` accepted by `POST /api/config`. The wifi password is
/// write-only and never appears in the document itself. Sensor calibration
/// is not part of the REST surface; it is set from the console.
export interface ConfigPatch {
  hostname?: string;
  wifi?: { ssid?: string; password?: string };
  control?: Partial<ControlConfig>;
}

export interface Info {
  uptime: number;
  device: {
    firmware: string;
    version: string;
    chip: string;
    sdk: string;
    core: string;
  };
  memory: {
    heapSize: number;
    freeHeap: number;
    minFreeHeap: number;
    psramSize: number;
  };
  storage: {
    flashSize: number;
    dashboard: boolean;
    littlefsTotal: number;
    littlefsUsed: number;
  };
  network: {
    wifi: string;
    rssi: number;
    ip: string;
    hostname: string;
  };
}

export interface Sample {
  t: number;
  temp: number;
  sp: number;
  out: number;
}

export interface LogEntry {
  seq: number;
  ts: number;
  level: string;
  text: string;
}

export type Connection = 'online' | 'offline' | 'reconnecting';
