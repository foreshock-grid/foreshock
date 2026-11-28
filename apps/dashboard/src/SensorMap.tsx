import { topScore } from "./Alerts";
import type { Latest, Source } from "./api";
import basemap from "./basemap.json";
import { project, ringPath } from "./map";

const WIDTH = 1000;
const proj = project(basemap.view, WIDTH);
const land = basemap.countries
  .flatMap((c) => c.rings.map((r) => ringPath(r, proj)))
  .join("");

export function SensorMap(p: {
  sources: Source[];
  latest: Latest[] | null;
  threshold: number;
  selected: string;
  onSelect: (id: string) => void;
}) {
  const { view } = basemap;
  const inView = (s: Source) =>
    s.lat !== null &&
    s.lon !== null &&
    s.lat >= view.south &&
    s.lat <= view.north &&
    s.lon >= view.west &&
    s.lon <= view.east;
  const placed = p.sources.filter(inView);
  const unplaced = p.sources.filter((s) => !inView(s));
  return (
    <section className="panel">
      <h2>
        Sensor map <span className="unit">colour from the latest score</span>
      </h2>
      <svg
        className="map"
        viewBox={`0 0 ${WIDTH} ${proj.height.toFixed(0)}`}
        role="img"
        aria-label="Map of sources"
      >
        <defs>
          <clipPath id="map-view">
            <rect width={WIDTH} height={proj.height} />
          </clipPath>
        </defs>
        <g clipPath="url(#map-view)">
          <rect className="sea" width={WIDTH} height={proj.height} />
          <path className="land" d={land} />
        </g>
        {placed.map((s) => {
          const top = p.latest ? topScore(p.latest, s.id) : null;
          const state =
            top === null ? "none" : top.score >= p.threshold ? "alert" : "ok";
          const x = proj.x(s.lon ?? 0);
          const y = proj.y(s.lat ?? 0);
          return (
            <g
              key={s.id}
              className={`site ${state}${s.id === p.selected ? " selected" : ""}`}
              onClick={() => p.onSelect(s.id)}
            >
              <title>
                {`${s.id}${top ? `: score ${top.score.toFixed(0)}` : ""}`}
              </title>
              <circle cx={x} cy={y} r={9} />
              <text x={x + 14} y={y + 5}>
                {s.kind === "simulation" ? `${s.id} (simulation)` : s.id}
              </text>
            </g>
          );
        })}
      </svg>
      {unplaced.length > 0 && (
        <p className="unit">
          Not on the map (no location or outside the view):{" "}
          {unplaced.map((s) => s.id).join(", ")}
        </p>
      )}
      <p className="unit">Basemap: {basemap.source}.</p>
    </section>
  );
}
