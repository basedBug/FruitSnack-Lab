import type { LogEntry, Sample, State } from './types';

export interface SseHandlers {
  onHello?: (payload: unknown) => void;
  onState?: (state: State) => void;
  onSamples?: (samples: Sample[]) => void;
  onLog?: (entry: LogEntry) => void;
  onOpen?: () => void;
  onError?: () => void;
}

export function connectEvents(handlers: SseHandlers): EventSource {
  const source = new EventSource('/api/events');

  source.addEventListener('open', () => handlers.onOpen?.());
  source.addEventListener('error', () => handlers.onError?.());

  source.addEventListener('hello', (event) => {
    try {
      handlers.onHello?.(JSON.parse((event as MessageEvent).data));
    } catch {
      // Ignore malformed hello frames; the REST endpoints still work.
    }
  });

  source.addEventListener('state', (event) => {
    try {
      handlers.onState?.(JSON.parse((event as MessageEvent).data) as State);
    } catch {
      // Ignore malformed state frames.
    }
  });

  source.addEventListener('samples', (event) => {
    try {
      const payload = JSON.parse((event as MessageEvent).data) as Sample[];
      if (Array.isArray(payload)) handlers.onSamples?.(payload);
    } catch {
      // Ignore malformed sample frames.
    }
  });

  source.addEventListener('log', (event) => {
    try {
      handlers.onLog?.(JSON.parse((event as MessageEvent).data) as LogEntry);
    } catch {
      // Ignore malformed log frames.
    }
  });

  return source;
}
