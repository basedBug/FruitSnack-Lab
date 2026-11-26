import { api, ApiError } from '../api';
import { toast } from '../components/toast';
import { duration, need, num, parseNumber, setIfNotFocused } from '../dom';
import { store } from '../store';
import type { Config, Info, State } from '../types';

function errorText(error: unknown): string {
  if (error instanceof ApiError) return error.serverError ?? error.message;
  if (error instanceof Error) return error.message;
  return String(error);
}

const FOCUSABLE = 'a[href], button:not([disabled]), input:not([disabled]), select:not([disabled]), textarea:not([disabled]), [tabindex]:not([tabindex="-1"])';

export class AdvancedView {
  private readonly drawer = need<HTMLElement>('advanced');
  private readonly backdrop = need<HTMLElement>('drawer-backdrop');
  private readonly openButton = need<HTMLButtonElement>('open-advanced');
  private readonly stateJson = need<HTMLElement>('state-json');
  private readonly deviceInfo = need<HTMLElement>('device-info');
  private readonly gainNote = need<HTMLElement>('gain-note');
  private readonly sensorDiag = need<HTMLElement>('sensor-diag');
  private readonly rebootDialog = need<HTMLDialogElement>('reboot-dialog');
  private readonly topbar = document.querySelector('.topbar') as HTMLElement | null;
  private readonly main = need<HTMLElement>('main');
  private lastFocus: HTMLElement | null = null;

  private readonly gainKp = need<HTMLInputElement>('gain-kp');
  private readonly gainKi = need<HTMLInputElement>('gain-ki');
  private readonly gainKd = need<HTMLInputElement>('gain-kd');
  private readonly sensorOffset = need<HTMLInputElement>('sensor-offset');
  private readonly ntcPullup = need<HTMLInputElement>('ntc-pullup');
  private readonly maxTemp = need<HTMLInputElement>('max-temp');
  private readonly outputLimit = need<HTMLInputElement>('output-limit');

  init(): void {
    this.openButton.addEventListener('click', () => this.open());
    need<HTMLButtonElement>('close-advanced').addEventListener('click', () => this.close());
    this.backdrop.addEventListener('click', () => this.close());
    document.addEventListener('keydown', (event) => this.onKeydown(event));

    need<HTMLButtonElement>('apply-gains').addEventListener('click', () => {
      void this.applyGains();
    });
    need<HTMLButtonElement>('reset-gains').addEventListener('click', () => this.fillConfig(store.config));
    need<HTMLButtonElement>('save-cal').addEventListener('click', () => {
      void this.saveCalibration();
    });
    need<HTMLButtonElement>('save-limits').addEventListener('click', () => {
      void this.saveLimits();
    });
    need<HTMLButtonElement>('copy-state').addEventListener('click', () => {
      void this.copyState();
    });
    need<HTMLButtonElement>('reboot-btn').addEventListener('click', () => {
      this.rebootDialog.showModal();
    });
    need<HTMLButtonElement>('reboot-cancel-btn').addEventListener('click', () => {
      this.rebootDialog.close();
    });
    need<HTMLButtonElement>('reboot-confirm-btn').addEventListener('click', () => {
      void this.reboot();
    });

    store.subscribe<State>('state', (state) => this.renderState(state));
    store.subscribe<Config>('config', (config) => this.fillConfig(config));
    store.subscribe<Info>('info', (info) => this.renderInfo(info));

    if (store.state) this.renderState(store.state);
    if (store.config) this.fillConfig(store.config);
    if (store.info) this.renderInfo(store.info);
  }

  private isOpen(): boolean {
    return this.drawer.classList.contains('open');
  }

  private open(): void {
    if (this.isOpen()) return;
    this.lastFocus = document.activeElement instanceof HTMLElement ? document.activeElement : this.openButton;
    this.drawer.classList.add('open');
    this.drawer.setAttribute('aria-hidden', 'false');
    this.drawer.inert = false;
    this.backdrop.hidden = false;
    document.body.classList.add('drawer-open');
    this.setBackgroundInert(true);
    requestAnimationFrame(() => need<HTMLButtonElement>('close-advanced').focus());
    void this.refreshInfo();
  }

  private close(): void {
    if (!this.isOpen()) return;
    this.drawer.classList.remove('open');
    this.drawer.setAttribute('aria-hidden', 'true');
    this.drawer.inert = true;
    this.backdrop.hidden = true;
    document.body.classList.remove('drawer-open');
    this.setBackgroundInert(false);
    const target = this.lastFocus && this.lastFocus.isConnected ? this.lastFocus : this.openButton;
    target.focus();
  }

  private setBackgroundInert(inert: boolean): void {
    if (this.topbar) this.topbar.inert = inert;
    this.main.inert = inert;
  }

  private onKeydown(event: KeyboardEvent): void {
    if (!this.isOpen()) return;
    if (event.key === 'Escape' && !this.rebootDialog.open) {
      event.preventDefault();
      this.close();
      return;
    }
    if (this.rebootDialog.open || event.key !== 'Tab') return;

    const focusable = Array.from(this.drawer.querySelectorAll<HTMLElement>(FOCUSABLE)).filter(
      (element) => !element.hidden && element.offsetParent !== null,
    );
    if (focusable.length === 0) return;
    const first = focusable[0];
    const last = focusable[focusable.length - 1];
    const active = document.activeElement;

    if (event.shiftKey && (active === first || !this.drawer.contains(active))) {
      event.preventDefault();
      last.focus();
    } else if (!event.shiftKey && (active === last || !this.drawer.contains(active))) {
      event.preventDefault();
      first.focus();
    }
  }

