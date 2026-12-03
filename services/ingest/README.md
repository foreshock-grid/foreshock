<div align="center">

# foreshock-ingest

**Moves sensor measurements from MQTT into the time-series database without losing a cycle.**

[![ci](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml/badge.svg)](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml)
![C++](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)

</div>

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

The ingest service subscribes to every Foreshock sensor, checks each message against the [sensor message contract](../../docs/architecture/CONTRACTS.md#1-sensor-message-firmware--ingest-v1) and writes the cycles to the `samples` table of the [storage contract](../../docs/architecture/CONTRACTS.md#2-storage-ingest-data-loaders--engine-dashboard-v1).

## Highlights

- **No silent loss.** QoS 1 with a persistent session and manual acknowledgement: a message is acknowledged only after the database committed it, so a crash or restart gets it redelivered.
- **Idempotent writes.** `(source, time)` is the key and inserts use `ON CONFLICT DO NOTHING`, so a redelivered batch is stored once.
- **Bounded input.** MQTT packets are read by a small built-in MQTT 3.1.1 client that rejects any packet over 1 MiB, so a 5 s batch of 500 cycles fits and an oversized one cannot exhaust memory.
- **Exact values.** Frequencies are stored bit for bit as the sensor sent them (correctly rounded JSON parsing; checked on 131 852 simulated cycles).
- **Strict input.** A batch with unknown fields, unequal arrays, non-increasing time, time more than 60 s ahead of the box's clock or non-finite values is logged and dropped whole.
- **Gap reporting.** The per-sensor `seq` counter shows lost batches, including across wrap-around.
- **Interruptions and voltage.** A gap of more than 10 s between samples, or RMS voltage outside 207–253 V for 1 s or more, is stored as a `power_events` row with the batch that ends it. A gap after which `seq` restarted is a power cut, one where it kept counting a lost connection.
- **One round trip per batch.** All cycles of a batch go in one `unnest` insert inside one transaction.

## Usage

Start the local stack from [`infra/`](../../infra/README.md), then:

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

## How it works

1. Connects to the broker with a fixed client id and a persistent session, and subscribes to `foreshock/v1/+/cycles` and `foreshock/v1/+/status`.
2. Parses the topic for the sensor id and the payload for a batch or a status.
3. Writes a batch in one transaction: it registers the sensor in `sources`, inserts the cycles into `samples` and any interruption or voltage excursion the batch ends into `power_events`. After a restart the gap is measured from the sensor's newest stored sample and its cause from `sources.last_seq`.
4. Writes a status to `sources` (firmware, and position once the GPS has a fix).
5. Acknowledges the message; on a database error it stops without acknowledging, so the broker keeps the message.

## Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-ingest
FORESHOCK_TEST_DB="host=localhost user=foreshock password=foreshock-dev dbname=foreshock" ctest --preset release -L db
cmake --preset asan && cmake --build build-asan && ctest --preset asan -R foreshock-ingest
```

The second command runs the database test against a database created with the files in [`infra/db/`](../../infra/db/).

| Path | Contents |
|------|----------|
| `src/message.*` | topics, message parsing and validation, `seq` gap tracking |
| `src/power.*` | interruptions and voltage excursions |
| `src/store.*` | database writes (libpq, prepared statements, one transaction per batch) |
| `src/mqtt.*` | MQTT 3.1.1 subscriber with manual acknowledgement |
| `src/main.cpp` | command line, MQTT loop and acknowledgement |
| `tests/` | unit tests and the database test (GoogleTest; the database test is skipped without `FORESHOCK_TEST_DB`) |
