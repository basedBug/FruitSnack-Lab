import { api, ApiError } from '../api';
import { ChartView } from '../components/chart';
import { ThermalRail } from '../components/thermal-rail';
import { toast } from '../components/toast';
import {
  clamp,
  duration,
  finite,
  maybe,
  need,
  num,
  parseNumber,
  setIfNotFocused,
  setText,
  whole,
} from '../dom';
import { store } from '../store';
import type { Connection, Mode, State } from '../types';

function errorText(error: unknown): string {
  if (error instanceof ApiError) return error.serverError ?? error.message;
  if (error instanceof Error) return error.message;
  return String(error);
}

function faultText(fault: string): { title: string; body: string } {
  switch (fault) {
    case 'sensor-short':
      return { title: 'Sensor short', body: 'The NTC divider is at 0 V. The heater is off.' };
    case 'sensor-open':
      return { title: 'Sensor open', body: 'The NTC divider is at the rail. The heater is off.' };
    case 'sensor-range':
      return { title: 'Sensor out of range', body: 'The NTC reading is outside the valid range. The heater is off.' };
    case 'overtemp':
      return { title: 'Overtemperature latch', body: 'The measured temperature exceeded the configured limit. The heater is off.' };
    case 'runaway':
      return { title: 'Thermal runaway latch', body: 'Heating was demanded without a temperature rise. The heater is off until reboot.' };
    case 'pwm-failure':
      return { title: 'PWM output detached', body: 'The LEDC channel did not attach. The heater output is disabled.' };
    default:
      return { title: 'Fault', body: fault };
  }
}

function phaseLabel(state: State): string {
  if (state.fault !== 'none') return state.fault.replaceAll('-', ' ');
  if (state.mode === 'manual') return 'manual';
  switch (state.phase) {
    case 'at-setpoint':
      return 'at setpoint';
    case 'idle':
      return 'idle';
    default:
      return state.phase;
  }
}

function visualPhase(state: State): string {
  if (state.fault !== 'none' || !state.pwmReady || state.phase === 'fault') return 'fault';
  if (state.mode === 'manual') return 'manual';
  return state.phase === 'idle' ? 'off' : state.phase;
}

function sensorLabel(state: State): string {
  if (!state.sensor.valid) return `sensor ${state.sensor.status}`;
  if (state.sensor.status === 'ok') return 'sensor ok';
  return `sensor ${state.sensor.status}`;
}

function setStatus(element: HTMLElement, state: string, text: string): void {
  element.dataset.state = state;
  element.title = text;
  const label = element.querySelector('.status-text');
  if (label) label.textContent = text;
  else element.textContent = text;
}

function updateRangeFill(input: HTMLInputElement, value: number): void {
  const min = Number(input.min || 0);
  const max = Number(input.max || 100);
  const percentage = max > min ? clamp(((value - min) / (max - min)) * 100, 0, 100) : 0;
  input.style.setProperty('--fill', `${percentage.toFixed(1)}%`);
}

export class DashboardView {
  private readonly rail = new ThermalRail();
  private readonly chart = new ChartView();
  private state: State | null = null;
  private connection: Connection = 'offline';
  private setpointTimer: number | null = null;
  private manualTimer: number | null = null;

  private readonly heroPanel = need<HTMLElement>('hero-panel');
  private readonly stateChip = need<HTMLElement>('state-chip');
  private readonly sensorChip = need<HTMLElement>('sensor-chip');
  private readonly heaterPill = need<HTMLElement>('heater-pill');
  private readonly spInput = need<HTMLInputElement>('sp-input');
  private readonly spSlider = need<HTMLInputElement>('sp-slider');
  private readonly spMaxLabel = need<HTMLElement>('sp-max-label');
  private readonly spRangeMax = need<HTMLElement>('sp-range-max');
  private readonly manualInput = need<HTMLInputElement>('manual-input');
  private readonly manualSlider = need<HTMLInputElement>('manual-slider');
  private readonly manualBlock = need<HTMLElement>('manual-block');
  private readonly manualValue = need<HTMLElement>('manual-value');
  private readonly modeGroup = need<HTMLElement>('mode-group');
  private readonly modeNote = need<HTMLElement>('mode-note');
  private readonly faultBanner = need<HTMLElement>('fault-banner');
  private readonly sensorWarning = need<HTMLElement>('sensor-warning');
  private readonly safetyText = need<HTMLElement>('safety-text');
  private readonly safetyState = need<HTMLElement>('safety-state');
  private readonly limitSummary = need<HTMLElement>('limit-summary');
  private readonly liveLabel = need<HTMLElement>('live-label');
  private readonly probeInline = need<HTMLElement>('probe-inline');
  private readonly chartCaption = need<HTMLElement>('chart-caption');

