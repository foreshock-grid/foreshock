# Architecture overview

Owner: trick230. Interfaces between the parts: [CONTRACTS.md](CONTRACTS.md).

```
ESP32 sensor (firmware/sensor)
  per-cycle frequency (zero crossings, GPS PPS time) + RMS voltage
        |
        | MQTT, foreshock/v1/<sensor>/cycles
        v
ingest service (services/ingest, Rust)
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
API (services/api, Rust): HTTP JSON over the database, serves the dashboard
        |
        v
dashboard (apps/dashboard, TypeScript)
  sensor map, live score, alerts, 28 April reconstruction mode
```

## Repository layout

| Path | Contents | Owner |
|------|----------|-------|
| `firmware/sensor/` | ESP32 firmware | Markley807 |
| `hardware/sensor/` | BOM, schematic, enclosure, safety | Markley807 |
| `services/ingest/` | MQTT → database | trick230 |
| `services/engine/` | data path (trick230); mode estimation, risk score, evaluation (Markley807) | trick230 / Markley807 |
| `services/api/` | read-only HTTP API for the dashboard | trick230 |
| `apps/dashboard/` | dashboard and reconstruction mode | trick230 |
| `infra/` | local stack (MQTT broker, database schema) | trick230 |
| `data/` | dataset provenance; data itself not versioned | KuroTori21 |
| `tools/` | developer tools, e.g. `fetch-energy-charts` | KuroTori21 / trick230 |
| `libs/` | C++ code shared by the services and tools (number formatting, parsing, Postgres handle) and the pinned HTTP server library | trick230 |
| `brand/` | logo and identity | trick230 |
| `docs/architecture/` | this overview, contracts, design notes | trick230 |

Languages per part: [CONTRIBUTING.md](../../CONTRIBUTING.md#5-languages).

## Open choices

- Database: TimescaleDB, schema v1 in [CONTRACTS.md](CONTRACTS.md#2-storage-ingest-data-loaders--engine-dashboard-v1). ClickHouse stays an option if write volume demands it; switching is a team decision.
