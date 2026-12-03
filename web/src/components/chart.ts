import uPlot from 'uplot';

import { clock } from '../dom';
import type { Sample } from '../types';

const COLORS = {
  text: '#818a97',
  grid: 'rgba(255, 255, 255, 0.055)',
  ticks: 'rgba(255, 255, 255, 0.09)',
  temperature: '#f5a524',
  setpoint: '#aab2be',
  output: '#6ea8fe',
};

function reading(value: number | null | undefined, digits: number, unit: string): string {
  if (typeof value !== 'number' || !Number.isFinite(value)) return '—';
  return `${value.toFixed(digits)} ${unit}`;
}

interface Tooltip {
  root: HTMLElement;
  time: HTMLElement;
  temperature: HTMLElement;
  setpoint: HTMLElement;
  output: HTMLElement;
}

export class ChartView {
  private el: HTMLElement | null = null;
  private empty: HTMLElement | null = null;
  private plot: uPlot | null = null;
  private tip: Tooltip | null = null;
  private samples: Sample[] = [];
  private windowSeconds = 60;
  private maxTemperature = 350;
  private xMin = 0;
  private xMax = 60;

  mount(el: HTMLElement, empty: HTMLElement): void {
    this.el = el;
    this.empty = empty;
    this.plot = new uPlot(this.options(), this.emptyData(), el);
    this.buildTooltip(el.parentElement);
    this.resize();

    const observer = new ResizeObserver(() => this.resize());
    observer.observe(el);
  }

  setSamples(samples: Sample[]): void {
    this.samples = samples;
    this.draw();
  }

  setMaxTemperature(value: number | null): void {
    if (typeof value === 'number' && Number.isFinite(value) && value > 0) {
      this.maxTemperature = value;
      this.draw();
    }
  }

  setWindow(seconds: number): void {
    this.windowSeconds = seconds;
    this.hideTooltip();
    this.draw();
  }

  resize(): void {
    if (!this.el || !this.plot) return;
    const width = Math.max(1, Math.round(this.el.clientWidth));
    const height = Math.max(260, Math.round(this.el.clientHeight || 340));
    if (width < 2) return;
    this.plot.setSize({ width, height });
  }

  private buildTooltip(host: HTMLElement | null): void {
    if (!host) return;

    const root = document.createElement('div');
    root.className = 'chart-tooltip';
    root.setAttribute('aria-hidden', 'true');

    const time = document.createElement('div');
    time.className = 'tip-time';
    time.textContent = '--:--';
    root.append(time);

    const addRow = (label: string, dotClass: string): HTMLElement => {
      const row = document.createElement('div');
      row.className = 'tip-row';

      const dot = document.createElement('i');
      dot.className = `tip-dot ${dotClass}`;
      const name = document.createElement('span');
      name.className = 'tip-label';
      name.textContent = label;
      const value = document.createElement('span');
      value.className = 'tip-value';
      value.textContent = '--';

      row.append(dot, name, value);
      root.append(row);
      return value;
    };

    const temperature = addRow('Temp', 'tip-dot-temp');
    const setpoint = addRow('Set', 'tip-dot-sp');
    const output = addRow('Out', 'tip-dot-out');

    host.append(root);
    this.tip = { root, time, temperature, setpoint, output };
  }

  private hideTooltip(): void {
    this.tip?.root.classList.remove('is-visible');
  }

  private syncTooltip(): void {
    const plot = this.plot;
    const tip = this.tip;
    if (!plot || !tip) return;

    const { idx, left, top } = plot.cursor;
    if (typeof idx !== 'number' || typeof left !== 'number' || typeof top !== 'number' || idx < 0 || left < 0) {
      this.hideTooltip();
      return;
    }

    const time = plot.data[0]?.[idx];
    if (typeof time !== 'number') {
      this.hideTooltip();
      return;
    }

    tip.time.textContent = clock(time * 1000);
    tip.temperature.textContent = reading(plot.data[1]?.[idx], 1, '°C');
    tip.setpoint.textContent = reading(plot.data[2]?.[idx], 1, '°C');
    tip.output.textContent = reading(plot.data[3]?.[idx], 0, '%');

    this.positionTooltip(left, top);
    tip.root.classList.add('is-visible');
  }

  private positionTooltip(left: number, top: number): void {
    const plot = this.plot;
    const tip = this.tip;
    const host = this.el?.parentElement;
    if (!plot || !tip || !host) return;

    const over = plot.over.getBoundingClientRect();
    const box = host.getBoundingClientRect();
    const width = tip.root.offsetWidth;
    const height = tip.root.offsetHeight;
    const gap = 14;
    const edge = 4;

    const plotLeft = over.left - box.left;
    const plotTop = over.top - box.top;
    const x = plotLeft + left;
    const y = plotTop + top;

    let tipLeft = x + gap;
    if (tipLeft + width > box.width - edge) tipLeft = x - width - gap;
    tipLeft = Math.max(edge, Math.min(tipLeft, box.width - width - edge));

    const minTop = plotTop + edge;
    const maxTop = plotTop + over.height - height - edge;
    let tipTop = y - height - gap;
    if (tipTop < minTop) tipTop = y + gap;
    tipTop = Math.max(minTop, Math.min(tipTop, maxTop));

    tip.root.style.left = `${Math.round(tipLeft)}px`;
    tip.root.style.top = `${Math.round(tipTop)}px`;
  }

