use crate::status::{plain, span, Card, Lang, Profile, State, ALERT_AT, V_HIGH, V_LOW};
use std::collections::{HashMap, HashSet};

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Topic {
    Instability,
    Power,
    Voltage,
    Gap,
    Silent,
}

impl std::str::FromStr for Topic {
    type Err = String;
    fn from_str(s: &str) -> Result<Self, String> {
        match s.trim() {
            "instability" => Ok(Topic::Instability),
            "power" => Ok(Topic::Power),
            "voltage" => Ok(Topic::Voltage),
            "gap" => Ok(Topic::Gap),
            "silent" => Ok(Topic::Silent),
            other => Err(format!(
                "unknown notification {other}; use instability, power, voltage, gap or silent"
            )),
        }
    }
}

pub fn defaults(profile: Profile) -> HashSet<Topic> {
    match profile {
        Profile::Home => HashSet::from([Topic::Power, Topic::Voltage]),
        Profile::Business => HashSet::from([
            Topic::Instability,
            Topic::Power,
            Topic::Voltage,
            Topic::Gap,
            Topic::Silent,
        ]),
    }
}

pub fn parse_topics(list: &str) -> Result<HashSet<Topic>, String> {
    list.split(',')
        .filter(|t| !t.trim().is_empty())
        .map(str::parse)
        .collect()
}

#[derive(Debug, PartialEq)]
pub struct Notice {
    pub topic: Topic,
    pub title: String,
    pub message: String,
    pub priority: u8,
}

#[derive(Default)]
pub struct Watcher {
    seeded: bool,
    state: HashMap<String, bool>,
    silent: HashMap<String, bool>,
    power: HashMap<(String, String), i64>,
}

impl Watcher {
    pub fn step(&mut self, cards: &[Card], lang: Lang, topics: &HashSet<Topic>) -> Vec<Notice> {
        let pt = lang == Lang::Pt;
        let mut out = Vec::new();
        for c in cards {
            let id = &c.source.id;
            let mut name = c.source.name.clone().unwrap_or_else(|| id.clone());
            if c.source.kind == "simulation" {
                name.push_str(if pt {
                    " (simulação)"
                } else {
                    " (simulation)"
                });
            }
            let alert = c.state == State::Alert;
            let was = self.state.insert(id.clone(), alert).unwrap_or(false);
            if self.seeded && alert && !was {
                if let Some(t) = c.top {
                    out.push(Notice {
                        topic: Topic::Instability,
                        title: if pt {
                            format!("Instabilidade em {name}")
                        } else {
                            format!("Instability at {name}")
                        },
                        message: format!(
                            "{} {} {:.0} ({ALERT_AT:.0}).",
                            plain(lang, t),
                            if pt { "Risco" } else { "Risk" },
                            t.score.score
                        ),
                        priority: 5,
                    });
                }
            }
            let silent = c.state == State::Silent;
            let was = self.silent.insert(id.clone(), silent).unwrap_or(false);
            if self.seeded && silent && !was {
                out.push(Notice {
                    topic: Topic::Silent,
                    title: if pt {
                        format!("{name} sem dados")
                    } else {
                        format!("No data from {name}")
                    },
                    message: if pt {
                        "Nada recebido há 2 minutos: sem energia, sem ligação ou avariado.".into()
                    } else {
                        "Nothing received for 2 minutes: no power, no connection or faulty.".into()
                    },
                    priority: 4,
                });
            }
            for p in &c.power {
                let key = (id.clone(), p.kind.clone());
                let seen = self.power.insert(key, p.starts_us);
                if !self.seeded || seen.is_some_and(|s| s >= p.starts_us) {
                    if let Some(s) = seen {
                        self.power
                            .insert((id.clone(), p.kind.clone()), s.max(p.starts_us));
                    }
                    continue;
                }
                let long = span(lang, p.ends_us - p.starts_us);
                let notice = match (p.kind.as_str(), p.cause.as_deref(), pt) {
                    ("voltage", _, _) => {
                        let v = p.value.map(|v| format!("{v:.0} V, ")).unwrap_or_default();
                        Notice {
                            topic: Topic::Voltage,
                            title: if pt {
                                format!("Tensão fora dos limites em {name}")
                            } else {
                                format!("Voltage out of limits at {name}")
                            },
                            message: if pt {
                                format!("{v}durante {long} (limites {V_LOW:.0}–{V_HIGH:.0} V).")
                            } else {
                                format!("{v}for {long} (limits {V_LOW:.0}–{V_HIGH:.0} V).")
                            },
                            priority: 4,
                        }
                    }
                    (_, Some("connection"), true) => Notice {
                        topic: Topic::Gap,
                        title: format!("Falha de dados em {name}"),
                        message: format!(
                            "Durante {long}; o sensor ficou ligado e perdeu-se a ligação."
                        ),
                        priority: 3,
                    },
                    (_, Some("connection"), false) => Notice {
                        topic: Topic::Gap,
                        title: format!("Data gap at {name}"),
                        message: format!(
                            "For {long}; the sensor stayed on and the connection was lost."
                        ),
                        priority: 3,
                    },
                    (_, cause, true) => Notice {
                        topic: Topic::Power,
                        title: format!("Corte de energia em {name}"),
                        message: if cause.is_some() {
                            format!("Durante {long}; a energia voltou.")
                        } else {
                            format!("Durante {long} (corte de energia ou da ligação); os dados voltaram.")
                        },
                        priority: 4,
                    },
                    (_, cause, false) => Notice {
                        topic: Topic::Power,
                        title: format!("Power cut at {name}"),
                        message: if cause.is_some() {
                            format!("For {long}; power is back.")
                        } else {
                            format!("For {long} (power or connection cut); data is back.")
                        },
                        priority: 4,
                    },
                };
                out.push(notice);
            }
        }
        self.seeded = true;
        out.retain(|n| topics.contains(&n.topic));
        out
    }
}

