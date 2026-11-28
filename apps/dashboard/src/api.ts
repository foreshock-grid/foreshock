export interface Source {
  id: string;
  kind: string;
  region: string | null;
  lat: number | null;
  lon: number | null;
  rate_hz: number | null;
  licence: string | null;
  last_seen_us: number | null;
}

export interface Series {
  bucket_us: number;
  t_us: number[];
  hz: (number | null)[];
  vrms: (number | null)[];
}

export interface Mode {
  hz: number;
  damping: number;
  amplitude: number;
}

export interface Score {
  t_us: number;
  model: string;
  window_s: number;
  score: number;
  reason: string;
  modes: Mode[];
}

export interface Latest extends Score {
  source: string;
}

export interface GridEvent {
  id: string;
  label: "instability" | "normal";
  starts_us: number;
  ends_us: number;
  description: string;
  reference: string;
}

export interface Query {
  source: string;
  from: string;
  to: string;
}

async function get<T>(
  path: string,
  params?: Record<string, string>,
  signal?: AbortSignal,
): Promise<T> {
  const url = params ? `${path}?${new URLSearchParams(params)}` : path;
  const res = await fetch(url, { signal });
  if (!res.ok) {
    throw new Error(`${res.status} ${await res.text()}`);
  }
  return (await res.json()) as T;
}

export const api = {
  sources: () => get<Source[]>("/api/sources"),
  events: () => get<GridEvent[]>("/api/events"),
  latest: () => get<Latest[]>("/api/latest"),
  samples: (q: Query, points: number, signal?: AbortSignal) =>
    get<Series>("/api/samples", { ...q, points: String(points) }, signal),
  scores: (q: Query, signal?: AbortSignal) =>
    get<Score[]>("/api/scores", { ...q }, signal),
};
