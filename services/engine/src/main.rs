use anyhow::{bail, Result};
use clap::Parser;
use foreshock_engine::band_power::BandPower;
use foreshock_engine::model::Model;
use foreshock_engine::prony::Prony;
use foreshock_engine::store::Store;
use foreshock_engine::window::{Cutter, MAX_WINDOW_S, MIN_WINDOW_S};

#[derive(Parser)]
#[command(about = "Scores sliding windows of one source and writes them to the scores table")]
struct Args {
    #[arg(long)]
    source: String,
    #[arg(long, help = "first window end, e.g. 2025-04-28T10:00Z")]
    from: String,
    #[arg(long, help = "last window end")]
    to: String,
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

fn utc(t_us: i64) -> String {
    let secs = t_us.div_euclid(1_000_000);
    let (days, rem) = (secs.div_euclid(86_400), secs.rem_euclid(86_400));
    let z = days + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z - era * 146_097;
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = yoe + era * 400 + i64::from(m <= 2);
    format!(
        "{y:04}-{m:02}-{d:02} {:02}:{:02}:{:02}Z",
        rem / 3600,
        rem % 3600 / 60,
        rem % 60
    )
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
        other => bail!("unknown model {other}; available: band-power, prony"),
    };
    let store = Store::connect(&a.db).await?;
    let (from, to) = (store.to_us(&a.from).await?, store.to_us(&a.to).await?);
    let cutter = Cutter {
        window_s: a.window_s,
        rate_hz: store.rate_hz(&a.source).await?,
        max_gap_us: (a.max_gap_s * 1e6) as i64,
    };
    let span = i64::from(a.window_s) * 1_000_000 + cutter.max_gap_us;
    let samples = store
        .samples(&a.source, from - span, to + cutter.max_gap_us)
        .await?;
    eprintln!(
        "engine: {} {} samples at {} Hz, model {}, window {} s, step {} s",
        a.source,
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
        match cutter.cut(&a.source, &samples[lo..hi], end) {
            Ok(w) => {
                let r = model.assess(&w);
                store
                    .write_score(&a.source, model.name(), a.window_s, end, &r)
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

#[cfg(test)]
mod tests {
    use super::utc;

    #[test]
    fn formats_utc() {
        assert_eq!(utc(0), "1970-01-01 00:00:00Z");
        assert_eq!(utc(1_745_836_380_000_000), "2025-04-28 10:33:00Z");
        assert_eq!(utc(951_825_600_000_000), "2000-02-29 12:00:00Z");
    }
}
