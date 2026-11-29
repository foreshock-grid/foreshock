use crate::db::{Latest, Source};
use std::fmt::Write;

pub const ALERT_AT: f32 = 60.0;
pub const STALE_US: i64 = 120_000_000;
pub const REFRESH_S: u32 = 10;

#[derive(Debug, PartialEq)]
pub enum State {
    Normal,
    Alert,
    Silent,
    Waiting,
}

pub struct Card<'a> {
    pub source: &'a Source,
    pub top: Option<&'a Latest>,
    pub state: State,
}

pub fn top<'a>(latest: &'a [Latest], source: &str) -> Option<&'a Latest> {
    let own: Vec<&Latest> = latest.iter().filter(|l| l.source == source).collect();
    let confirmed: Vec<&Latest> = own
        .iter()
        .copied()
        .filter(|l| l.score.model.ends_with("-confirmed"))
        .collect();
    let pick = if confirmed.is_empty() { own } else { confirmed };
    pick.into_iter()
        .reduce(|a, l| if a.score.score >= l.score.score { a } else { l })
}

pub fn cards<'a>(sources: &'a [Source], latest: &'a [Latest], now_us: i64) -> Vec<Card<'a>> {
    let mut out = sources
        .iter()
        .filter(|s| s.kind == "sensor" || s.kind == "simulation")
        .map(|source| {
            let top = top(latest, &source.id);
            let silent = source.kind == "sensor"
                && source.last_seen_us.is_none_or(|t| now_us - t > STALE_US);
            let state = match top {
                _ if silent => State::Silent,
                None => State::Waiting,
                Some(t) if t.score.score >= ALERT_AT => State::Alert,
                Some(_) => State::Normal,
            };
            Card { source, top, state }
        })
        .collect::<Vec<_>>();
    out.sort_by_key(|c| c.state != State::Alert);
    out
}

pub fn ago(now_us: i64, t_us: i64) -> String {
    let s = (now_us - t_us).max(0) / 1_000_000;
    match s {
        0..60 => format!("{s} s ago"),
        60..3600 => format!("{} min ago", s / 60),
        3600..172_800 => format!("{} h ago", s / 3600),
        _ => format!("{} days ago", s / 86_400),
    }
}

fn escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for c in s.chars() {
        match c {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '"' => out.push_str("&quot;"),
            '\'' => out.push_str("&#39;"),
            _ => out.push(c),
        }
    }
    out
}

const STYLE: &str = "body{margin:0;font:16px/1.4 system-ui,sans-serif;background:#0d1117;color:#e6edf3}\
main{max-width:640px;margin:0 auto;padding:16px}\
h1{font-size:22px;margin:0 0 12px}\
.banner{border-radius:12px;padding:16px;font-size:20px;font-weight:600;margin-bottom:16px}\
.card{background:#161b22;border-radius:12px;padding:14px 16px;margin-bottom:10px;border-left:6px solid #8b949e}\
.top{display:flex;justify-content:space-between;align-items:baseline;gap:8px}\
.name{font-weight:600}.score{font-size:28px;font-weight:700}\
.why,.foot,.tag{color:#8b949e;font-size:14px}.why{margin-top:6px}\
.tag{border:1px solid #8b949e;border-radius:6px;padding:0 6px;margin-left:6px}\
.Normal{border-color:#3fb950}.Alert{border-color:#f85149}\
.banner.Normal{background:#12361f}.banner.Alert{background:#4a1714}.banner.Silent,.banner.Waiting{background:#161b22}\
a{color:#58a6ff}";

