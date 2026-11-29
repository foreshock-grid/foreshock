import { describe, expect, it } from "vitest";
import type { Latest } from "./api";
import { topScore } from "./Alerts";

function latest(source: string, model: string, score: number): Latest {
  return {
    source,
    model,
    score,
    t_us: 0,
    window_s: 600,
    reason: "",
    modes: [],
  };
}

describe("topScore", () => {
  it("takes the highest score of a source", () => {
    const l = [
      latest("a", "risk", 40),
      latest("a", "prony", 70),
      latest("b", "risk", 90),
    ];
    expect(topScore(l, "a")?.score).toBe(70);
    expect(topScore(l, "c")).toBeNull();
  });

  it("uses only confirmed scores when the source has them", () => {
    const l = [
      latest("a", "risk", 85),
      latest("a", "risk-confirmed", 30),
      latest("a", "prony", 95),
    ];
    expect(topScore(l, "a")?.model).toBe("risk-confirmed");
    expect(topScore(l, "a")?.score).toBe(30);
  });
});
