export interface View {
  west: number;
  east: number;
  south: number;
  north: number;
}

export interface Projection {
  width: number;
  height: number;
  x: (lon: number) => number;
  y: (lat: number) => number;
}

export function project(view: View, width: number): Projection {
  const k = Math.cos((((view.south + view.north) / 2) * Math.PI) / 180);
  const scale = width / ((view.east - view.west) * k);
  return {
    width,
    height: (view.north - view.south) * scale,
    x: (lon) => (lon - view.west) * k * scale,
    y: (lat) => (view.north - lat) * scale,
  };
}

export function ringPath(flat: number[], p: Projection): string {
  let d = "";
  for (let i = 0; i + 1 < flat.length; i += 2) {
    d += `${i === 0 ? "M" : "L"}${p.x(flat[i]).toFixed(1)},${p.y(flat[i + 1]).toFixed(1)}`;
  }
  return d ? `${d}Z` : "";
}