  private emptyData(): uPlot.AlignedData {
    return [[], [], [], []] as unknown as uPlot.AlignedData;
  }

  private draw(): void {
    if (!this.plot) return;

    if (this.samples.length < 2) {
      this.xMin = 0;
      this.xMax = this.windowSeconds;
      this.hideTooltip();
      this.plot.setData(this.emptyData());
      if (this.empty) this.empty.hidden = false;
      return;
    }

    if (this.empty) this.empty.hidden = true;

    const latestSeconds = Math.max(1, this.samples[this.samples.length - 1].t / 1000);
    this.xMin = Math.max(0, latestSeconds - this.windowSeconds);
    this.xMax = latestSeconds;

    const visible = this.samples.filter((sample) => sample.t / 1000 >= this.xMin);
    const x = visible.map((sample) => sample.t / 1000);
    const temperature = visible.map(
      (sample) => (typeof sample.temp === 'number' && Number.isFinite(sample.temp) ? sample.temp : null),
    );
    const setpoint = visible.map((sample) => sample.sp);
    const output = visible.map((sample) => sample.out);
    this.plot.setData([x, temperature, setpoint, output] as uPlot.AlignedData);
  }

  // The temperature axis fits the visible band instead of always spanning
  // 0..maxTemperature, so low-temperature detail is not flattened into a
  // strip. The band is quantized to 5 degC steps and padded to keep the
  // 10 Hz redraws from jittering the scale.
  private tempRange(): [number, number] {
    const limit = Math.max(1, this.maxTemperature);
    let lo = Number.POSITIVE_INFINITY;
    let hi = Number.NEGATIVE_INFINITY;
    for (const sample of this.samples) {
      if (sample.t / 1000 < this.xMin) continue;
      for (const value of [sample.temp, sample.sp]) {
        if (typeof value === 'number' && Number.isFinite(value)) {
          if (value < lo) lo = value;
          if (value > hi) hi = value;
        }
      }
    }
    if (lo === Number.POSITIVE_INFINITY) return [0, limit];

    if (hi - lo < 20) {
      const mid = (lo + hi) / 2;
      lo = mid - 10;
      hi = mid + 10;
    }
    const pad = Math.max(5, (hi - lo) * 0.15);
    lo = Math.max(0, Math.floor((lo - pad) / 5) * 5);
    hi = Math.min(limit, Math.ceil((hi + pad) / 5) * 5);
    if (hi <= lo) return [0, limit];
    return [lo, hi];
  }

  private options(): uPlot.Options {
    return {
      width: 640,
      height: 340,
      padding: [10, 8, 2, 2],
      legend: { show: false },
      cursor: {
        x: true,
        y: false,
        drag: { x: false, y: false },
        points: { size: 5, width: 1 },
      },
      hooks: {
        setCursor: [() => this.syncTooltip()],
      },
      scales: {
        x: { time: false, range: () => [this.xMin, this.xMax] },
        temp: { range: () => this.tempRange() },
        out: { range: () => [0, 100] },
      },
      axes: [
        {
          stroke: COLORS.text,
          grid: { stroke: COLORS.grid, width: 1 },
          ticks: { stroke: COLORS.ticks, width: 1, size: 3 },
          font: '9px "Geist Mono Variable", monospace',
          values: (_u, splits) => splits.map((value) => clock(value * 1000)),
        },
        {
          scale: 'temp',
          stroke: COLORS.text,
          grid: { stroke: COLORS.grid, width: 1 },
          ticks: { stroke: COLORS.ticks, width: 1, size: 3 },
          size: 38,
          font: '9px "Geist Mono Variable", monospace',
          values: (_u, splits) => splits.map((value) => `${Math.round(value)}`),
        },
        {
          scale: 'out',
          side: 1,
          stroke: '#79a7ec',
          grid: { show: false },
          ticks: { stroke: COLORS.ticks, width: 1, size: 3 },
          size: 38,
          font: '9px "Geist Mono Variable", monospace',
          values: (_u, splits) => splits.map((value) => `${Math.round(value)}%`),
        },
      ],
      series: [
        {},
        {
          label: 'Temperature',
          scale: 'temp',
          stroke: COLORS.temperature,
          width: 1.75,
          points: { show: false },
        },
        {
          label: 'Setpoint',
          scale: 'temp',
          stroke: COLORS.setpoint,
          width: 1.25,
          dash: [5, 5],
          points: { show: false },
        },
        {
          label: 'Output',
          scale: 'out',
          stroke: COLORS.output,
          width: 1.25,
          points: { show: false },
        },
      ],
    };
  }
}
