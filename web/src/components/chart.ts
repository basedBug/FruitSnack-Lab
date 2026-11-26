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

export class ChartView {
  private el: HTMLElement | null = null;
  private empty: HTMLElement | null = null;
  private plot: uPlot | null = null;
  private samples: Sample[] = [];
  private windowSeconds = 60;
  private maxTemperature = 350;
  private xMin = 0;
  private xMax = 60;

  mount(el: HTMLElement, empty: HTMLElement): void {
    this.el = el;
    this.empty = empty;
    this.plot = new uPlot(this.options(), this.emptyData(), el);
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
    this.draw();
  }

  resize(): void {
    if (!this.el || !this.plot) return;
    const width = Math.max(1, Math.round(this.el.clientWidth));
    const height = Math.max(180, Math.round(this.el.clientHeight || 240));
    if (width < 2) return;
    this.plot.setSize({ width, height });
  }

  private emptyData(): uPlot.AlignedData {
    return [[], [], [], []] as unknown as uPlot.AlignedData;
  }

  private draw(): void {
    if (!this.plot) return;

    if (this.samples.length < 2) {
      this.xMin = 0;
      this.xMax = this.windowSeconds;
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
    const temperature = visible.map((sample) => (sample.temp > 0 ? sample.temp : null));
    const setpoint = visible.map((sample) => sample.sp);
    const output = visible.map((sample) => sample.out);
    this.plot.setData([x, temperature, setpoint, output] as uPlot.AlignedData);
  }

  private options(): uPlot.Options {
    return {
      width: 640,
      height: 240,
      padding: [10, 8, 2, 2],
      legend: { show: false },
      cursor: {
        drag: { x: true, y: false },
        points: { size: 5, width: 1 },
      },
      scales: {
        x: { time: false, range: () => [this.xMin, this.xMax] },
        temp: { range: () => [0, Math.max(1, this.maxTemperature)] },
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
