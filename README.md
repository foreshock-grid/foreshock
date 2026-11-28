<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="brand/logo/foreshock-mark-white.png">
  <img src="brand/logo/foreshock-mark-black.png" alt="Foreshock" width="132">
</picture>

<h1>foreshock</h1>

<p><strong>Every blackout has a foreshock.</strong></p>

<p>Low-cost grid sensors and AI that detect power-grid instability early enough to act on it.</p>

<p>
  <a href="docs/project/PLAN.md">Plan</a> ·
  <a href="docs/architecture/OVERVIEW.md">Architecture</a> ·
  <a href="docs/pitch/DECK.md">Pitch</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
</p>

<p>
  <a href="https://github.com/foreshock-grid/foreshock-grid/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/foreshock-grid/foreshock-grid/actions/workflows/ci.yml/badge.svg"></a>
  <img alt="Rust" src="https://img.shields.io/badge/Rust-stable-000000?logo=rust">
  <img alt="ESP32" src="https://img.shields.io/badge/ESP32-ESP--IDF-E7352C?logo=espressif&logoColor=white">
  <img alt="Licence" src="https://img.shields.io/badge/licence-proprietary-lightgrey">
</p>

</div>

---

## What it does

Foreshock Grid places inexpensive sensors at the distribution level of the power grid. Each one measures frequency every mains cycle (~50 per second, GPS-timestamped) and RMS voltage. A stability engine tracks the frequency and damping of oscillation modes in sliding windows, and a risk model turns them into a 0–100 score that explains why it went up. The alert goes to critical sites (hospitals, data centres, telecoms, industry) and to distribution operators.

It detects instability and buys time to react. It does not predict blackouts.

## Highlights

- **Sees what 1 s data cannot.** Public frequency data, at one sample per second, cannot show oscillations above 0.5 Hz. The 0.63 Hz oscillation before the Iberian blackout of 28 April 2025 is invisible at that rate; per-cycle sampling shows it.
- **Frequency and voltage.** The final collapse on 28 April was a voltage collapse, so the sensor measures both.
- **About €30–40 per sensor.** ESP32, an enclosed CE-marked 230 V → 9 V AC transformer, a GPS module with PPS and a closed case.
- **Explainable score.** Each alert says which mode's damping dropped or which regime change raised the score.

## Measured proof

Not measured yet. The three numbers we will report here, each with its data source:

1. Minutes of warning before 11:33 on 28 April 2025.
2. False alarms per month on normal grid data.
3. Known events detected.

## Quick start

Requirements: Rust (stable), Docker.

Download 28 April 2025 frequency (Germany, Energy-Charts, CC BY 4.0):

```bash
cargo run --release -p fetch-energy-charts
```

Start the local stack (MQTT broker and TimescaleDB):

```bash
docker compose -f infra/docker-compose.yml up -d
```

## Safety

The only thing connected to a socket is the enclosed, CE-marked transformer. Nobody works on 230 V directly.

## Architecture

| Path | Contents |
|------|----------|
| `firmware/sensor/` | ESP32 sensor firmware |
| `hardware/sensor/` | Bill of materials, schematic, safety |
| `services/ingest/` | MQTT → time-series database |
| `services/engine/` | Oscillation-mode estimation and risk score |
| `apps/dashboard/` | Sensor map, live score, alerts, 28 April reconstruction |
| `infra/` | Local stack (MQTT broker, TimescaleDB) |
| `data/` | Dataset provenance (data itself is not versioned) |
| `tools/` | Developer tools (dataset download) |
| `brand/` | Logo and identity |
| `docs/` | [Plan](docs/project/PLAN.md), [decisions](docs/project/DECISIONS.md), [sources](docs/research/SOURCES.md), [pitch](docs/pitch/), [architecture](docs/architecture/OVERVIEW.md), [business](docs/business/) |

## Contributing

Standards for commits, folders, code, languages and READMEs: [CONTRIBUTING.md](CONTRIBUTING.md).

## Licence

Private. All rights reserved.
