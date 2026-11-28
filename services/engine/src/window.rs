use std::fmt;

pub const MIN_WINDOW_S: u32 = 300;
pub const MAX_WINDOW_S: u32 = 1200;

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Sample {
    pub t_us: i64,
    pub hz: Option<f64>,
    pub vrms: Option<f32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Window {
    pub source: String,
    pub end_us: i64,
    pub window_s: u32,
    pub rate_hz: f64,
    pub hz: Vec<f64>,
    pub vrms: Option<Vec<f64>>,
}

#[derive(Debug, PartialEq)]
pub enum Skip {
    Uncovered,
    Gap { after_us: i64 },
}

impl fmt::Display for Skip {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Skip::Uncovered => write!(f, "samples do not cover both ends of the window"),
            Skip::Gap { after_us } => write!(f, "gap in the samples after t_us {after_us}"),
        }
    }
}

pub struct Cutter {
    pub window_s: u32,
    pub rate_hz: f64,
    pub max_gap_us: i64,
}

impl Cutter {
    pub fn points(&self) -> usize {
        (f64::from(self.window_s) * self.rate_hz).round() as usize
    }

    pub fn grid(&self, end_us: i64) -> impl Iterator<Item = i64> {
        let n = self.points();
        let step = 1e6 / self.rate_hz;
        (0..n).map(move |k| end_us - ((n - 1 - k) as f64 * step).round() as i64)
    }

    pub fn cut(&self, source: &str, samples: &[Sample], end_us: i64) -> Result<Window, Skip> {
        let hz: Vec<(i64, f64)> = samples
            .iter()
            .filter_map(|s| s.hz.map(|v| (s.t_us, v)))
            .collect();
        let vrms: Vec<(i64, f64)> = samples
            .iter()
            .filter_map(|s| s.vrms.map(|v| (s.t_us, f64::from(v))))
            .collect();
        Ok(Window {
            source: source.to_owned(),
            end_us,
            window_s: self.window_s,
            rate_hz: self.rate_hz,
            hz: interpolate(&hz, self.grid(end_us), self.max_gap_us)?,
            vrms: interpolate(&vrms, self.grid(end_us), self.max_gap_us).ok(),
        })
    }
}

fn interpolate(
    points: &[(i64, f64)],
    grid: impl Iterator<Item = i64>,
    max_gap_us: i64,
) -> Result<Vec<f64>, Skip> {
    let mut out = Vec::new();
    let mut j = None;
    for t in grid {
        let j = j.get_or_insert_with(|| points.partition_point(|p| p.0 <= t).max(1) - 1);
        while *j + 1 < points.len() && points[*j + 1].0 <= t {
            *j += 1;
        }
        let Some(&(t0, v0)) = points.get(*j) else {
            return Err(Skip::Uncovered);
        };
        if t0 == t {
            out.push(v0);
            continue;
        }
        let Some(&(t1, v1)) = points.get(*j + 1) else {
            return Err(Skip::Uncovered);
        };
        if t0 > t {
            return Err(Skip::Uncovered);
        }
        if t1 - t0 > max_gap_us {
            return Err(Skip::Gap { after_us: t0 });
        }
        let a = (t - t0) as f64 / (t1 - t0) as f64;
        out.push(v0 + a * (v1 - v0));
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn s(t_s: i64, hz: f64) -> Sample {
        Sample {
            t_us: t_s * 1_000_000,
            hz: Some(hz),
            vrms: None,
        }
    }

    fn cutter() -> Cutter {
        Cutter {
            window_s: 4,
            rate_hz: 1.0,
            max_gap_us: 2_000_000,
        }
    }

    #[test]
    fn grid_ends_at_window_end() {
        let c = Cutter {
            window_s: 1,
            rate_hz: 4.0,
            max_gap_us: 1,
        };
        assert_eq!(
            c.grid(1_000_000).collect::<Vec<_>>(),
            vec![250_000, 500_000, 750_000, 1_000_000]
        );
    }

    #[test]
    fn regular_samples_pass_through() {
        let v: Vec<Sample> = (0..10).map(|t| s(t, 50.0 + t as f64)).collect();
        let w = cutter().cut("x", &v, 6_000_000).unwrap();
        assert_eq!(w.hz, vec![53.0, 54.0, 55.0, 56.0]);
        assert_eq!(w.vrms, None);
    }

    #[test]
    fn short_gaps_are_interpolated() {
        let v = [s(0, 50.0), s(2, 50.2), s(4, 50.0), s(5, 49.9)];
        let w = cutter().cut("x", &v, 4_000_000).unwrap();
        assert_eq!(w.hz.len(), 4);
        assert!((w.hz[0] - 50.1).abs() < 1e-9);
        assert!((w.hz[2] - 50.1).abs() < 1e-9);
    }

    #[test]
    fn long_gaps_and_uncovered_ends_skip_the_window() {
        let v = [s(0, 50.0), s(1, 50.0), s(5, 50.0), s(6, 50.0)];
        assert_eq!(
            cutter().cut("x", &v, 6_000_000),
            Err(Skip::Gap {
                after_us: 1_000_000
            })
        );
        let v: Vec<Sample> = (2..10).map(|t| s(t, 50.0)).collect();
        assert_eq!(cutter().cut("x", &v, 4_000_000), Err(Skip::Uncovered));
        assert_eq!(cutter().cut("x", &v, 10_000_000), Err(Skip::Uncovered));
    }

    #[test]
    fn missing_frequency_counts_as_gap() {
        let mut v: Vec<Sample> = (0..8).map(|t| s(t, 50.0)).collect();
        for x in &mut v[2..6] {
            x.hz = None;
        }
        assert_eq!(
            cutter().cut("x", &v, 7_000_000),
            Err(Skip::Gap {
                after_us: 1_000_000
            })
        );
    }

    #[test]
    fn irregular_sensor_cycles_resample() {
        let v: Vec<Sample> = (0..300)
            .map(|k| Sample {
                t_us: k * 20_000 + if k % 2 == 0 { 300 } else { -300 },
                hz: Some(50.0),
                vrms: Some(230.0),
            })
            .collect();
        let c = Cutter {
            window_s: 5,
            rate_hz: 50.0,
            max_gap_us: 2_000_000,
        };
        let w = c.cut("fs-001", &v, 5_500_000).unwrap();
        assert_eq!(w.hz.len(), 250);
        assert!(w.hz.iter().all(|&h| (h - 50.0).abs() < 1e-12));
        assert_eq!(w.vrms.map(|v| v.len()), Some(250));
    }
}
