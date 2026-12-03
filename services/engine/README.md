<div align="center">

# foreshock-engine

**Scores grid frequency in sliding windows so that instability shows up as a rising number.**

[![ci](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml/badge.svg)](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml)
![C++](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)

</div>

```console
$ build/bin/foreshock-engine --source energy-charts:DE-Freiburg --from 2025-04-28T09:40Z --to 2025-04-28T10:40Z --step-s 300
engine: energy-charts:DE-Freiburg 4203 samples at 1 Hz, model band-power, window 600 s, step 300 s
2025-04-28 09:40:00Z    8.4  8 % of 0.05–0.5 Hz power is in 0.15–0.25 Hz; strongest component 0.070 Hz
2025-04-28 09:55:00Z    6.4  6 % of 0.05–0.5 Hz power is in 0.15–0.25 Hz; strongest component 0.050 Hz
2025-04-28 10:10:00Z   21.0  21 % of 0.05–0.5 Hz power is in 0.15–0.25 Hz; strongest component 0.092 Hz
2025-04-28 10:20:00Z   13.7  14 % of 0.05–0.5 Hz power is in 0.15–0.25 Hz; strongest component 0.050 Hz
2025-04-28 10:25:00Z   58.3  58 % of 0.05–0.5 Hz power is in 0.15–0.25 Hz; strongest component 0.217 Hz
2025-04-28 10:30:00Z   15.5  15 % of 0.05–0.5 Hz power is in 0.15–0.25 Hz; strongest component 0.053 Hz
engine: 13 window(s) scored, 0 skipped
```

<sub>Real run, abridged: Energy-Charts 1 s frequency measured in Freiburg (Fraunhofer ISE, CC BY 4.0) on 28 April 2025, the day of the Iberian blackout at 10:33 UTC. Each line is the 10-minute window ending at that time.</sub>

