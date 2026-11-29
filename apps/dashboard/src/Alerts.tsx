import type { Latest, Score, Source } from "./api";
import { utc } from "./chart";

export function topScore(latest: Latest[], source: string): Latest | null {
  const own = latest.filter((l) => l.source === source);
  const confirmed = own.filter((l) => l.model.endsWith("-confirmed"));
  return (confirmed.length > 0 ? confirmed : own).reduce<Latest | null>(
    (a, l) => (a && a.score >= l.score ? a : l),
    null,
  );
}

export function SourceTable(p: {
  sources: Source[];
  latest: Latest[] | null;
  threshold: number;
  selected: string;
  onSelect: (id: string) => void;
}) {
  return (
    <section className="panel">
      <h2>Sources</h2>
      {p.latest === null && (
        <p className="error">Latest scores could not be loaded.</p>
      )}
      <table>
        <thead>
          <tr>
            <th>Source</th>
            <th>Kind</th>
            <th>Location</th>
            <th>Latest score</th>
            <th>Window ending</th>
            <th>Status</th>
          </tr>
        </thead>
        <tbody>
          {p.sources.map((s) => {
            const top = topScore(p.latest ?? [], s.id);
            const alert = top !== null && top.score >= p.threshold;
            return (
              <tr
                key={s.id}
                className={s.id === p.selected ? "selected" : undefined}
                onClick={() => p.onSelect(s.id)}
              >
                <td>{s.id}</td>
                <td>
                  {s.kind === "simulation" ? (
                    <span className="tag">simulation</span>
                  ) : (
                    s.kind
                  )}
                </td>
                <td>
                  {s.lat !== null && s.lon !== null
                    ? `${s.lat.toFixed(3)}, ${s.lon.toFixed(3)}`
                    : (s.region ?? "")}
                </td>
                <td>{top ? top.score.toFixed(0) : ""}</td>
                <td>{top ? utc(top.t_us, true) : ""}</td>
                <td>
                  {p.latest === null ? null : top === null ? (
                    <span className="unit">no scores</span>
                  ) : (
                    <span className={alert ? "status alert" : "status ok"}>
                      {alert ? "alert" : "normal"}
                    </span>
                  )}
                </td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </section>
  );
}

export function AlertList(p: {
  scores: Score[];
  threshold: number;
  onPick: (t_us: number) => void;
}) {
  const over = p.scores.filter((s) => s.score >= p.threshold);
  return (
    <section className="panel">
      <h2>
        Alerts in this range{" "}
        <span className="unit">score at or above {p.threshold}</span>
      </h2>
      {over.length === 0 ? (
        <p className="unit">No window reached the threshold.</p>
      ) : (
        <ul className="alerts">
          {over.map((s) => (
            <li key={s.t_us}>
              <button onClick={() => p.onPick(s.t_us)}>
                {utc(s.t_us, true)}
              </button>{" "}
              <span className="score-small">{s.score.toFixed(0)}</span>{" "}
              {s.reason}
            </li>
          ))}
        </ul>
      )}
    </section>
  );
}
