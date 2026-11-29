use anyhow::{anyhow, bail, Context, Result};
use clap::Parser;
use rumqttc::{AsyncClient, Event, MqttOptions, Packet, QoS};
use sensor_sim::{batches, cycles, per_second, summary, Injected, Ramp, Series, Settings};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

#[derive(Parser)]
#[command(
    about = "Virtual Foreshock sensor: turns a 1 s frequency series into simulated per-cycle measurements and publishes them as a sensor would (contract v1)"
)]
struct Args {
    #[arg(long, help = "CSV from fetch-energy-charts: unix_seconds,hz")]
    csv: String,
    #[arg(long, default_value = "fs-sim-001")]
    sensor: String,
    #[arg(long, default_value = "localhost")]
    mqtt_host: String,
    #[arg(long, default_value_t = 1883)]
    mqtt_port: u16,
    #[arg(
        long,
        default_value_t = 1.0,
        help = "replay speed; 0 sends as fast as the broker accepts"
    )]
    speed: f64,
    #[arg(
        long,
        default_value_t = 1.0,
        help = "measurement noise per cycle, mHz (standard deviation)"
    )]
    noise_mhz: f64,
    #[arg(long, default_value_t = 230.0)]
    vrms: f64,
    #[arg(long, default_value_t = 0.3)]
    vrms_noise: f64,
    #[arg(
        long,
        help = "ramp the voltage linearly from --vrms to VOLTS between the two times, then hold: VOLTS:FROM_UNIX:TO_UNIX"
    )]
    voltage: Option<Ramp>,
    #[arg(
        long = "mode",
        help = "inject a mode: HZ:DAMPING:AMPLITUDE_MHZ:FROM_UNIX:TO_UNIX"
    )]
    modes: Vec<Injected>,
    #[arg(long)]
    lat: Option<f64>,
    #[arg(long)]
    lon: Option<f64>,
    #[arg(long, default_value_t = 1)]
    seed: u64,
    #[arg(
        long,
        help = "publish one averaged value per second, like a 1 s public meter, instead of every cycle"
    )]
    per_second: bool,
    #[arg(
        long,
        conflicts_with = "per_second",
        help = "send 1 s averages while the grid is calm and every cycle from 10 s before to 60 s after a cycle 0.1 Hz off 50 Hz or outside 230 V +-10 %"
    )]
    summary: bool,
    #[arg(long, default_value_t = 1, help = "seconds of data per batch, 1 to 5")]
    batch_s: i64,
    #[arg(
        long,
        help = "pairing code from foreshock-pair; sent as the password with the sensor id as user"
    )]
    pairing_code: Option<String>,
    #[arg(long, help = "print the first batches as JSON instead of publishing")]
    dry_run: bool,
}

fn valid_sensor(id: &str) -> bool {
    (1..=32).contains(&id.len())
        && id
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-')
}