The engine reads one source from the database (or, with `--follow`, every live sensor), cuts it into sliding windows on a uniform time grid, passes each window to a model and writes the result to the `scores` table. The window and score formats are the [engine contracts](../../docs/architecture/CONTRACTS.md#3-engine-input-database--engine-v1); the same code path serves 1 s public data and 50 Hz sensor cycles.

## Highlights

- **One window format for every source.** Samples are resampled to the source rate on a grid that ends at the window end, so a model never deals with jitter or rate.
- **No invented data.** A gap longer than 2 s, or a window not covered at both ends, skips the window instead of filling it.
- **Pluggable models.** A model is one trait method from window to score, reason and modes; `band-power` is the baseline, `prony` estimates oscillation modes with their damping, `voltage` scores the RMS voltage against the EN 50160 ±10 % band, `risk` combines them into one 0–100 score that names the indicator that raised it.
- **Explained scores.** Every score carries a one-sentence reason for the dashboard.
- **Live mode.** `--follow` keeps the newest samples of each live sensor in memory, reads only the rows added since the last round and scores every sensor every few seconds.
- **Confirmed across sensors.** In live mode each score also gets a `-confirmed` row held to the highest recent score of the other sensors on the site, so while another sensor is scoring, one disturbed sensor alone cannot raise it.
- **Rerunnable.** Scores are keyed by source, model, window length and time; a rerun replaces them.
- **Measured against labels.** `foreshock-evaluate` turns the stored scores and the labelled `events` into detections, lead time and false alarms per month for each threshold.

## Results

| Window (UTC, 28 April 2025) | `band-power`: share of 0.05–0.5 Hz power in 0.15–0.25 Hz | `prony`: strongest oscillation mode | `band-power` score | `prony` score | `risk` score |
|---|---|---|---|---|---|
| 09:00–09:10 | 25 % | 0.204 Hz, 3.2 % damping | 25.4 | 36.1 | 32.9 |
| 09:42–09:52 | 6 % | 0.226 Hz, 12.0 % damping | 5.5 | 0.0 | 1.7 |
| 10:15–10:25 | 58 % | 0.218 Hz, 1.2 % damping | 58.3 | 75.7 | 70.5 |
| 10:18–10:28 | 41 % | 0.218 Hz, 1.1 % damping | 41.1 | 79.0 | 67.6 |

Measured with `--from 2025-04-28T09:10Z --to 2025-04-28T10:40Z --step-s 180` for each model, 600 s windows. Single source, single event: this shows both models run on real data, not detection performance, which needs the evaluation set. The `prony` alert level of 5 % damping and the `risk` threshold of 50 are provisional until they are calibrated on that set.

With 1-minute steps, `prony` and `risk` first reach 50 in the window ending at 10:20 UTC, 13 minutes before the collapse; `risk` first reaches 60, the dashboard alert threshold, at 10:22 UTC, 11 minutes before; the highest `risk` score before 10:00 UTC is 33.9. The same data replayed as simulated 50 Hz sensor cycles by [sensor-sim](../../tools/sensor-sim/README.md) gives the first alert at 10:23 UTC at 60.

Energy-Charts publishes frequency only, so the measured day has no voltage and `risk` is the oscillation score there. On simulated sensor data with an assumed voltage rise from 230 to 253 V between 10:28 and 10:33 UTC (`SCENARIO=overvoltage infra/simulate.sh`, a what-if: the distribution-level voltage on the day is not known here), `risk` stays above 50 after the oscillation fades: 49.4 at 10:30 UTC, then 50, 70 and 90 at 10:31, 10:32 and 10:33, each raised mostly by voltage.

## Usage

Load samples for a source into the database (sensors through the ingest service, public datasets through the loaders), then:

```bash
cmake --preset release && cmake --build build --target foreshock-engine foreshock-evaluate
build/bin/foreshock-engine --source energy-charts:DE-Freiburg --from 2025-04-28T09:40Z --to 2025-04-28T10:40Z
```

| Flag | Default | Meaning |
|------|---------|---------|
| `--source` | | source id in `sources` |
| `--from`, `--to` | | first and last window end, any PostgreSQL time format |
| `--follow` | | live mode instead of `--source`, `--from` and `--to`: runs until stopped |
| `--window-s` | `600` | window length, 300 to 1200 s |
| `--step-s` | `60` | time between window ends; in live mode, time between rounds |
| `--max-gap-s` | `2` | longest gap that is interpolated |
| `--model` | `band-power` | model to run: `band-power`, `prony`, `voltage` or `risk` |
| `--db` | `FORESHOCK_DB` or the local stack | database connection |

Live mode, as the site box runs it (`foreshock-engine.service` passes `FORESHOCK_ENGINE_MODEL` and `FORESHOCK_ENGINE_STEP_S` from `foreshock.env`: `risk`, 10 s):

```bash
build/bin/foreshock-engine --follow --model risk --step-s 10
```

Each round takes the sensors with `kind = 'sensor'` seen in the last 2 minutes, adds their new samples to an in-memory buffer of one window plus margin, and scores the window that ends at the last whole second of the newest sample. A sensor whose newest sample has not reached a new second is left for the next round. After the round, each sensor scored in it also gets a row with model `<model>-confirmed` (`risk-confirmed`), compared with the latest score of every other live sensor whose window ends within 60 s of its own: its own score when the highest of them is as high or higher, otherwise that score; when no other sensor has such a score it is the sensor's own score, marked as not confirmed. The dashboard alert of a sensor with `-confirmed` scores takes only those. A skipped window is logged once until the reason changes.

### Evaluation

Once the engine has scored the range of every labelled period in `events` ([contract](../../docs/architecture/CONTRACTS.md#5-evaluation-set-data--engine-v1)):

```bash
build/bin/foreshock-evaluate --model band-power --threshold 20,50,60 --detail
```

Each event is evaluated on every source with scores in its range; a score's time is its window's end. For an `instability` event, the first window at or above the threshold that ends before the event's end is the alarm, and the lead time runs from that window's end to the event's end; a source with no such window is a miss. An alarm already raised by the first window is flagged in `--detail`, because its lead depends on where the event was labelled to start. For a `normal` event, every rise to or above the threshold is one false alarm (a first window already above counts as one), counted per 30 days of scored time: the part of the event covered by the scored windows, so gaps without scores do not count. Sources with samples but no scores in an event's range, and events with no samples at all, are listed and left out. Overlapping events are reported, since their shared windows count in both.

| Flag | Default | Meaning |
|------|---------|---------|
| `--model` | `band-power` | model whose scores are evaluated |
| `--window-s` | `600` | window length of those scores |
| `--threshold` | `10,20,…,90` | comma-separated thresholds, one summary row each |
| `--detail` | off | one line per event and source under each row |
| `--db` | `FORESHOCK_DB` or the local stack | database connection |

## How it works

1. Reads the samples of the source once, from the first window start to the last window end, plus `--max-gap-s` on each side.
2. For each window end, interpolates frequency (and voltage, when the source has it) onto `window_s × rate_hz` points.
3. Runs the model:
   - `band-power` averages the window down to at most 5 Hz (sensor cycles; 1 s data stays as it is), detrends, applies a Hann window and measures how much of the 0.05–0.5 Hz power lies in 0.15–0.25 Hz.
   - `prony` averages the window down to at most 2 Hz, removes the linear trend and fits an autoregressive model of order 12 per hertz of the fit rate (12 for 1 s data, 24 for sensor cycles) by least squares. The roots of its characteristic polynomial are the modes: each gives a frequency and a damping ratio. Modes outside 0.1–1 Hz (capped below the Nyquist frequency) or with more than 15 % damping are dropped, the rest are ranked by spectral amplitude, and the score falls from 100 at 0 % damping to 0 at 5 %.
   - `voltage` averages the RMS voltage over 60 s blocks and takes the block furthest from 230 V; the score rises from 0 at 230 V to 100 at the EN 50160 limit of ±10 %. A window without voltage scores 0.
   - `risk` weights 0.7 `prony` and 0.3 `band-power` into an oscillation score. When the window has voltage and `voltage` scores higher, `risk` takes that score and its reason starts with voltage; otherwise it keeps the oscillation score, whose reason starts with the indicator that contributed more.
4. Writes score, reason and modes to `scores` and prints one line per window.

## Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-engine
FORESHOCK_TEST_DB="host=localhost user=foreshock password=foreshock-dev dbname=foreshock" ctest --preset release -L db
cmake --preset asan && cmake --build build-asan && ctest --preset asan -R foreshock-engine
```

A new model implements `Model` in `src/model.hpp` and is added to the `--model` choice in `src/main.cpp`.

| Path | Contents |
|------|----------|
| `src/window.*` | windows and resampling |
| `src/model.hpp` | `Model` trait, `Assessment`, `Mode` |
| `src/band_power.*` | baseline model |
| `src/prony.*` | mode estimator: autoregressive fit, polynomial roots, damping |
| `src/voltage.*` | voltage deviation from 230 V against the EN 50160 band |
| `src/risk.*` | risk score combining mode damping, band power and voltage |
| `src/store.*` | database reads and score writes |
| `src/main.cpp` | command line and window loop |
| `src/evaluate.*` | alarms, lead time and false-alarm rate, unit-tested |
| `src/bin/evaluate.cpp` | `foreshock-evaluate` command line |
| `src/time.*` | UTC formatting |
| `src/num.*` | Rust-compatible numeric helpers (integer powers, saturating casts) |
| `tests/` | unit tests and the database test (GoogleTest; skipped without `FORESHOCK_TEST_DB`) |
