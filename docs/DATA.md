# Data

Dataset provenance and the download tool. Large data files are never committed. Raw downloads go to `data/raw/` and derived files to `data/processed/` (both ignored by git). Record each dataset here: what, where from, licence, date fetched, by whom.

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

## Download tool

[`tools/fetch-energy-charts`](../tools/fetch-energy-charts) downloads grid frequency from the Energy-Charts API (Fraunhofer ISE, CC BY 4.0):

```bash
cmake --preset release && cmake --build build --target fetch-energy-charts
build/bin/fetch-energy-charts --region DE-Freiburg --start 2025-04-28T10:00Z --end 2025-04-28T10:40Z --out data/raw/energy-charts
```

Without options it fetches 28 April 2025, 10:00–10:40 UTC (the blackout was at 10:33 UTC, 11:33 in Portugal), region `DE-Freiburg` (the only one the API offers; 1 s data from 1 May 2022, measured at Fraunhofer ISE in Freiburg). It writes the raw JSON response and a CSV (`unix_seconds,hz`, empty value for gaps) and prints the sample count and step. Written in C17 with libcurl and cJSON; tests: `ctest --preset release -R fetch-energy-charts`. Record each download in the table above.
