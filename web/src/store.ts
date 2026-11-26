import type { Config, Connection, Info, LogEntry, Sample, State } from './types';

type Listener<T> = (value: T) => void;

class Store {
  state: State | null = null;
  config: Config | null = null;
  info: Info | null = null;
  samples: Sample[] = [];
  logs: LogEntry[] = [];
  connection: Connection = 'offline';
  lastStateAt = 0;

  private listeners = new Map<string, Set<Listener<unknown>>>();
  private readonly maxSamples = 1200;
  private readonly maxLogs = 500;

  subscribe<T>(key: string, listener: Listener<T>): () => void {
    let set = this.listeners.get(key);
    if (!set) {
      set = new Set();
      this.listeners.set(key, set);
    }
    set.add(listener as Listener<unknown>);
    return () => set?.delete(listener as Listener<unknown>);
  }

  private emit<T>(key: string, value: T): void {
    const set = this.listeners.get(key);
    if (!set) return;
    for (const listener of set) {
      try {
        (listener as Listener<T>)(value);
      } catch (error) {
        console.error(`store listener failed (${key})`, error);
      }
    }
  }

  setState(state: State): void {
    const previous = this.state;
    if (previous && state.uptime + 2000 < previous.uptime) {
      // The device rebooted: the device uptime restarted.
      this.samples = [];
      this.logs = [];
      this.emit('samples', this.samples);
      this.emit('logs', this.logs);
    }
    this.state = state;
    this.lastStateAt = Date.now();
    this.emit('state', state);
  }

  setConfig(config: Config): void {
    this.config = config;
    this.emit('config', config);
  }

  setInfo(info: Info): void {
    this.info = info;
    this.emit('info', info);
  }

  replaceSamples(samples: Sample[]): void {
    this.samples = samples.slice(-this.maxSamples);
    this.emit('samples', this.samples);
  }

  appendSamples(samples: Sample[]): void {
    if (samples.length === 0) return;
    const last = this.samples.length > 0 ? this.samples[this.samples.length - 1].t : -1;
    const newest = samples[samples.length - 1].t;
    if (newest < last) {
      this.samples = samples.slice(-this.maxSamples);
    } else {
      for (const sample of samples) {
        if (sample.t > last) this.samples.push(sample);
      }
      if (this.samples.length > this.maxSamples) {
        this.samples.splice(0, this.samples.length - this.maxSamples);
      }
    }
    this.emit('samples', this.samples);
  }

  addLog(entry: LogEntry): void {
    const last = this.logs.length > 0 ? this.logs[this.logs.length - 1].seq : 0;
    if (entry.seq <= last) return;
    this.logs.push(entry);
    if (this.logs.length > this.maxLogs) this.logs.splice(0, this.logs.length - this.maxLogs);
    this.emit('log', entry);
  }

  setLogs(entries: LogEntry[]): void {
    this.logs = entries.slice(-this.maxLogs);
    this.emit('logs', this.logs);
  }

  clearLogs(): void {
    this.logs = [];
    this.emit('logs', this.logs);
  }

  setConnection(connection: Connection): void {
    if (this.connection === connection) return;
    this.connection = connection;
    this.emit('connection', connection);
  }
}

export const store = new Store();
