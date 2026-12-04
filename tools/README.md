<div align="center">

# tools

**Developer tools: a virtual sensor and the dataset download.**

</div>

| Tool | What it does |
|------|--------------|
| [`sensor-sim`](#sensor-sim) | replays a recorded day as simulated per-cycle sensor measurements over MQTT |
| [`fetch-energy-charts`](#fetch-energy-charts) | downloads 1 s grid frequency from Energy-Charts |

## sensor-sim

*A virtual Foreshock sensor: replays a recorded day as simulated per-cycle measurements over MQTT.* Code in [`sensor-sim/`](sensor-sim).

```console
$ SPEED=200 infra/simulate.sh
sensor-sim: SIMULATION fs-sim-001 from data/raw/energy-charts/freq_DE-Freiburg_2025-04-28T0900Z_2025-04-28T1040Z.csv: 299947 cycles in 6000 batches, noise 1 mHz, 0 injected mode(s)
sensor-sim: 6001 messages acknowledged by the broker
simulate: 299947 simulated cycles stored for fs-sim-001
2025-04-28 10:20:00Z   53.2  raised mostly by mode damping: strongest mode 0.219 Hz with 1.5 % damping (alert below 5 %), ...
```

<sub>Real run, abridged. Every value it publishes is simulation: the input is Energy-Charts 1 s frequency measured in Freiburg (Fraunhofer ISE, CC BY 4.0) on 28 April 2025, the day of the Iberian blackout at 10:33 UTC.</sub>

The physical sensor is not built in this phase. `sensor-sim` stands in for it: it turns a 1 s frequency series into the measurements a sensor would make at every mains cycle and publishes them on the [sensor contract](../ARCHITECTURE.md#contracts), so the ingest service, the database, the engine and the dashboard run unchanged on the path a real sensor will use.

### Highlights

- **Same contract as the hardware.** One `cycles` batch per second on `foreshock/v1/<sensor>/cycles` and a retained `status` with firmware `sim-0.1.0`.
- **Labelled simulation.** `infra/simulate.sh` registers each virtual sensor with source kind `simulation`; ingest never changes the kind of a registered source.
- **Summary mode.** `--summary --batch-s 5` sends 0.37 MB of JSON per hour instead of 8.6 MB for every cycle (SIMULATION: one synthetic hour of a calm 50 Hz grid with one 5 s dip to 49.85 Hz).
- **Reproducible.** A fixed seed gives the same noise on every run.
- **What-if scenarios.** `--mode` adds a damped oscillation of chosen frequency, damping, amplitude and time span on top of the recorded data; `--voltage` ramps the RMS voltage to a chosen level.

### Results

| Source (all windows 10 min, steps of 1 min, threshold 60) | First `risk` alert (UTC) | Before the collapse | Highest `risk` before 10:00 UTC |
|---|---|---|---|
| `energy-charts:DE-Freiburg`, measured 1 s data | 10:22 | 11 min | 33.9 |
| SIMULATION `fs-sim-002`, cycles without measurement noise | 10:22 | 11 min | 37.8 |
| SIMULATION `fs-sim-001`, cycles with 1 mHz noise (default) | 10:23 | 10 min | 32.6 |
| SIMULATION `fs-sim-003`, plus an assumed 0.63 Hz forced oscillation 10:03–10:08 UTC | 10:09 | 24 min | 32.6 |
| SIMULATION `fs-sim-004`, plus an assumed voltage rise from 230 to 253 V 10:28–10:33 UTC | 10:23 | 10 min | 32.6 |

The 0.63 Hz frequency and its timing (11:03–11:08 Portugal time) are reported for the day; its 10 mHz amplitude and 1 % damping are assumptions, so that row is a what-if, not a result. The voltage rise is assumed too: the voltage on the distribution grid that day is not known here. It does not move the first alert, but after the oscillation score falls below 60 at 10:30 UTC it raises `risk` above 60 again from 10:32 UTC and names voltage as the reason. Single site, single event: this shows that the chain works on simulated sensor data, not detection performance, which needs the evaluation set and its false-alarm rate.

### A sensor network: local oscillations

Grid frequency is nearly the same across the synchronous area, so a single meter in Freiburg sees the 0.2 Hz inter-area oscillation but not what happens close to a local source. `infra/simulate-network.sh` places four virtual sensors and adds the same local 0.63 Hz oscillation at each, weaker with distance from its source in southern Spain:

| Source, all SIMULATION | Assumed local amplitude | Output | First `risk` alert (UTC) | Strongest mode, window ending 10:08 UTC |
|---|---|---|---|---|
| `fs-net-near`, southern Spain | 10 mHz | every cycle | 10:05 | 0.634 Hz, 0.6 % damping, 5.9 mHz |
| `fs-net-mid`, Lisbon | 3 mHz | every cycle | 10:05 | 0.634 Hz, 0.7 % damping, 1.8 mHz |
| `fs-net-far`, Freiburg | none | every cycle | 10:23 | 0.217 Hz, 5.1 % damping, 0.2 mHz |
| `fs-net-near-1s`, southern Spain | 10 mHz | 1 s averages | 10:05 | 0.367 Hz, 1.2 % damping, 3.1 mHz |

What it shows, under its assumptions:

- **Only sensors near the source see the local oscillation.** The far sensor alerts 18 minutes later, on the inter-area mode.
- **The network points at the source.** The same 0.634 Hz mode is about three times stronger at the near sensor than at the mid one.
- **1 s data misnames it.** Averaged to one value per second, the 0.63 Hz oscillation folds to 0.367 Hz, so it still raises the score but looks like a different, slower mode. Cycle-by-cycle measurement gives the right frequency.

The positions are illustrative and the amplitudes, the 1 % damping and the decay with distance are assumptions; the 0.63 Hz frequency, its timing (11:03–11:08 Portugal time) and its origin in southern Spain are reported for the day. All four sensors share the Freiburg recording as their background, so the inter-area oscillation has the same size everywhere here, which need not hold on the real grid. This is a what-if of the sensor concept; showing it on the real grid needs sensors in the field.

### Usage

The whole demo, with the local stack from `infra/docker-compose.yml`:

```bash
infra/simulate.sh
```

| Variable | Default | Meaning |
|----------|---------|---------|
| `SENSOR` | `fs-sim-001` | virtual sensor id |
| `SPEED` | `100` | replay speed; 100 minutes of data take one minute |
| `SCENARIO` | | `forced-0.63` adds the assumed 0.63 Hz oscillation; `overvoltage` the assumed voltage rise |

`infra/simulate-network.sh` takes `SPEED` only.

The tool alone:

```bash
cmake --preset release && cmake --build build --target sensor-sim
build/bin/sensor-sim --csv data/raw/energy-charts/freq_DE-Freiburg_2025-04-28T0900Z_2025-04-28T1040Z.csv --speed 100
```

| Flag | Default | Meaning |
|------|---------|---------|
| `--csv` | | `unix_seconds,hz` file from `fetch-energy-charts` |
| `--sensor` | `fs-sim-001` | sensor id: 1 to 32 lowercase letters, digits or `-` |
| `--mqtt-host`, `--mqtt-port` | `localhost`, `1883` | broker |
| `--speed` | `1` | replay speed; `0` sends as fast as the broker accepts |
| `--noise-mhz` | `1.0` | measurement noise per cycle, standard deviation |
| `--vrms`, `--vrms-noise` | `230`, `0.3` | simulated RMS voltage and its noise, V |
| `--mode` | | `HZ:DAMPING:AMPLITUDE_MHZ:FROM_UNIX:TO_UNIX`, repeatable |
| `--voltage` | | `VOLTS:FROM_UNIX:TO_UNIX`: linear ramp from `--vrms` to `VOLTS`, then held |
| `--lat`, `--lon` | | position in the `status` message (`--lon=-9.1` or `--lon -9.1`) |
| `--seed` | `1` | noise seed |
| `--per-second` | | publish one averaged value per second, like a 1 s public meter |
| `--summary` | | contract summary mode: 1 s means while calm, every cycle from 10 s before to 60 s after a cycle 0.1 Hz off 50 Hz or outside 207–253 V |
| `--batch-s` | `1` | seconds of data per batch, 1 to 5 |
| `--pairing-code` | | code from `foreshock-pair`, sent as the password with the sensor id as user |
| `--dry-run` | | print the first two batches instead of publishing |

The broker configurations in `infra/` queue up to 64 MB for the ingest client (about 28 000 one-second batches of 2.4 kB), so even `--speed 0` stores every cycle: the 6000-batch replay above stored all 299 947 cycles, against 53 283 with Mosquitto's default limit of 1000 queued messages. The tool reports how many messages the broker acknowledged.

### How it works

1. Reads the series, fills gaps by linear interpolation and checks that it is evenly spaced.
2. Interpolates frequency between the 1 s points with a cubic curve, so the simulated signal has no corners every second.
3. Steps from one zero crossing to the next: each cycle lasts one over the frequency at its midpoint. Cycle times are what the sensor would timestamp.
4. Adds each `--mode` as a damped oscillation driven only inside its time span, applies the `--voltage` ramp, then Gaussian noise on frequency and voltage.
5. With `--per-second`, replaces the cycles of each second by their mean (`q` bit `8`). With `--summary`, keeps the cycles around each trigger and replaces the others by the mean of their second.
6. Groups the cycles by `--batch-s` seconds into contract batches and publishes them at QoS 1, paced by `--speed`.

### Development

C++20 with libmosquitto and CLI11; JSON numbers are written in the shortest form that reads back to the same value.

```bash
cmake --preset release && cmake --build build && ctest --preset release -R sensor-sim
cmake --preset asan && cmake --build build-asan && ctest --preset asan -R sensor-sim
```

| Path | Contents |
|------|----------|
| `sensor-sim/src/sim.hpp`, `sensor-sim/src/sim.cpp` | series, interpolation, cycle generation, injected modes, batches |
| `sensor-sim/src/main.cpp` | command line and MQTT publishing |
| `sensor-sim/tests/sim_test.cpp` | unit tests (GoogleTest) |
| `../../infra/simulate.sh` | demo: stack, registration as simulation, replay, scores |
| `../../infra/simulate-network.sh` | four virtual sensors around a local oscillation |

## fetch-energy-charts

[`fetch-energy-charts/`](fetch-energy-charts) downloads grid frequency from the Energy-Charts API (Fraunhofer ISE, CC BY 4.0):

```bash
cmake --preset release && cmake --build build --target fetch-energy-charts
build/bin/fetch-energy-charts --region DE-Freiburg --start 2025-04-28T10:00Z --end 2025-04-28T10:40Z --out data/raw/energy-charts
```

Without options it fetches 28 April 2025, 10:00–10:40 UTC (the blackout was at 10:33 UTC, 11:33 in Portugal), region `DE-Freiburg` (the only one the API offers; 1 s data from 1 May 2022, measured at Fraunhofer ISE in Freiburg). It writes the raw JSON response and a CSV (`unix_seconds,hz`, empty value for gaps) and prints the sample count and step. Written in C++20 with libcurl and nlohmann/json; tests: `ctest --preset release -R fetch-energy-charts`. Record each download in the [data table](../ARCHITECTURE.md#data).
