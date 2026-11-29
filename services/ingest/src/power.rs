use crate::message::Cycles;

pub const GAP_US: i64 = 10_000_000;
pub const V_LOW: f32 = 207.0;
pub const V_HIGH: f32 = 253.0;
pub const NOMINAL_V: f32 = 230.0;
pub const MIN_EXCURSION_US: i64 = 1_000_000;

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Kind {
    Interruption,
    Voltage,
}

impl Kind {
    pub fn as_str(self) -> &'static str {
        match self {
            Kind::Interruption => "interruption",
            Kind::Voltage => "voltage",
        }
    }
}

#[derive(Debug, PartialEq)]
pub struct PowerEvent {
    pub kind: Kind,
    pub starts_us: i64,
    pub ends_us: i64,
    pub value: Option<f32>,
    pub cause: Option<Cause>,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Cause {
    Power,
    Connection,
}

impl Cause {
    pub fn as_str(self) -> &'static str {
        match self {
            Cause::Power => "power",
            Cause::Connection => "connection",
        }
    }
}

#[derive(Clone, Copy, Debug)]
struct Excursion {
    starts_us: i64,
    worst: f32,
}

#[derive(Debug, Default)]
pub struct Watch {
    seeded: bool,
    last_us: Option<i64>,
    last_seq: Option<u32>,
    excursion: Option<Excursion>,
}

impl Watch {
    pub fn is_seeded(&self) -> bool {
        self.seeded
    }

    pub fn seed(&mut self, last_us: Option<i64>, last_seq: Option<u32>) {
        self.seeded = true;
        self.last_us = last_us;
        self.last_seq = last_seq;
    }

    pub fn last_seq(&self) -> Option<u32> {
        self.last_seq
    }

    fn close(&mut self, ends_us: i64, out: &mut Vec<PowerEvent>) {
        if let Some(e) = self.excursion.take() {
            if ends_us - e.starts_us >= MIN_EXCURSION_US {
                out.push(PowerEvent {
                    kind: Kind::Voltage,
                    starts_us: e.starts_us,
                    ends_us,
                    value: Some(e.worst),
                    cause: None,
                });
            }
        }
    }