pub struct Ntfy {
    client: reqwest::Client,
    base: String,
    topic: String,
    token: Option<String>,
}

impl Ntfy {
    pub fn new(url: &str, token: Option<String>) -> Result<Self, String> {
        let url = url.trim_end_matches('/');
        let (base, topic) = url
            .rsplit_once('/')
            .filter(|(b, t)| b.contains("://") && !b.ends_with('/') && !t.is_empty())
            .ok_or_else(|| format!("ntfy url must be https://server/topic, not {url}"))?;
        Ok(Self {
            client: reqwest::Client::builder()
                .timeout(std::time::Duration::from_secs(10))
                .build()
                .map_err(|e| e.to_string())?,
            base: base.to_owned(),
            topic: topic.to_owned(),
            token,
        })
    }

    pub async fn send(&self, n: &Notice) -> anyhow::Result<()> {
        let mut req = self.client.post(&self.base).json(&serde_json::json!({
            "topic": self.topic,
            "title": n.title,
            "message": n.message,
            "priority": n.priority,
            "tags": ["zap"],
        }));
        if let Some(t) = &self.token {
            req = req.bearer_auth(t);
        }
        req.send().await?.error_for_status()?;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::db::{Latest, Power, Score, Source};
    use crate::status::cards;

    const NOW: i64 = 1_764_331_200_000_000;

    fn source(id: &str, name: Option<&str>, seen: Option<i64>) -> Source {
        Source {
            id: id.into(),
            name: name.map(Into::into),
            kind: "sensor".into(),
            region: None,
            lat: None,
            lon: None,
            rate_hz: Some(50.0),
            licence: None,
            last_seen_us: seen,
        }
    }

    fn latest(id: &str, score: f32) -> Latest {
        Latest {
            source: id.into(),
            score: Score {
                t_us: NOW,
                model: "risk".into(),
                window_s: 600,
                score,
                reason: "raised mostly by band power".into(),
                modes: serde_json::json!([]),
            },
        }
    }

    fn cut(starts_us: i64, cause: Option<&str>) -> Power {
        Power {
            kind: "interruption".into(),
            starts_us,
            ends_us: starts_us + 180_000_000,
            value: None,
            cause: cause.map(Into::into),
        }
    }

    #[test]
    fn the_first_round_only_records_what_is_there() {
        let s = [source("fs-kitchen", Some("Kitchen"), Some(NOW))];
        let l = [latest("fs-kitchen", 80.0)];
        let mut c = cards(&s, &l, NOW);
        c[0].power = vec![cut(NOW - 600_000_000, Some("power"))];
        let mut w = Watcher::default();
        let all = defaults(Profile::Business);
        assert!(w.step(&c, Lang::En, &all).is_empty());
        assert!(w.step(&c, Lang::En, &all).is_empty());
    }

    #[test]
    fn an_alert_notifies_once_when_it_starts() {
        let s = [source("fs-kitchen", Some("Kitchen"), Some(NOW))];
        let calm = [latest("fs-kitchen", 20.0)];
        let high = [latest("fs-kitchen", 72.0)];
        let mut w = Watcher::default();
        let all = defaults(Profile::Business);
        assert!(w.step(&cards(&s, &calm, NOW), Lang::En, &all).is_empty());
        let n = w.step(&cards(&s, &high, NOW), Lang::En, &all);
        assert_eq!(n.len(), 1);
        assert_eq!(n[0].title, "Instability at Kitchen");
        assert_eq!(
            n[0].message,
            "Slow grid oscillation stronger than usual. Risk 72 (60)."
        );
        assert!(w.step(&cards(&s, &high, NOW), Lang::En, &all).is_empty());
    }

    #[test]
    fn a_home_hears_about_power_but_not_instability() {
        let s = [source("fs-kitchen", Some("Cozinha"), Some(NOW))];
        let calm = [latest("fs-kitchen", 20.0)];
        let high = [latest("fs-kitchen", 72.0)];
        let mut w = Watcher::default();
        let home = defaults(Profile::Home);
        assert!(w.step(&cards(&s, &calm, NOW), Lang::Pt, &home).is_empty());
        let mut c = cards(&s, &high, NOW);
        c[0].power = vec![cut(NOW - 600_000_000, Some("power"))];
        let n = w.step(&c, Lang::Pt, &home);
        assert_eq!(
            n,
            vec![Notice {
                topic: Topic::Power,
                title: "Corte de energia em Cozinha".into(),
                message: "Durante 3 min; a energia voltou.".into(),
                priority: 4,
            }]
        );
        c[0].power = vec![cut(NOW - 300_000_000, Some("connection"))];
        assert!(w.step(&c, Lang::Pt, &home).is_empty());
    }

    #[test]
    fn a_sensor_going_silent_notifies_a_business() {
        let mut w = Watcher::default();
        let all = defaults(Profile::Business);
        let live = [source("fs-garage", None, Some(NOW))];
        let l = [latest("fs-garage", 10.0)];
        assert!(w.step(&cards(&live, &l, NOW), Lang::En, &all).is_empty());
        let gone = [source("fs-garage", None, Some(NOW - 200_000_000))];
        let n = w.step(&cards(&gone, &l, NOW), Lang::En, &all);
        assert_eq!(n[0].title, "No data from fs-garage");
        assert!(w.step(&cards(&gone, &l, NOW), Lang::En, &all).is_empty());
    }

    #[test]
    fn topics_parse_from_a_list() {
        assert_eq!(
            parse_topics("power, voltage").unwrap(),
            HashSet::from([Topic::Power, Topic::Voltage])
        );
        assert!(parse_topics("").unwrap().is_empty());
        assert!(parse_topics("rain").is_err());
        assert!(Ntfy::new("https://ntfy.sh/foreshock-test", None).is_ok());
        assert!(Ntfy::new("https://ntfy.sh/", None).is_err());
    }
}
