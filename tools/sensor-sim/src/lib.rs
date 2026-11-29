use anyhow::{bail, Context, Result};
use serde::Serialize;
use std::f64::consts::PI;
use std::str::FromStr;

pub const MAX_BATCH: usize = 500;
pub const AVERAGED: u8 = 8;
pub const NOMINAL_HZ: f64 = 50.0;
pub const TRIGGER_HZ: f64 = 0.1;
pub const TRIGGER_VRMS: (f32, f32) = (207.0, 253.0);

#[derive(Debug, Clone, PartialEq)]
pub struct Series {
    pub t0: f64,
    pub step: f64,
    pub hz: Vec<f64>,
}

impl Series {
    pub fn from_csv(text: &str) -> Result<Self> {
        let mut rows = Vec::new();
        for (i, line) in text.lines().enumerate() {
            let line = line.trim();
            if line.is_empty() || (i == 0 && !line.starts_with(|c: char| c.is_ascii_digit())) {
                continue;
            }
            let (t, f) = line
                .split_once(',')
                .with_context(|| format!("line {}: expected unix_seconds,hz", i + 1))?;
            let t: f64 = t
                .trim()
                .parse()
                .with_context(|| format!("line {}", i + 1))?;
            let f = f.trim();
            let f: Option<f64> = if f.is_empty() {
                None
            } else {
                Some(f.parse().with_context(|| format!("line {}", i + 1))?)
            };
            rows.push((t, f));
        }
        if rows.len() < 2 {
            bail!("need at least two samples");
        }
        let t0 = rows[0].0;
        let step = rows[1].0 - t0;
        if step.is_nan() || step <= 0.0 {
            bail!("timestamps must increase");
        }
        let mut hz = Vec::with_capacity(rows.len());
        for (k, (t, f)) in rows.iter().enumerate() {
            if (t - (t0 + k as f64 * step)).abs() > 1e-6 {
                bail!("samples must be evenly spaced: gap at {t}");
            }
            hz.push(*f);
        }
        let hz = fill(&hz).context("no frequency values")?;
        Ok(Self { t0, step, hz })
    }

    pub fn end(&self) -> f64 {
        self.t0 + (self.hz.len() - 1) as f64 * self.step
    }

    pub fn at(&self, t: f64) -> f64 {
        let x = ((t - self.t0) / self.step).clamp(0.0, (self.hz.len() - 1) as f64);
        let i = (x.floor() as usize).min(self.hz.len() - 2);
        let a = x - i as f64;
        let get = |k: isize| self.hz[k.clamp(0, self.hz.len() as isize - 1) as usize];
        let (p0, p1, p2, p3) = (
            get(i as isize - 1),
            get(i as isize),
            get(i as isize + 1),
            get(i as isize + 2),
        );
        p1 + 0.5
            * a
            * (p2 - p0
                + a * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + a * (3.0 * (p1 - p2) + p3 - p0)))
    }
}

