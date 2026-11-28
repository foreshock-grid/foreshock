# Data

Large data files are never committed. Raw downloads go to `data/raw/` and derived files to `data/processed/` (both ignored by git). Record each dataset here: what, where from, licence, date fetched, by whom.

| Dataset | Origin | Licence | Fetched | By | Local path |
|---------|--------|---------|---------|----|------------|
| Energy-Charts frequency, 28 Apr 2025, 09:30–10:40 UTC, 1 s, DE-Freiburg | `https://api.energy-charts.info/frequency` via `tools/fetch-energy-charts` | CC BY 4.0 (Fraunhofer ISE) | 2026-11-28 | trick230 | `data/raw/energy-charts/` |
| Energy-Charts frequency, 28 Apr 2025, 09:00–10:40 UTC, 1 s, DE-Freiburg | `https://api.energy-charts.info/frequency` via `tools/fetch-energy-charts` | CC BY 4.0 (Fraunhofer ISE) | 2026-11-28 | Markley807 | `data/raw/energy-charts/` |
| Gridradar, 28 Apr 2025 | email request, academic use | per agreement | | | `data/raw/gridradar/` |
| KIT power grid frequency database (2017–2020, 1 s) | KIT | | | | `data/raw/kit/` |
| NESO historic frequency (1 s) | NESO data portal | | | | `data/raw/neso/` |
| Iberian separation, 24 Jul 2021 | | | | | `data/raw/2021-07-24/` |
