use anyhow::{bail, Result};
use clap::Parser;
use foreshock_ingest::message::{parse_topic, Cycles, SeqTracker, Status, Topic, TOPIC_PREFIX};
use foreshock_ingest::power::Watch;
use foreshock_ingest::store::Store;
use rumqttc::{AsyncClient, Event, MqttOptions, Packet, Publish, QoS};
use std::collections::HashMap;
use std::time::Duration;

#[derive(Parser)]
#[command(about = "Store sensor cycles from MQTT in the Foreshock database")]
struct Args {
    #[arg(long, env = "FORESHOCK_MQTT_HOST", default_value = "localhost")]
    mqtt_host: String,
    #[arg(long, env = "FORESHOCK_MQTT_PORT", default_value_t = 1883)]
    mqtt_port: u16,
    #[arg(
        long,
        env = "FORESHOCK_MQTT_CLIENT_ID",
        default_value = "foreshock-ingest"
    )]
    client_id: String,
    #[arg(
        long,
        env = "FORESHOCK_DB",
        default_value = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock"
    )]
    db: String,
}

enum Outcome {
    Stored,
    Dropped,
}

struct Ingest {
    store: Store,
    seq: HashMap<String, SeqTracker>,
    power: HashMap<String, Watch>,
}

impl Ingest {
    async fn handle(&mut self, p: &Publish) -> Result<Outcome> {
        let topic = match parse_topic(&p.topic) {
            Ok(t) => t,
            Err(e) => return Ok(drop_message(&p.topic, &e)),
        };
        match topic {
            Topic::Cycles(sensor) => {
                let c = match Cycles::parse(&p.payload) {
                    Ok(c) => c,
                    Err(e) => return Ok(drop_message(&p.topic, &e)),
                };
                if let Err(e) = c.check_clock(now_us()) {
                    return Ok(drop_message(&p.topic, &e));
                }
                let lost = self
                    .seq
                    .entry(sensor.to_owned())
                    .or_default()
                    .lost_before(c.seq);
                if lost > 0 {
                    eprintln!("{sensor}: {lost} batch(es) lost before seq {}", c.seq);
                }
                let watch = self.power.entry(sensor.to_owned()).or_default();
                if !watch.is_seeded() {
                    watch.seed(
                        self.store.last_sample_us(sensor).await?,
                        self.store.last_seq(sensor).await?,
                    );
                }
                let events = watch.feed(&c);
                for e in &events {
                    eprintln!(
                        "{sensor}: {} {:.1} s{}",
                        e.kind.as_str(),
                        (e.ends_us - e.starts_us) as f64 / 1e6,
                        e.cause
                            .map(|c| format!(" ({})", c.as_str()))
                            .unwrap_or_default()
                    );
                }
                let last_seq = watch.last_seq();
                self.store
                    .write_cycles(sensor, &c, &events, last_seq)
                    .await?;
            }
            Topic::Status(sensor) => {
                let s = match Status::parse(&p.payload) {
                    Ok(s) => s,
                    Err(e) => return Ok(drop_message(&p.topic, &e)),
                };
                self.store.write_status(sensor, &s).await?;
                eprintln!("{sensor}: status fw {}", s.fw);
            }
        }
        Ok(Outcome::Stored)
    }
}

fn now_us() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |d| d.as_micros() as i64)
}

fn drop_message(topic: &str, e: &dyn std::fmt::Display) -> Outcome {
    eprintln!("dropped {topic}: {e}");
    Outcome::Dropped
}

#[tokio::main]
async fn main() -> Result<()> {
    let a = Args::parse();
    let mut ingest = Ingest {
        store: Store::connect(&a.db).await?,
        seq: HashMap::new(),
        power: HashMap::new(),
    };

    let mut opts = MqttOptions::new(&a.client_id, &a.mqtt_host, a.mqtt_port);
    opts.set_keep_alive(Duration::from_secs(15));
    opts.set_clean_session(false);
    opts.set_manual_acks(true);
    let (client, mut events) = AsyncClient::new(opts, 64);
    let filters = [
        format!("{TOPIC_PREFIX}+/cycles"),
        format!("{TOPIC_PREFIX}+/status"),
    ];
    eprintln!("ingest: mqtt {}:{}", a.mqtt_host, a.mqtt_port);

    let mut stored: u64 = 0;
    loop {
        let event = tokio::select! {
            e = events.poll() => e,
            _ = tokio::signal::ctrl_c() => break,
        };
        match event {
            Ok(Event::Incoming(Packet::ConnAck(_))) => {
                for f in &filters {
                    client.subscribe(f, QoS::AtLeastOnce).await?;
                }
                eprintln!("ingest: connected, subscribed to {}", filters.join(", "));
            }
            Ok(Event::Incoming(Packet::Publish(p))) => {
                match ingest.handle(&p).await {
                    Ok(Outcome::Stored) => stored += 1,
                    Ok(Outcome::Dropped) => {}
                    Err(e) => bail!("database write failed, message left unacknowledged: {e:#}"),
                }
                client.ack(&p).await?;
                if ingest.store.is_closed() {
                    bail!("database connection closed");
                }
            }
            Ok(_) => {}
            Err(e) => {
                eprintln!("mqtt: {e}; retrying");
                tokio::time::sleep(Duration::from_secs(1)).await;
            }
        }
    }
    eprintln!("ingest: stopped after {stored} stored message(s)");
    Ok(())
}
