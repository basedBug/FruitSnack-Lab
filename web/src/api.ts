import type { Config, ConfigPatch, Info, LogEntry, Sample, State } from './types';

export class ApiError extends Error {
  readonly status: number;
  readonly serverError?: string;

  constructor(message: string, status: number, serverError?: string) {
    super(message);
    this.name = 'ApiError';
    this.status = status;
    this.serverError = serverError;
  }
}

export function errorText(error: unknown): string {
  if (error instanceof ApiError) return error.serverError ?? error.message;
  if (error instanceof Error) return error.message;
  return String(error);
}

async function request<T>(url: string, init?: RequestInit): Promise<T> {
  let response: Response;
  try {
    response = await fetch(url, init);
  } catch (error) {
    throw new ApiError('Cannot reach device', 0, error instanceof Error ? error.message : String(error));
  }

  const text = await response.text();
  let payload: unknown = null;
  if (text.length > 0) {
    try {
      payload = JSON.parse(text);
    } catch {
      payload = null;
    }
  }

  if (!response.ok) {
    const body = payload as { error?: string } | null;
    const serverError = body?.error ?? (text.length > 0 ? text : undefined);
    throw new ApiError(serverError ?? `HTTP ${response.status}`, response.status, serverError);
  }
  return payload as T;
}

function post<T>(url: string, body: unknown): Promise<T> {
  return request<T>(url, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body),
  });
}

export const api = {
  getState: () => request<State>('/api/state'),
  getConfig: () => request<Config>('/api/config'),
  getInfo: () => request<Info>('/api/info'),
  getTelemetry: (since = 0, limit = 600) =>
    request<{ samples: Sample[] }>(`/api/telemetry?since=${since}&limit=${limit}`),
  getLogs: (since = 0) => request<{ lines: LogEntry[] }>(`/api/logs?since=${since}`),

  postSetpoint: (value: number) => post<{ ok: boolean; text: string }>('/api/setpoint', { value }),
  postMode: (mode: string) => post<{ ok: boolean; text: string }>('/api/mode', { mode }),
  postManual: (duty: number) => post<{ ok: boolean; text: string }>('/api/manual', { duty }),
  postPid: (kp: number, ki: number, kd: number, persist = false) =>
    post<{ ok: boolean; text: string }>('/api/pid', { kp, ki, kd, persist }),
  postConfig: (patch: ConfigPatch) => post<{ ok: boolean }>('/api/config', patch),
  postConsole: (command: string) =>
    post<{ ok: boolean; text: string }>('/api/console', { command }),
  postReboot: () => post<{ ok: boolean }>('/api/reboot', {}),
};
