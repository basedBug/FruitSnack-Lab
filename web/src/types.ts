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

export interface SensorState {
  status: string;
  valid: boolean;
  adcMv: number | null;
  adcRaw: number;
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
  mode: Mode;
  phase: Phase;
  fault: Fault;
  setpoint: number | null;
  temperature: number | null;
  temperatureRaw: number | null;
  output: number | null;
  duty: number | null;
  heaterOn: boolean;
  pwmReady: boolean;
  maxTemperature: number | null;
  loopHz: number;
  pid: PidState;
  sensor: SensorState;
  system: SystemState;
}

export interface Config {
  hostname: string;
  wifiSsid: string;
  wifiConfigured: boolean;
  setpoint: number | null;
  maxTemperature: number | null;
  outputLimit: number | null;
  sensorOffset: number | null;
  ntcPullupOhms: number | null;
  kp: number | null;
  ki: number | null;
  kd: number | null;
}

export interface Info {
  firmware: string;
  version: string;
  chip: string;
  sdk: string;
  core: string;
  heapSize: number;
  freeHeap: number;
  minFreeHeap: number;
  flashSize: number;
  psramSize: number;
  uptime: number;
  ip: string;
  rssi: number;
  hostname: string;
  wifi: string;
  dashboard: boolean;
  littlefsTotal: number;
  littlefsUsed: number;
}

export interface Sample {
  t: number;
  temp: number;
  sp: number;
  out: number;
  duty: number;
}

export interface LogEntry {
  seq: number;
  ts: number;
  level: string;
  text: string;
}

export type Connection = 'online' | 'offline' | 'reconnecting';
