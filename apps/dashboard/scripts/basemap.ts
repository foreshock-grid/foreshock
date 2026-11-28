import { readFileSync, writeFileSync } from "node:fs";
import { argv, exit } from "node:process";

type Ring = [number, number][];
interface Feature {
  properties: { ISO_A2_EH: string };
  geometry:
    | { type: "Polygon"; coordinates: Ring[] }
    | { type: "MultiPolygon"; coordinates: Ring[][] };
}

const VIEW = { west: -12, east: 26, south: 35, north: 56 };
const MARGIN = 2;
const STEP = 0.05;

const [input, output] = argv.slice(2);
if (!input || !output) {
  console.error(
    "usage: node scripts/basemap.ts <ne_50m_admin_0_countries.geojson> <out.json>",
  );
  exit(2);
}

const clamp = (v: number, lo: number, hi: number) =>
  Math.min(hi, Math.max(lo, v));
const round = (v: number) => Math.round(v * 100) / 100;

function inView(ring: Ring): boolean {
  const lons = ring.map((p) => p[0]);
  const lats = ring.map((p) => p[1]);
  return (
    Math.max(...lons) >= VIEW.west - MARGIN &&
    Math.min(...lons) <= VIEW.east + MARGIN &&
    Math.max(...lats) >= VIEW.south - MARGIN &&
    Math.min(...lats) <= VIEW.north + MARGIN
  );
}

function thin(ring: Ring): number[] {
  const out: number[] = [];
  let last: [number, number] | null = null;
  for (const [rawLon, rawLat] of ring) {
    const lon = clamp(rawLon, VIEW.west - MARGIN, VIEW.east + MARGIN);
    const lat = clamp(rawLat, VIEW.south - MARGIN, VIEW.north + MARGIN);
    if (last && Math.hypot(lon - last[0], lat - last[1]) < STEP) continue;
    out.push(round(lon), round(lat));
    last = [lon, lat];
  }
  return out;
}

const features = (
  JSON.parse(readFileSync(input, "utf8")) as { features: Feature[] }
).features;
const countries = features
  .map((f) => {
    const polygons =
      f.geometry.type === "Polygon"
        ? [f.geometry.coordinates]
        : f.geometry.coordinates;
    const rings = polygons
      .map((p) => p[0])
      .filter(inView)
      .map(thin)
      .filter((r) => r.length >= 8);
    return { iso: f.properties.ISO_A2_EH, rings };
  })
  .filter((c) => c.rings.length > 0)
  .sort((a, b) => a.iso.localeCompare(b.iso));

writeFileSync(
  output,
  JSON.stringify({
    source: "Natural Earth 1:50m Admin 0 Countries v5.1.2, public domain",
    view: VIEW,
    countries,
  }),
);
console.error(
  `basemap: ${countries.length} countries, ${countries.reduce((n, c) => n + c.rings.length, 0)} rings`,
);