  init(): void {
    this.chart.mount(need('temp-chart'), need('chart-empty'));
    this.bindControls();

    store.subscribe<State>('state', (state) => this.renderState(state));
    store.subscribe<'samples'>('samples', () => {
      this.chart.setSamples(store.samples);
      this.chart.setMaxTemperature(this.state?.maxTemperature ?? null);
    });
    store.subscribe<Connection>('connection', (connection) => this.renderConnection(connection));

    this.renderConnection(store.connection);
    if (store.state) this.renderState(store.state);
    this.chart.setSamples(store.samples);
    window.setInterval(() => this.renderAge(), 1000);
    this.renderAge();
  }

  resize(): void {
    this.chart.resize();
  }

  private bindControls(): void {
    this.spInput.addEventListener('change', () => {
      const value = parseNumber(this.spInput);
      if (value === null) {
        this.restoreSetpoint();
        toast('Setpoint cannot be empty', 'warn');
        return;
      }
      const target = clamp(value, 0, finite(this.state?.maxTemperature, 350));
      this.spInput.value = target.toFixed(0);
      this.spSlider.value = target.toFixed(0);
      updateRangeFill(this.spSlider, target);
      void this.sendSetpoint(target, false);
    });

    this.spSlider.addEventListener('input', () => {
      this.spInput.value = this.spSlider.value;
      const value = Number(this.spSlider.value);
      updateRangeFill(this.spSlider, value);
      this.queueSetpoint(value);
    });

    need<HTMLButtonElement>('sp-minus').addEventListener('click', () => {
      this.stepSetpoint(-1);
    });
    need<HTMLButtonElement>('sp-plus').addEventListener('click', () => {
      this.stepSetpoint(1);
    });

    this.modeGroup.querySelectorAll<HTMLButtonElement>('button[data-mode]').forEach((button) => {
      button.addEventListener('click', () => {
        const mode = button.dataset.mode as Mode;
        void this.sendMode(mode);
      });
    });

    this.manualInput.addEventListener('change', () => {
      const value = parseNumber(this.manualInput);
      if (value === null) {
        this.restoreManual();
        toast('Manual duty cannot be empty', 'warn');
        return;
      }
      const duty = clamp(value, 0, 100);
      this.manualInput.value = duty.toFixed(0);
      this.manualSlider.value = duty.toFixed(0);
      updateRangeFill(this.manualSlider, duty);
      void this.sendManual(duty, false);
    });

    this.manualSlider.addEventListener('input', () => {
      this.manualInput.value = this.manualSlider.value;
      const value = Number(this.manualSlider.value);
      updateRangeFill(this.manualSlider, value);
      this.queueManual(value);
    });

    need<HTMLButtonElement>('heater-off').addEventListener('click', () => {
      void this.sendMode('off');
    });

    document.querySelectorAll<HTMLButtonElement>('#chart-windows button[data-window]').forEach((button) => {
      button.addEventListener('click', () => {
        const seconds = Number(button.dataset.window ?? 60);
        document.querySelectorAll('#chart-windows button').forEach((item) => item.classList.remove('active'));
        button.classList.add('active');
        this.chartCaption.textContent = seconds === 60 ? 'last 60 s' : 'last 5 min';
        this.chart.setWindow(seconds);
      });
    });
  }

  private queueSetpoint(value: number): void {
    if (this.setpointTimer !== null) window.clearTimeout(this.setpointTimer);
    this.setpointTimer = window.setTimeout(() => {
      this.setpointTimer = null;
      void this.sendSetpoint(value, true);
    }, 200);
  }

  private queueManual(value: number): void {
    if (this.manualTimer !== null) window.clearTimeout(this.manualTimer);
    this.manualTimer = window.setTimeout(() => {
      this.manualTimer = null;
      void this.sendManual(value, true);
    }, 200);
  }

