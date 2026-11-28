export type Scale = (v: number) => number;

export function linear(d0: number, d1: number, r0: number, r1: number): Scale {
  const k = d1 === d0 ? 0 : (r1 - r0) / (d1 - d0);
  return (v) => r0 + (v - d0) * k;
}

export function extent(
  values: readonly (number | null)[],
): [number, number] | null {
  let lo = Infinity;
  let hi = -Infinity;
  for (const v of values) {
    if (v === null || !Number.isFinite(v)) continue;
    lo = Math.min(lo, v);
    hi = Math.max(hi, v);
  }
  return lo <= hi ? [lo, hi] : null;
}

export function linePath(
  xs: readonly number[],
  ys: readonly (number | null)[],
  sx: Scale,
  sy: Scale,
  maxGap = Infinity,
): string {
  let d = "";
  let pen = false;
  for (let i = 0; i < xs.length; i++) {
    const y = ys[i];
    if (y === null || y === undefined || !Number.isFinite(y)) {
      pen = false;
      continue;
    }
    if (i > 0 && xs[i] - xs[i - 1] > maxGap) pen = false;
    d += `${pen ? "L" : "M"}${sx(xs[i]).toFixed(1)},${sy(y).toFixed(1)}`;
    pen = true;
  }
  return d;
}

export function niceTicks(lo: number, hi: number, count: number): number[] {
  if (!(hi > lo) || count < 1) return [lo];
  const raw = (hi - lo) / count;
  const mag = 10 ** Math.floor(Math.log10(raw));
  const step =
    [1, 2, 5, 10].map((m) => m * mag).find((s) => s >= raw * (1 - 1e-9)) ??
    10 * mag;
  const out: number[] = [];
  for (let v = Math.ceil(lo / step) * step; v <= hi + step * 1e-9; v += step) {
    out.push(Number(v.toFixed(12)));
  }
  return out;
}

const MINUTE_US = 60e6;

export function timeTicks(
  from_us: number,
  to_us: number,
  count: number,
): number[] {
  const steps = [1, 2, 5, 10, 15, 30, 60, 120, 360, 720, 1440].map(
    (m) => m * MINUTE_US,
  );
  const raw = (to_us - from_us) / Math.max(count, 1);
  const day = 1440 * MINUTE_US;
  const step = steps.find((s) => s >= raw) ?? Math.ceil(raw / day) * day;
  const out: number[] = [];
  for (let t = Math.ceil(from_us / step) * step; t <= to_us; t += step)
    out.push(t);
  return out;
}

export function utc(t_us: number, withDate = false): string {
  const iso = new Date(t_us / 1000).toISOString();
  return withDate
    ? `${iso.slice(0, 10)} ${iso.slice(11, 19)} UTC`
    : iso.slice(11, 16);
}

export function tickLabel(t_us: number, span_us: number): string {
  const iso = new Date(t_us / 1000).toISOString();
  return span_us > 1440 * MINUTE_US
    ? `${iso.slice(5, 10)} ${iso.slice(11, 16)}`
    : iso.slice(11, 16);
}

export function nearestIndex(sorted: readonly number[], x: number): number {
  if (sorted.length === 0) return -1;
  let lo = 0;
  let hi = sorted.length - 1;
  while (hi - lo > 1) {
    const mid = (lo + hi) >> 1;
    if (sorted[mid] <= x) lo = mid;
    else hi = mid;
  }
  return Math.abs(sorted[hi] - x) < Math.abs(sorted[lo] - x) ? hi : lo;
}

export function latestAtOrBefore(sorted: readonly number[], x: number): number {
  let lo = 0;
  let hi = sorted.length;
  while (lo < hi) {
    const mid = (lo + hi) >> 1;
    if (sorted[mid] <= x) lo = mid + 1;
    else hi = mid;
  }
  return lo - 1;
}
