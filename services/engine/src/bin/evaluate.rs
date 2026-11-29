use anyhow::{bail, Result};
use clap::Parser;
use foreshock_engine::evaluate::{assess, summarise, Case, Label, Outcome, Point};
use foreshock_engine::store::Store;
use foreshock_engine::time::utc;

#[derive(Parser)]
#[command(
    about = "Scores the stored windows of one model against the labelled events: detections, lead time and false alarms per threshold"
)]
struct Args {
    #[arg(long, default_value = "band-power")]
    model: String,
    #[arg(long, default_value_t = 600)]
    window_s: u32,
    #[arg(
        long,
        value_delimiter = ',',
        default_value = "10,20,30,40,50,60,70,80,90",
        help = "comma-separated score thresholds"
    )]
    threshold: Vec<f32>,
    #[arg(long, help = "one line per event and source for each threshold")]
    detail: bool,
    #[arg(
        long,
        env = "FORESHOCK_DB",
        default_value = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock"
    )]
    db: String,
}

fn minutes(s: f64) -> String {
    format!("{:.1} min", s / 60.0)
}

#[tokio::main]
async fn main() -> Result<()> {
    let a = Args::parse();
    if a.threshold.iter().any(|t| !t.is_finite()) {
        bail!("--threshold values must be numbers");
    }
    let store = Store::connect(&a.db).await?;
    let mut cases = Vec::new();
    let mut unscored = Vec::new();
    let mut latest_end: Option<(String, i64)> = None;
    for e in store.events().await? {
        if let Some((other, end)) = &latest_end {
            if e.starts_us <= *end {
                eprintln!(
                    "evaluate: event {} overlaps {other}; their shared windows count in both",
                    e.id
                );
            }
        }
        if latest_end.as_ref().is_none_or(|(_, end)| e.ends_us > *end) {
            latest_end = Some((e.id.clone(), e.ends_us));
        }
        let Some(label) = Label::parse(&e.label) else {
            bail!("event {} has unknown label {}", e.id, e.label);
        };
        let rows = store
            .event_scores(&a.model, a.window_s, e.starts_us, e.ends_us)
            .await?;
        let mut by_source: Vec<(String, Vec<Point>)> = Vec::new();
        for (source, p) in rows {
            match by_source.last_mut() {
                Some((s, points)) if *s == source => points.push(p),
                _ => by_source.push((source, vec![p])),
            }
        }
        let sampled = store.sampled_sources(e.starts_us, e.ends_us).await?;
        let missing: Vec<&String> = sampled
            .iter()
            .filter(|source| !by_source.iter().any(|(s, _)| s == *source))
            .collect();
        for source in &missing {
            unscored.push(format!("{} on {source}", e.id));
        }
        if by_source.is_empty() && missing.is_empty() {
            unscored.push(format!("{} (no samples)", e.id));
        }
        for (source, points) in by_source {
            cases.push(Case {
                event: e.id.clone(),
                source,
                label,
                starts_us: e.starts_us,
                ends_us: e.ends_us,
                window_us: i64::from(a.window_s) * 1_000_000,
                points,
            });
        }
    }
    let count = |l: Label| cases.iter().filter(|c| c.label == l).count();
    eprintln!(
        "evaluate: model {}, window {} s; {} instability and {} normal case(s) (event x source)",
        a.model,
        a.window_s,
        count(Label::Instability),
        count(Label::Normal)
    );
    if !unscored.is_empty() {
        eprintln!(
            "evaluate: left out, not scored: {}; load samples and run the engine over their range",
            unscored.join(", ")
        );
    }
    if cases.is_empty() {
        bail!("nothing to evaluate");
    }

    println!("threshold  detected  median lead  false alarms  normal scored  per month");
    for &t in &a.threshold {
        let s = summarise(&cases, t);
        println!(
            "{:9.1}  {:>8}  {:>11}  {:>12}  {:>13}  {:>9}",
            t,
            format!("{}/{}", s.detected, s.instability),
            s.median_lead_s.map_or("-".into(), minutes),
            s.false_alarms,
            format!("{:.1} h", s.normal_s / 3600.0),
            s.false_alarms_per_month()
                .map_or("-".into(), |r| format!("{r:.1}"))
        );
        if a.detail {
            for c in &cases {
                let what = match assess(c, t) {
                    Outcome::Instability {
                        first_alarm_us: Some(at),
                        lead_s: Some(lead),
                        at_start,
                    } => format!(
                        "first alarm {}, {} before the end{}",
                        utc(at),
                        minutes(lead),
                        if at_start {
                            " (already above at the first window: the lead depends on where the event starts)"
                        } else {
                            ""
                        }
                    ),
                    Outcome::Instability { .. } => "missed".into(),
                    Outcome::Normal { alarms, scored_s } => {
                        format!("{alarms} false alarm(s) in {:.1} h", scored_s / 3600.0)
                    }
                };
                println!("           {} {}: {what}", c.event, c.source);
            }
        }
    }
    Ok(())
}
