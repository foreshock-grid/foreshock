import { describe, expect, it } from "vitest";
import {
  extent,
  latestAtOrBefore,
  linear,
  linePath,
  nearestIndex,
  niceTicks,
  tickLabel,
  timeTicks,
  utc,
} from "./chart";

describe("chart helpers", () => {
  it("scales linearly", () => {
    const s = linear(0, 10, 100, 200);
    expect(s(5)).toBe(150);
    expect(linear(3, 3, 0, 1)(3)).toBe(0);
  });

  it("ignores missing values in the extent", () => {
    expect(extent([null, 2, NaN, -1, 5])).toEqual([-1, 5]);
    expect(extent([null])).toBeNull();
  });

  it("breaks the line at gaps", () => {
    const id = (v: number) => v;
    expect(linePath([0, 1, 2, 3], [1, null, 3, 4], id, id)).toBe(
      "M0.0,1.0M2.0,3.0L3.0,4.0",
    );
    expect(linePath([0, 1, 5, 6], [1, 2, 3, 4], id, id, 2)).toBe(
      "M0.0,1.0L1.0,2.0M5.0,3.0L6.0,4.0",
    );
  });

  it("makes round ticks", () => {
    expect(niceTicks(49.8, 50.2, 4)).toEqual([49.8, 49.9, 50, 50.1, 50.2]);
    expect(niceTicks(0, 100, 4)).toEqual([0, 50, 100]);
  });

  it("makes minute ticks in UTC", () => {
    const t0 = Date.UTC(2025, 3, 28, 9, 30) * 1000;
    const ticks = timeTicks(t0, t0 + 70 * 60e6, 6);
    expect(ticks.map((t) => utc(t))).toEqual([
      "09:30",
      "09:45",
      "10:00",
      "10:15",
      "10:30",
    ]);
    expect(utc(t0, true)).toBe("2025-04-28 09:30:00 UTC");
  });

  it("finds the nearest and latest points", () => {
    const xs = [10, 20, 30];
    expect(nearestIndex(xs, 24)).toBe(1);
    expect(nearestIndex(xs, 26)).toBe(2);
    expect(nearestIndex([], 1)).toBe(-1);
    expect(latestAtOrBefore(xs, 25)).toBe(1);
    expect(latestAtOrBefore(xs, 30)).toBe(2);
    expect(latestAtOrBefore(xs, 5)).toBe(-1);
  });
});

describe("long ranges", () => {
  it("steps whole days and labels dates", () => {
    const day = 86_400_000_000;
    const ticks = timeTicks(0, 60 * day, 6);
    expect(ticks[1] - ticks[0]).toBe(10 * day);
    expect(tickLabel(day, 2 * day)).toBe("01-02 00:00");
    expect(tickLabel(day, day / 2)).toBe("00:00");
  });
});
