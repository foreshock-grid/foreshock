# Architecture overview

Owner: CTO.

```
ESP32 sensor (firmware/sensor)
  per-cycle frequency (zero crossings, GPS PPS time) + RMS voltage
        |
        | MQTT
        v
ingest service (services/ingest, Rust)
        |
        v
time-series DB (TimescaleDB or ClickHouse; local stack in infra/)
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
dashboard (apps/dashboard)
  sensor map, live score, alerts, 28 April reconstruction mode
```

## Repository layout

| Path | Contents | Owner |
|------|----------|-------|
| `firmware/sensor/` | ESP32 firmware | CTO |
| `hardware/sensor/` | BOM, schematic, enclosure, safety | CTO |
| `services/ingest/` | MQTT → time-series DB | CTO |
| `services/engine/` | mode estimation, risk score, evaluation | Risk |
| `apps/dashboard/` | dashboard and reconstruction mode | Data |
| `infra/` | local stack (MQTT broker, database) | CTO / Data |
| `data/` | dataset provenance; data itself not versioned | Data |
| `tools/` | developer tools, e.g. `fetch-energy-charts` | Data / Risk |
| `brand/` | logo and identity | Data |
| `docs/project/` | plan, decision log | All |
| `docs/research/` | sources | All |
| `docs/pitch/` | deck, Idea Pitch Framework, hard questions | All |
| `docs/business/` | business model, market, competition | Risk |
| `docs/architecture/` | this overview, design notes | CTO |

Languages per part: [CONTRIBUTING.md](../../CONTRIBUTING.md#5-languages).

## Open choices

- Database: TimescaleDB or ClickHouse. The local stack in `infra/` starts with TimescaleDB; switching is a decision-log line.
