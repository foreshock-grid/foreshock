<div align="center">

# foreshock-api

**Serves sources, samples, scores and labelled events from the database to the dashboard.**

[![ci](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml/badge.svg)](https://github.com/foreshock-grid/foreshock/actions/workflows/ci.yml)
![C++](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)

</div>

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

A small HTTP server over the TimescaleDB schema. It implements the [dashboard API contract](../../docs/architecture/CONTRACTS.md#6-dashboard-api-database--dashboard-v1) (read-only), serves a plain status page at `/status` and, optionally, the built dashboard from the same address. Its only write is an alert acknowledgement from the status page.

## Highlights

- **Bounded responses.** Samples are averaged in the database into buckets of whole sample periods, at most 10000 per request, so a day of 50 Hz data reaches the browser as a few thousand points. Where the site database has the `samples_1s` aggregate, buckets of whole seconds are read from it, so history older than the raw retention still shows.
- **Contract errors.** An unknown source is `404`, a bad time or reversed range is `400`; database errors are logged and returned as `500` without details.
- **Status page without JavaScript.** `/status` is HTML rendered on the box (about 3.2 kB, 1.2 kB compressed) that reloads itself every 10 s: one card per sensor with its latest score, normal or instability at 60 or more, a one-sentence reason and how long ago it was updated, when it last alerted in the past 30 days, the voltage now and the last interruption (power cut or lost connection, when the sensor's batch counter tells) and voltage excursion; a sensor not heard from for 2 minutes shows "no data" and is named under the headline, alerts come first and silent sensors next and a simulated source is labelled simulation. It uses the same alert rule as the dashboard (only `-confirmed` scores when a sensor has them), so it opens fast on any phone joined to the box. In the default `business` profile a card in alert links to a form where a person records their name (`POST /status/ack`, stored in `acks`, cross-site posts refused); the card then shows who acknowledged it and when, until the next alert. With `--profile home` it shows only the states and plain sentences, without scores or acknowledgement.
- **Portuguese or English, friendly names.** The page follows the phone's language (Portuguese for `pt`, English otherwise; `?lang=pt` or `?lang=en` forces one) and shows a sensor's `name`, such as "Kitchen", instead of its id when one is set; the technical reason stays in English under a fold.
- **Phone notifications.** With `--ntfy-url` the server checks the same cards every 10 s and pushes a message to an [ntfy](https://ntfy.sh) topic (public server or self-hosted) when something starts: an alert, a power cut, a data gap with the sensor still on, a voltage excursion, or a sensor going silent. The first check after a start only records what is there, so a restart sends nothing old. By default a `home` hears about power cuts (and gaps the counter cannot tell from one) and voltage, a `business` about all five; `--notify` overrides the list.
- **One binary.** `--dashboard` serves the built single-page app with an `index.html` fallback, so the demo needs no other web server.

## Usage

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
The JSON routes and fields are in the [contract](../../docs/architecture/CONTRACTS.md#6-dashboard-api-database--dashboard-v1).

## Development

```bash
cmake --preset release && cmake --build build && ctest --preset release -R foreshock-api
FORESHOCK_TEST_DB="host=localhost user=foreshock password=foreshock-dev dbname=foreshock" ctest --preset release -L db
cmake --preset asan && cmake --build build-asan && ctest --preset asan -R foreshock-api
```

| Path | Contents |
|------|----------|
| `src/db.*` | queries and bucket size |
| `src/routes.*` | routes and errors |
| `src/files.*` | static dashboard files: paths, types, ranges, conditional requests |
| `src/json.*` | JSON responses and the `modes` parser |
| `src/status.*` | status page, unit-tested |
| `src/notify.*` | notifications and ntfy client, unit-tested |
| `src/text.*` | UTF-8, query and form decoding |
| `src/main.cpp` | command line and server |
| `tests/` | unit tests and the database test (GoogleTest; skipped without `FORESHOCK_TEST_DB`) |