  private renderState(state: State): void {
    this.stateJson.textContent = JSON.stringify(state, null, 2);
    this.sensorDiag.textContent =
      `ADC ${num(state.sensor.adcMv, 0)} mV · raw ${state.sensor.adcRaw} · ` +
      `${num(state.sensor.resistance, 0)} Ω · ${state.sensor.status}`;
  }

  private fillConfig(config: Config | null): void {
    if (!config) return;
    setIfNotFocused(this.gainKp, num(config.kp, 4, '0'));
    setIfNotFocused(this.gainKi, num(config.ki, 4, '0'));
    setIfNotFocused(this.gainKd, num(config.kd, 4, '0'));
    setIfNotFocused(this.sensorOffset, num(config.sensorOffset, 1, '0'));
    setIfNotFocused(this.ntcPullup, num(config.ntcPullupOhms, 0, '4700'));
    setIfNotFocused(this.maxTemp, num(config.maxTemperature, 0, '250'));
    setIfNotFocused(this.outputLimit, num(config.outputLimit, 0, '100'));
    this.gainNote.textContent = 'Gains are stored in NVS after a successful apply.';
  }

  private renderInfo(info: Info): void {
    this.deviceInfo.replaceChildren();
    const rows: Array<[string, string]> = [
      ['Firmware', `${info.firmware} ${info.version}`],
      ['Chip', info.chip],
      ['SDK', info.sdk],
      ['Core', info.core],
      ['Hostname', info.hostname],
      ['IP', info.ip || '--'],
      ['WiFi', `${info.wifi}${info.rssi ? ` · ${info.rssi} dBm` : ''}`],
      ['Uptime', duration(info.uptime)],
      ['Heap', `${Math.round(info.freeHeap / 1024)} KiB free`],
      ['Flash', `${Math.round(info.flashSize / 1024 / 1024)} MiB`],
      ['PSRAM', info.psramSize > 0 ? `${Math.round(info.psramSize / 1024 / 1024)} MiB` : 'none'],
      ['LittleFS', info.littlefsTotal > 0 ? `${Math.round(info.littlefsUsed / 1024)} / ${Math.round(info.littlefsTotal / 1024)} KiB` : 'not mounted'],
      ['Dashboard', info.dashboard ? 'installed' : 'missing'],
    ];
    for (const [key, value] of rows) {
      const row = document.createElement('div');
      const term = document.createElement('dt');
      term.textContent = key;
      const detail = document.createElement('dd');
      detail.textContent = value;
      row.append(term, detail);
      this.deviceInfo.appendChild(row);
    }
  }

  private async refreshInfo(): Promise<void> {
    try {
      const info = await api.getInfo();
      store.setInfo(info);
    } catch (error) {
      toast(errorText(error), 'warn');
    }
  }

  private async applyGains(): Promise<void> {
    const kp = parseNumber(this.gainKp);
    const ki = parseNumber(this.gainKi);
    const kd = parseNumber(this.gainKd);
    if (kp === null || ki === null || kd === null) {
      toast('All three gains are required', 'warn');
      return;
    }
    if (kp < 0 || ki < 0 || kd < 0) {
      toast('Gains must be zero or positive', 'warn');
      return;
    }

    try {
      const reply = await api.postPid(kp, ki, kd);
      toast(reply.text || 'PID gains updated', 'success');
      const config = await api.getConfig();
      store.setConfig(config);
    } catch (error) {
      toast(errorText(error), 'error');
      this.fillConfig(store.config);
    }
  }

  private async saveLimits(): Promise<void> {
    const maxTemperature = parseNumber(this.maxTemp);
    const outputLimit = parseNumber(this.outputLimit);
    if (maxTemperature === null || outputLimit === null) {
      toast('Max temperature and output limit are required', 'warn');
      return;
    }
    if (maxTemperature <= 0 || maxTemperature > 350) {
      toast('Max temperature must be between 1 and 350 °C', 'warn');
      return;
    }
    if (outputLimit < 0 || outputLimit > 100) {
      toast('Output limit must be between 0 and 100 %', 'warn');
      return;
    }

    try {
      await api.postConfig({ maxTemperature, outputLimit });
      toast('Safety limits saved', 'success');
      const config = await api.getConfig();
      store.setConfig(config);
    } catch (error) {
      toast(errorText(error), 'error');
      this.fillConfig(store.config);
    }
  }

  private async saveCalibration(): Promise<void> {
    const offset = parseNumber(this.sensorOffset);
    const pullup = parseNumber(this.ntcPullup);
    if (offset === null || pullup === null) {
      toast('Offset and pull-up are required', 'warn');
      return;
    }
    if (pullup <= 0) {
      toast('Pull-up must be positive', 'warn');
      return;
    }

    try {
      await api.postConfig({ sensorOffset: offset, ntcPullupOhms: pullup });
      toast('Sensor calibration saved', 'success');
      const config = await api.getConfig();
      store.setConfig(config);
    } catch (error) {
      toast(errorText(error), 'error');
      this.fillConfig(store.config);
    }
  }

  private async copyState(): Promise<void> {
    const text = this.stateJson.textContent ?? '';
    try {
      await navigator.clipboard.writeText(text);
      toast('State copied', 'success');
    } catch {
      const area = document.createElement('textarea');
      area.value = text;
      document.body.appendChild(area);
      area.select();
      document.execCommand('copy');
      area.remove();
      toast('State copied', 'success');
    }
  }

  private async reboot(): Promise<void> {
    this.rebootDialog.close();
    try {
      await api.postReboot();
      toast('Reboot requested', 'warn');
    } catch (error) {
      toast(errorText(error), 'error');
    }
  }
}
