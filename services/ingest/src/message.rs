use serde::Deserialize;
use std::fmt;

pub const TOPIC_PREFIX: &str = "foreshock/v1/";
pub const MAX_CYCLES: usize = 500;
pub const MAX_AHEAD_US: i64 = 60_000_000;

#[derive(Debug, PartialEq)]
pub enum Topic<'a> {
    Cycles(&'a str),
    Status(&'a str),
}

#[derive(Debug, PartialEq)]
pub enum Invalid {
    Topic,
    Json(String),
    Empty,
    TooLong(usize),
    LengthMismatch,
    TimeNotIncreasing(usize),
    NotFinite(usize),
    Ahead(i64),
    Position,
}

impl fmt::Display for Invalid {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Invalid::Topic => write!(f, "topic is not foreshock/v1/<sensor>/(cycles|status)"),
            Invalid::Json(e) => write!(f, "payload is not valid JSON for this topic: {e}"),
            Invalid::Empty => write!(f, "batch is empty"),
            Invalid::TooLong(n) => write!(f, "batch has {n} cycles, more than {MAX_CYCLES}"),
            Invalid::LengthMismatch => write!(f, "t_us, hz, vrms and q differ in length"),
            Invalid::TimeNotIncreasing(i) => write!(f, "t_us is not strictly increasing at {i}"),
            Invalid::NotFinite(i) => write!(f, "hz or vrms is not finite at {i}"),
            Invalid::Ahead(us) => write!(
                f,
                "last t_us is {:.1} s ahead of this box's clock, more than {} s",
                *us as f64 / 1e6,
                MAX_AHEAD_US / 1_000_000
            ),
            Invalid::Position => write!(f, "lat or lon out of range"),
        }
    }
}

impl std::error::Error for Invalid {}

pub fn parse_topic(topic: &str) -> Result<Topic<'_>, Invalid> {
    let rest = topic.strip_prefix(TOPIC_PREFIX).ok_or(Invalid::Topic)?;
    let (sensor, kind) = rest.split_once('/').ok_or(Invalid::Topic)?;
    if !valid_sensor_id(sensor) {
        return Err(Invalid::Topic);
    }
    match kind {
        "cycles" => Ok(Topic::Cycles(sensor)),
        "status" => Ok(Topic::Status(sensor)),
        _ => Err(Invalid::Topic),
    }
}

pub fn valid_sensor_id(id: &str) -> bool {
    (1..=32).contains(&id.len())
        && id
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-')
        && !id.starts_with('-')
}

#[derive(Debug, Deserialize, PartialEq)]
#[serde(deny_unknown_fields)]
pub struct Cycles {
    pub seq: u32,
    pub t_us: Vec<i64>,
    pub hz: Vec<f64>,
    pub vrms: Vec<f32>,
    pub q: Vec<u8>,
}

impl Cycles {
    pub fn parse(payload: &[u8]) -> Result<Self, Invalid> {
        let c: Cycles =
            serde_json::from_slice(payload).map_err(|e| Invalid::Json(e.to_string()))?;
        c.validate()?;
        Ok(c)
    }

    fn validate(&self) -> Result<(), Invalid> {
        let n = self.t_us.len();
        if n == 0 {
            return Err(Invalid::Empty);
        }
        if n > MAX_CYCLES {
            return Err(Invalid::TooLong(n));
        }
        if self.hz.len() != n || self.vrms.len() != n || self.q.len() != n {
            return Err(Invalid::LengthMismatch);
        }
        if let Some(i) = self.t_us.windows(2).position(|w| w[1] <= w[0]) {
            return Err(Invalid::TimeNotIncreasing(i + 1));
        }
        if let Some(i) = (0..n).find(|&i| !self.hz[i].is_finite() || !self.vrms[i].is_finite()) {
            return Err(Invalid::NotFinite(i));
        }
        Ok(())
    }

    pub fn check_clock(&self, now_us: i64) -> Result<(), Invalid> {
        match self.t_us.last() {
            Some(&t) if t.saturating_sub(now_us) > MAX_AHEAD_US => Err(Invalid::Ahead(t - now_us)),
            _ => Ok(()),
        }
    }

    pub fn len(&self) -> usize {
        self.t_us.len()
    }

    pub fn is_empty(&self) -> bool {
        self.t_us.is_empty()
    }
}

#[derive(Debug, Deserialize, PartialEq)]
pub struct Status {
    pub fw: String,
    pub lat: Option<f64>,
    pub lon: Option<f64>,
}

impl Status {
    pub fn parse(payload: &[u8]) -> Result<Self, Invalid> {
        let s: Status =
            serde_json::from_slice(payload).map_err(|e| Invalid::Json(e.to_string()))?;
        let lat_ok = s.lat.is_none_or(|v| (-90.0..=90.0).contains(&v));
        let lon_ok = s.lon.is_none_or(|v| (-180.0..=180.0).contains(&v));
        if !lat_ok || !lon_ok {
            return Err(Invalid::Position);
        }
        Ok(s)
    }
}

#[derive(Debug, Default, PartialEq)]
pub struct SeqTracker {
    last: Option<u32>,
}

