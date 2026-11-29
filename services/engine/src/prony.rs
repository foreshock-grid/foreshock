use crate::band_power::{detrend_hann, power_at};
use crate::model::{Assessment, Mode, Model};
use crate::window::Window;
use std::f64::consts::PI;

pub struct Prony {
    pub order_per_hz: f64,
    pub fit_rate_hz: f64,
    pub band: (f64, f64),
    pub alert_damping: f64,
    pub max_damping: f64,
}

impl Default for Prony {
    fn default() -> Self {
        Self {
            order_per_hz: 12.0,
            fit_rate_hz: 2.0,
            band: (0.1, 1.0),
            alert_damping: 0.05,
            max_damping: 0.15,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
struct C {
    re: f64,
    im: f64,
}

impl C {
    fn new(re: f64, im: f64) -> Self {
        Self { re, im }
    }
    fn add(self, o: C) -> C {
        C::new(self.re + o.re, self.im + o.im)
    }
    fn sub(self, o: C) -> C {
        C::new(self.re - o.re, self.im - o.im)
    }
    fn mul(self, o: C) -> C {
        C::new(
            self.re * o.re - self.im * o.im,
            self.re * o.im + self.im * o.re,
        )
    }
    fn div(self, o: C) -> C {
        let d = o.re * o.re + o.im * o.im;
        C::new(
            (self.re * o.re + self.im * o.im) / d,
            (self.im * o.re - self.re * o.im) / d,
        )
    }
    fn abs(self) -> f64 {
        self.re.hypot(self.im)
    }
}

pub fn decimate(x: &[f64], factor: usize) -> Vec<f64> {
    if factor <= 1 {
        return x.to_vec();
    }
    x.chunks_exact(factor)
        .map(|c| c.iter().sum::<f64>() / factor as f64)
        .collect()
}

fn detrend(x: &[f64]) -> Vec<f64> {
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
        .map(|(i, &v)| v - mean_x - slope * (i as f64 - mean_t))
        .collect()
}

pub fn ar_fit(y: &[f64], p: usize) -> Option<Vec<f64>> {
    if p == 0 || y.len() <= 2 * p {
        return None;
    }
    let mut a = vec![vec![0.0; p + 1]; p];
    for n in p..y.len() {
        for i in 0..p {
            let yi = y[n - 1 - i];
            for j in 0..p {
                a[i][j] += yi * y[n - 1 - j];
            }
            a[i][p] += yi * y[n];
        }
    }
    for col in 0..p {
        let piv = (col..p).max_by(|&r, &s| a[r][col].abs().total_cmp(&a[s][col].abs()))?;
        if a[piv][col].abs() < 1e-300 {
            return None;
        }
        a.swap(col, piv);
        let pivot = a[col].clone();
        for (r, row) in a.iter_mut().enumerate() {
            if r != col {
                let k = row[col] / pivot[col];
                for (v, pv) in row[col..].iter_mut().zip(&pivot[col..]) {
                    *v -= k * pv;
                }
            }
        }
    }
    Some((0..p).map(|i| a[i][p] / a[i][i]).collect())
}

fn roots(coef: &[f64]) -> Vec<C> {
    let n = coef.len() - 1;
    let radius = 1.0 + coef[1..].iter().fold(0.0_f64, |m, c| m.max(c.abs()));
    let mut z: Vec<C> = (0..n)
        .map(|k| {
            let th = 2.0 * PI * k as f64 / n as f64 + 0.4;
            C::new(0.9 * radius * th.cos(), 0.9 * radius * th.sin())
        })
        .collect();
    let eval = |x: C| {
        coef.iter()
            .fold(C::new(0.0, 0.0), |acc, &c| acc.mul(x).add(C::new(c, 0.0)))
    };
    for _ in 0..500 {
        let mut moved = 0.0_f64;
        for i in 0..n {
            let mut den = C::new(1.0, 0.0);
            for j in 0..n {
                if i != j {
                    den = den.mul(z[i].sub(z[j]));
                }
            }
            let step = eval(z[i]).div(den);
            z[i] = z[i].sub(step);
            moved = moved.max(step.abs());
        }
        if moved < 1e-13 {
            break;
        }
    }
    z
}

pub fn modes(y: &[f64], rate_hz: f64, order: usize, band: (f64, f64)) -> Vec<Mode> {
    let y = detrend(y);
    let Some(a) = ar_fit(&y, order) else {
        return Vec::new();
    };
    let mut coef = vec![1.0];
    coef.extend(a.iter().map(|v| -v));
    let tapered = detrend_hann(&y);
    let gain = tapered.len() as f64 / 2.0 / 2.0;
    let mut out: Vec<Mode> = roots(&coef)
        .into_iter()
        .filter(|z| z.im > 0.0 && z.abs() > 0.0)
        .filter_map(|z| {
            let (re, im) = (z.abs().ln() * rate_hz, z.im.atan2(z.re) * rate_hz);
            let hz = im / (2.0 * PI);
            if !(band.0..=band.1).contains(&hz) {
                return None;
            }
            let damping = -re / re.hypot(im);
            let amplitude = power_at(&tapered, hz, rate_hz).sqrt() / gain;
            Some(Mode {
                hz,
                damping,
                amplitude,
            })
        })
        .collect();
    out.sort_by(|m, n| n.amplitude.total_cmp(&m.amplitude));
    out
}

impl Prony {
    pub fn order(&self, rate_hz: f64) -> usize {
        ((self.order_per_hz * rate_hz).round() as usize).max(4)
    }
}

impl Model for Prony {
    fn name(&self) -> &'static str {
        "prony"
    }

    fn assess(&self, w: &Window) -> Assessment {
        let factor = ((w.rate_hz / self.fit_rate_hz).floor() as usize).max(1);
        let rate = w.rate_hz / factor as f64;
        let band = (self.band.0, self.band.1.min(0.45 * rate));
        let found: Vec<Mode> = modes(&decimate(&w.hz, factor), rate, self.order(rate), band)
            .into_iter()
            .filter(|m| m.damping <= self.max_damping)
            .collect();
        let Some(top) = found.first().cloned() else {
            return Assessment {
                score: 0.0,
                reason: format!(
                    "no oscillation mode below {:.0} % damping in {}–{} Hz",
                    100.0 * self.max_damping,
                    band.0,
                    band.1
                ),
                modes: found,
            };
        };
        let score = (100.0 * (1.0 - top.damping / self.alert_damping)).clamp(0.0, 100.0);
        Assessment {
            score: score as f32,
            reason: format!(
                "strongest mode {:.3} Hz with {:.1} % damping (alert below {:.0} %), amplitude {:.1} mHz",
                top.hz,
                100.0 * top.damping,
                100.0 * self.alert_damping,
                1000.0 * top.amplitude
            ),
            modes: found,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Lcg(u64);

    impl Lcg {
        fn gauss(&mut self) -> f64 {
            let mut u = || {
                self.0 = self
                    .0
                    .wrapping_mul(6_364_136_223_846_793_005)
                    .wrapping_add(1_442_695_040_888_963_407);
                ((self.0 >> 11) as f64 + 0.5) / (1u64 << 53) as f64
            };
            let (a, b) = (u(), u());
            (-2.0 * a.ln()).sqrt() * (2.0 * PI * b).cos()
        }
    }

    fn ringing(hz: f64, damping: f64, rate: f64, secs: f64, seed: u64) -> Vec<f64> {
        let w = 2.0 * PI * hz;
        let dt = 1.0 / rate;
        let r = (-damping * w * dt).exp();
        let th = w * (1.0 - damping * damping).sqrt() * dt;
        let (a1, a2) = (2.0 * r * th.cos(), -r * r);
        let mut rng = Lcg(seed);
        let n = (secs * rate) as usize;
        let mut x = vec![0.0; n];
        for i in 2..n {
            x[i] = a1 * x[i - 1] + a2 * x[i - 2] + 1e-3 * rng.gauss();
        }
        x.iter()
            .enumerate()
            .map(|(i, v)| 50.0 + 2e-6 * i as f64 * dt + v + 1e-4 * rng.gauss())
            .collect()
    }

    fn window(rate_hz: f64, hz: Vec<f64>) -> Window {
        Window {
            source: "x".into(),
            end_us: 0,
            window_s: 600,
            rate_hz,
            hz,
            vrms: None,
        }
    }

    #[test]
    fn finds_roots_of_a_known_polynomial() {
        let z = roots(&[1.0, -6.0, 11.0, -6.0]);
        let mut re: Vec<f64> = z.iter().map(|c| c.re).collect();
        re.sort_by(f64::total_cmp);
        for (got, want) in re.iter().zip([1.0, 2.0, 3.0]) {
            assert!((got - want).abs() < 1e-9, "{re:?}");
        }
    }

    #[test]
    fn recovers_frequency_and_damping_at_1_hz() {
        for (hz, damping) in [(0.217, 0.01), (0.217, 0.03), (0.35, 0.05)] {
            let mut got: Vec<(f64, f64)> = (1..=9)
                .map(|seed| {
                    let a = Prony::default()
                        .assess(&window(1.0, ringing(hz, damping, 1.0, 600.0, seed)));
                    a.modes.first().map_or((0.0, 1.0), |m| (m.hz, m.damping))
                })
                .collect();
            got.sort_by(|a, b| a.1.total_cmp(&b.1));
            let (f, d) = got[got.len() / 2];
            assert!((f - hz).abs() < 0.01, "{hz} {damping}: {got:?}");
            assert!((d - damping).abs() < 0.01, "{hz} {damping}: {got:?}");
        }
    }

    #[test]
    fn sees_a_mode_above_half_a_hertz_at_50_hz() {
        let x = ringing(0.63, 0.02, 50.0, 600.0, 11);
        let a = Prony::default().assess(&window(50.0, x));
        let top = &a.modes[0];
        assert!((top.hz - 0.63).abs() < 0.02, "{}", a.reason);
        assert!((top.damping - 0.02).abs() < 0.015, "{}", a.reason);
    }

    #[test]
    fn lower_damping_scores_higher() {
        let m = Prony::default();
        let weak = m.assess(&window(1.0, ringing(0.217, 0.01, 1.0, 600.0, 3)));
        let strong = m.assess(&window(1.0, ringing(0.217, 0.04, 1.0, 600.0, 3)));
        assert!(
            weak.score > strong.score,
            "{} vs {}",
            weak.reason,
            strong.reason
        );
    }
}
