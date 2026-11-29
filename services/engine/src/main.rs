use anyhow::{bail, Result};
use clap::Parser;
use foreshock_engine::band_power::BandPower;
use foreshock_engine::follow::{confirm, window_end, Buffer, Scored};
use foreshock_engine::model::Model;
use foreshock_engine::prony::Prony;
use foreshock_engine::risk::Risk;
use foreshock_engine::store::Store;
use foreshock_engine::time::utc;
use foreshock_engine::voltage::Voltage;
use foreshock_engine::window::{Cutter, MAX_WINDOW_S, MIN_WINDOW_S};
use std::collections::HashMap;
use std::time::Duration;

#[derive(Parser)]
#[command(
    about = "Scores sliding windows of one source, or with --follow of every live sensor, and writes them to the scores table"
)]
struct Args {
    #[arg(long, required_unless_present = "follow")]
    source: Option<String>,
    #[arg(
        long,
        help = "first window end, e.g. 2025-04-28T10:00Z",
        required_unless_present = "follow"
    )]
    from: Option<String>,
    #[arg(long, help = "last window end", required_unless_present = "follow")]
    to: Option<String>,
    #[arg(
        long,
        conflicts_with_all = ["source", "from", "to"],
        help = "keep running: every --step-s, score the newest window of every live sensor"
    )]
    follow: bool,
    #[arg(long, default_value_t = 600)]
    window_s: u32,
    #[arg(long, default_value_t = 60)]
    step_s: u32,
    #[arg(long, default_value_t = 2.0)]
    max_gap_s: f64,
    #[arg(long, default_value = "band-power")]
    model: String,
    #[arg(
        long,
        env = "FORESHOCK_DB",
        default_value = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock"
    )]
    db: String,
}

#[tokio::main]
async fn main() -> Result<()> {
    let a = Args::parse();
    if !(MIN_WINDOW_S..=MAX_WINDOW_S).contains(&a.window_s) {
        bail!("--window-s must be {MIN_WINDOW_S} to {MAX_WINDOW_S}");
    }
    if a.step_s == 0 {
        bail!("--step-s must be positive");
    }
    if !(a.max_gap_s.is_finite() && a.max_gap_s > 0.0) {
        bail!("--max-gap-s must be positive");
    }
    let model: Box<dyn Model> = match a.model.as_str() {
        "band-power" => Box::new(BandPower::default()),
        "prony" => Box::new(Prony::default()),
        "risk" => Box::new(Risk::default()),
        "voltage" => Box::new(Voltage::default()),
        other => bail!("unknown model {other}; available: band-power, prony, risk, voltage"),
    };
    let store = Store::connect(&a.db).await?;
    if a.follow {
        return follow(&a, model.as_ref(), &store).await;
    }
    let (Some(source), Some(from), Some(to)) = (&a.source, &a.from, &a.to) else {
        bail!("--source, --from and --to are needed without --follow");
    };
    let (from, to) = (store.to_us(from).await?, store.to_us(to).await?);
    let cutter = Cutter {
        window_s: a.window_s,
        rate_hz: store.rate_hz(source).await?,
        max_gap_us: (a.max_gap_s * 1e6) as i64,
    };
    let span = i64::from(a.window_s) * 1_000_000 + cutter.max_gap_us;
    let samples = store
        .samples(source, from - span, to + cutter.max_gap_us)
        .await?;
    eprintln!(
        "engine: {} {} samples at {} Hz, model {}, window {} s, step {} s",
        source,
        samples.len(),
        cutter.rate_hz,
        model.name(),
        a.window_s,
        a.step_s
    );

    let (mut scored, mut skipped) = (0, 0);
    let mut end = from;
    while end <= to {
        let lo = samples.partition_point(|s| s.t_us < end - span);
        let hi = samples.partition_point(|s| s.t_us <= end + cutter.max_gap_us);
        match cutter.cut(source, &samples[lo..hi], end) {
            Ok(w) => {
                let r = model.assess(&w);
                store
                    .write_score(source, model.name(), a.window_s, end, &r)
                    .await?;
                println!("{}  {:5.1}  {}", utc(end), r.score, r.reason);
                scored += 1;
            }
            Err(skip) => {
                println!("{}  skip   {skip}", utc(end));
                skipped += 1;
            }
        }
        end += i64::from(a.step_s) * 1_000_000;
    }
    eprintln!("engine: {scored} window(s) scored, {skipped} skipped");
    Ok(())
}

const CONFIRM_WITHIN_US: i64 = 60_000_000;

#[derive(Default)]
struct Live {
    buffer: Buffer,
    scored_us: Option<i64>,
    last: Option<Scored>,
    skip: String,
}

async fn follow(a: &Args, model: &dyn Model, store: &Store) -> Result<()> {
    let max_gap_us = (a.max_gap_s * 1e6) as i64;
    let span = i64::from(a.window_s) * 1_000_000 + max_gap_us + 1_000_000;
    let confirmed = format!("{}-confirmed", model.name());
    let mut live: HashMap<String, Live> = HashMap::new();
    let mut tick = tokio::time::interval(Duration::from_secs(a.step_s.into()));
    tick.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
    eprintln!(
        "engine: following live sensors, model {}, window {} s, step {} s",
        model.name(),
        a.window_s,
        a.step_s
    );
    loop {
        tick.tick().await;
        let sensors = store.live_sensors().await?;
        live.retain(|id, _| sensors.iter().any(|(s, _)| s == id));
        let mut round = Vec::new();
        for (id, rate_hz) in sensors {
            let l = live.entry(id.clone()).or_default();
            let new = match l.buffer.last_us() {
                Some(t) => store.samples_after(&id, t).await?,
                None => match store.latest_us(&id).await? {
                    Some(t) => store.samples(&id, t - span, t).await?,
                    None => continue,
                },
            };
            l.buffer.extend(new);
            let Some(last) = l.buffer.last_us() else {
                continue;
            };
            l.buffer.trim(last - span);
            let end = window_end(last);
            if l.scored_us.is_some_and(|s| s >= end) {
                continue;
            }
            let cutter = Cutter {
                window_s: a.window_s,
                rate_hz,
                max_gap_us,
            };
            match cutter.cut(&id, l.buffer.samples(), end) {
                Ok(w) => {
                    let r = model.assess(&w);
                    store
                        .write_score(&id, model.name(), a.window_s, end, &r)
                        .await?;
                    l.scored_us = Some(end);
                    l.skip.clear();
                    l.last = Some(Scored {
                        source: id.clone(),
                        end_us: end,
                        assessment: r,
                    });
                    round.push(id);
                }
                Err(skip) => {
                    let skip = skip.to_string();
                    if skip != l.skip {
                        eprintln!("engine: {id} {} skip {skip}", utc(end));
                        l.skip = skip;
                    }
                }
            }
        }
        let latest: Vec<&Scored> = live.values().filter_map(|l| l.last.as_ref()).collect();
        for c in confirm(&latest, &round, CONFIRM_WITHIN_US) {
            store
                .write_score(&c.source, &confirmed, a.window_s, c.end_us, &c.assessment)
                .await?;
        }
    }
}