  private stepSetpoint(delta: number): void {
    const current = finite(this.state?.setpoint, finite(this.state?.temperature, 0));
    const maximum = finite(this.state?.maxTemperature, 350);
    const value = clamp(current + delta, 0, maximum);
    this.spInput.value = value.toFixed(0);
    this.spSlider.value = value.toFixed(0);
    updateRangeFill(this.spSlider, value);
    void this.sendSetpoint(value, false);
  }

  private async sendSetpoint(value: number, silent: boolean): Promise<void> {
    try {
      const reply = await api.postSetpoint(value);
      if (!reply.ok) throw new Error(reply.text || 'setpoint rejected');
      if (!silent) toast(reply.text || `setpoint = ${value.toFixed(1)} °C`, 'success');
    } catch (error) {
      this.restoreSetpoint();
      toast(errorText(error), 'error');
    }
  }

  private async sendMode(mode: Mode): Promise<void> {
    try {
      const reply = await api.postMode(mode);
      if (!reply.ok) throw new Error(reply.text || 'mode rejected');
      toast(reply.text || `mode = ${mode}`, 'success');
    } catch (error) {
      toast(errorText(error), 'error');
      if (this.state) this.renderState(this.state);
    }
  }

  private async sendManual(value: number, silent: boolean): Promise<void> {
    try {
      const reply = await api.postManual(value);
      if (!reply.ok) throw new Error(reply.text || 'manual duty rejected');
      if (!silent) toast(reply.text || `manual duty = ${value.toFixed(1)} %`, 'success');
    } catch (error) {
      this.restoreManual();
      toast(errorText(error), 'error');
    }
  }

  private restoreSetpoint(): void {
    if (!this.state) return;
    const value = finite(this.state.setpoint, 0);
    this.spInput.value = value.toFixed(0);
    this.spSlider.value = value.toFixed(0);
    updateRangeFill(this.spSlider, value);
  }

  private restoreManual(): void {
    if (!this.state) return;
    const value = finite(this.state.output, 0);
    this.manualInput.value = value.toFixed(0);
    this.manualSlider.value = value.toFixed(0);
    updateRangeFill(this.manualSlider, value);
  }

  private renderConnection(connection: Connection): void {
    this.connection = connection;
    document.body.dataset.conn = connection;
    setStatus(need('conn-pill'), connection, connection);

    const state = this.state;
    const online = connection === 'online';
    const enabled = online && state !== null && state.seq > 0;
    const heatingAllowed = enabled && !!state && state.fault === 'none' && state.pwmReady;
    const manualEnabled = enabled && !!state && state.mode === 'manual' && state.fault === 'none' && state.pwmReady;

    this.spInput.disabled = !enabled;
    this.spSlider.disabled = !enabled;
    need<HTMLButtonElement>('sp-minus').disabled = !enabled;
    need<HTMLButtonElement>('sp-plus').disabled = !enabled;
    need<HTMLButtonElement>('heater-off').disabled = !enabled;

    this.modeGroup.querySelectorAll<HTMLButtonElement>('button[data-mode]').forEach((button) => {
      const mode = button.dataset.mode;
      button.disabled = !enabled || (mode !== 'off' && !heatingAllowed);
    });

    this.manualInput.disabled = !manualEnabled;
    this.manualSlider.disabled = !manualEnabled;
    this.manualBlock.classList.toggle('is-locked', !manualEnabled);

    if (online && state) this.setHeaterPill(state.heaterOn);
    else this.setHeaterPill(false, false);

    this.liveLabel.textContent = online ? 'live' : 'stale';
    this.updateStateChip();
  }

  private updateStateChip(): void {
    const state = this.state;
    if (!state || state.seq === 0) {
      this.stateChip.textContent = 'waiting for loop';
      this.stateChip.dataset.phase = 'off';
      return;
    }
    if (this.connection === 'offline') {
      this.stateChip.textContent = 'offline';
      this.stateChip.dataset.phase = 'off';
      return;
    }
    if (this.connection === 'reconnecting') {
      this.stateChip.textContent = 'reconnecting';
      this.stateChip.dataset.phase = 'reconnecting';
      return;
    }
    this.stateChip.textContent = phaseLabel(state);
    this.stateChip.dataset.phase = visualPhase(state);
  }