    pub fn feed(&mut self, c: &Cycles) -> Vec<PowerEvent> {
        let mut out = Vec::new();
        let mut cause = self.last_seq.map(|l| {
            let d = c.seq.wrapping_sub(l);
            if d == 0 || d > u32::MAX / 2 {
                Cause::Power
            } else {
                Cause::Connection
            }
        });
        let mut fresh = false;
        for (&t, &v) in c.t_us.iter().zip(&c.vrms) {
            if let Some(prev) = self.last_us {
                if t <= prev {
                    continue;
                }
                if t - prev > GAP_US {
                    self.close(prev, &mut out);
                    out.push(PowerEvent {
                        kind: Kind::Interruption,
                        starts_us: prev,
                        ends_us: t,
                        value: None,
                        cause,
                    });
                }
            }
            if !fresh {
                fresh = true;
                cause = None;
            }
            if (V_LOW..=V_HIGH).contains(&v) {
                self.close(t, &mut out);
            } else {
                let e = self.excursion.get_or_insert(Excursion {
                    starts_us: t,
                    worst: v,
                });
                if (v - NOMINAL_V).abs() > (e.worst - NOMINAL_V).abs() {
                    e.worst = v;
                }
            }
            self.last_us = Some(t);
        }
        if fresh {
            self.last_seq = Some(c.seq);
        }
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn batch(t_us: Vec<i64>, vrms: Vec<f32>) -> Cycles {
        numbered(1, t_us, vrms)
    }

    fn numbered(seq: u32, t_us: Vec<i64>, vrms: Vec<f32>) -> Cycles {
        let n = t_us.len();
        Cycles {
            seq,
            t_us,
            hz: vec![50.0; n],
            vrms,
            q: vec![0; n],
        }
    }

    #[test]
    fn a_gap_longer_than_ten_seconds_is_an_interruption() {
        let mut w = Watch::default();
        w.seed(Some(1_000_000), None);
        let e = w.feed(&batch(vec![2_000_000, 15_000_000], vec![230.0, 230.0]));
        assert_eq!(
            e,
            vec![PowerEvent {
                kind: Kind::Interruption,
                starts_us: 2_000_000,
                ends_us: 15_000_000,
                value: None,
                cause: None
            }]
        );
        assert!(w.feed(&batch(vec![16_000_000], vec![230.0])).is_empty());
    }

    #[test]
    fn the_gap_to_the_stored_data_counts_after_a_restart() {
        let mut w = Watch::default();
        w.seed(Some(0), None);
        let e = w.feed(&batch(vec![60_000_000], vec![230.0]));
        assert_eq!(e[0].kind, Kind::Interruption);
        assert_eq!((e[0].starts_us, e[0].ends_us), (0, 60_000_000));
    }

    #[test]
    fn a_redelivered_batch_adds_nothing() {
        let mut w = Watch::default();
        w.seed(None, None);
        let b = batch(vec![1_000_000, 30_000_000], vec![230.0, 230.0]);
        assert_eq!(w.feed(&b).len(), 1);
        assert!(w.feed(&b).is_empty());
    }

    #[test]
    fn voltage_outside_the_limits_for_a_second_is_an_event_with_the_worst_value() {
        let mut w = Watch::default();
        w.seed(None, None);
        let t: Vec<i64> = (0..80).map(|i| i * 20_000).collect();
        let mut v = vec![230.0_f32; 80];
        for (i, x) in v.iter_mut().enumerate().take(70).skip(10) {
            *x = if i == 40 { 190.0 } else { 200.0 };
        }
        let e = w.feed(&batch(t, v));
        assert_eq!(
            e,
            vec![PowerEvent {
                kind: Kind::Voltage,
                starts_us: 200_000,
                ends_us: 1_400_000,
                value: Some(190.0),
                cause: None
            }]
        );
    }

    #[test]
    fn a_short_excursion_is_ignored() {
        let mut w = Watch::default();
        w.seed(None, None);
        let e = w.feed(&batch(
            vec![0, 20_000, 40_000, 60_000],
            vec![230.0, 260.0, 260.0, 230.0],
        ));
        assert!(e.is_empty());
    }

    #[test]
    fn an_excursion_continues_across_batches() {
        let mut w = Watch::default();
        w.seed(None, None);
        assert!(w
            .feed(&batch(vec![0, 1_000_000], vec![230.0, 255.0]))
            .is_empty());
        let e = w.feed(&batch(vec![2_000_000, 3_000_000], vec![258.0, 231.0]));
        assert_eq!(e[0].value, Some(258.0));
        assert_eq!((e[0].starts_us, e[0].ends_us), (1_000_000, 3_000_000));
    }

    #[test]
    fn a_sensor_that_restarted_lost_power() {
        let mut w = Watch::default();
        w.seed(Some(0), Some(41));
        let e = w.feed(&numbered(0, vec![60_000_000, 80_000_000], vec![230.0; 2]));
        assert_eq!(e[0].cause, Some(Cause::Power));
        assert_eq!(e[1].cause, None);
        assert_eq!(w.last_seq(), Some(0));
        let e = w.feed(&numbered(0, vec![120_000_000], vec![230.0]));
        assert_eq!(e[0].cause, Some(Cause::Power));
    }

    #[test]
    fn a_sensor_that_kept_counting_lost_the_connection() {
        let mut w = Watch::default();
        w.seed(Some(0), Some(u32::MAX));
        let e = w.feed(&numbered(30, vec![60_000_000], vec![230.0]));
        assert_eq!(e[0].cause, Some(Cause::Connection));
        assert!(w
            .feed(&numbered(29, vec![60_000_000], vec![230.0]))
            .is_empty());
        assert_eq!(w.last_seq(), Some(30));
    }
}
