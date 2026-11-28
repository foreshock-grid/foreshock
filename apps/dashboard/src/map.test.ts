import { describe, expect, it } from "vitest";
import { project, ringPath } from "./map";

const view = { west: 0, east: 10, south: 0, north: 10 };

describe("project", () => {
  it("maps the view corners to the box", () => {
    const p = project(view, 100);
    expect(p.x(0)).toBe(0);
    expect(p.x(10)).toBeCloseTo(100);
    expect(p.y(10)).toBe(0);
    expect(p.y(0)).toBeCloseTo(p.height);
  });

  it("narrows longitude by the cosine of the mid latitude", () => {
    const p = project({ west: 0, east: 10, south: 50, north: 70 }, 100);
    expect(p.height).toBeCloseTo(
      (20 * 100) / (10 * Math.cos((60 * Math.PI) / 180)),
    );
  });
});

describe("ringPath", () => {
  it("closes the ring", () => {
    const p = project(view, 100);
    expect(ringPath([0, 10, 10, 10, 10, 0], p)).toBe(
      `M0.0,0.0L100.0,0.0L100.0,${p.height.toFixed(1)}Z`,
    );
  });

  it("is empty without points", () => {
    expect(ringPath([], project(view, 100))).toBe("");
  });
});