  private renderState(state: State): void {
    this.state = state;
    if (state.seq === 0) {
      this.rail.clear();
      this.heroPanel.dataset.valid = 'false';
      setText('dash-temp', '--');
      setText('dash-setpoint', '--');
      setText('dash-delta', '--');
      setText('dash-output', '--');
      setText('dash-duty', '--');
      setText('dash-raw', '--');
      setText('dash-loop', '--');
      setText('rail-max', 'limit --');
      this.probeInline.textContent = '--';
      this.safetyText.textContent = 'Runaway guard armed';
      this.safetyState.textContent = 'armed';
      this.sensorChip.textContent = 'sensor --';
      this.sensorChip.dataset.tone = '';
      this.sensorWarning.hidden = true;
      this.faultBanner.hidden = true;
      document.body.classList.remove('has-fault');
      this.setHeaterPill(false);
      this.renderConnection(this.connection);
      return;
    }

    const maximum = finite(state.maxTemperature, 350);
    const temperature = state.sensor.valid ? maybe(state.temperature) : null;
    const setpoint = maybe(state.setpoint);
    const rawTemperature = state.sensor.valid ? maybe(state.temperatureRaw) : null;
    const phase = visualPhase(state);
    const faulted = state.fault !== 'none' || !state.pwmReady;

    this.rail.update(temperature, maximum, setpoint, phase);
    this.heroPanel.dataset.valid = temperature === null ? 'false' : 'true';
    document.body.classList.toggle('has-fault', faulted);

    setText('dash-temp', num(temperature, 1));
    setText('dash-setpoint', setpoint === null ? '--' : `${setpoint.toFixed(1)} °C`);
    setText(
      'dash-delta',
      setpoint === null || temperature === null
        ? '--'
        : `${setpoint - temperature >= 0 ? '+' : ''}${(setpoint - temperature).toFixed(1)} °C to target`,
    );
    setText('state-chip', phaseLabel(state));
    this.stateChip.dataset.phase = phase;
    this.setHeaterPill(state.heaterOn);
    this.sensorChip.textContent = sensorLabel(state);
    this.sensorChip.dataset.tone = !state.sensor.valid ? 'error' : state.sensor.status !== 'ok' ? 'warn' : '';

    setText('dash-output', state.pwmReady ? `${num(state.output, 1)} %` : '--');
    setText('dash-duty', state.pwmReady ? `${whole(state.duty)} / 255` : '--');
    setText('dash-raw', rawTemperature === null ? '--' : `${num(rawTemperature, 2)} °C`);
    setText('dash-loop', `${num(state.loopHz, 0)} Hz`);
    setText('rail-max', `max ${maximum.toFixed(0)} °C`);

    this.spMaxLabel.textContent = `max ${maximum.toFixed(0)} °C`;
    this.spRangeMax.textContent = `${maximum.toFixed(0)} °C`;
    this.spSlider.max = maximum.toFixed(0);
    this.spInput.max = maximum.toFixed(0);
    setIfNotFocused(this.spInput, setpoint === null ? '' : setpoint.toFixed(0));
    if (document.activeElement !== this.spSlider) {
      this.spSlider.value = setpoint === null ? '0' : setpoint.toFixed(0);
    }
    updateRangeFill(this.spSlider, setpoint ?? 0);

    this.modeGroup.querySelectorAll<HTMLButtonElement>('button[data-mode]').forEach((button) => {
      const active = button.dataset.mode === state.mode;
      button.classList.toggle('active', active);
      button.setAttribute('aria-checked', active ? 'true' : 'false');
    });

    const manualEnabled = state.mode === 'manual' && state.fault === 'none' && state.pwmReady && this.connection === 'online';
    const duty = finite(state.output, 0);
    this.manualBlock.classList.toggle('is-locked', !manualEnabled);
    this.manualInput.disabled = !manualEnabled;
    this.manualSlider.disabled = !manualEnabled;
    this.manualValue.textContent = state.mode === 'manual' ? `${num(state.output, 1)} %` : 'manual only';
    setIfNotFocused(this.manualInput, duty.toFixed(0));
    if (document.activeElement !== this.manualSlider) this.manualSlider.value = duty.toFixed(0);
    updateRangeFill(this.manualSlider, duty);

    if (state.fault !== 'none') {
      this.modeNote.textContent = `Heating disabled: ${state.fault.replaceAll('-', ' ')}.`;
    } else if (!state.pwmReady) {
      this.modeNote.textContent = 'Heating disabled: PWM output is detached.';
    } else if (state.mode === 'manual') {
      this.modeNote.textContent = 'Open-loop control. The runaway supervisor remains active.';
    } else if (state.mode === 'pid') {
      this.modeNote.textContent = `Closed-loop control at ${num(state.loopHz, 0)} Hz.`;
    } else {
      this.modeNote.textContent = 'Output is off. Select PID or Manual to heat.';
    }

    this.safetyText.textContent = state.fault !== 'none'
      ? `${state.fault.replaceAll('-', ' ')} latched`
      : !state.pwmReady
        ? 'Output stage detached'
        : 'Runaway guard armed';
    this.safetyState.textContent = faulted ? 'latched' : 'armed';
    const outputLimit = store.config?.outputLimit;
    this.limitSummary.textContent = `max ${maximum.toFixed(0)} °C${typeof outputLimit === 'number' ? ` · limit ${outputLimit.toFixed(0)} %` : ''}`;

    this.renderFault(state);
    this.renderSensor(state);
    this.renderSystem(state);
    this.renderConnection(this.connection);
    this.renderAge();
    this.chart.setMaxTemperature(maximum);
  }

