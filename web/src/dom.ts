export function need<T extends HTMLElement>(id: string): T {
  const element = document.getElementById(id);
  if (!element) throw new Error(`missing #${id}`);
  return element as T;
}

export function setText(id: string, value: string): void {
  need(id).textContent = value;
}

export function clamp(value: number, low: number, high: number): number {
  return Math.min(high, Math.max(low, value));
}

export function finite(value: number | null | undefined, fallback = NaN): number {
  return typeof value === 'number' && Number.isFinite(value) ? value : fallback;
}

export function maybe(value: number | null | undefined): number | null {
  return typeof value === 'number' && Number.isFinite(value) ? value : null;
}

export function num(value: number | null | undefined, digits = 1, fallback = '--'): string {
  if (typeof value !== 'number' || !Number.isFinite(value)) return fallback;
  return value.toFixed(digits);
}

export function whole(value: number | null | undefined, fallback = '--'): string {
  if (typeof value !== 'number' || !Number.isFinite(value)) return fallback;
  return Math.round(value).toString();
}

export function duration(ms: number): string {
  if (!Number.isFinite(ms) || ms < 0) return '--';
  const total = Math.floor(ms / 1000);
  const hours = Math.floor(total / 3600);
  const minutes = Math.floor((total % 3600) / 60);
  const seconds = total % 60;
  if (hours > 0) return `${hours}h ${minutes}m`;
  if (minutes > 0) return `${minutes}m ${seconds}s`;
  return `${seconds}s`;
}

export function clock(ms: number): string {
  if (!Number.isFinite(ms) || ms < 0) return '--:--';
  const total = Math.floor(ms / 1000);
  const minutes = Math.floor(total / 60);
  const seconds = total % 60;
  return `${minutes.toString().padStart(2, '0')}:${seconds.toString().padStart(2, '0')}`;
}

export function parseNumber(input: HTMLInputElement): number | null {
  const text = input.value.trim();
  if (text.length === 0) return null;
  const value = Number(text);
  return Number.isFinite(value) ? value : null;
}

export function setDisabled(disabled: boolean, ...ids: string[]): void {
  for (const id of ids) {
    const element = document.getElementById(id) as HTMLButtonElement | HTMLInputElement | null;
    if (element) element.disabled = disabled;
  }
}

export function setIfNotFocused(input: HTMLInputElement, value: string): void {
  if (document.activeElement === input) return;
  input.value = value;
}

export function debounce<T>(delayMs: number, run: (value: T) => void): (value: T) => void {
  let timer: number | null = null;
  return (value: T) => {
    if (timer !== null) window.clearTimeout(timer);
    timer = window.setTimeout(() => {
      timer = null;
      run(value);
    }, delayMs);
  };
}
