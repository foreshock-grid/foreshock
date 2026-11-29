use crate::model::Assessment;
use crate::window::Sample;

#[derive(Default)]
pub struct Buffer {
    samples: Vec<Sample>,
}

impl Buffer {
    pub fn extend(&mut self, new: Vec<Sample>) {
        let last = self.last_us();
        self.samples
            .extend(new.into_iter().filter(|s| last.is_none_or(|l| s.t_us > l)));
    }

    pub fn trim(&mut self, keep_from_us: i64) {
        let k = self.samples.partition_point(|s| s.t_us < keep_from_us);
        self.samples.drain(..k);
    }

    pub fn last_us(&self) -> Option<i64> {
        self.samples.last().map(|s| s.t_us)
    }

    pub fn samples(&self) -> &[Sample] {
        &self.samples
    }
}

pub fn window_end(last_us: i64) -> i64 {
    last_us - last_us.rem_euclid(1_000_000)
}

pub struct Scored {
    pub source: String,
    pub end_us: i64,
    pub assessment: Assessment,
}

pub fn confirm(latest: &[&Scored], round: &[String], within_us: i64) -> Vec<Scored> {
    latest
        .iter()
        .filter(|s| round.contains(&s.source))
        .map(|s| {
            let own = &s.assessment;
            let other = latest
                .iter()
                .filter(|o| o.source != s.source && (o.end_us - s.end_us).abs() <= within_us)
                .max_by(|a, b| a.assessment.score.total_cmp(&b.assessment.score));
            let (score, reason) = match other {
                None => (
                    own.score,
                    format!(
                        "no other sensor scored in the last minute, not confirmed: {}",
                        own.reason
                    ),
                ),
                Some(o) if o.assessment.score >= own.score => (
                    own.score,
                    format!(
                        "confirmed by {} ({:.0}): {}",
                        o.source, o.assessment.score, own.reason
                    ),
                ),
                Some(o) => (
                    o.assessment.score,
                    format!(
                        "held to {:.0} by {}, the highest other sensor; own score {:.0}: {}",
                        o.assessment.score, o.source, own.score, own.reason
                    ),
                ),
            };
            Scored {
                source: s.source.clone(),
                end_us: s.end_us,
                assessment: Assessment {
                    score,
                    reason,
                    modes: own.modes.clone(),
                },
            }
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample(t_us: i64) -> Sample {
        Sample {
            t_us,
            hz: Some(50.0),
            vrms: None,
        }
    }

    fn scored(source: &str, score: f32) -> Scored {
        scored_at(source, score, 500_000_000)
    }

    fn scored_at(source: &str, score: f32, end_us: i64) -> Scored {
        Scored {
            source: source.into(),
            end_us,
            assessment: Assessment {
                score,
                reason: "r".into(),
                modes: Vec::new(),
            },
        }
    }

    #[test]
    fn buffer_keeps_only_new_samples_in_order() {
        let mut b = Buffer::default();
        b.extend(vec![sample(1), sample(2), sample(3)]);
        b.extend(vec![sample(2), sample(3), sample(4)]);
        assert_eq!(b.samples().len(), 4);
        b.trim(3);
        assert_eq!(b.samples()[0].t_us, 3);
        assert_eq!(b.last_us(), Some(4));
    }

    #[test]
    fn window_ends_on_a_whole_second() {
        assert_eq!(window_end(1_764_331_207_250_000), 1_764_331_207_000_000);
        assert_eq!(window_end(3_000_000), 3_000_000);
    }

    #[test]
    fn a_sensor_is_held_to_the_highest_other_sensor() {
        let s = [
            scored("fs-001", 80.0),
            scored("fs-002", 30.0),
            scored("fs-003", 50.0),
        ];
        let c = confirm(
            &s.iter().collect::<Vec<_>>(),
            &["fs-001".into(), "fs-002".into(), "fs-003".into()],
            60_000_000,
        );
        assert_eq!(c[0].assessment.score, 50.0);
        assert!(c[0].assessment.reason.starts_with("held to 50 by fs-003"));
        assert_eq!(c[1].assessment.score, 30.0);
        assert!(c[1]
            .assessment
            .reason
            .starts_with("confirmed by fs-001 (80)"));
        assert_eq!(c[2].assessment.score, 50.0);
    }

    #[test]
    fn a_single_sensor_keeps_its_score() {
        let s = scored("fs-001", 70.0);
        let c = confirm(&[&s], &["fs-001".into()], 60_000_000);
        assert_eq!(c[0].assessment.score, 70.0);
        assert!(c[0].assessment.reason.starts_with("no other sensor"));
    }

    #[test]
    fn a_skipped_sensor_still_confirms_with_its_last_recent_score() {
        let s = [
            scored("fs-001", 80.0),
            scored_at("fs-002", 20.0, 470_000_000),
            scored_at("fs-003", 90.0, 300_000_000),
        ];
        let c = confirm(
            &s.iter().collect::<Vec<_>>(),
            &["fs-001".into()],
            60_000_000,
        );
        assert_eq!(c.len(), 1);
        assert_eq!(c[0].assessment.score, 20.0);
        assert!(c[0].assessment.reason.starts_with("held to 20 by fs-002"));
    }
}
