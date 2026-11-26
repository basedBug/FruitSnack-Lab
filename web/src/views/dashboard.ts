import { api, ApiError } from '../api';
import { ChartView } from '../components/chart';
import { Gauge } from '../components/gauge';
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

export class DashboardView {
  private readonly gauge = new Gauge();
  private readonly chart = new ChartView();
  private state: State | null = null;
  private connection: Connection = 'offline';
  private setpointTimer: number | null = null;
  private manualTimer: number | null = null;

  private readonly spInput = need<HTMLInputElement>('sp-input');
  private readonly spSlider = need<HTMLInputElement>('sp-slider');
  private readonly spMaxLabel = need<HTMLElement>('sp-max-label');
  private readonly manualInput = need<HTMLInputElement>('manual-input');
  private readonly manualSlider = need<HTMLInputElement>('manual-slider');
  private readonly manualBlock = need<HTMLElement>('manual-block');
  private readonly modeGroup = need<HTMLElement>('mode-group');
  private readonly modeNote = need<HTMLElement>('mode-note');
  private readonly faultBanner = need<HTMLElement>('fault-banner');
  private readonly sensorWarning = need<HTMLElement>('sensor-warning');

  init(): void {
    this.chart.mount(need('temp-chart'));
    this.bindControls();
    this.bindRouting();

    store.subscribe<State>('state', (state) => this.renderState(state));
    store.subscribe<'samples'>('samples', () => {
      this.chart.setSamples(store.samples);
      this.chart.setMaxTemperature(this.state?.maxTemperature ?? null);
    });
    store.subscribe<Connection>('connection', (connection) => this.renderConnection(connection));

    this.renderConnection(store.connection);
    if (store.state) this.renderState(store.state);
    this.chart.setSamples(store.samples);
  }

  resize(): void {
    this.chart.resize();
  }