fn fill(v: &[Option<f64>]) -> Option<Vec<f64>> {
    let known: Vec<(usize, f64)> = v
        .iter()
        .enumerate()
        .filter_map(|(i, f)| f.map(|f| (i, f)))
        .collect();
    let first = *known.first()?;
    let last = *known.last()?;
    let mut out = vec![0.0; v.len()];
    for o in out.iter_mut().take(first.0) {
        *o = first.1;
    }
    for w in known.windows(2) {
        let ((i, a), (j, b)) = (w[0], w[1]);
        for (k, o) in out.iter_mut().enumerate().take(j + 1).skip(i) {
            *o = a + (b - a) * (k - i) as f64 / (j - i) as f64;
        }
    }
    for o in out.iter_mut().skip(last.0) {
        *o = last.1;
    }
    Some(out)
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Injected {
    pub hz: f64,
    pub damping: f64,
    pub amplitude_hz: f64,
    pub from: f64,
    pub to: f64,
}

impl FromStr for Injected {
    type Err = String;

    fn from_str(s: &str) -> Result<Self, Self::Err> {
        let p: Vec<&str> = s.split(':').collect();
        if p.len() != 5 {
            return Err("expected HZ:DAMPING:AMPLITUDE_MHZ:FROM_UNIX:TO_UNIX".into());
        }
        let n = |x: &str| x.parse::<f64>().map_err(|e| format!("{x}: {e}"));
        let m = Self {
            hz: n(p[0])?,
            damping: n(p[1])?,
            amplitude_hz: n(p[2])? / 1000.0,
            from: n(p[3])?,
            to: n(p[4])?,
        };
        if !(m.hz > 0.0 && m.hz < 5.0) {
            return Err("mode frequency must be between 0 and 5 Hz".into());
        }
        if !(0.0..1.0).contains(&m.damping) {
            return Err("damping must be at least 0 and below 1".into());
        }
        if m.amplitude_hz.is_nan() || m.amplitude_hz < 0.0 || m.to.is_nan() || m.to <= m.from {
            return Err("amplitude must be non-negative and TO after FROM".into());
        }
        Ok(m)
    }
}

pub struct Rng(u64);

impl Rng {
    pub fn new(seed: u64) -> Self {
        Self(seed ^ 0x9e37_79b9_7f4a_7c15)
    }

    fn uniform(&mut self) -> f64 {
        self.0 = self
            .0
            .wrapping_mul(6_364_136_223_846_793_005)
            .wrapping_add(1_442_695_040_888_963_407);
        ((self.0 >> 11) as f64 + 0.5) / (1u64 << 53) as f64
    }

    pub fn gauss(&mut self) -> f64 {
        let (a, b) = (self.uniform(), self.uniform());
        (-2.0 * a.ln()).sqrt() * (2.0 * PI * b).cos()
    }
}

struct Resonator {
    mode: Injected,
    x: [f64; 2],
    last_t: Option<f64>,
}

impl Resonator {
    fn step(&mut self, t: f64, rng: &mut Rng) -> f64 {
        let dt = match self.last_t {
            Some(l) => t - l,
            None => {
                self.last_t = Some(t);
                return 0.0;
            }
        };
        self.last_t = Some(t);
        let m = self.mode;
        let w = 2.0 * PI * m.hz;
        let r = (-m.damping * w * dt).exp();
        let th = w * (1.0 - m.damping * m.damping).sqrt() * dt;
        let (a1, a2) = (2.0 * r * th.cos(), -r * r);
        let var = (1.0 - a2) / ((1.0 + a2) * ((1.0 - a2).powi(2) - a1 * a1));
        let drive = if var.is_finite() && var > 0.0 {
            m.amplitude_hz * 2f64.sqrt() / var.sqrt()
        } else {
            0.0
        };
        let active = t >= m.from && t <= m.to;
        let x = a1 * self.x[0] + a2 * self.x[1] + if active { drive * rng.gauss() } else { 0.0 };
        self.x = [x, self.x[0]];
        x
    }
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Ramp {
    pub to_v: f64,
    pub from: f64,
    pub to: f64,
}

impl Ramp {
    pub fn level(&self, base: f64, t: f64) -> f64 {
        let f = ((t - self.from) / (self.to - self.from)).clamp(0.0, 1.0);
        base + f * (self.to_v - base)
    }
}

impl FromStr for Ramp {
    type Err = String;

    fn from_str(s: &str) -> Result<Self, Self::Err> {
        let p: Vec<&str> = s.split(':').collect();
        if p.len() != 3 {
            return Err("expected VOLTS:FROM_UNIX:TO_UNIX".into());
        }
        let n = |x: &str| x.parse::<f64>().map_err(|e| format!("{x}: {e}"));
        let r = Self {
            to_v: n(p[0])?,
            from: n(p[1])?,
            to: n(p[2])?,
        };
        if !(r.to_v > 0.0 && r.to_v < 1000.0) {
            return Err("voltage must be between 0 and 1000 V".into());
        }
        if r.to.is_nan() || r.to <= r.from {
            return Err("TO must be after FROM".into());
        }
        Ok(r)
    }
}

#[derive(Debug, Clone)]
pub struct Settings {
    pub noise_hz: f64,
    pub vrms: f64,
    pub vrms_noise: f64,
    pub ramp: Option<Ramp>,
    pub modes: Vec<Injected>,
    pub seed: u64,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Cycle {
    pub t_us: i64,
    pub hz: f64,
    pub vrms: f32,
    pub q: u8,
}

pub fn cycles(series: &Series, s: &Settings) -> Vec<Cycle> {
    let mut rng = Rng::new(s.seed);
    let mut res: Vec<Resonator> = s
        .modes
        .iter()
        .map(|&mode| Resonator {
            mode,
            x: [0.0; 2],
            last_t: None,
        })
        .collect();
    let end = series.end();
    let mut t = series.t0;
    let mut out = Vec::with_capacity(((end - t) * 50.0) as usize + 1);
    let mut extra = 0.0;
    while t < end {
        let f = series.at(t) + extra;
        let mid = series.at(t + 0.5 / f) + extra;
        let period = 1.0 / mid;
        if t + period > end {
            break;
        }
        t += period;
        extra = res.iter_mut().map(|r| r.step(t, &mut rng)).sum();
        out.push(Cycle {
            t_us: (t * 1e6).round() as i64,
            hz: 1.0 / period + s.noise_hz * rng.gauss(),
            vrms: (s.ramp.map_or(s.vrms, |r| r.level(s.vrms, t)) + s.vrms_noise * rng.gauss())
                as f32,
            q: 0,
        });
    }
    out.dedup_by(|b, a| b.t_us <= a.t_us);
    out
}

pub fn per_second(cycles: &[Cycle]) -> Vec<Cycle> {
    let mut out: Vec<Cycle> = Vec::new();
    let mut sum = (0.0, 0.0, 0usize);
    let mut current: Option<i64> = None;
    let flush = |second: i64, sum: (f64, f64, usize), out: &mut Vec<Cycle>| {
        if sum.2 > 0 {
            out.push(Cycle {
                t_us: second * 1_000_000,
                hz: sum.0 / sum.2 as f64,
                vrms: (sum.1 / sum.2 as f64) as f32,
                q: AVERAGED,
            });
        }
    };
    for c in cycles {
        let second = c.t_us.div_euclid(1_000_000);
        if current != Some(second) {
            if let Some(prev) = current {
                flush(prev, sum, &mut out);
            }
            current = Some(second);
            sum = (0.0, 0.0, 0);
        }
        sum = (sum.0 + c.hz, sum.1 + f64::from(c.vrms), sum.2 + 1);
    }
    if let Some(prev) = current {
        flush(prev, sum, &mut out);
    }
    out
}

pub fn triggers(c: &Cycle) -> bool {
    (c.hz - NOMINAL_HZ).abs() >= TRIGGER_HZ || !(TRIGGER_VRMS.0..=TRIGGER_VRMS.1).contains(&c.vrms)
}

pub fn summary(cycles: &[Cycle], before_s: i64, after_s: i64) -> Vec<Cycle> {
    let second = |c: &Cycle| c.t_us.div_euclid(1_000_000);
    let mut full: Vec<(i64, i64)> = Vec::new();
    for c in cycles.iter().filter(|c| triggers(c)) {
        let (from, to) = (second(c) - before_s, second(c) + after_s);
        match full.last_mut() {
            Some(last) if from <= last.1 + 1 => last.1 = last.1.max(to),
            _ => full.push((from, to)),
        }
    }
    let detailed = |s: i64| {
        let i = full.partition_point(|r| r.1 < s);
        full.get(i).is_some_and(|r| r.0 <= s)
    };
    let mut out = Vec::new();
    let mut i = 0;
    while i < cycles.len() {
        let s = second(&cycles[i]);
        let j = i + cycles[i..].partition_point(|c| second(c) == s);
        if detailed(s) {
            out.extend_from_slice(&cycles[i..j]);
        } else {
            out.extend(per_second(&cycles[i..j]).into_iter().map(|c| Cycle {
                t_us: c.t_us + 500_000,
                ..c
            }));
        }
        i = j;
    }
    out
}

#[derive(Debug, Serialize, PartialEq)]
pub struct Batch {
    pub seq: u32,
    pub t_us: Vec<i64>,
    pub hz: Vec<f64>,
    pub vrms: Vec<f32>,
    pub q: Vec<u8>,
}

pub fn batches(cycles: &[Cycle], batch_s: i64) -> Vec<Batch> {
    let mut out: Vec<Batch> = Vec::new();
    let mut current: Option<i64> = None;
    for c in cycles {
        let slot = c.t_us.div_euclid(1_000_000 * batch_s.max(1));
        let full = out.last().is_some_and(|b| b.t_us.len() >= MAX_BATCH);
        if current != Some(slot) || full {
            current = Some(slot);
            out.push(Batch {
                seq: out.len() as u32,
                t_us: Vec::new(),
                hz: Vec::new(),
                vrms: Vec::new(),
                q: Vec::new(),
            });
        }
        let b = out.last_mut().expect("batch was just pushed");
        b.t_us.push(c.t_us);
        b.hz.push(c.hz);
        b.vrms.push(c.vrms);
        b.q.push(c.q);
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    fn flat(n: usize, f: impl Fn(f64) -> f64) -> Series {
        Series {
            t0: 1_745_830_800.0,
            step: 1.0,
            hz: (0..n).map(|i| f(i as f64)).collect(),
        }
    }

    #[test]
    fn per_second_averages_each_second_and_damps_fast_oscillations() {
        let series = flat(400, |_| 50.0);
        let mut cs = cycles(&series, &quiet());
        for c in cs.iter_mut() {
            let t = c.t_us as f64 / 1e6;
            c.hz = 50.0 + 0.01 * (2.0 * PI * 0.63 * t).sin();
        }
        let avg = per_second(&cs);
        assert!((398..=400).contains(&avg.len()), "{}", avg.len());
        assert!(avg.windows(2).all(|w| w[1].t_us - w[0].t_us == 1_000_000));
        let peak = avg.iter().map(|c| (c.hz - 50.0).abs()).fold(0.0, f64::max);
        assert!(peak > 0.003 && peak < 0.006, "{peak}");
        assert!((f64::from(avg[10].vrms) - 230.0).abs() < 1e-3);
    }

    #[test]
    fn summary_averages_calm_seconds_and_keeps_cycles_around_a_trigger() {
        let series = flat(300, |_| 50.0);
        let mut cs = cycles(&series, &quiet());
        let t0 = cs[0].t_us.div_euclid(1_000_000);
        for c in cs.iter_mut() {
            if c.t_us.div_euclid(1_000_000) == t0 + 100 {
                c.hz = 49.85;
            }
        }
        let s = summary(&cs, 10, 60);
        assert!(s.windows(2).all(|w| w[1].t_us > w[0].t_us));
        let raw: Vec<i64> = s
            .iter()
            .filter(|c| c.q == 0)
            .map(|c| c.t_us.div_euclid(1_000_000) - t0)
            .collect();
        assert_eq!(raw.first(), Some(&90));
        assert_eq!(raw.last(), Some(&160));
        let averaged = s.iter().filter(|c| c.q == AVERAGED).count();
        assert!((226..=230).contains(&averaged), "{averaged}");
        assert_eq!(s.len(), averaged + raw.len());
        assert!(s.len() * 3 < cs.len(), "{} of {}", s.len(), cs.len());
        assert_eq!(batches(&s[..averaged.min(50)], 5).len(), 10);
    }

    fn quiet() -> Settings {
        Settings {
            noise_hz: 0.0,
            vrms: 230.0,
            vrms_noise: 0.0,
            ramp: None,
            modes: Vec::new(),
            seed: 1,
        }
    }

    #[test]
    fn voltage_ramp_rises_linearly_then_holds() {
        let r: Ramp = "253:100:110".parse().unwrap();
        assert_eq!(r.level(230.0, 90.0), 230.0);
        assert!((r.level(230.0, 105.0) - 241.5).abs() < 1e-9);
        assert_eq!(r.level(230.0, 200.0), 253.0);
        assert!("253:110:100".parse::<Ramp>().is_err());
        assert!("253:100".parse::<Ramp>().is_err());
        let series = Series::from_csv(
            &("unix_seconds,hz\n".to_string()
                + &(0..30)
                    .map(|i| format!("{},50.0\n", 100 + i))
                    .collect::<String>()),
        )
        .unwrap();
        let c = cycles(
            &series,
            &Settings {
                ramp: Some(r),
                ..quiet()
            },
        );
        assert!((f64::from(c[0].vrms) - 230.0).abs() < 0.1);
        assert!((f64::from(c.last().unwrap().vrms) - 253.0).abs() < 1e-3);
    }

    #[test]
    fn reads_the_fetch_tool_csv_and_fills_missing_values() {
        let s = Series::from_csv("unix_seconds,hz\n100,50.0\n101,\n102,50.02\n").unwrap();
        assert_eq!(s.t0, 100.0);
        assert_eq!(s.step, 1.0);
        assert!((s.hz[1] - 50.01).abs() < 1e-12);
        assert!(Series::from_csv("unix_seconds,hz\n100,50\n102,50\n103,50\n").is_err());
    }

    #[test]
    fn about_fifty_cycles_per_second_tracking_the_input() {
        let s = flat(61, |t| 50.0 + 0.05 * (t / 60.0));
        let c = cycles(&s, &quiet());
        assert!((c.len() as f64 - 60.0 * 50.025).abs() < 2.0, "{}", c.len());
        let last = c.last().unwrap();
        assert!((last.hz - 50.05).abs() < 1e-3, "{}", last.hz);
        assert!(c.windows(2).all(|w| w[1].t_us > w[0].t_us));
    }

    #[test]
    fn batches_follow_contract_v1() {
        let c = cycles(&flat(4, |_| 50.0), &quiet());
        let b = batches(&c, 1);
        assert_eq!(b.len(), 3);
        assert!(b
            .iter()
            .all(|b| !b.t_us.is_empty() && b.t_us.len() <= MAX_BATCH));
        assert!(b.iter().enumerate().all(|(i, b)| b.seq == i as u32));
        assert!(b.iter().all(|b| b.t_us.len() == b.hz.len()
            && b.hz.len() == b.vrms.len()
            && b.q.len() == b.hz.len()));
        let json = serde_json::to_value(&b[0]).unwrap();
        for k in ["seq", "t_us", "hz", "vrms", "q"] {
            assert!(json.get(k).is_some(), "{k}");
        }
    }

    #[test]
    fn injected_mode_appears_only_in_its_interval() {
        let s = flat(301, |_| 50.0);
        let mode: Injected = format!("0.63:0.02:20:{}:{}", s.t0 + 100.0, s.t0 + 200.0)
            .parse()
            .unwrap();
        let c = cycles(
            &s,
            &Settings {
                modes: vec![mode],
                ..quiet()
            },
        );
        let spread = |a: f64, b: f64| {
            c.iter()
                .filter(|x| (a..b).contains(&(x.t_us as f64 / 1e6 - s.t0)))
                .map(|x| (x.hz - 50.0).abs())
                .fold(0.0, f64::max)
        };
        assert!(spread(0.0, 100.0) < 1e-6);
        assert!(spread(120.0, 200.0) > 0.01, "{}", spread(120.0, 200.0));
    }

    #[test]
    fn rejects_bad_modes() {
        assert!("0.63:0.02:20:0".parse::<Injected>().is_err());
        assert!("0.63:1.5:20:0:10".parse::<Injected>().is_err());
        assert!("0.63:0.02:20:10:0".parse::<Injected>().is_err());
    }
}
