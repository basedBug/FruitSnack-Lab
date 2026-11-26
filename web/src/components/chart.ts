import uPlot from 'uplot';

import { clock } from '../dom';
import type { Sample } from '../types';

export class ChartView {
  private el: HTMLElement | null = null;
  private plot: uPlot | null = null;
  private samples: Sample[] = [];
  private windowSeconds = 60;
  private maxTemperature = 350;
  private xMin = 0;
  private xMax = 60;

  mount(el: HTMLElement): void {
    this.el = el;
    this.plot = new uPlot(this.options(), this.emptyData(), el);
    this.resize();
  }

  setSamples(samples: Sample[]): void {
    this.samples = samples;
    this.draw();
  }

  setMaxTemperature(value: number | null): void {
    if (typeof value === 'number' && Number.isFinite(value) && value > 0) {
      this.maxTemperature = value;
    }
  }

  setWindow(seconds: number): void {
    this.windowSeconds = seconds;
    this.draw();
  }

  resize(): void {
    if (!this.el || !this.plot) return;
    const width = this.el.clientWidth > 0 ? this.el.clientWidth : 320;
    this.plot.setSize({ width, height: 280 });
  }

  private emptyData(): uPlot.AlignedData {
    return [[], [], [], []] as unknown as uPlot.AlignedData;
  }

  private draw(): void {
    if (!this.plot) return;

    if (this.samples.length === 0) {
      this.xMin = 0;
      this.xMax = this.windowSeconds;
      this.plot.setData(this.emptyData());
      return;
    }

    const latestSeconds = Math.max(1, this.samples[this.samples.length - 1].t / 1000);
    this.xMin = Math.max(0, latestSeconds - this.windowSeconds);
    this.xMax = latestSeconds;

    const visible = this.samples.filter((sample) => sample.t / 1000 >= this.xMin);
    const x = visible.map((sample) => sample.t / 1000);
    const temperature = visible.map((sample) => sample.temp);
    const setpoint = visible.map((sample) => sample.sp);
    const output = visible.map((sample) => sample.out);
    this.plot.setData([x, temperature, setpoint, output] as uPlot.AlignedData);
  }

  private options(): uPlot.Options {
    return {
      width: 640,
      height: 280,
      padding: [12, 16, 8, 8],
      legend: { show: true },
      cursor: { drag: { x: true, y: false } },
      scales: {
        x: { range: () => [this.xMin, this.xMax] },
        temp: { range: () => [0, Math.max(1, this.maxTemperature)] },
        out: { range: () => [0, 100] },
      },
      axes: [
        {
          stroke: '#73737c',
          grid: { stroke: '#e4e3dd' },
          values: (_u, splits) => splits.map((value) => clock(value * 1000)),
        },
        {
          scale: 'temp',
          stroke: '#73737c',
          grid: { stroke: '#e4e3dd' },
          size: 44,
          values: (_u, splits) => splits.map((value) => `${Math.round(value)}`),
        },
        {
          scale: 'out',
          side: 1,
          stroke: '#a85a06',
          grid: { show: false },
          size: 44,
          values: (_u, splits) => splits.map((value) => `${Math.round(value)}%`),
        },
      ],
      series: [
        {},
        {
          label: 'Temperature',
          scale: 'temp',
          stroke: '#1d4ed8',
          width: 2,
          points: { show: false },
        },
        {
          label: 'Setpoint',
          scale: 'temp',
          stroke: '#73737c',
          width: 1.5,
          dash: [6, 4],
          points: { show: false },
        },
        {
          label: 'Output',
          scale: 'out',
          stroke: '#a85a06',
          width: 1.5,
          points: { show: false },
        },
      ],
    };
  }
}
