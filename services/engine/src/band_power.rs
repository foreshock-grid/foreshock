use crate::model::{Assessment, Model};
use crate::prony::decimate;
use crate::window::Window;
use std::f64::consts::PI;

pub struct BandPower {
    pub range: (f64, f64),
    pub band: (f64, f64),
    pub fit_rate_hz: f64,
}

impl Default for BandPower {
    fn default() -> Self {
        Self {
            range: (0.05, 0.5),
            band: (0.15, 0.25),
            fit_rate_hz: 5.0,
        }
    }
}

pub fn detrend_hann(x: &[f64]) -> Vec<f64> {
    let n = x.len() as f64;
    let mean_t = (n - 1.0) / 2.0;
    let mean_x = x.iter().sum::<f64>() / n;
    let (mut sxy, mut sxx) = (0.0, 0.0);
    for (i, &v) in x.iter().enumerate() {
        let d = i as f64 - mean_t;
        sxy += d * (v - mean_x);
        sxx += d * d;
    }
    let slope = if sxx > 0.0 { sxy / sxx } else { 0.0 };
    x.iter()
        .enumerate()
        .map(|(i, &v)| {
            let hann = 0.5 - 0.5 * (2.0 * PI * i as f64 / (n - 1.0)).cos();
            (v - mean_x - slope * (i as f64 - mean_t)) * hann
        })
        .collect()
}

pub fn power_at(x: &[f64], f: f64, rate_hz: f64) -> f64 {
    let w = 2.0 * PI * f / rate_hz;
    let (c, s) = (w.cos(), w.sin());
    let (mut re, mut im) = (1.0_f64, 0.0_f64);
    let (mut acc_re, mut acc_im) = (0.0, 0.0);
    for &v in x {
        acc_re += v * re;
        acc_im -= v * im;
        (re, im) = (re * c - im * s, re * s + im * c);
    }
    acc_re * acc_re + acc_im * acc_im
}

impl Model for BandPower {
    fn name(&self) -> &'static str {
        "band-power"
    }

    fn assess(&self, w: &Window) -> Assessment {
        let factor = ((w.rate_hz / self.fit_rate_hz).floor() as usize).max(1);
        let rate = w.rate_hz / factor as f64;
        let x = detrend_hann(&decimate(&w.hz, factor));
        let span = f64::from(w.window_s);
        let first = (self.range.0 * span - 1e-9).ceil() as u32;
        let last = (self.range.1 * span + 1e-9).floor() as u32;
        let (mut total, mut inside, mut peak) = (0.0, 0.0, (0.0, 0.0));
        for k in first..=last {
            let f = f64::from(k) / span;
            let p = power_at(&x, f, rate);
            total += p;
            if (self.band.0..=self.band.1).contains(&f) {
                inside += p;
            }
            if p > peak.1 {
                peak = (f, p);
            }
        }
        let share = if total > 0.0 { inside / total } else { 0.0 };
        Assessment {
            score: (100.0 * share) as f32,
            reason: format!(
                "{:.0} % of {}–{} Hz power is in {}–{} Hz; strongest component {:.3} Hz",
                100.0 * share,
                self.range.0,
                self.range.1,
                self.band.0,
                self.band.1,
                peak.0
            ),
            modes: Vec::new(),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn window(rate_hz: f64, f: impl Fn(f64) -> f64) -> Window {
        let n = (600.0 * rate_hz) as usize;
        Window {
            source: "x".into(),
            end_us: 0,
            window_s: 600,
            rate_hz,
            hz: (0..n).map(|i| f(i as f64 / rate_hz)).collect(),
            vrms: None,
        }
    }

    fn noise(t: f64) -> f64 {
        let mut s = 0.0;
        for k in 3..30 {
            let f = 0.017 * k as f64;
            s += 0.002 * (2.0 * PI * f * t + k as f64 * 1.7).sin();
        }
        s
    }

    #[test]
    fn oscillation_in_band_scores_high() {
        let m = BandPower::default();
        let w = window(1.0, |t| {
            50.0 + 0.0005 * t + noise(t) + 0.02 * (2.0 * PI * 0.217 * t).sin()
        });
        let a = m.assess(&w);
        assert!(a.score > 80.0, "{}", a.reason);
        assert!(a.reason.contains("0.217 Hz"), "{}", a.reason);
    }

    #[test]
    fn band_edges_hold_for_every_window_length() {
        let m = BandPower::default();
        for window_s in 300..=1200 {
            let span = f64::from(window_s);
            let first = (m.range.0 * span - 1e-9).ceil() as u32;
            let last = (m.range.1 * span + 1e-9).floor() as u32;
            assert!(f64::from(first) / span >= m.range.0, "{window_s}");
            assert!(f64::from(first - 1) / span < m.range.0, "{window_s}");
            assert!(f64::from(last) / span <= m.range.1, "{window_s}");
            assert!(f64::from(last + 1) / span > m.range.1, "{window_s}");
        }
    }

    #[test]
    fn background_scores_low() {
        let m = BandPower::default();
        let a = m.assess(&window(1.0, |t| 50.0 + noise(t)));
        assert!(a.score < 30.0, "{}", a.reason);
    }

    #[test]
    fn same_signal_same_score_at_any_rate() {
        let m = BandPower::default();
        let f = |t: f64| 50.0 + noise(t) + 0.01 * (2.0 * PI * 0.2 * t).sin();
        let slow = m.assess(&window(1.0, f)).score;
        let fast = m.assess(&window(50.0, f)).score;
        assert!((slow - fast).abs() < 2.0, "{slow} vs {fast}");
    }
}