#[tokio::main]
async fn main() -> Result<()> {
    let a = Args::parse();
    if !valid_sensor(&a.sensor) {
        bail!("--sensor must be 1 to 32 lowercase letters, digits or '-'");
    }
    if !(a.speed >= 0.0 && a.speed.is_finite()) {
        bail!("--speed must be 0 or positive");
    }
    let text = std::fs::read_to_string(&a.csv).with_context(|| format!("reading {}", a.csv))?;
    let series = Series::from_csv(&text)?;
    let settings = Settings {
        noise_hz: a.noise_mhz / 1000.0,
        vrms: a.vrms,
        vrms_noise: a.vrms_noise,
        ramp: a.voltage,
        modes: a.modes.clone(),
        seed: a.seed,
    };
    let mut measured = cycles(&series, &settings);
    if !(1..=5).contains(&a.batch_s) {
        bail!("--batch-s must be 1 to 5");
    }
    if a.per_second {
        measured = per_second(&measured);
    }
    if a.summary {
        measured = summary(&measured, 10, 60);
    }
    let all = batches(&measured, a.batch_s);
    let bytes: usize = all
        .iter()
        .map(|b| serde_json::to_vec(b).map_or(0, |v| v.len()))
        .sum();
    let total: usize = all.iter().map(|b| b.t_us.len()).sum();
    eprintln!(
        "sensor-sim: SIMULATION {} from {}: {} {} in {} batches ({} bytes of JSON), noise {} mHz, {} injected mode(s)",
        a.sensor,
        a.csv,
        total,
        if a.per_second {
            "1 s averages"
        } else if a.summary {
            "entries (1 s averages and cycles)"
        } else {
            "cycles"
        },
        all.len(),
        bytes,
        a.noise_mhz,
        a.modes.len()
    );
    if a.dry_run {
        for b in all.iter().take(2) {
            println!("{}", serde_json::to_string(b)?);
        }
        return Ok(());
    }

    let mut opts = MqttOptions::new(
        format!("sensor-sim-{}", a.sensor),
        &a.mqtt_host,
        a.mqtt_port,
    );
    opts.set_keep_alive(Duration::from_secs(15));
    if let Some(code) = &a.pairing_code {
        opts.set_credentials(a.sensor.clone(), code.clone());
    }
    opts.set_max_packet_size(1 << 20, 1 << 20);
    let (client, mut events) = AsyncClient::new(opts, 256);
    let acked = Arc::new(AtomicUsize::new(0));
    let counter = acked.clone();
    let poller = tokio::spawn(async move {
        loop {
            match events.poll().await {
                Ok(Event::Incoming(Packet::PubAck(_))) => {
                    counter.fetch_add(1, Ordering::Relaxed);
                }
                Ok(_) => {}
                Err(e) => return Err::<(), _>(e),
            }
        }
    });

    let topic = format!("foreshock/v1/{}", a.sensor);
    let mut status = serde_json::json!({ "fw": "sim-0.1.0" });
    if let (Some(lat), Some(lon)) = (a.lat, a.lon) {
        status["lat"] = lat.into();
        status["lon"] = lon.into();
    }
    client
        .publish(
            format!("{topic}/status"),
            QoS::AtLeastOnce,
            true,
            status.to_string(),
        )
        .await?;
    let start = Instant::now();
    let t0 = all.first().map_or(0, |b| b.t_us[0]);
    for (i, b) in all.iter().enumerate() {
        if a.speed > 0.0 {
            let due = Duration::from_secs_f64((b.t_us[0] - t0) as f64 / 1e6 / a.speed);
            if let Some(wait) = due.checked_sub(start.elapsed()) {
                tokio::time::sleep(wait).await;
            }
        }
        let sent = client
            .publish(
                format!("{topic}/cycles"),
                QoS::AtLeastOnce,
                false,
                serde_json::to_vec(b)?,
            )
            .await;
        if sent.is_err() {
            return Err(match poller.await? {
                Err(e) => anyhow!("broker: {e}"),
                Ok(()) => anyhow!("broker closed the connection"),
            });
        }
        if i % 600 == 0 {
            eprintln!("sensor-sim: batch {i}/{}", all.len());
        }
    }
    let expected = all.len() + 1;
    let deadline = Instant::now() + Duration::from_secs(60);
    while acked.load(Ordering::Relaxed) < expected {
        if poller.is_finished() || Instant::now() > deadline {
            bail!(
                "broker acknowledged {} of {expected} messages",
                acked.load(Ordering::Relaxed)
            );
        }
        tokio::time::sleep(Duration::from_millis(50)).await;
    }
    client.disconnect().await.ok();
    eprintln!("sensor-sim: {expected} messages acknowledged by the broker");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::valid_sensor;

    #[test]
    fn sensor_ids_follow_the_topic_rule() {
        assert!(valid_sensor("fs-sim-001"));
        assert!(!valid_sensor("FS-1"));
        assert!(!valid_sensor(""));
        assert!(!valid_sensor(&"a".repeat(33)));
    }
}
