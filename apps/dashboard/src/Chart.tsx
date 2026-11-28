import { useRef, type MouseEvent } from "react";
import type { GridEvent } from "./api";
import {
  extent,
  linear,
  linePath,
  niceTicks,
  tickLabel,
  timeTicks,
} from "./chart";

const W = 960;
const PAD = { left: 56, right: 16, top: 12, bottom: 24 };

export interface ChartProps {
  title: string;
  unit: string;
  from_us: number;
  to_us: number;
  xs: number[];
  ys: (number | null)[];
  height: number;
  domain?: [number, number];
  dots?: boolean;
  maxGap?: number;
  threshold?: number;
  events: GridEvent[];
  cursor: number | null;
  onCursor: (t_us: number | null) => void;
}

export function Chart(p: ChartProps) {
  const svg = useRef<SVGSVGElement>(null);
  const H = p.height;
  const sx = linear(p.from_us, p.to_us, PAD.left, W - PAD.right);
  const data = extent(p.ys);
  let [lo, hi] = p.domain ?? data ?? [0, 1];
  if (!p.domain && hi - lo < 1e-6) {
    lo -= 0.05;
    hi += 0.05;
  }
  const pad = p.domain ? 0 : (hi - lo) * 0.08;
  const sy = linear(lo - pad, hi + pad, H - PAD.bottom, PAD.top);
  const yTicks = niceTicks(lo - pad, hi + pad, 4);
  const xTicks = timeTicks(p.from_us, p.to_us, 8);

  function move(e: MouseEvent<SVGSVGElement>) {
    const box = svg.current?.getBoundingClientRect();
    if (!box) return;
    const x = ((e.clientX - box.left) / box.width) * W;
    if (x < PAD.left || x > W - PAD.right) return p.onCursor(null);
    p.onCursor(
      p.from_us +
        ((x - PAD.left) / (W - PAD.left - PAD.right)) * (p.to_us - p.from_us),
    );
  }

  return (
    <figure className="chart">
      <figcaption>
        {p.title} <span className="unit">{p.unit}</span>
      </figcaption>
      <svg
        ref={svg}
        viewBox={`0 0 ${W} ${H}`}
        onMouseMove={move}
        onMouseLeave={() => p.onCursor(null)}
        role="img"
        aria-label={p.title}
      >
        {p.events.map((e) => {
          const x0 = Math.max(sx(e.starts_us), PAD.left);
          const x1 = Math.min(sx(e.ends_us), W - PAD.right);
          if (x1 <= x0) return null;
          return (
            <rect
              key={e.id}
              className={`event ${e.label}`}
              x={x0}
              y={PAD.top}
              width={x1 - x0}
              height={H - PAD.top - PAD.bottom}
            >
              <title>{e.description}</title>
            </rect>
          );
        })}
        {yTicks.map((v) => (
          <g key={v} className="tick">
            <line x1={PAD.left} x2={W - PAD.right} y1={sy(v)} y2={sy(v)} />
            <text
              x={PAD.left - 6}
              y={sy(v)}
              textAnchor="end"
              dominantBaseline="middle"
            >
              {Number(v.toFixed(3))}
            </text>
          </g>
        ))}
        {xTicks.map((t) => (
          <text
            key={t}
            className="tick"
            x={sx(t)}
            y={H - 6}
            textAnchor="middle"
          >
            {tickLabel(t, p.to_us - p.from_us)}
          </text>
        ))}
        {p.threshold !== undefined && (
          <line
            className="threshold"
            x1={PAD.left}
            x2={W - PAD.right}
            y1={sy(p.threshold)}
            y2={sy(p.threshold)}
          />
        )}
        <path className="line" d={linePath(p.xs, p.ys, sx, sy, p.maxGap)} />
        {p.dots &&
          p.xs.map((x, i) => {
            const y = p.ys[i];
            return y === null ? null : (
              <circle key={x} className="dot" cx={sx(x)} cy={sy(y)} r={3} />
            );
          })}
        {p.cursor !== null && (
          <line
            className="cursor"
            x1={sx(p.cursor)}
            x2={sx(p.cursor)}
            y1={PAD.top}
            y2={H - PAD.bottom}
          />
        )}
        {data === null && (
          <text className="empty" x={W / 2} y={H / 2} textAnchor="middle">
            no data in this range
          </text>
        )}
      </svg>
    </figure>
  );
}
