<div align="center">

# sensor-sim

**A virtual Foreshock sensor: replays a recorded day as simulated per-cycle measurements over MQTT.**

</div>

```console
$ SPEED=200 infra/simulate.sh
sensor-sim: SIMULATION fs-sim-001 from data/raw/energy-charts/freq_DE-Freiburg_2025-04-28T0900Z_2025-04-28T1040Z.csv: 299947 cycles in 6000 batches, noise 1 mHz, 0 injected mode(s)
sensor-sim: 6001 messages acknowledged by the broker
simulate: 299947 simulated cycles stored for fs-sim-001
2025-04-28 10:20:00Z   53.2  raised mostly by mode damping: strongest mode 0.219 Hz with 1.5 % damping (alert below 5 %), ...
```

<sub>Real run, abridged. Every value it publishes is simulation: the input is Energy-Charts 1 s frequency measured in Freiburg (Fraunhofer ISE, CC BY 4.0) on 28 April 2025, the day of the Iberian blackout at 10:33 UTC.</sub>

The physical sensor is not built in this phase. `sensor-sim` stands in for it: it turns a 1 s frequency series into the measurements a sensor would make at every mains cycle and publishes them on the [sensor contract](../../docs/architecture/CONTRACTS.md), so the ingest service, the database, the engine and the dashboard run unchanged on the path a real sensor will use.

## Highlights

- **Same contract as the hardware.** One `cycles` batch per second on `foreshock/v1/<sensor>/cycles` and a retained `status` with firmware `sim-0.1.0`.
- **Labelled simulation.** `infra/simulate.sh` registers each virtual sensor with source kind `simulation`; ingest never changes the kind of a registered source.
- **Reproducible.** A fixed seed gives the same noise on every run.
- **What-if scenarios.** `--mode` adds a damped oscillation of chosen frequency, damping, amplitude and time span on top of the recorded data.

## Results

| Source (all windows 10 min, steps of 1 min, threshold 50) | First `risk` alert (UTC) | Before the collapse | Highest `risk` before 10:00 UTC |
|---|---|---|---|
| `energy-charts:DE-Freiburg`, measured 1 s data | 10:20 | 13 min | 33.9 |
| SIMULATION `fs-sim-002`, cycles without measurement noise | 10:20 | 13 min | 37.8 |
| SIMULATION `fs-sim-001`, cycles with 1 mHz noise (default) | 10:20 | 13 min | 32.6 |
| SIMULATION `fs-sim-003`, plus an assumed 0.63 Hz forced oscillation 10:03–10:08 UTC | 10:09 | 24 min | 32.6 |

The 0.63 Hz frequency and its timing (11:03–11:08 Portugal time) are reported for the day; its 10 mHz amplitude and 1 % damping are assumptions, so that row is a what-if, not a result. Single site, single event: this shows that the chain works on simulated sensor data, not detection performance, which needs the evaluation set and its false-alarm rate. The threshold is provisional.

## Usage

The whole demo, with the local stack from `infra/docker-compose.yml`:

```bash
infra/simulate.sh
```

| Variable | Default | Meaning |
|----------|---------|---------|
| `SENSOR` | `fs-sim-001` | virtual sensor id |
| `SPEED` | `100` | replay speed; 100 minutes of data take one minute |
| `SCENARIO` | | `forced-0.63` adds the assumed 0.63 Hz oscillation |

The tool alone:

```bash
cargo run --release -p sensor-sim -- --csv data/raw/energy-charts/freq_DE-Freiburg_2025-04-28T0900Z_2025-04-28T1040Z.csv --speed 100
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
| `--lat`, `--lon` | | position in the `status` message |
| `--seed` | `1` | noise seed |
| `--dry-run` | | print the first two batches instead of publishing |

Speeds far above 100 can overflow the broker queue of the ingest client; the tool reports how many messages the broker acknowledged.

## How it works

1. Reads the series, fills gaps by linear interpolation and checks that it is evenly spaced.
2. Interpolates frequency between the 1 s points with a cubic curve, so the simulated signal has no corners every second.
3. Steps from one zero crossing to the next: each cycle lasts one over the frequency at its midpoint. Cycle times are what the sensor would timestamp.
4. Adds each `--mode` as a damped oscillation driven only inside its time span, then Gaussian noise on frequency and voltage.
5. Groups the cycles by second into contract batches and publishes them at QoS 1, paced by `--speed`.

## Development

```bash
cargo test -p sensor-sim
```

| Path | Contents |
|------|----------|
| `src/lib.rs` | series, interpolation, cycle generation, injected modes, batches |
| `src/main.rs` | command line and MQTT publishing |
| `../../infra/simulate.sh` | demo: stack, registration as simulation, replay, scores |
