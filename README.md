<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="brand/logo/foreshock-mark-white.png">
  <img src="brand/logo/foreshock-mark-black.png" alt="Foreshock" width="132">
</picture>

<h1>foreshock</h1>

<p><strong>Every blackout has a foreshock.</strong></p>

<p>
  <a href="https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml/badge.svg"></a>
  <img alt="Rust" src="https://img.shields.io/badge/Rust-stable-000000?logo=rust">
  <img alt="ESP32" src="https://img.shields.io/badge/ESP32-ESP--IDF-E7352C?logo=espressif&logoColor=white">
  <img alt="Licence" src="https://img.shields.io/badge/licence-proprietary-lightgrey">
</p>

</div>

---

Foreshock places inexpensive sensors at the distribution level of the power grid. Each one measures frequency every mains cycle (~50 per second, timestamped by GPS or network time) and RMS voltage. A stability engine tracks the frequency and damping of oscillation modes in sliding windows, and a risk model turns them into a 0–100 score that explains why it went up. The alert goes to critical sites (hospitals, data centres, telecoms, industry) and to distribution operators.

It detects instability and buys time to react. It does not predict blackouts.

> [!IMPORTANT]
> Hardware safety: the only part connected to a socket is an enclosed, CE-marked 230 V to 9 V AC transformer. Nobody works on 230 V directly.

## Highlights

- **Sees what 1 s data cannot.** Public frequency data, at one sample per second, cannot show oscillations above 0.5 Hz. The 0.63 Hz oscillation before the Iberian blackout of 28 April 2025 is invisible at that rate; per-cycle sampling shows it.
- **Frequency and voltage.** The final collapse on 28 April was a voltage collapse, so the sensor measures both.
- **About €30–40 per sensor.** ESP32, an enclosed CE-marked 230 V → 9 V AC plug-in adapter and a closed case, assembled without soldering; GPS optional.
- **Runs on site, offline.** Broker, database, engine, API and dashboard (with an offline map) run on one small local computer; nothing depends on a cloud service.
- **Readable on any phone.** A plain status page at `/status`, in Portuguese or English, shows each sensor by its own name ("Kitchen"), normal or instability, the reason in one sentence and the last alert; no app and no JavaScript, about 1 kB compressed.
- **Explainable score.** Each alert says which mode's damping dropped or which regime change raised the score.

## Results

First measurements of the `risk` model with the alert threshold at 60, on public 1-second frequency data for Freiburg (Energy-Charts, 600 s windows):

| Measure | Result |
| --- | --- |
| Warning before the collapse at 10:33 UTC on 28 April 2025 | first alert 10:22 UTC, 11 minutes earlier (peak 70.5) |
| False alarms on normal grid data, May 2022 – Nov 2025 | 0.12 a month without days with reported oscillations (5 in 29,499 h); 0.38 with all days |

One real collapse is not a validated detection rate: these numbers will change as more labelled events are added.

## Installation

Requirements: Rust (stable), Docker.

Download 28 April 2025 frequency (Germany, Energy-Charts, CC BY 4.0):

```bash
cargo run --release -p fetch-energy-charts
```

Start the local stack (MQTT broker and TimescaleDB):

```bash
docker compose -f infra/docker-compose.yml up -d
```

Or run the whole demo with one command: database, 28 April 2025 data, engine scores and the dashboard at http://127.0.0.1:8080 (also needs Node.js):

```bash
infra/demo.sh
```

To run it permanently at a site, without Docker, as system services on one Debian or Ubuntu computer: [site box](infra/README.md#site-box).

## How it works

1. **Measure:** each sensor timestamps every mains zero crossing (GPS PPS when fitted, otherwise network time) and computes per-cycle frequency and RMS voltage.
2. **Ingest:** readings stream over MQTT into a time-series database.
3. **Estimate:** the stability engine fits oscillation modes (Prony / ARMA) over 5–20 minute sliding windows and tracks their frequency and damping.
4. **Score:** change detection and a learned model turn the modes into a 0–100 risk score with the reason it rose.
5. **Alert:** the status page says on any phone whether the grid is normal; the dashboard shows the sensor map, live score and alerts, and replays 28 April 2025.

## Development

```bash
cargo fmt --all --check
cargo clippy --all-targets -- -D warnings
cargo test
```

| Path | Contents |
|------|----------|
| `firmware/sensor/` | ESP32 sensor firmware |
| `hardware/sensor/` | Bill of materials, schematic, safety |
| `services/ingest/` | MQTT → time-series database |
| `services/engine/` | Oscillation-mode estimation and risk score |
| `services/api/` | Read-only HTTP API for the dashboard and the phone status page |
| `apps/dashboard/` | Frequency and score charts, live and 28 April reconstruction |
| `infra/` | Local stack (MQTT broker, TimescaleDB) |
| `data/` | Dataset provenance (data itself is not versioned) |
| `tools/` | Developer tools (dataset download) |
| `brand/` | Logo and identity |
| `docs/` | [Architecture overview](docs/architecture/OVERVIEW.md) |

Standards for commits, folders, code, languages and READMEs: [CONTRIBUTING.md](CONTRIBUTING.md).

## Acknowledgements

Grid frequency data: [Energy-Charts](https://www.energy-charts.info) (Fraunhofer ISE, CC BY 4.0).

## Licence

Private. All rights reserved.