  private renderFault(state: State): void {
    if (state.fault === 'none' && state.pwmReady) {
      this.faultBanner.hidden = true;
      return;
    }
    const info = state.fault !== 'none'
      ? faultText(state.fault)
      : { title: 'Output stage detached', body: 'The LEDC channel did not attach. The heater output is disabled.' };
    setText('fault-title', info.title);
    setText('fault-text', info.body);
    this.faultBanner.hidden = false;
  }

  private renderSensor(state: State): void {
    let message = '';
    let tone = 'info';
    if (state.sensor.status === 'below-range') {
      message = 'NTC below the calibrated ADC range. The reading is only an upper bound.';
      tone = 'warn';
    } else if (!state.sensor.valid || state.fault.startsWith('sensor-')) {
      message = `Sensor ${state.sensor.status}. The heater is disabled.`;
      tone = 'error';
    } else if (state.sensor.status !== 'ok') {
      message = `Sensor status: ${state.sensor.status}`;
    }

    this.sensorWarning.hidden = message.length === 0;
    this.sensorWarning.textContent = message;
    this.sensorWarning.dataset.tone = tone;
  }

  private renderSystem(state: State): void {
    setText('sys-uptime', duration(state.uptime));
    setText('sys-loop', `${num(state.loopHz, 0)} Hz`);
    setText('sys-heap', `${Math.round(state.system.freeHeap / 1024)} KiB`);
    setText('sys-wifi', state.system.wifi);
    setText('sys-ip', state.system.ip || '--');
    setText('sys-rssi', state.system.rssi ? `${state.system.rssi} dBm` : '--');
    setText('loop-p', num(state.pid.p, 2));
    setText('loop-i', num(state.pid.i, 2));
    setText('loop-d', num(state.pid.d, 2));
    setText('loop-saturated', state.pid.saturated ? 'yes' : 'no');
    const adc = state.sensor.adcMv === null ? '--' : `${num(state.sensor.adcMv, 0)} mV`;
    const resistance = state.sensor.resistance === null ? '--' : `${num(state.sensor.resistance, 0)} Ω`;
    this.probeInline.textContent =
      `ADC ${adc} · raw ${state.sensor.adcRaw} · ${resistance} · ${state.sensor.status}`;
  }

  private setHeaterPill(on: boolean, known = true): void {
    this.heaterPill.dataset.on = on && known ? 'true' : 'false';
    this.heaterPill.dataset.known = known ? 'true' : 'false';
    const label = this.heaterPill.querySelector('.status-text');
    if (label) label.textContent = known ? (on ? 'heater on' : 'heater off') : 'heater ?';
    this.heaterPill.title = known ? (on ? 'heater on' : 'heater off') : 'heater state unavailable';
  }

  private renderAge(): void {
    if (!this.state) {
      setText('snapshot-age', 'waiting');
      return;
    }
    if (this.connection !== 'online') {
      setText('snapshot-age', 'stale');
      return;
    }
    const age = Math.max(0, Math.round((Date.now() - store.lastStateAt) / 1000));
    setText('snapshot-age', age < 2 ? 'just now' : `${age}s ago`);
  }
}
