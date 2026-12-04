# Architecture

Interfaces between the parts: [Contracts](#contracts). Datasets: [Data](#data).

```
ESP32 sensor (sensor/)
  per-cycle frequency (zero crossings, GPS PPS time) + RMS voltage
        |
        | MQTT, foreshock/v1/<sensor>/cycles
        v
ingest service (services/ingest, C++)
        |
        v
TimescaleDB (schema infra/db, local stack in infra/)
        |
        v
stability engine (services/engine)
  sliding windows 5-20 min, Prony / ARMA -> frequency and damping per mode
        |
        v
risk model (services/engine)
  CUSUM / regime models + learned model -> score 0-100 with explanation
        |
        v
API (services/api, C++): HTTP JSON over the database, serves the dashboard
        |
        v
dashboard (apps/dashboard, TypeScript)
  sensor map, live score, alerts, 28 April reconstruction mode
```

## Repository layout

| Path | Contents |
|------|----------|
| [`sensor/`](sensor/README.md) | ESP32 sensor: parts, assembly, safety, firmware |
| [`services/`](services/README.md) | `foreshock-ingest` (MQTT to database), `foreshock-engine` (scores), `foreshock-api` (data, dashboard, status page) |
| [`apps/dashboard/`](apps/dashboard/README.md) | dashboard and 28 April reconstruction |
| [`infra/`](infra/README.md) | database schema, local stack, demo, site computer install |
| [`tools/`](tools/README.md) | virtual sensor and dataset download |
| `libs/` | C++ code shared by the services and tools, and the pinned HTTP library ([services](services/README.md#shared-code-libs)) |
| `brand/` | logo files |
| `data/` | local datasets, never versioned ([Data](#data)) |

Languages per part: [CONTRIBUTING.md](CONTRIBUTING.md#5-languages).

## Open choices

- Database: TimescaleDB, schema v1 in [Contracts](#2-storage-ingest-data-loaders--engine-dashboard-v1). ClickHouse stays an option if write volume demands it; switching is a team decision.

## Contracts

The interfaces between the parts of Foreshock. Each part is built against these, so the sensor, the ingest service, the data loaders, the engine and the dashboard can be developed in parallel. A change to a contract is agreed by the owners on both sides and bumps its version.

### 1. Sensor message (firmware → ingest), v1

MQTT, broker from `infra/`. The sensor id is part of the topic, so it is never repeated in the payload. On a site box with paired sensors the sensor connects with its id as MQTT user and its pairing code as password, and may publish only to its own two topics.

| Topic | QoS | Retained | Payload |
|-------|-----|----------|---------|
| `foreshock/v1/<sensor>/cycles` | 1 | no | one batch of mains cycles |
| `foreshock/v1/<sensor>/status` | 1 | yes | sensor metadata |

`<sensor>`: lowercase letters, digits and `-`, 1 to 32 characters, e.g. `fs-001`.

#### cycles

One JSON object with parallel arrays, one entry per mains cycle, in time order. The sensor sends one batch every 1–5 s (about 50–250 cycles; fewer radio wake-ups at 5 s); a batch holds 1 to 500 cycles.

```json
{
  "seq": 1842,
  "t_us": [1764331200000000, 1764331200020004],
  "hz": [49.9981, 49.9978],
  "vrms": [231.4, 231.5],
  "q": [0, 0]
}
```

| Field | Type | Meaning |
|-------|------|---------|
| `seq` | u32 | batch counter, 0 at power-on, +1 per batch, wraps; a gap means lost batches, a restart means the sensor lost power |
| `t_us` | i64[] | end of each cycle (rising zero crossing), Unix time in microseconds, GPS-disciplined when the sensor has a fix, otherwise network time (`q` bit `1`); strictly increasing |
| `hz` | f64[] | frequency of that cycle, `1 / period` |
| `vrms` | f32[] | RMS voltage over that cycle, volts at the socket |
| `q` | u8[] | quality bits: `1` no GPS fix (time from the local clock), `2` ADC clipped, `4` cycle interpolated, `8` mean of one second (summary mode) |

Summary mode cuts the radio traffic while the grid is calm. The sensor then sends one entry per second, the mean of its cycles, stamped at the middle of the second with `q` bit `8`, in a batch every 5 s. When a cycle is 0.1 Hz or more from 50 Hz, or its RMS voltage is outside 207–253 V, it sends every cycle from 10 s before to 60 s after it; a new trigger in that time extends it. Means and cycles share the same arrays in time order. A 1 s mean cannot show an oscillation above 0.5 Hz, so a sensor meant to watch faster modes sends every cycle.

The ingest service rejects a whole batch when the arrays differ in length, are empty or longer than 500, when `t_us` is not strictly increasing, when its last `t_us` is more than 60 s ahead of the receiving box's clock (a sensor clock running ahead would otherwise hold back that sensor's scoring until real time caught up), or when a value is not a finite number.

#### status

```json
{ "fw": "0.1.0", "lat": 38.7489, "lon": -9.1532 }
```

Sent on every connection. `lat` and `lon` come from the GPS fix and may be omitted until there is one.

### 2. Storage (ingest, data loaders → engine, dashboard), v1

PostgreSQL with TimescaleDB; the schema is [`infra/db/001_schema.sql`](infra/db/001_schema.sql), applied when the database is created. [`infra/db/002_compression.sql`](infra/db/002_compression.sql) compresses `samples` chunks older than 7 days (segmented by source, ordered by time; about 17× smaller on one day of simulated 50 Hz data); writes into compressed chunks still work, more slowly. Without TimescaleDB the same schema works on plain PostgreSQL with ordinary tables. A site box also applies [`infra/site/retention.sql`](infra/site/retention.sql): the continuous aggregate `samples_1s` (`time` at the start of each second, `source`, mean `hz` and `vrms`, and `n_hz`, `n_vrms` counts), refreshed every 5 minutes and read live for the newest data; raw `samples` chunks older than 30 days are dropped, so the engine can only rescore the last 30 days.

| Table | One row per | Written by | Read by |
|-------|-------------|------------|---------|
| `sources` | sensor or dataset | ingest (sensors), loaders (datasets) | engine, dashboard |
| `samples` | measurement: time, frequency, voltage, quality | ingest, loaders | engine, dashboard |
| `scores` | engine result for one source, model and window | engine | dashboard |
| `events` | labelled period for evaluation | data (KuroTori21) | engine evaluation |
| `power_events` | interruption or voltage excursion seen at a sensor ([`004_power.sql`](infra/db/004_power.sql)) | ingest | status page |
| `acks` | who acknowledged an alert on the status page, and when ([`005_acks.sql`](infra/db/005_acks.sql)) | api | status page |

- A source id is the sensor id (`fs-001`) or `<dataset>:<site>` for public data (`energy-charts:DE-Freiburg`). `kind` says which; `simulation` marks simulated data, which is always labelled as such.
- `samples` holds every rate: 50 Hz sensor cycles and 1 s public data. `rate_hz` in `sources` says which. A missing value in a dataset is a row with `hz` NULL.
- Loads are idempotent: `(source, time)` is the key of `samples`, and writers use `ON CONFLICT DO NOTHING`.
- `scores` are written as described in section 4.
- `power_events`: `kind` `interruption` is a gap of more than 10 s between two samples of a sensor from the last sample before to the first after, with `cause` ([`006_cause.sql`](infra/db/006_cause.sql)) from `seq`: `power` when the first batch after the gap restarted the count (the sensor lost power), `connection` when it kept counting (the sensor stayed on and its batches were lost on the way), NULL when the sensor's previous `seq` is unknown or the gap lies inside a batch; `sources.last_seq` keeps the newest `seq` across ingest restarts; `voltage` is RMS voltage outside 207–253 V (230 V ± 10 %, the EN 50160 band) for at least 1 s, with `value` the furthest voltage. Key `(source, kind, starts)`, written in the same transaction as the samples that close the event.

### 3. Engine input (database → engine), v1

The engine reads one source at a time and cuts it into sliding windows. Every model gets the same `Window`, whatever the source rate, so the code path is the same for 1 s public data and 50 Hz sensor cycles.

| Field | Meaning |
|-------|---------|
| `source` | source id |
| `end_us` | end of the window, Unix microseconds; the score is stored at this time |
| `rate_hz` | samples per second of the grid: `sources.rate_hz` |
| `hz` | frequency on a uniform grid of `window_s × rate_hz` points ending at `end_us`, linearly interpolated from the samples |
| `vrms` | voltage on the same grid, or absent when the voltage has no values, a gap or does not cover the window |

- A window is skipped, not scored, when two neighbouring samples with a frequency are more than `max_gap` apart (default 2 s) anywhere in it, or when it is not covered at both ends. The model never sees a missing value.
- Defaults: window 600 s, step 60 s. Allowed windows: 300 to 1200 s.
- `quality` bits are not used in v1.

### 4. Engine output (engine → dashboard), v1

One row in `scores` per source, model, window length and window end.

| Column | Meaning |
|--------|---------|
| `time` | window end |
| `source` | source id |
| `model` | model that produced it, e.g. `band-power`, `prony` |
| `window_s` | window length in seconds |
| `score` | 0 to 100; higher means less stable |
| `reason` | one sentence on what raised the score, for the dashboard |
| `modes` | JSON array of `{ "hz": f64, "damping": f64, "amplitude": f64 }`: oscillation modes found in the window; damping ratio as a fraction, amplitude in Hz; empty when the model does not estimate modes |

A rerun replaces the row with the same key, so a model can be scored again after a change.

In live mode the engine also writes `<model>-confirmed` (e.g. `risk-confirmed`) for each sensor scored in a round: the sensor's score held to the highest latest score of the other live sensors whose window ends within 60 s of its own, with the same `modes`; when there is none it is the sensor's own score.

### 5. Evaluation set (data → engine), v1

The `events` table. One row per labelled period:

| Column | Meaning |
|--------|---------|
| `id` | short id, e.g. `iberia-2025-04-28` |
| `label` | `instability` (the score should rise before `ends`) or `normal` (any alarm is a false alarm) |
| `starts`, `ends` | time range, UTC |
| `description` | one sentence |
| `reference` | source of the label: a row of the sources list or a report |

An event is not tied to one source: the evaluation scores every source that has samples in its range.

### 6. Dashboard API (database → dashboard), v1

HTTP, JSON, read-only, served by `services/api`. Times in requests are any PostgreSQL time format, e.g. `2025-04-28T10:00Z`; times in responses are Unix microseconds.

| Request | Response |
|---------|----------|
| `GET /api/sources` | array of `{ id, name, kind, region, lat, lon, rate_hz, licence, last_seen_us }`; `name` is the optional friendly name of a sensor (`sources.name`, at most 40 characters), `null` when not set |
| `GET /api/samples?source&from&to[&points]` | `{ bucket_us, t_us[], hz[], vrms[] }` |
| `GET /api/scores?source&from&to[&model]` | array of `{ t_us, model, window_s, score, reason, modes }`, rows of section 4 |
| `GET /api/latest` | array of `{ source, t_us, model, window_s, score, reason, modes }`: the most recent row of section 4 for each source, model and window length, among the rows within 24 h of that source's newest score |
| `GET /api/events` | array of `{ id, label, starts_us, ends_us, description, reference }`, rows of section 5 |

`samples` averages the source into buckets of `bucket_us`, a whole number of sample periods chosen so that the range gives about `points` buckets (default 2000, at most 10000; one more when the range is not aligned). Buckets are aligned to multiples of `bucket_us` since the Unix epoch, so the first `t_us` may lie before `from`; `from` and `to` are both inclusive. `t_us` is the bucket start; a bucket without samples has no entry, and a bucket without frequency or voltage has `null` there. On `samples` and `scores`, an unknown source is `404`, a bad time or `to` before `from` is `400`.

## Data

Dataset provenance; the download tool is in [tools](tools/README.md#fetch-energy-charts). Large data files are never committed. Raw downloads go to `data/raw/` and derived files to `data/processed/` (both ignored by git). Record each dataset here: what, where from, licence, date fetched, by whom.

| Dataset | Origin | Licence | Fetched | By | Local path |
|---------|--------|---------|---------|----|------------|
| Energy-Charts frequency, 28 Apr 2025, 09:30–10:40 UTC, 1 s, DE-Freiburg | `https://api.energy-charts.info/frequency` via `tools/fetch-energy-charts` | CC BY 4.0 (Fraunhofer ISE) | 2026-11-28 | trick230 | `data/raw/energy-charts/` |
| Energy-Charts frequency, 28 Apr 2025, 09:00–10:40 UTC, 1 s, DE-Freiburg | `https://api.energy-charts.info/frequency` via `tools/fetch-energy-charts` | CC BY 4.0 (Fraunhofer ISE) | 2026-11-28 | Markley807 | `data/raw/energy-charts/` |
| Energy-Charts frequency, the 1st and 15th of each month Jun 2022 – Nov 2025 (84 days), full days 00:00–24:00 UTC, 1 s, DE-Freiburg (normal reference days for the evaluation set) | `https://api.energy-charts.info/frequency` via `tools/fetch-energy-charts` | CC BY 4.0 (Fraunhofer ISE) | 2026-11-29 | trick230 | `data/raw/energy-charts/` |
| Energy-Charts frequency, 21 Jun 2024, 08:00–11:00 UTC, 1 s, DE-Freiburg (South-East Europe incident, exploratory) | `https://api.energy-charts.info/frequency` via `tools/fetch-energy-charts` | CC BY 4.0 (Fraunhofer ISE) | 2026-11-29 | trick230 | `data/raw/energy-charts/` |
| SIMULATION: virtual sensor network `fs-net-*` (illustrative positions, assumed local 0.63 Hz amplitudes), derived from the same Energy-Charts file | `tools/sensor-sim` via `infra/simulate-network.sh`, written to the local database only | derived from CC BY 4.0 (Fraunhofer ISE) | 2026-11-29 | Markley807 | database, source kind `simulation` |
| SIMULATION: virtual sensors `fs-sim-*`, 50 Hz cycles derived from the 09:00–10:40 UTC Energy-Charts file | `tools/sensor-sim` via `infra/simulate.sh`, written to the local database only | derived from CC BY 4.0 (Fraunhofer ISE) | 2026-11-29 | Markley807 | database, source kind `simulation` |
| Gridradar, 28 Apr 2025 | email request, academic use | per agreement | | | `data/raw/gridradar/` |
| KIT power grid frequency archive, TransnetBW 1 s: Dec 2016 and Dec 2017 (deviation in mHz, local time CET); Lisbon campaigns Feb 2018 and Jul–Aug 2019 | `https://power-grid-frequency.org/archive-database/` (OSF downloads) | none stated: evaluation only, cited, never redistributed | 2026-11-29 (2016, Lisbon), 2026-11-30 (2017) | trick230 | not kept; loaded into a local evaluation database only |
| NESO historic frequency (1 s) | NESO data portal | | | | `data/raw/neso/` |
| Iberian separation, 24 Jul 2021 | | | | | `data/raw/2021-07-24/` |
| Natural Earth 1:50m Admin 0 Countries v5.1.2 (map outlines) | `https://github.com/nvkelso/natural-earth-vector` | public domain | 2026-11-28 | trick230 | generated from it and committed as a dashboard asset: `apps/dashboard/src/basemap.json` (115 kB, 38 kB gzipped); the source file is not kept |

The demo places `energy-charts:DE-Freiburg` at 47.99° N, 7.85° E, the centre of the city of Freiburg, not the exact position of the meter.
