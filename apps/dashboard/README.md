<div align="center">

# Foreshock dashboard

**Shows grid frequency and the instability score side by side, live or for any past range.**

[![ci](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml/badge.svg)](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml)
![TypeScript](https://img.shields.io/badge/typescript-5.9-3178c6)
![React](https://img.shields.io/badge/react-19-61dafb)

</div>

[![Dashboard on 28 April 2025](docs/hero.png)](docs/hero.png)

<sub>The 28 April 2025 reconstruction: Energy-Charts 1 s frequency measured in Freiburg (Fraunhofer ISE, CC BY 4.0) and the `band-power` score of 10-minute windows every 5 minutes. The shaded range is an example row of the events table, not a finished label; the cursor shows the frequency and the latest score at that time.</sub>

The dashboard is a single page that reads the [dashboard API](../../docs/architecture/CONTRACTS.md#6-dashboard-api-database--dashboard-v1) of [`services/api`](../../services/api/README.md). It charts any source in the database, sensors and public datasets alike, and explains each score in one sentence.

## Highlights

- **One cursor for both charts.** Frequency and score share the time axis; the panel below shows the value at the cursor, the score of the latest window ending before it and its reason.
- **Alerts against a threshold.** A provisional threshold (default 50, not yet evaluated on labelled events) draws a dashed line on the score chart, lists the windows at or above it in the shown range, and marks each source normal or alert from its latest scores.
- **Live or replay.** Live mode shows the last 30 minutes and refreshes every 10 s; the reconstruction button opens 28 April 2025 from 09:30 to 10:40 UTC.
- **Honest charts.** The server averages samples into whole sample periods, and the line breaks at every missing bucket instead of bridging the gap.
- **Labelled data stays labelled.** Simulated sources are marked in the source list and with a banner; labelled events are shaded; every source shows its licence.
- **Small.** React and hand-written SVG charts, no chart library: 72 kB of JavaScript gzipped.

## Usage

The quickest start is [`infra/demo.sh`](../../infra/README.md#demo), which loads the data, runs the engine and serves the dashboard. By hand, start the API with the built dashboard (database from [`infra/`](../../infra/README.md)):

```bash
cd apps/dashboard && npm ci && npm run build && cd ../..
cargo run --release -p foreshock-api -- --dashboard apps/dashboard/dist
```

Then open http://127.0.0.1:8080. For development with hot reload, keep the API running and use `npm run dev` in `apps/dashboard`; it proxies `/api` to `FORESHOCK_API` (default `http://127.0.0.1:8080`).

## Development

```bash
npm run lint
npm test
npm run build
```

`npm run format` applies Prettier. Lint is ESLint with `typescript-eslint` strict and the React hooks rules.

| Path | Contents |
|------|----------|
| `src/App.tsx` | controls, data loading, readout |
| `src/Chart.tsx` | SVG time chart with event shading and cursor |
| `src/chart.ts` | scales, ticks, paths and lookups, unit-tested in `src/chart.test.ts` |
| `src/api.ts` | API types and requests |
