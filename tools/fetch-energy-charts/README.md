<div align="center">

# fetch-energy-charts

Downloads grid frequency from the Energy-Charts API (Fraunhofer ISE, CC BY 4.0).

</div>

## Quick start

```bash
cmake --preset release && cmake --build build --target fetch-energy-charts
build/bin/fetch-energy-charts
```

Default window: 28 April 2025, 10:00–10:40 UTC (the blackout was at 10:33 UTC, 11:33 in Portugal), region `DE-Freiburg` (the only one the API offers; 1 s data from 1 May 2022, measured at Fraunhofer ISE in Freiburg).

## Usage

```bash
build/bin/fetch-energy-charts --region DE-Freiburg --start 2025-04-28T10:00Z --end 2025-04-28T10:40Z --out data/raw/energy-charts
```

Writes the raw JSON response and a CSV (`unix_seconds,hz`, empty value for gaps) and prints the sample count and step. Written in C17 with libcurl and cJSON; tests: `ctest --test-dir build -R fetch-energy-charts`. Record each download in [data/README.md](../../data/README.md).
