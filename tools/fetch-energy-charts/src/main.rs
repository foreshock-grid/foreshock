use anyhow::{Context, Result};
use clap::Parser;
use serde::Deserialize;
use std::fmt::Write as _;
use std::fs;
use std::path::PathBuf;

const API: &str = "https://api.energy-charts.info/frequency";

#[derive(Parser)]
#[command(about = "Download grid frequency from the Energy-Charts API (Fraunhofer ISE, CC BY 4.0)")]
struct Args {
    #[arg(long, default_value = "DE-Freiburg")]
    region: String,
    #[arg(long, default_value = "2025-04-28T10:00Z")]
    start: String,
    #[arg(long, default_value = "2025-04-28T10:40Z")]
    end: String,
    #[arg(long, default_value = "data/raw/energy-charts")]
    out: PathBuf,
}

#[derive(Deserialize)]
struct Frequency {
    #[serde(default)]
    unix_seconds: Vec<f64>,
    #[serde(default)]
    data: Vec<Option<f64>>,
}

fn to_csv(f: &Frequency) -> String {
    let mut csv = String::with_capacity(f.unix_seconds.len() * 24 + 16);
    csv.push_str("unix_seconds,hz\n");
    for (t, hz) in f.unix_seconds.iter().zip(&f.data) {
        match hz {
            Some(v) => writeln!(csv, "{t},{v}"),
            None => writeln!(csv, "{t},"),
        }
        .expect("writing to a String cannot fail");
    }
    csv
}

fn main() -> Result<()> {
    let a = Args::parse();
    let body = reqwest::blocking::Client::builder()
        .timeout(std::time::Duration::from_secs(120))
        .build()?
        .get(API)
        .query(&[("region", &a.region), ("start", &a.start), ("end", &a.end)])
        .send()
        .context("request to Energy-Charts failed")?
        .error_for_status()?
        .text()?;
    let freq: Frequency = serde_json::from_str(&body).context("unexpected response format")?;

    fs::create_dir_all(&a.out)?;
    let stem = format!("freq_{}_{}_{}", a.region, a.start, a.end).replace(':', "");
    let json_path = a.out.join(format!("{stem}.json"));
    let csv_path = a.out.join(format!("{stem}.csv"));
    fs::write(&json_path, &body)?;
    fs::write(&csv_path, to_csv(&freq))?;

    let step = freq.unix_seconds.windows(2).next().map(|w| w[1] - w[0]);
    println!(
        "{} samples, step {:?} s -> {}",
        freq.unix_seconds.len(),
        step,
        csv_path.display()
    );
    println!(
        "source: {API}?region={}&start={}&end={}",
        a.region, a.start, a.end
    );
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn csv_keeps_gaps_as_empty_values() {
        let f = Frequency {
            unix_seconds: vec![1.0, 2.0],
            data: vec![Some(50.01), None],
        };
        assert_eq!(to_csv(&f), "unix_seconds,hz\n1,50.01\n2,\n");
    }
}
