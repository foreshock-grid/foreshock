<div align="center">

# services

**The three programs that run on the site computer, and the code they share.**

</div>

| Part | What it does |
|------|--------------|
| [`foreshock-ingest`](#foreshock-ingest) | moves sensor measurements from MQTT into the database |
| [`foreshock-engine`](#foreshock-engine) | scores the measurements in sliding windows; `foreshock-evaluate` measures alerts and false alarms |
| [`foreshock-api`](#foreshock-api) | serves the data, the dashboard and the phone status page |
| [Shared code](#shared-code-libs) | number formatting, parsing, Postgres handle and the HTTP library in [`libs/`](../libs) |

Build and test everything from the repository root: `cmake --preset release && cmake --build build && ctest --preset release`.

## foreshock-ingest

*Moves sensor measurements from MQTT into the time-series database without losing a cycle.* Code in [`ingest/`](ingest).

```console
$ build/bin/foreshock-ingest
ingest: mqtt localhost:1883
ingest: connected, subscribed to foreshock/v1/+/cycles, foreshock/v1/+/status
fs-001: status fw 0.1.0
fs-001: 1 batch(es) lost before seq 4
dropped foreshock/v1/fs-001/cycles: t_us is not strictly increasing at 1
^C
ingest: stopped after 4 stored message(s)
```

<sub>A local run with hand-published test messages: one status, three batches with a gap in `seq`, and one invalid batch.</sub>

The ingest service subscribes to every Foreshock sensor, checks each message against the [sensor message contract](../ARCHITECTURE.md#1-sensor-message-firmware--ingest-v1) and writes the cycles to the `samples` table of the [storage contract](../ARCHITECTURE.md#2-storage-ingest-data-loaders--engine-dashboard-v1).

### Highlights

- **No silent loss.** QoS 1 with a persistent session and manual acknowledgement: a message is acknowledged only after the database committed it, so a crash or restart gets it redelivered.
- **Idempotent writes.** `(source, time)` is the key and inserts use `ON CONFLICT DO NOTHING`, so a redelivered batch is stored once.
- **Bounded input.** MQTT packets are read by a small built-in MQTT 3.1.1 client that rejects any packet over 1 MiB, so a 5 s batch of 500 cycles fits and an oversized one cannot exhaust memory.
- **Exact values.** Frequencies are stored bit for bit as the sensor sent them (correctly rounded JSON parsing; checked on 131 852 simulated cycles).
- **Strict input.** A batch with unknown fields, unequal arrays, non-increasing time, time more than 60 s ahead of the box's clock or non-finite values is logged and dropped whole.
- **Gap reporting.** The per-sensor `seq` counter shows lost batches, including across wrap-around.
- **Interruptions and voltage.** A gap of more than 10 s between samples, or RMS voltage outside 207–253 V for 1 s or more, is stored as a `power_events` row with the batch that ends it. A gap after which `seq` restarted is a power cut, one where it kept counting a lost connection.
- **One round trip per batch.** All cycles of a batch go in one `unnest` insert inside one transaction.

### Usage

Start the local stack from [`infra/`](../infra/README.md), then:

```bash
cmake --preset release && cmake --build build --target foreshock-ingest
build/bin/foreshock-ingest
```

| Flag | Environment variable | Default |
|------|----------------------|---------|
| `--mqtt-host` | `FORESHOCK_MQTT_HOST` | `localhost` |
| `--mqtt-port` | `FORESHOCK_MQTT_PORT` | `1883` |
| `--client-id` | `FORESHOCK_MQTT_CLIENT_ID` | `foreshock-ingest` |
| `--db` | `FORESHOCK_DB` | `host=localhost user=foreshock password=foreshock-dev dbname=foreshock` |

Publish a test batch by hand:

```bash
mosquitto_pub -q 1 -t foreshock/v1/fs-001/cycles -m '{"seq":1,"t_us":[1764331200000000,1764331200020004],"hz":[49.9981,49.9978],"vrms":[231.4,231.5],"q":[0,0]}'
```

### How it works

1. Connects to the broker with a fixed client id and a persistent session, and subscribes to `foreshock/v1/+/cycles` and `foreshock/v1/+/status`.
2. Parses the topic for the sensor id and the payload for a batch or a status.
3. Writes a batch in one transaction: it registers the sensor in `sources`, inserts the cycles into `samples` and any interruption or voltage excursion the batch ends into `power_events`. After a restart the gap is measured from the sensor's newest stored sample and its cause from `sources.last_seq`.
4. Writes a status to `sources` (firmware, and position once the GPS has a fix).
5. Acknowledges the message; on a database error it stops without acknowledging, so the broker keeps the message.

### Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-ingest
FORESHOCK_TEST_DB="host=localhost user=foreshock password=foreshock-dev dbname=foreshock" ctest --preset release -L db
cmake --preset asan && cmake --build build-asan && ctest --preset asan -R foreshock-ingest
```

The second command runs the database test against a database created with the files in [`infra/db/`](../infra/db/).

| Path | Contents |
|------|----------|
| `ingest/src/message.*` | topics, message parsing and validation, `seq` gap tracking |
| `ingest/src/power.*` | interruptions and voltage excursions |
| `ingest/src/store.*` | database writes (libpq, prepared statements, one transaction per batch) |
| `ingest/src/mqtt.*` | MQTT 3.1.1 subscriber with manual acknowledgement |
| `ingest/src/main.cpp` | command line, MQTT loop and acknowledgement |
| `ingest/tests/` | unit tests and the database test (GoogleTest; the database test is skipped without `FORESHOCK_TEST_DB`) |

## foreshock-engine

*Scores grid frequency in sliding windows so that instability shows up as a rising number.* Code in [`engine/`](engine).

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

The engine reads one source from the database (or, with `--follow`, every live sensor), cuts it into sliding windows on a uniform time grid, passes each window to a model and writes the result to the `scores` table. The window and score formats are the [engine contracts](../ARCHITECTURE.md#3-engine-input-database--engine-v1); the same code path serves 1 s public data and 50 Hz sensor cycles.

### Highlights

- **One window format for every source.** Samples are resampled to the source rate on a grid that ends at the window end, so a model never deals with jitter or rate.
- **No invented data.** A gap longer than 2 s, or a window not covered at both ends, skips the window instead of filling it.
- **Pluggable models.** A model is one trait method from window to score, reason and modes; `band-power` is the baseline, `prony` estimates oscillation modes with their damping, `voltage` scores the RMS voltage against the EN 50160 ±10 % band, `risk` combines them into one 0–100 score that names the indicator that raised it.
- **Explained scores.** Every score carries a one-sentence reason for the dashboard.
- **Live mode.** `--follow` keeps the newest samples of each live sensor in memory, reads only the rows added since the last round and scores every sensor every few seconds.
- **Confirmed across sensors.** In live mode each score also gets a `-confirmed` row held to the highest recent score of the other sensors on the site, so while another sensor is scoring, one disturbed sensor alone cannot raise it.
- **Rerunnable.** Scores are keyed by source, model, window length and time; a rerun replaces them.
- **Measured against labels.** `foreshock-evaluate` turns the stored scores and the labelled `events` into detections, lead time and false alarms per month for each threshold.

### Results

| Window (UTC, 28 April 2025) | `band-power`: share of 0.05–0.5 Hz power in 0.15–0.25 Hz | `prony`: strongest oscillation mode | `band-power` score | `prony` score | `risk` score |
|---|---|---|---|---|---|
| 09:00–09:10 | 25 % | 0.204 Hz, 3.2 % damping | 25.4 | 36.1 | 32.9 |
| 09:42–09:52 | 6 % | 0.226 Hz, 12.0 % damping | 5.5 | 0.0 | 1.7 |
| 10:15–10:25 | 58 % | 0.218 Hz, 1.2 % damping | 58.3 | 75.7 | 70.5 |
| 10:18–10:28 | 41 % | 0.218 Hz, 1.1 % damping | 41.1 | 79.0 | 67.6 |

Measured with `--from 2025-04-28T09:10Z --to 2025-04-28T10:40Z --step-s 180` for each model, 600 s windows. Single source, single event: this shows both models run on real data, not detection performance, which needs the evaluation set. The `prony` alert level of 5 % damping and the `risk` threshold of 50 are provisional until they are calibrated on that set.

With 1-minute steps, `prony` and `risk` first reach 50 in the window ending at 10:20 UTC, 13 minutes before the collapse; `risk` first reaches 60, the dashboard alert threshold, at 10:22 UTC, 11 minutes before; the highest `risk` score before 10:00 UTC is 33.9. The same data replayed as simulated 50 Hz sensor cycles by [sensor-sim](../tools/README.md#sensor-sim) gives the first alert at 10:23 UTC at 60.

Energy-Charts publishes frequency only, so the measured day has no voltage and `risk` is the oscillation score there. On simulated sensor data with an assumed voltage rise from 230 to 253 V between 10:28 and 10:33 UTC (`SCENARIO=overvoltage infra/simulate.sh`, a what-if: the distribution-level voltage on the day is not known here), `risk` stays above 50 after the oscillation fades: 49.4 at 10:30 UTC, then 50, 70 and 90 at 10:31, 10:32 and 10:33, each raised mostly by voltage.

### Usage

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

#### Evaluation

Once the engine has scored the range of every labelled period in `events` ([contract](../ARCHITECTURE.md#5-evaluation-set-data--engine-v1)):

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

### How it works

1. Reads the samples of the source once, from the first window start to the last window end, plus `--max-gap-s` on each side.
2. For each window end, interpolates frequency (and voltage, when the source has it) onto `window_s × rate_hz` points.
3. Runs the model:
   - `band-power` averages the window down to at most 5 Hz (sensor cycles; 1 s data stays as it is), detrends, applies a Hann window and measures how much of the 0.05–0.5 Hz power lies in 0.15–0.25 Hz.
   - `prony` averages the window down to at most 2 Hz, removes the linear trend and fits an autoregressive model of order 12 per hertz of the fit rate (12 for 1 s data, 24 for sensor cycles) by least squares. The roots of its characteristic polynomial are the modes: each gives a frequency and a damping ratio. Modes outside 0.1–1 Hz (capped below the Nyquist frequency) or with more than 15 % damping are dropped, the rest are ranked by spectral amplitude, and the score falls from 100 at 0 % damping to 0 at 5 %. To tell a forced oscillation from a weakly damped mode, it demodulates the strongest mode (±0.05 Hz) and measures the kurtosis of that band while its envelope is above 30 % of its peak: a steady sine gives 1.5, a random swing about 2 or more. Below 1.8 the reason adds "looks forced"; the score does not change.
   - `voltage` averages the RMS voltage over 60 s blocks and takes the block furthest from 230 V; the score rises from 0 at 230 V to 100 at the EN 50160 limit of ±10 %. A window without voltage scores 0.
   - `risk` weights 0.7 `prony` and 0.3 `band-power` into an oscillation score. When the window has voltage and `voltage` scores higher, `risk` takes that score and its reason starts with voltage; otherwise it keeps the oscillation score, whose reason starts with the indicator that contributed more.
4. Writes score, reason and modes to `scores` and prints one line per window.

### Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-engine
FORESHOCK_TEST_DB="host=localhost user=foreshock password=foreshock-dev dbname=foreshock" ctest --preset release -L db
cmake --preset asan && cmake --build build-asan && ctest --preset asan -R foreshock-engine
```

A new model implements `Model` in `engine/src/model.hpp` and is added to the `--model` choice in `engine/src/main.cpp`.

| Path | Contents |
|------|----------|
| `engine/src/window.*` | windows and resampling |
| `engine/src/model.hpp` | `Model` trait, `Assessment`, `Mode` |
| `engine/src/band_power.*` | baseline model |
| `engine/src/prony.*` | mode estimator: autoregressive fit, polynomial roots, damping |
| `engine/src/voltage.*` | voltage deviation from 230 V against the EN 50160 band |
| `engine/src/risk.*` | risk score combining mode damping, band power and voltage |
| `engine/src/store.*` | database reads and score writes |
| `engine/src/main.cpp` | command line and window loop |
| `engine/src/evaluate.*` | alarms, lead time and false-alarm rate, unit-tested |
| `engine/src/bin/evaluate.cpp` | `foreshock-evaluate` command line |
| `engine/src/time.*` | UTC formatting |
| `engine/src/num.*` | Numeric helpers (integer powers, saturating casts) |
| `engine/tests/` | unit tests and the database test (GoogleTest; skipped without `FORESHOCK_TEST_DB`) |

## foreshock-api

*Serves sources, samples, scores and labelled events from the database to the dashboard.* Code in [`api/`](api).

```console
$ cmake --preset release && cmake --build build --target foreshock-api
$ build/bin/foreshock-api --dashboard apps/dashboard/dist
api: http://127.0.0.1:8080
$ curl -s 'http://127.0.0.1:8080/api/samples?source=energy-charts:DE-Freiburg&from=2025-04-28T10:00Z&to=2025-04-28T10:40Z&points=600' | jq '{bucket_us, n: (.t_us | length)}'
{
  "bucket_us": 4000000,
  "n": 601
}
```

<sub>A local run on Energy-Charts 1 s frequency for 28 April 2025: 40 minutes asked at 600 points come back as 4 s averages.</sub>

A small HTTP server over the TimescaleDB schema. It implements the [dashboard API contract](../ARCHITECTURE.md#6-dashboard-api-database--dashboard-v1) (read-only), serves a plain status page at `/status` and, optionally, the built dashboard from the same address. Its only write is an alert acknowledgement from the status page.

### Highlights

- **Bounded responses.** Samples are averaged in the database into buckets of whole sample periods, at most 10000 per request, so a day of 50 Hz data reaches the browser as a few thousand points. Where the site database has the `samples_1s` aggregate, buckets of whole seconds are read from it, so history older than the raw retention still shows.
- **Contract errors.** An unknown source is `404`, a bad time or reversed range is `400`; database errors are logged and returned as `500` without details.
- **Status page without JavaScript.** `/status` is HTML rendered on the box (about 3.2 kB, 1.2 kB compressed) that reloads itself every 10 s: one card per sensor with its latest score, normal or instability at 60 or more, a one-sentence reason and how long ago it was updated, when it last alerted in the past 30 days, the voltage now and the last interruption (power cut or lost connection, when the sensor's batch counter tells) and voltage excursion; a sensor not heard from for 2 minutes shows "no data" and is named under the headline, alerts come first and silent sensors next and a simulated source is labelled simulation. It uses the same alert rule as the dashboard (only `-confirmed` scores when a sensor has them), so it opens fast on any phone joined to the box. In the default `business` profile a card in alert links to a form where a person records their name (`POST /status/ack`, stored in `acks`, cross-site posts refused); the card then shows who acknowledged it and when, until the next alert. With `--profile home` it shows only the states and plain sentences, without scores or acknowledgement.
- **Portuguese or English, friendly names.** The page follows the phone's language (Portuguese for `pt`, English otherwise; `?lang=pt` or `?lang=en` forces one) and shows a sensor's `name`, such as "Kitchen", instead of its id when one is set; the technical reason stays in English under a fold.
- **Phone notifications.** With `--ntfy-url` the server checks the same cards every 10 s and pushes a message to an [ntfy](https://ntfy.sh) topic (public server or self-hosted) when something starts: an alert, a power cut, a data gap with the sensor still on, a voltage excursion, or a sensor going silent. The first check after a start only records what is there, so a restart sends nothing old. By default a `home` hears about power cuts (and gaps the counter cannot tell from one) and voltage, a `business` about all five; `--notify` overrides the list.
- **One binary.** `--dashboard` serves the built single-page app with an `index.html` fallback, so the demo needs no other web server.

### Usage

| Flag | Default | Meaning |
|------|---------|---------|
| `--listen` | `FORESHOCK_API_LISTEN` or `127.0.0.1:8080` | address to listen on |
| `--dashboard` | | built dashboard to serve at `/` |
| `--db` | `FORESHOCK_DB` or the local stack | database connection |
| `--profile` | `FORESHOCK_PROFILE` or `business` | `/status` for a `home` (no scores, technical detail or dashboard link) or a `business` |
| `--ntfy-url` | `FORESHOCK_NTFY_URL`, off when unset | ntfy topic URL, e.g. `https://ntfy.sh/<topic>`; on the public server the topic name is the only secret, so pick a long random one |
| `--ntfy-token` | `FORESHOCK_NTFY_TOKEN` | access token for a protected topic |
| `--notify` | `FORESHOCK_NOTIFY` or the profile's list | comma list of `instability`, `power`, `voltage`, `gap`, `silent` |
| `--notify-lang` | `FORESHOCK_NOTIFY_LANG` or `en` | `en` or `pt` for the messages |

`/status` is for people, not programs. To name a sensor: `psql -d foreshock -c "UPDATE sources SET name = 'Kitchen' WHERE id = 'fs-kitchen'"` (1 to 40 characters).
The JSON routes and fields are in the [contract](../ARCHITECTURE.md#6-dashboard-api-database--dashboard-v1).

### Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-api
FORESHOCK_TEST_DB="host=localhost user=foreshock password=foreshock-dev dbname=foreshock" ctest --preset release -L db
cmake --preset asan && cmake --build build-asan && ctest --preset asan -R foreshock-api
```

| Path | Contents |
|------|----------|
| `api/src/db.*` | queries and bucket size |
| `api/src/routes.*` | routes and errors |
| `api/src/json.*` | JSON responses and the `modes` parser |
| `api/src/status.*` | status page, unit-tested |
| `api/src/notify.*` | notifications and ntfy client, unit-tested |
| `api/src/text.*` | UTF-8, query and form decoding |
| `api/src/main.cpp` | command line and server |
| `api/tests/` | unit tests and the database test (GoogleTest; skipped without `FORESHOCK_TEST_DB`) |

## Shared code (`libs/`)

*C++20 code shared by the Foreshock services and tools.*

### Highlights

- **`core`: same JSON numbers as before the C++ port.** `json_number` writes the shortest form that reads back to the same `double` or `float`, with the layout the services have always used (`50.0`, `0.00001`, `1e+16`); checked against 40 000 values.
- **`core`: strict number parsing.** `parse_double`, `parse_float` and `parse_int` accept a whole field or nothing; parsing errors are values, never exceptions.
- **`core`: one Postgres handle.** `foreshock/pg.hpp` wraps libpq connections and results so they are always freed.
- **`httplib`: one pinned HTTP server.** [cpp-httplib](https://github.com/yhirose/cpp-httplib) 0.69.0 (MIT, [LICENSE](../libs/httplib/LICENSE)), header only and built without TLS or compression, so the API behaves the same on every Debian or Ubuntu release whatever its packaged version.

### Usage

```cmake
target_link_libraries(my-target PRIVATE foreshock_core foreshock_pg foreshock_httplib)
```

```cpp
#include "foreshock/number.hpp"
#include "foreshock/parse.hpp"
#include "foreshock/pg.hpp"
#include <httplib.h>
```

### Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-core
```

To update cpp-httplib, replace `httplib/include/httplib.h` and `httplib/LICENSE` with those of the new release tag, change the version above and run the API tests.
