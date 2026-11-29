#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Point {
    pub t_us: i64,
    pub score: f32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Label {
    Instability,
    Normal,
}

impl Label {
    pub fn parse(label: &str) -> Option<Self> {
        match label {
            "instability" => Some(Self::Instability),
            "normal" => Some(Self::Normal),
            _ => None,
        }
    }
}

#[derive(Debug, Clone, PartialEq)]
pub struct Case {
    pub event: String,
    pub source: String,
    pub label: Label,
    pub starts_us: i64,
    pub ends_us: i64,
    pub window_us: i64,
    pub points: Vec<Point>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Outcome {
    Instability {
        first_alarm_us: Option<i64>,
        lead_s: Option<f64>,
        at_start: bool,
    },
    Normal {
        alarms: usize,
        scored_s: f64,
    },
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Summary {
    pub threshold: f32,
    pub detected: usize,
    pub instability: usize,
    pub median_lead_s: Option<f64>,
    pub false_alarms: usize,
    pub normal_s: f64,
}

pub const MONTH_S: f64 = 30.0 * 86_400.0;

impl Summary {
    pub fn false_alarms_per_month(&self) -> Option<f64> {
        (self.normal_s > 0.0).then(|| self.false_alarms as f64 * MONTH_S / self.normal_s)
    }
}

pub fn onsets(points: &[Point], threshold: f32) -> Vec<i64> {
    let mut out = Vec::new();
    let mut above = false;
    for p in points {
        let now = p.score >= threshold;
        if now && !above {
            out.push(p.t_us);
        }
        above = now;
    }
    out
}

pub fn covered_us(points: &[Point], window_us: i64, starts_us: i64, ends_us: i64) -> i64 {
    let mut total = 0;
    let mut reached = starts_us;
    for p in points {
        let lo = (p.t_us - window_us).max(reached);
        let hi = p.t_us.min(ends_us);
        if hi > lo {
            total += hi - lo;
            reached = hi;
        }
    }
    total
}

pub fn assess(case: &Case, threshold: f32) -> Outcome {
    match case.label {
        Label::Instability => {
            let before_end: Vec<Point> = case
                .points
                .iter()
                .copied()
                .filter(|p| p.t_us < case.ends_us)
                .collect();
            let first_alarm_us = onsets(&before_end, threshold).first().copied();
            Outcome::Instability {
                first_alarm_us,
                lead_s: first_alarm_us.map(|t| (case.ends_us - t) as f64 / 1e6),
                at_start: first_alarm_us.is_some()
                    && first_alarm_us == before_end.first().map(|p| p.t_us),
            }
        }
        Label::Normal => Outcome::Normal {
            alarms: onsets(&case.points, threshold).len(),
            scored_s: covered_us(&case.points, case.window_us, case.starts_us, case.ends_us) as f64
                / 1e6,
        },
    }
}

pub fn summarise(cases: &[Case], threshold: f32) -> Summary {
    let mut s = Summary {
        threshold,
        detected: 0,
        instability: 0,
        median_lead_s: None,
        false_alarms: 0,
        normal_s: 0.0,
    };
    let mut leads = Vec::new();
    for case in cases {
        match assess(case, threshold) {
            Outcome::Instability { lead_s, .. } => {
                s.instability += 1;
                if let Some(lead) = lead_s {
                    s.detected += 1;
                    leads.push(lead);
                }
            }
            Outcome::Normal { alarms, scored_s } => {
                s.false_alarms += alarms;
                s.normal_s += scored_s;
            }
        }
    }
    s.median_lead_s = median(&mut leads);
    s
}

fn median(v: &mut [f64]) -> Option<f64> {
    if v.is_empty() {
        return None;
    }
    v.sort_by(f64::total_cmp);
    let n = v.len();
    Some(if n % 2 == 1 {
        v[n / 2]
    } else {
        (v[n / 2 - 1] + v[n / 2]) / 2.0
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    const MIN: i64 = 60_000_000;

    fn points(scores: &[f32]) -> Vec<Point> {
        scores
            .iter()
            .enumerate()
            .map(|(i, &score)| Point {
                t_us: i as i64 * 5 * MIN,
                score,
            })
            .collect()
    }

    fn case(label: Label, scores: &[f32], ends_us: i64) -> Case {
        Case {
            event: "e".into(),
            source: "s".into(),
            label,
            starts_us: 0,
            ends_us,
            window_us: 5 * MIN,
            points: points(scores),
        }
    }

    #[test]
    fn counts_rising_edges_only() {
        let p = points(&[10.0, 60.0, 70.0, 20.0, 50.0, 55.0, 10.0]);
        assert_eq!(onsets(&p, 50.0), vec![5 * MIN, 20 * MIN]);
        assert_eq!(onsets(&points(&[60.0, 60.0]), 50.0), vec![0]);
        assert!(onsets(&p, 80.0).is_empty());
    }

    #[test]
    fn lead_is_from_first_alarm_to_event_end() {
        let c = case(Label::Instability, &[10.0, 20.0, 58.0, 15.0], 18 * MIN);
        assert_eq!(
            assess(&c, 50.0),
            Outcome::Instability {
                first_alarm_us: Some(10 * MIN),
                lead_s: Some(480.0),
                at_start: false
            }
        );
        assert_eq!(
            assess(&c, 60.0),
            Outcome::Instability {
                first_alarm_us: None,
                lead_s: None,
                at_start: false
            }
        );
    }

    #[test]
    fn alarm_at_the_event_end_is_a_miss() {
        let c = case(Label::Instability, &[10.0, 60.0], 5 * MIN);
        assert_eq!(
            assess(&c, 50.0),
            Outcome::Instability {
                first_alarm_us: None,
                lead_s: None,
                at_start: false
            }
        );
    }

    #[test]
    fn flags_an_alarm_already_raised_at_the_start() {
        let c = case(Label::Instability, &[60.0, 10.0], 20 * MIN);
        assert!(matches!(
            assess(&c, 50.0),
            Outcome::Instability { at_start: true, lead_s: Some(l), .. } if l == 1200.0
        ));
    }

    #[test]
    fn covered_time_skips_gaps_and_clips_to_the_event() {
        let p = [0, 5, 10, 60].map(|m| Point {
            t_us: m * MIN,
            score: 0.0,
        });
        assert_eq!(covered_us(&p, 10 * MIN, 0, 60 * MIN), 20 * MIN);
        assert_eq!(covered_us(&p, 10 * MIN, 0, 55 * MIN), 15 * MIN);
        assert_eq!(covered_us(&p[..1], 10 * MIN, -30 * MIN, 0), 10 * MIN);
    }

    #[test]
    fn false_alarms_per_month_of_scored_time() {
        let normal = case(Label::Normal, &[60.0, 10.0, 60.0, 10.0], 15 * MIN);
        let missed = case(Label::Instability, &[10.0], 10 * MIN);
        let hit = case(Label::Instability, &[10.0, 60.0], 15 * MIN);
        let s = summarise(&[normal, missed, hit], 50.0);
        assert_eq!((s.detected, s.instability), (1, 2));
        assert_eq!(s.median_lead_s, Some(600.0));
        assert_eq!((s.false_alarms, s.normal_s), (2, 900.0));
        assert_eq!(s.false_alarms_per_month(), Some(2.0 * MONTH_S / 900.0));
    }

    #[test]
    fn no_normal_time_has_no_rate() {
        let s = summarise(&[case(Label::Normal, &[60.0], 0)], 50.0);
        assert_eq!(s.false_alarms, 1);
        assert_eq!(s.false_alarms_per_month(), None);
    }

    #[test]
    fn median_of_even_count() {
        assert_eq!(median(&mut [4.0, 1.0, 3.0, 2.0]), Some(2.5));
        assert_eq!(median(&mut []), None);
    }
}