  private bindRouting(): void {
    document.querySelectorAll<HTMLElement>('[data-route]').forEach((link) => {
      link.addEventListener('click', () => {
        const route = link.dataset.route;
        if (route) window.location.hash = route;
      });
    });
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
      void this.sendSetpoint(target, false);
    });

    this.spSlider.addEventListener('input', () => {
      this.spInput.value = this.spSlider.value;
      this.queueSetpoint(Number(this.spSlider.value));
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
      void this.sendManual(duty, false);
    });

    this.manualSlider.addEventListener('input', () => {
      this.manualInput.value = this.manualSlider.value;
      this.queueManual(Number(this.manualSlider.value));
    });

    need<HTMLButtonElement>('heater-off').addEventListener('click', () => {
      void this.sendMode('off');
    });

    document.querySelectorAll<HTMLButtonElement>('#chart-windows button[data-window]').forEach((button) => {
      button.addEventListener('click', () => {
        const seconds = Number(button.dataset.window ?? 60);
        document.querySelectorAll('#chart-windows button').forEach((item) => item.classList.remove('active'));
        button.classList.add('active');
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
  }

  private restoreManual(): void {
    if (!this.state) return;
    const value = finite(this.state.output, 0);
    this.manualInput.value = value.toFixed(0);
    this.manualSlider.value = value.toFixed(0);
  }

  private renderConnection(connection: Connection): void {
    this.connection = connection;
    const pill = need<HTMLElement>('conn-pill');
    pill.textContent = connection;
    pill.dataset.state = connection;
    const consolePill = need<HTMLElement>('console-conn');
    consolePill.textContent = connection;
    consolePill.dataset.state = connection;

    const offline = connection === 'offline';
    if (offline) setText('state-chip', 'offline');
    const enabled = !offline && this.state !== null && this.state.seq > 0;
    this.spInput.disabled = !enabled;
    this.spSlider.disabled = !enabled;
    this.manualInput.disabled = !enabled;
    this.manualSlider.disabled = !enabled;
    need<HTMLButtonElement>('sp-minus').disabled = !enabled;
    need<HTMLButtonElement>('sp-plus').disabled = !enabled;
    need<HTMLButtonElement>('heater-off').disabled = !enabled;
    this.modeGroup.querySelectorAll<HTMLButtonElement>('button').forEach((button) => {
      const mode = button.dataset.mode;
      button.disabled = !enabled || (mode !== 'off' && !!this.state && (!this.state.pwmReady || this.state.fault !== 'none'));
    });
  }

  private renderState(state: State): void {
    this.state = state;
    if (state.seq === 0) {
      this.gauge.update(null, 350, null);
      setText('dash-temp', '--');
      setText('dash-setpoint', 'target --');
      setText('dash-output', '--');
      setText('dash-duty', '--');
      setText('dash-raw', '--');
      setText('dash-delta', '--');
      setText('state-chip', 'waiting for control loop');
      this.faultBanner.hidden = true;
      this.sensorWarning.hidden = true;
      this.renderConnection(this.connection);
      return;
    }

    const maximum = finite(state.maxTemperature, 350);
    const temperature = state.sensor.valid ? maybe(state.temperature) : null;
    const setpoint = maybe(state.setpoint);
    const rawTemperature = state.sensor.valid ? maybe(state.temperatureRaw) : null;

    this.gauge.update(temperature, maximum, setpoint);
    setText('dash-temp', num(temperature, 1));
    setText('dash-setpoint', setpoint === null ? 'target --' : `target ${setpoint.toFixed(1)} °C`);
    setText('dash-output', state.pwmReady ? `${num(state.output, 1)} %` : '--');
    setText('dash-duty', state.pwmReady ? whole(state.duty) : '--');
    setText('dash-raw', num(rawTemperature, 2));
    setText(
      'dash-delta',
      setpoint === null || temperature === null ? '--' : `${(setpoint - temperature >= 0 ? '+' : '')}${(setpoint - temperature).toFixed(1)} °C`,
    );

    setText(
      'state-chip',
      this.connection === 'offline'
        ? 'offline'
        : this.connection === 'reconnecting'
          ? 'reconnecting'
          : state.fault !== 'none'
            ? state.fault
            : state.phase,
    );
    const heaterPill = need<HTMLElement>('heater-pill');
    heaterPill.textContent = state.heaterOn ? 'heater on' : 'heater off';
    heaterPill.dataset.on = state.heaterOn ? 'true' : 'false';

    this.spMaxLabel.textContent = `max ${maximum.toFixed(0)} °C`;
    this.spSlider.max = maximum.toFixed(0);
    this.spInput.max = maximum.toFixed(0);
    setIfNotFocused(this.spInput, setpoint === null ? '' : setpoint.toFixed(0));
    if (document.activeElement !== this.spSlider) this.spSlider.value = setpoint === null ? '0' : setpoint.toFixed(0);

    this.modeGroup.querySelectorAll<HTMLButtonElement>('button[data-mode]').forEach((button) => {
      button.classList.toggle('active', button.dataset.mode === state.mode);
    });

    this.manualBlock.hidden = state.mode !== 'manual';
    if (state.mode === 'manual') {
      const duty = finite(state.output, 0);
      setIfNotFocused(this.manualInput, duty.toFixed(0));
      if (document.activeElement !== this.manualSlider) this.manualSlider.value = duty.toFixed(0);
    }

    if (state.fault !== 'none') {
      this.modeNote.textContent = `Heating disabled: ${state.fault}.`;
    } else if (!state.pwmReady) {
      this.modeNote.textContent = 'Heating disabled: PWM output is detached.';
    } else if (state.mode === 'manual') {
      this.modeNote.textContent = 'Open-loop control. The runaway supervisor remains active.';
    } else if (state.mode === 'pid') {
      this.modeNote.textContent = `Closed-loop control at ${num(state.loopHz, 0)} Hz.`;
    } else {
      this.modeNote.textContent = 'Output is off. Select PID or Manual to heat.';
    }

    this.renderFault(state);
    this.renderSensor(state);
    this.renderSystem(state);
    this.renderConnection(this.connection);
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
      message = 'NTC is below the ADC calibrated range; the reading is only an upper bound.';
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
    setText('sensor-diag', `adc ${num(state.sensor.adcMv, 0)} mV · raw ${state.sensor.adcRaw} · ${num(state.sensor.resistance, 0)} Ω · ${state.sensor.status}`);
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
  }
}