impl SeqTracker {
    pub fn lost_before(&mut self, seq: u32) -> u32 {
        let lost = match self.last {
            Some(prev) => seq.wrapping_sub(prev).wrapping_sub(1),
            None => 0,
        };
        self.last = Some(seq);
        if lost > u32::MAX / 2 {
            0
        } else {
            lost
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const GOOD: &str =
        r#"{"seq":7,"t_us":[100,20100],"hz":[50.0,49.99],"vrms":[230.0,230.1],"q":[0,1]}"#;

    #[test]
    fn topics() {
        assert_eq!(
            parse_topic("foreshock/v1/fs-001/cycles"),
            Ok(Topic::Cycles("fs-001"))
        );
        assert_eq!(
            parse_topic("foreshock/v1/fs-001/status"),
            Ok(Topic::Status("fs-001"))
        );
        for bad in [
            "foreshock/v2/fs-001/cycles",
            "foreshock/v1/FS-001/cycles",
            "foreshock/v1/-x/cycles",
            "foreshock/v1//cycles",
            "foreshock/v1/fs-001/other",
            "foreshock/v1/fs-001/cycles/x",
            "foreshock/v1/fs-001",
        ] {
            assert_eq!(parse_topic(bad), Err(Invalid::Topic), "{bad}");
        }
    }

    #[test]
    fn valid_batch_parses() {
        let c = Cycles::parse(GOOD.as_bytes()).unwrap();
        assert_eq!(c.seq, 7);
        assert_eq!(c.len(), 2);
        assert_eq!(c.q, vec![0, 1]);
    }

    #[test]
    fn invalid_batches_are_rejected() {
        let cases = [
            (
                r#"{"seq":1,"t_us":[],"hz":[],"vrms":[],"q":[]}"#,
                Invalid::Empty,
            ),
            (
                r#"{"seq":1,"t_us":[1,2],"hz":[50],"vrms":[230,230],"q":[0,0]}"#,
                Invalid::LengthMismatch,
            ),
            (
                r#"{"seq":1,"t_us":[5,5],"hz":[50,50],"vrms":[230,230],"q":[0,0]}"#,
                Invalid::TimeNotIncreasing(1),
            ),
        ];
        for (json, want) in cases {
            assert_eq!(Cycles::parse(json.as_bytes()), Err(want), "{json}");
        }
        assert!(matches!(
            Cycles::parse(br#"{"seq":1,"t_us":[1],"hz":[50],"vrms":[230],"q":[0],"x":1}"#),
            Err(Invalid::Json(_))
        ));
        assert!(matches!(
            Cycles::parse(br#"{"seq":1,"t_us":[1],"hz":[50],"vrms":[230],"q":[300]}"#),
            Err(Invalid::Json(_))
        ));
    }

    #[test]
    fn oversized_batch_is_rejected() {
        let n = MAX_CYCLES + 1;
        let c = Cycles {
            seq: 0,
            t_us: (0..n as i64).collect(),
            hz: vec![50.0; n],
            vrms: vec![230.0; n],
            q: vec![0; n],
        };
        assert_eq!(c.validate(), Err(Invalid::TooLong(n)));
    }

    #[test]
    fn non_finite_values_are_rejected() {
        let c = Cycles {
            seq: 0,
            t_us: vec![1, 2],
            hz: vec![50.0, f64::NAN],
            vrms: vec![230.0, 230.0],
            q: vec![0, 0],
        };
        assert_eq!(c.validate(), Err(Invalid::NotFinite(1)));
    }

    #[test]
    fn batches_ahead_of_the_clock_are_rejected() {
        let c = Cycles {
            seq: 0,
            t_us: vec![1_000_000, 61_000_000],
            hz: vec![50.0; 2],
            vrms: vec![230.0; 2],
            q: vec![0; 2],
        };
        assert_eq!(c.check_clock(1_000_000), Ok(()));
        assert_eq!(c.check_clock(0), Err(Invalid::Ahead(61_000_000)));
        assert_eq!(c.check_clock(i64::MAX), Ok(()));
    }

    #[test]
    fn status_position_is_checked() {
        let s = Status::parse(br#"{"fw":"0.1.0","lat":38.7,"lon":-9.1}"#).unwrap();
        assert_eq!(s.lat, Some(38.7));
        assert!(Status::parse(br#"{"fw":"0.1.0"}"#).is_ok());
        assert_eq!(
            Status::parse(br#"{"fw":"0.1.0","lat":91,"lon":0}"#),
            Err(Invalid::Position)
        );
    }

    #[test]
    fn sequence_gaps_count_lost_batches() {
        let mut t = SeqTracker::default();
        assert_eq!(t.lost_before(10), 0);
        assert_eq!(t.lost_before(11), 0);
        assert_eq!(t.lost_before(14), 2);
        assert_eq!(t.lost_before(0), 0);
        assert_eq!(t.lost_before(1), 0);
        let mut w = SeqTracker::default();
        w.lost_before(u32::MAX);
        assert_eq!(w.lost_before(0), 0);
        assert_eq!(w.lost_before(0), 0);
        assert_eq!(w.lost_before(3), 2);
    }
}
