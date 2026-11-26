import { finite } from '../dom';

const CX = 120;
const CY = 110;
const RADIUS = 90;
const START_DEG = 135;
const SWEEP_DEG = 270;

function point(angleDeg: number, radius: number): { x: number; y: number } {
  const rad = (angleDeg * Math.PI) / 180;
  return { x: CX + radius * Math.cos(rad), y: CY + radius * Math.sin(rad) };
}

function arcPath(): string {
  const start = point(START_DEG, RADIUS);
  const end = point(START_DEG + SWEEP_DEG, RADIUS);
  return `M ${start.x.toFixed(2)} ${start.y.toFixed(2)} A ${RADIUS} ${RADIUS} 0 1 1 ${end.x.toFixed(2)} ${end.y.toFixed(2)}`;
}

export class Gauge {
  private readonly fill: SVGPathElement;
  private readonly target: SVGLineElement;
  private readonly svg: SVGSVGElement;
  private length = 1;

  constructor() {
    this.svg = document.getElementById('gauge') as unknown as SVGSVGElement;
    this.fill = document.getElementById('gauge-fill') as unknown as SVGPathElement;
    this.target = document.getElementById('gauge-target') as unknown as SVGLineElement;
    const track = document.getElementById('gauge-track') as unknown as SVGPathElement;
    const path = arcPath();
    track.setAttribute('d', path);
    this.fill.setAttribute('d', path);
    this.length = this.fill.getTotalLength();
    this.fill.style.strokeDasharray = `${this.length}`;
    this.fill.style.strokeDashoffset = `${this.length}`;
    this.update(null, 350, null);
  }

  update(value: number | null, max: number | null, target: number | null): void {
    const maximum = Math.max(1, finite(max, 350));
    const current = finite(value, 0);
    const fraction = Math.min(1, Math.max(0, current / maximum));
    this.fill.style.strokeDashoffset = `${this.length * (1 - fraction)}`;

    const targetValue = finite(target, NaN);
    if (!Number.isFinite(targetValue)) {
      this.target.style.opacity = '0';
      return;
    }
    this.target.style.opacity = '1';
    const targetFraction = Math.min(1, Math.max(0, targetValue / maximum));
    const angle = START_DEG + SWEEP_DEG * targetFraction;
    const inner = point(angle, RADIUS - 11);
    const outer = point(angle, RADIUS + 11);
    this.target.setAttribute('x1', inner.x.toFixed(2));
    this.target.setAttribute('y1', inner.y.toFixed(2));
    this.target.setAttribute('x2', outer.x.toFixed(2));
    this.target.setAttribute('y2', outer.y.toFixed(2));
    this.svg.setAttribute(
      'aria-label',
      `Temperature ${current.toFixed(1)} of ${maximum.toFixed(0)} degrees Celsius, target ${targetValue.toFixed(1)}`,
    );
  }
}
