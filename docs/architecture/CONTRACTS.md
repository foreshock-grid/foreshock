# Contracts

The interfaces between the parts of Foreshock. Each part is built against these, so the sensor, the ingest service, the data loaders, the engine and the dashboard can be developed in parallel. A change to a contract is agreed by the owners on both sides and bumps its version.

Owner: trick230.

## 1. Sensor message (firmware → ingest), v1

MQTT, broker from `infra/`. The sensor id is part of the topic, so it is never repeated in the payload.

| Topic | QoS | Retained | Payload |
|-------|-----|----------|---------|
| `foreshock/v1/<sensor>/cycles` | 1 | no | one batch of mains cycles |
| `foreshock/v1/<sensor>/status` | 1 | yes | sensor metadata |

`<sensor>`: lowercase letters, digits and `-`, 1 to 32 characters, e.g. `fs-001`.

### cycles

One JSON object with parallel arrays, one entry per mains cycle, in time order. The sensor sends one batch per second (about 50 cycles); a batch holds 1 to 500 cycles.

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
| `seq` | u32 | batch counter, +1 per batch, wraps; a gap means lost batches |
| `t_us` | i64[] | end of each cycle (rising zero crossing), Unix time in microseconds, GPS-disciplined; strictly increasing |
| `hz` | f64[] | frequency of that cycle, `1 / period` |
| `vrms` | f32[] | RMS voltage over that cycle, volts at the socket |
| `q` | u8[] | quality bits: `1` no GPS fix (time from the local clock), `2` ADC clipped, `4` cycle interpolated |

The ingest service rejects a whole batch when the arrays differ in length, are empty or longer than 500, when `t_us` is not strictly increasing, or when a value is not a finite number.

### status

```json
{ "fw": "0.1.0", "lat": 38.7489, "lon": -9.1532 }
```

Sent on every connection. `lat` and `lon` come from the GPS fix and may be omitted until there is one.

## 2. Storage (ingest, data loaders → engine, dashboard), v1

PostgreSQL with TimescaleDB; the schema is [`infra/db/001_schema.sql`](../../infra/db/001_schema.sql), applied when the database is created. Without TimescaleDB the same schema works on plain PostgreSQL with ordinary tables.

| Table | One row per | Written by | Read by |
|-------|-------------|------------|---------|
| `sources` | sensor or dataset | ingest (sensors), loaders (datasets) | engine, dashboard |
| `samples` | measurement: time, frequency, voltage, quality | ingest, loaders | engine, dashboard |
| `scores` | engine result for one source and window | engine | dashboard |
| `events` | labelled period for evaluation | data (KuroTori21) | engine evaluation |

- A source id is the sensor id (`fs-001`) or `<dataset>:<site>` for public data (`energy-charts:DE-Freiburg`). `kind` says which; `simulation` marks simulated data, which is always labelled as such.
- `samples` holds every rate: 50 Hz sensor cycles and 1 s public data. `rate_hz` in `sources` says which. A missing value in a dataset is a row with `hz` NULL.
- Loads are idempotent: `(source, time)` is the key of `samples`, and writers use `ON CONFLICT DO NOTHING`.
- `scores.modes` is a JSON array of `{ "hz": f64, "damping": f64, "amplitude": f64 }`, the oscillation modes found in that window; `reason` says in one sentence what raised the score.
