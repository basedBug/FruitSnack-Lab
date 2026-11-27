import { api, errorText } from '../api';
import { toast } from '../components/toast';
import { duration, need, num, parseNumber, setIfNotFocused } from '../dom';
import { store } from '../store';
import type { Config, Info, PidGains, State } from '../types';

function isGain(value: number | null | undefined): value is number {
  return typeof value === 'number' && Number.isFinite(value);
}

function gainText(value: number | null | undefined): string {
  if (!isGain(value)) return '--';
  return String(Number(value.toFixed(4)));
}

function gainChanged(
  active: number | null | undefined,
  saved: number | null | undefined,
): boolean {
  if (!isGain(active) || !isGain(saved)) return isGain(active) !== isGain(saved);
  return Math.abs(active - saved) >= 0.00005;
}

function gainsDiffer(active: PidGains, saved: PidGains): boolean {
  return (
    gainChanged(active.kp, saved.kp) ||
    gainChanged(active.ki, saved.ki) ||
    gainChanged(active.kd, saved.kd)
  );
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
  private lastUptime: number | null = null;
  private appliedGains: { kp: number; ki: number; kd: number } | null = null;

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
    need<HTMLButtonElement>('save-gains').addEventListener('click', () => {
      void this.saveGains();
    });
    need<HTMLButtonElement>('reset-gains').addEventListener('click', () => {
      void this.resetGains();
    });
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

    store.subscribe<State>('state', (state) => {
      this.syncAfterReboot(state);
      this.renderState(state);
      this.renderGainNote();
    });
    store.subscribe<Config>('config', (config) => this.fillConfig(config));
    store.subscribe<Info>('info', (info) => this.renderInfo(info));

    if (store.state) {
      this.lastUptime = store.state.uptime;
      this.renderState(store.state);
      this.renderGainNote();
    }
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
      `ADC ${num(state.sensor.adcMv, 0)} mV · counts ${state.sensor.adcCounts} · ` +
      `${num(state.sensor.resistance, 0)} Ω · ${state.sensor.status}`;
  }

  private fillConfig(config: Config | null, gainSource: 'active' | 'saved' = 'active'): void {
    if (!config) return;
    const active = store.state?.pid.gains;
    const gains: PidGains =
      gainSource === 'active' && active && isGain(active.kp) && isGain(active.ki) && isGain(active.kd)
        ? active
        : config.pid;
    setIfNotFocused(this.gainKp, num(gains.kp, 6, '0'));
    setIfNotFocused(this.gainKi, num(gains.ki, 6, '0'));
    setIfNotFocused(this.gainKd, num(gains.kd, 6, '0'));
    setIfNotFocused(this.sensorOffset, num(config.sensor.offset, 1, '0'));
    setIfNotFocused(this.ntcPullup, num(config.sensor.pullupOhms, 0, '4700'));
    setIfNotFocused(this.maxTemp, num(config.control.maxTemperature, 0, '250'));
    setIfNotFocused(this.outputLimit, num(config.control.outputLimit, 0, '100'));
    this.renderGainNote();
  }

  private syncAfterReboot(state: State): void {
    const rebooted = this.lastUptime !== null && state.uptime + 2000 < this.lastUptime;
    this.lastUptime = state.uptime;
    if (rebooted) {
      this.appliedGains = null;
      this.fillConfig(store.config);
    }
  }

  private renderGainNote(): void {
    const saved = store.config;
    const active = store.state?.pid.gains;
    if (!saved) {
      this.gainNote.classList.remove('is-pending');
      this.gainNote.textContent = 'Apply changes the running controller. Save keeps gains after reboot.';
      return;
    }
    const savedText = `${gainText(saved.pid.kp)} / ${gainText(saved.pid.ki)} / ${gainText(saved.pid.kd)}`;
    const pending = active !== undefined && gainsDiffer(active, saved.pid);
    this.gainNote.classList.toggle('is-pending', pending);
    this.gainNote.textContent = pending
      ? `Applied gains are not saved (saved ${savedText}). Press Save gains to keep them.`
      : `Saved gains are active (${savedText}). Apply changes live; Save keeps them after reboot.`;
  }

  private renderInfo(info: Info): void {
    this.deviceInfo.replaceChildren();
    const rows: Array<[string, string]> = [
      ['Firmware', `${info.device.firmware} ${info.device.version}`],
      ['Chip', info.device.chip],
      ['SDK', info.device.sdk],
      ['Core', info.device.core],
      ['Hostname', info.network.hostname],
      ['IP', info.network.ip || '--'],
      ['WiFi', `${info.network.wifi}${info.network.rssi ? ` · ${info.network.rssi} dBm` : ''}`],
      ['Uptime', duration(info.uptime)],
      ['Heap', `${Math.round(info.memory.freeHeap / 1024)} KiB free`],
      ['Flash', `${Math.round(info.storage.flashSize / 1024 / 1024)} MiB`],
      ['PSRAM', info.memory.psramSize > 0 ? `${Math.round(info.memory.psramSize / 1024 / 1024)} MiB` : 'none'],
      ['LittleFS', info.storage.littlefsTotal > 0 ? `${Math.round(info.storage.littlefsUsed / 1024)} / ${Math.round(info.storage.littlefsTotal / 1024)} KiB` : 'not mounted'],
      ['Dashboard', info.storage.dashboard ? 'installed' : 'missing'],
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

  private readGains(): { kp: number; ki: number; kd: number } | null {
    const kp = parseNumber(this.gainKp);
    const ki = parseNumber(this.gainKi);
    const kd = parseNumber(this.gainKd);
    if (kp === null || ki === null || kd === null) {
      toast('All three gains are required', 'warn');
      return null;
    }
    if (kp < 0 || ki < 0 || kd < 0) {
      toast('Gains must be zero or positive', 'warn');
      return null;
    }
    return { kp, ki, kd };
  }

  private async applyGains(): Promise<void> {
    const gains = this.readGains();
    if (!gains) return;

    const previous = this.appliedGains;
    this.appliedGains = gains;
    try {
      await api.postPid(gains.kp, gains.ki, gains.kd, false);
      toast('PID gains applied · not saved', 'info');
      this.renderGainNote();
    } catch (error) {
      this.appliedGains = previous;
      toast(errorText(error), 'error');
      this.fillConfig(store.config);
    }
  }

  private async saveGains(): Promise<void> {
    const gains = this.readGains();
    if (!gains) return;

    this.appliedGains = gains;
    try {
      await api.postPid(gains.kp, gains.ki, gains.kd, true);
      this.appliedGains = null;
      toast('PID gains saved', 'success');
      const config = await api.getConfig();
      store.setConfig(config);
      this.fillConfig(config, 'saved');
    } catch (error) {
      toast(errorText(error), 'error');
      this.fillConfig(store.config);
    }
  }

  private async resetGains(): Promise<void> {
    const saved = store.config;
    if (!saved) {
      toast('Saved gains are unavailable', 'warn');
      return;
    }
    const kp = saved.pid.kp;
    const ki = saved.pid.ki;
    const kd = saved.pid.kd;
    if (!isGain(kp) || !isGain(ki) || !isGain(kd)) {
      toast('Saved gains are unavailable', 'warn');
      return;
    }

    this.fillConfig(saved, 'saved');

    const active = store.state?.pid.gains;
    const activeDiffers = active !== undefined && gainsDiffer(active, saved.pid);
    if (this.appliedGains === null && !activeDiffers) return;

    try {
      await api.postPid(kp, ki, kd, false);
      this.appliedGains = null;
      toast('Gains reset to saved values', 'info');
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
      await api.postConfig({ control: { maxTemperature, outputLimit } });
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
      await api.postConfig({ sensor: { offset, pullupOhms: pullup } });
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
