import { clamp, finite } from '../dom';

export class ThermalRail {
  private readonly panel = document.getElementById('hero-panel') as HTMLElement;
  private readonly rail = document.getElementById('thermal-rail') as HTMLElement;
  private readonly fill = document.getElementById('rail-fill') as HTMLElement;
  private readonly target = document.getElementById('rail-target') as HTMLElement;
  private readonly marker = document.getElementById('rail-marker') as HTMLElement;

  update(
    value: number | null,
    max: number | null,
    target: number | null,
    phase: string,
  ): void {
    const maximum = Math.max(1, finite(max, 350));
    const current = finite(value, 0);
    const fraction = clamp(current / maximum, 0, 1);
    const targetValue = finite(target, NaN);

    this.panel.dataset.phase = phase;
    this.panel.dataset.valid = value === null ? 'false' : 'true';

    this.fill.style.width = `${(fraction * 100).toFixed(2)}%`;
    this.marker.style.left = `${(fraction * 100).toFixed(2)}%`;

    if (Number.isFinite(targetValue)) {
      const targetFraction = clamp(targetValue / maximum, 0, 1);
      this.target.style.opacity = '1';
      this.target.style.left = `${(targetFraction * 100).toFixed(2)}%`;
    } else {
      this.target.style.opacity = '0';
    }

    this.rail.setAttribute(
      'aria-label',
      Number.isFinite(targetValue)
        ? `Temperature ${current.toFixed(1)} of ${maximum.toFixed(0)} degrees Celsius, target ${targetValue.toFixed(1)}`
        : `Temperature ${value === null ? 'unavailable' : current.toFixed(1)} of ${maximum.toFixed(0)} degrees Celsius`,
    );
  }

  clear(): void {
    this.panel.dataset.phase = 'off';
    this.panel.dataset.valid = 'false';
    this.fill.style.width = '0%';
    this.marker.style.left = '0%';
    this.target.style.opacity = '0';
    this.rail.setAttribute('aria-label', 'Temperature unavailable');
  }
}
