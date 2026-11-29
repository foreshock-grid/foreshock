import { useEffect, useMemo, useState } from "react";
import {
  api,
  type GridEvent,
  type Latest,
  type Score,
  type Series,
  type Source,
} from "./api";
import { AlertList, SourceTable } from "./Alerts";
import { Chart } from "./Chart";
import { SensorMap } from "./SensorMap";
import { latestAtOrBefore, nearestIndex, utc } from "./chart";

const RECONSTRUCTION = {
  source: "energy-charts:DE-Freiburg",
  from: "2025-04-28T09:30Z",
  to: "2025-04-28T10:40Z",
};
const LIVE_MINUTES = 30;
const LIVE_REFRESH_MS = 10_000;
const TYPING_MS = 400;
const DEFAULT_THRESHOLD = 60;

interface Loaded {
  source: string;
  series: Series;
  scores: Score[];
}

function iso(text: string): string | null {
  const t = Date.parse(text);
  return Number.isFinite(t) ? new Date(t).toISOString() : null;
}

function liveRange() {
  const now = Date.now();
  return {
    from: new Date(now - LIVE_MINUTES * 60_000).toISOString(),
    to: new Date(now).toISOString(),
  };
}

export function App() {
  const [sources, setSources] = useState<Source[]>([]);
  const [events, setEvents] = useState<GridEvent[]>([]);
  const [source, setSource] = useState("");
  const [from, setFrom] = useState(RECONSTRUCTION.from);
  const [to, setTo] = useState(RECONSTRUCTION.to);
  const [live, setLive] = useState(false);
  const [loaded, setLoaded] = useState<Loaded | null>(null);
  const [model, setModel] = useState("");
  const [latest, setLatest] = useState<Latest[]>([]);
  const [thresholdText, setThresholdText] = useState(String(DEFAULT_THRESHOLD));
  const [latestError, setLatestError] = useState(false);
  const [cursor, setCursor] = useState<number | null>(null);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    Promise.all([api.sources(), api.events()])
      .then(([s, e]) => {
        setSources(s);
        setEvents(e);
        setSource(
          s.find((x) => x.id === RECONSTRUCTION.source)?.id ?? s[0]?.id ?? "",
        );
      })
      .catch((e: Error) => setError(e.message));
  }, []);

  useEffect(() => {
    const q = { source, from: iso(from), to: iso(to) };
    if (!q.source || !q.from || !q.to || q.to <= q.from) return;
    const query = { source: q.source, from: q.from, to: q.to };
    const abort = new AbortController();
    const timer = setTimeout(
      () => {
        Promise.all([
          api.samples(query, 2400, abort.signal),
          api.scores(query, abort.signal),
        ])
          .then(([series, scores]) => {
            setLoaded({ source: query.source, series, scores });
            api.latest().then(
              (l) => {
                setLatest(l);
                setLatestError(false);
              },
              () => setLatestError(true),
            );
            setError(null);
          })
          .catch((e: Error) => {
            if (e.name !== "AbortError") setError(e.message);
          });
      },
      live ? 0 : TYPING_MS,
    );
    return () => {
      clearTimeout(timer);
      abort.abort();
    };
  }, [source, from, to, live]);

  useEffect(() => {
    if (!live) return;
    const tick = () => {
      if (document.hidden) return;
      const r = liveRange();
      setFrom(r.from);
      setTo(r.to);
    };
    tick();
    const id = setInterval(tick, LIVE_REFRESH_MS);
    document.addEventListener("visibilitychange", tick);
    return () => {
      clearInterval(id);
      document.removeEventListener("visibilitychange", tick);
    };
  }, [live]);

  const range = useMemo(() => {
    const f = Date.parse(from) * 1000;
    const t = Date.parse(to) * 1000;
    return Number.isFinite(f) && Number.isFinite(t) && t > f ? { f, t } : null;
  }, [from, to]);

  const current = loaded?.source === source ? loaded : null;
  const series = current?.series ?? null;
  const models = useMemo(
    () => [
      ...new Set(
        (current?.scores ?? []).map((s) => `${s.model} ${s.window_s}`),
      ),
    ],
    [current],
  );
  const shownModel = models.includes(model) ? model : (models[0] ?? "");
  const shown = useMemo(
    () =>
      (current?.scores ?? [])
        .filter((s) => `${s.model} ${s.window_s}` === shownModel)
        .sort((a, b) => a.t_us - b.t_us),
    [current, shownModel],
  );
  const meta = sources.find((s) => s.id === source);
  const parsedThreshold = Number(thresholdText);
  const threshold =
    thresholdText.trim() !== "" &&
    Number.isFinite(parsedThreshold) &&
    parsedThreshold >= 0 &&
    parsedThreshold <= 100
      ? parsedThreshold
      : DEFAULT_THRESHOLD;

  const readout = useMemo(() => {
    if (cursor === null) {
      const top = shown.reduce<Score | null>(
        (a, s) => (a && a.score >= s.score ? a : s),
        null,
      );
      return {
        t: top?.t_us ?? null,
        hz: null as number | null,
        score: top,
        label: "highest score",
      };
    }
    const n = series ? nearestIndex(series.t_us, cursor) : -1;
    const i =
      series && n >= 0 && Math.abs(series.t_us[n] - cursor) <= series.bucket_us
        ? n
        : -1;
    const j = latestAtOrBefore(
      shown.map((s) => s.t_us),
      cursor,
    );
    return {
      t: cursor,
      hz: i >= 0 && series ? series.hz[i] : null,
      score: j >= 0 ? shown[j] : null,
      label: "at cursor",
    };
  }, [cursor, series, shown]);

  return (
    <main>
      <header>
        <h1>Foreshock</h1>
        <p>Grid instability detection from mains frequency</p>
      </header>

      <section className="controls">
        <label>
          Source
          <select value={source} onChange={(e) => setSource(e.target.value)}>
            {sources.map((s) => (
              <option key={s.id} value={s.id}>
                {s.id} ({s.kind === "simulation" ? "SIMULATION" : s.kind})
              </option>
            ))}
          </select>
        </label>
        <label>
          From
          <input
            value={from}
            disabled={live}
            onChange={(e) => setFrom(e.target.value)}
          />
        </label>
        <label>
          To
          <input
            value={to}
            disabled={live}
            onChange={(e) => setTo(e.target.value)}
          />
        </label>
        <label>
          Model
          <select value={shownModel} onChange={(e) => setModel(e.target.value)}>
            {models.map((m) => (
              <option key={m} value={m}>
                {m.replace(" ", ", ")} s
              </option>
            ))}
          </select>
        </label>
        <button
          onClick={() => {
            setLive(false);
            setSource(RECONSTRUCTION.source);
            setFrom(RECONSTRUCTION.from);
            setTo(RECONSTRUCTION.to);
          }}
        >
          28 April 2025 reconstruction
        </button>
        <label className="live">
          <input
            type="checkbox"
            checked={live}
            onChange={(e) => setLive(e.target.checked)}
          />
          Live (last {LIVE_MINUTES} min)
        </label>
        <label title="Set for the risk score from two labelled events; other models need their own value">
          Alert threshold (risk)
          <input
            type="number"
            min={0}
            max={100}
            value={thresholdText}
            onChange={(e) => setThresholdText(e.target.value)}
          />
        </label>
      </section>

      {meta?.kind === "simulation" && (
        <p className="banner">Simulated data: not a measurement.</p>
      )}
      {error && <p className="error">{error}</p>}

      {range && (
        <>
          <Chart
            title="Frequency"
            unit="Hz"
            from_us={range.f}
            to_us={range.t}
            xs={series?.t_us ?? []}
            ys={series?.hz ?? []}
            height={240}
            maxGap={series?.bucket_us}
            events={events}
            cursor={cursor}
            onCursor={setCursor}
          />
          <Chart
            title={`Instability score${shown[0] ? `, ${shown[0].window_s / 60} min windows` : ""}`}
            unit="0–100"
            from_us={range.f}
            to_us={range.t}
            xs={shown.map((s) => s.t_us)}
            ys={shown.map((s) => s.score)}
            height={180}
            domain={[0, 100]}
            dots
            threshold={threshold}
            events={events}
            cursor={cursor}
            onCursor={setCursor}
          />
        </>
      )}

      <section className="readout">
        {readout.t !== null && (
          <h2>
            {utc(readout.t, true)} <span className="unit">{readout.label}</span>
          </h2>
        )}
        {readout.hz !== null && <p>Frequency {readout.hz.toFixed(4)} Hz</p>}
        {readout.score ? (
          <>
            <p className="score">
              Score {readout.score.score.toFixed(0)}{" "}
              <span className="unit">
                window ending {utc(readout.score.t_us)}
              </span>
            </p>
            <p>{readout.score.reason}</p>
            {readout.score.modes.length > 0 && (
              <ul>
                {readout.score.modes.map((m) => (
                  <li key={m.hz}>
                    {m.hz.toFixed(3)} Hz, damping {(100 * m.damping).toFixed(1)}{" "}
                    %, amplitude {(1000 * m.amplitude).toFixed(1)} mHz
                  </li>
                ))}
              </ul>
            )}
          </>
        ) : (
          <p className="unit">No scores in this range.</p>
        )}
      </section>

      <AlertList scores={shown} threshold={threshold} onPick={setCursor} />
      <SensorMap
        sources={sources}
        latest={latestError ? null : latest}
        threshold={threshold}
        selected={source}
        onSelect={setSource}
      />
      <SourceTable
        sources={sources}
        latest={latestError ? null : latest}
        threshold={threshold}
        selected={source}
        onSelect={setSource}
      />

      {events
        .filter((e) => range && e.ends_us >= range.f && e.starts_us <= range.t)
        .map((e) => (
          <p key={e.id} className={`legend ${e.label}`}>
            {e.label === "instability"
              ? "Labelled instability"
              : "Labelled normal"}
            : {e.description}
          </p>
        ))}

      <footer>
        {meta?.licence && (
          <span>
            Data: {meta.id}, licence {meta.licence}.
          </span>
        )}
      </footer>
    </main>
  );
}