pub fn render(cards: &[Card], now_us: i64) -> String {
    let alerts = cards.iter().filter(|c| c.state == State::Alert).count();
    let simulated = cards
        .iter()
        .filter(|c| c.state == State::Alert && c.source.kind == "simulation")
        .count();
    let silent = cards.iter().filter(|c| c.state == State::Silent).count();
    let (class, headline) = if cards.is_empty() {
        ("Waiting", "No sensors yet".to_owned())
    } else if alerts > 0 {
        (
            "Alert",
            format!(
                "Instability detected on {alerts} of {} sensor(s){}",
                cards.len(),
                if simulated == alerts {
                    " (simulation)"
                } else {
                    ""
                }
            ),
        )
    } else if silent == cards.len() {
        ("Silent", "No sensor is sending data".to_owned())
    } else {
        ("Normal", "Grid normal".to_owned())
    };
    let mut h = String::with_capacity(2048);
    let _ = write!(
        h,
        "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">\
<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\
<meta http-equiv=\"refresh\" content=\"{REFRESH_S}\"><title>Foreshock: {}</title>\
<style>{STYLE}</style></head><body><main><h1>Foreshock</h1>\
<div class=\"banner {class}\">{}</div>",
        escape(&headline),
        escape(&headline)
    );
    for c in cards {
        let (label, score, why, when) = match (&c.state, c.top) {
            (State::Silent, _) => (
                "no data".to_owned(),
                String::new(),
                match c.source.last_seen_us {
                    Some(seen) => format!("Last heard from {}.", ago(now_us, seen)),
                    None => "Never heard from.".to_owned(),
                },
                None,
            ),
            (State::Waiting, _) => (
                "starting".to_owned(),
                String::new(),
                "Collecting the first 10 minutes of data.".to_owned(),
                None,
            ),
            (state, Some(t)) => (
                if *state == State::Alert {
                    "instability"
                } else {
                    "normal"
                }
                .to_owned(),
                format!("{:.0}", t.score.score),
                t.score.reason.clone(),
                Some(t.score.t_us),
            ),
            (_, None) => unreachable!(),
        };
        let state = match c.state {
            State::Normal => "Normal",
            State::Alert => "Alert",
            State::Silent => "Silent",
            State::Waiting => "Waiting",
        };
        let tag = if c.source.kind == "simulation" {
            "<span class=\"tag\">simulation</span>"
        } else {
            ""
        };
        let _ = write!(
            h,
            "<div class=\"card {state}\"><div class=\"top\"><span><span class=\"name\">{}</span>{tag}<br>\
<span class=\"foot\">{label}{}</span></span><span class=\"score\">{score}</span></div>\
<div class=\"why\">{}</div></div>",
            escape(&c.source.id),
            when.map(|t| format!(", updated {}", ago(now_us, t)))
                .unwrap_or_default(),
            escape(&why)
        );
    }
    let _ = write!(
        h,
        "<p class=\"foot\">Score 0–100 per sensor; {ALERT_AT:.0} or more is an alert. \
Refreshes every {REFRESH_S} s. <a href=\"/\">Detailed dashboard</a></p></main></body></html>"
    );
    h
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::db::Score;

    const NOW: i64 = 1_800_000_000_000_000;

    fn source(id: &str, kind: &str, last_seen_us: Option<i64>) -> Source {
        Source {
            id: id.into(),
            kind: kind.into(),
            region: None,
            lat: None,
            lon: None,
            rate_hz: Some(50.0),
            licence: None,
            last_seen_us,
        }
    }

    fn latest(source: &str, model: &str, score: f32) -> Latest {
        Latest {
            source: source.into(),
            score: Score {
                t_us: NOW - 5_000_000,
                model: model.into(),
                window_s: 600,
                score,
                reason: format!("{model} <reason>"),
                modes: serde_json::Value::Null,
            },
        }
    }

    #[test]
    fn confirmed_scores_decide_when_present() {
        let l = [
            latest("a", "risk", 85.0),
            latest("a", "risk-confirmed", 30.0),
            latest("a", "prony", 95.0),
            latest("b", "risk", 70.0),
        ];
        assert_eq!(top(&l, "a").unwrap().score.model, "risk-confirmed");
        assert_eq!(top(&l, "b").unwrap().score.score, 70.0);
        assert!(top(&l, "c").is_none());
    }

    #[test]
    fn each_sensor_gets_a_state() {
        let s = [
            source("fs-001", "sensor", Some(NOW - 1_000_000)),
            source("fs-002", "sensor", Some(NOW - 1_000_000)),
            source("fs-003", "sensor", Some(NOW - 600_000_000)),
            source("fs-004", "sensor", Some(NOW)),
            source("energy-charts:DE-Freiburg", "energy-charts", None),
        ];
        let l = [
            latest("fs-001", "risk", 20.0),
            latest("fs-002", "risk", 75.0),
            latest("fs-003", "risk", 90.0),
        ];
        let c = cards(&s, &l, NOW);
        let states: Vec<_> = c.iter().map(|c| &c.state).collect();
        assert_eq!(
            states,
            [
                &State::Alert,
                &State::Normal,
                &State::Silent,
                &State::Waiting
            ]
        );
    }

    #[test]
    fn page_shows_the_alert_and_escapes_text() {
        let s = [
            source("fs-001", "sensor", Some(NOW)),
            source("fs-sim-001", "simulation", None),
        ];
        let l = [
            latest("fs-001", "risk", 64.1),
            latest("fs-sim-001", "risk", 10.0),
        ];
        let h = render(&cards(&s, &l, NOW), NOW);
        assert!(h.contains("Instability detected on 1 of 2 sensor(s)<"));
        assert!(h.contains(">64<"));
        assert!(h.contains("risk &lt;reason&gt;"));
        assert!(!h.contains("<reason>"));
        assert!(h.contains("simulation</span>"));
        assert!(h.contains("updated 5 s ago"));
        assert!(!h.contains("<script"));
    }

    #[test]
    fn alerts_come_first_and_a_simulated_alert_says_so() {
        let s = [
            source("fs-001", "sensor", Some(NOW)),
            source("fs-sim-001", "simulation", None),
        ];
        let l = [
            latest("fs-001", "risk", 10.0),
            latest("fs-sim-001", "risk", 70.0),
        ];
        let c = cards(&s, &l, NOW);
        assert_eq!(c[0].source.id, "fs-sim-001");
        assert!(render(&c, NOW).contains("on 1 of 2 sensor(s) (simulation)"));
    }

    #[test]
    fn empty_site_says_so() {
        let h = render(&[], NOW);
        assert!(h.contains("No sensors yet"));
    }

    #[test]
    fn ages_read_naturally() {
        assert_eq!(ago(NOW, NOW - 42_000_000), "42 s ago");
        assert_eq!(ago(NOW, NOW - 180_000_000), "3 min ago");
        assert_eq!(ago(NOW, NOW - 7_200_000_000), "2 h ago");
        assert_eq!(ago(NOW, NOW + 5_000_000), "0 s ago");
    }
}
