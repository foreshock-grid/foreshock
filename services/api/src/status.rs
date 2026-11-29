use crate::db::{Latest, Power, Source};
use std::fmt::Write;

pub const ALERT_AT: f32 = 60.0;
pub const STALE_US: i64 = 120_000_000;
pub const REFRESH_S: u32 = 10;
pub const ALERT_DAYS: i64 = 30;
pub const V_LOW: f32 = 207.0;
pub const V_HIGH: f32 = 253.0;

#[derive(Debug, PartialEq)]
pub enum State {
    Normal,
    Alert,
    Silent,
    Waiting,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Lang {
    En,
    Pt,
}

impl Lang {
    pub fn pick(query: Option<&str>, accept_language: Option<&str>) -> Lang {
        let pt = |s: &str| s.trim().to_ascii_lowercase().starts_with("pt");
        match query {
            Some(q) if pt(q) => Lang::Pt,
            Some(q) if q.trim().eq_ignore_ascii_case("en") => Lang::En,
            _ => match accept_language.and_then(|a| a.split(',').next()) {
                Some(first) if pt(first) => Lang::Pt,
                _ => Lang::En,
            },
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Profile {
    Home,
    Business,
}

impl std::str::FromStr for Lang {
    type Err = String;
    fn from_str(s: &str) -> Result<Self, String> {
        match s {
            "en" => Ok(Lang::En),
            "pt" => Ok(Lang::Pt),
            other => Err(format!("unknown language {other}; use en or pt")),
        }
    }
}

impl std::str::FromStr for Profile {
    type Err = String;
    fn from_str(s: &str) -> Result<Self, String> {
        match s {
            "home" => Ok(Profile::Home),
            "business" => Ok(Profile::Business),
            other => Err(format!("unknown profile {other}; use home or business")),
        }
    }
}

pub struct Card<'a> {
    pub source: &'a Source,
    pub top: Option<&'a Latest>,
    pub state: State,
    pub last_alert: Option<(i64, f32)>,
    pub vrms: Option<f32>,
    pub power: Vec<Power>,
    pub ack: Option<(String, i64)>,
}

pub fn considered<'a>(latest: &'a [Latest], source: &str) -> Vec<&'a Latest> {
    let own: Vec<&Latest> = latest.iter().filter(|l| l.source == source).collect();
    let confirmed: Vec<&Latest> = own
        .iter()
        .copied()
        .filter(|l| l.score.model.ends_with("-confirmed"))
        .collect();
    if confirmed.is_empty() {
        own
    } else {
        confirmed
    }
}

pub fn top<'a>(latest: &'a [Latest], source: &str) -> Option<&'a Latest> {
    considered(latest, source).into_iter().reduce(|a, l| {
        if a.score.score >= l.score.score {
            a
        } else {
            l
        }
    })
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
            Card {
                source,
                top,
                state,
                last_alert: None,
                vrms: None,
                power: Vec::new(),
                ack: None,
            }
        })
        .collect::<Vec<_>>();
    out.sort_by_key(|c| match c.state {
        State::Alert => 0,
        State::Silent => 1,
        _ => 2,
    });
    out
}

pub fn span(lang: Lang, us: i64) -> String {
    let s = us.max(0) / 1_000_000;
    let (n, unit) = match s {
        0..60 => (s, "s"),
        60..3600 => (s / 60, "min"),
        3600..172_800 => (s / 3600, "h"),
        _ => (s / 86_400, if lang == Lang::Pt { "dias" } else { "days" }),
    };
    format!("{n} {unit}")
}

fn power_lines(lang: Lang, now_us: i64, c: &Card) -> Vec<String> {
    let pt = lang == Lang::Pt;
    let mut out = Vec::new();
    if let (Some(v), State::Normal | State::Alert) = (c.vrms, &c.state) {
        let inside = (V_LOW..=V_HIGH).contains(&v);
        out.push(match (pt, inside) {
            (true, true) => format!("Tensão agora {v:.0} V."),
            (false, true) => format!("Voltage now {v:.0} V."),
            (true, false) => {
                format!("Tensão agora {v:.0} V, fora dos limites ({V_LOW:.0}–{V_HIGH:.0} V).")
            }
            (false, false) => {
                format!("Voltage now {v:.0} V, outside the limits ({V_LOW:.0}–{V_HIGH:.0} V).")
            }
        });
    }
    if c.source.kind != "sensor" && c.power.is_empty() {
        return out;
    }
    let cut = c.power.iter().find(|p| p.kind == "interruption");
    out.push(match (cut, pt) {
        (Some(p), _) => {
            let (when, long) = (
                ago(lang, now_us, p.starts_us),
                span(lang, p.ends_us - p.starts_us),
            );
            match (p.cause.as_deref(), pt) {
                (Some("power"), true) => format!(
                    "Último corte de energia {when}, durante {long} (o sensor reiniciou)."
                ),
                (Some("power"), false) => {
                    format!("Last power cut {when}, for {long} (the sensor restarted).")
                }
                (Some("connection"), true) => format!(
                    "Última falha de dados {when}, durante {long} (o sensor ficou ligado; perdeu-se a ligação)."
                ),
                (Some("connection"), false) => format!(
                    "Last data gap {when}, for {long} (the sensor stayed on; the connection was lost)."
                ),
                (_, true) => format!(
                    "Última interrupção {when}, durante {long} (corte de energia ou da ligação)."
                ),
                (_, false) => {
                    format!("Last interruption {when}, for {long} (power or connection cut).")
                }
            }
        }
        (None, true) => format!("Sem interrupções nos últimos {ALERT_DAYS} dias."),
        (None, false) => format!("No interruption in the last {ALERT_DAYS} days."),
    });
    if let Some(p) = c.power.iter().find(|p| p.kind == "voltage") {
        let v = p.value.map(|v| format!("{v:.0} V, ")).unwrap_or_default();
        out.push(if pt {
            format!(
                "Última tensão fora dos limites {} ({v}durante {}).",
                ago(lang, now_us, p.starts_us),
                span(lang, p.ends_us - p.starts_us)
            )
        } else {
            format!(
                "Last voltage outside the limits {} ({v}for {}).",
                ago(lang, now_us, p.starts_us),
                span(lang, p.ends_us - p.starts_us)
            )
        });
    }
    out
}

pub fn ago(lang: Lang, now_us: i64, t_us: i64) -> String {
    let s = (now_us - t_us).max(0) / 1_000_000;
    if s < 10 {
        return match lang {
            Lang::En => "just now",
            Lang::Pt => "agora mesmo",
        }
        .to_owned();
    }
    let (n, unit) = match s {
        0..60 => (s, "s"),
        60..3600 => (s / 60, "min"),
        3600..172_800 => (s / 3600, "h"),
        _ => (s / 86_400, if lang == Lang::Pt { "dias" } else { "days" }),
    };
    match lang {
        Lang::En => format!("{n} {unit} ago"),
        Lang::Pt => format!("há {n} {unit}"),
    }
}

pub fn plain(lang: Lang, t: &Latest) -> &'static str {
    let r = &t.score.reason;
    let m = t.score.model.trim_end_matches("-confirmed");
    let (voltage, damping, band, other) = match lang {
        Lang::En => (
            "Voltage far from 230 V.",
            "Slow grid oscillation that is dying out too slowly.",
            "Slow grid oscillation stronger than usual.",
            "Score above the alert level.",
        ),
        Lang::Pt => (
            "Tensão longe dos 230 V.",
            "Oscilação lenta da rede que se atenua demasiado devagar.",
            "Oscilação lenta da rede mais forte do que o habitual.",
            "Pontuação acima do nível de alerta.",
        ),
    };
    if m == "voltage" || r.contains("raised mostly by voltage") {
        voltage
    } else if m == "prony" || r.contains("raised mostly by mode damping") {
        damping
    } else if m == "band-power" || r.contains("raised mostly by band power") {
        band
    } else {
        other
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
.why{margin-top:6px}.foot,.tag,details{color:#8b949e;font-size:14px}details{margin-top:6px}\
.tag{border:1px solid #8b949e;border-radius:6px;padding:0 6px;margin-left:6px}\
.Normal{border-color:#3fb950}.Alert{border-color:#f85149}\
.banner.Normal{background:#12361f}.banner.Alert{background:#4a1714}.banner.Silent,.banner.Waiting{background:#161b22}\
.notice{font-size:15px;font-weight:400;margin-top:6px;color:#f0c674}\
a{color:#58a6ff}\
input,button{font:inherit;padding:10px;border-radius:8px;border:1px solid #30363d;margin-top:8px;width:100%;box-sizing:border-box}\
input{background:#0d1117;color:#e6edf3}button{background:#238636;color:#fff;border:0}";

pub fn render(cards: &[Card], now_us: i64, lang: Lang, profile: Profile) -> String {
    let pt = lang == Lang::Pt;
    let business = profile == Profile::Business;
    let alerts = cards.iter().filter(|c| c.state == State::Alert).count();
    let simulated = cards
        .iter()
        .filter(|c| c.state == State::Alert && c.source.kind == "simulation")
        .count();
    let silent = cards.iter().filter(|c| c.state == State::Silent).count();
    let sim_word = if pt { "simulação" } else { "simulation" };
    let (class, headline) = if cards.is_empty() {
        (
            "Waiting",
            if pt {
                "Ainda sem sensores"
            } else {
                "No sensors yet"
            }
            .to_owned(),
        )
    } else if alerts > 0 {
        let sim = if simulated == alerts {
            format!(" ({sim_word})")
        } else {
            String::new()
        };
        let n = cards.len();
        (
            "Alert",
            if pt {
                format!("Instabilidade detetada em {alerts} de {n} sensor(es){sim}")
            } else {
                format!("Instability detected on {alerts} of {n} sensor(s){sim}")
            },
        )
    } else if silent == cards.len() {
        (
            "Silent",
            if pt {
                "Nenhum sensor está a enviar dados"
            } else {
                "No sensor is sending data"
            }
            .to_owned(),
        )
    } else {
        (
            "Normal",
            if pt { "Rede normal" } else { "Grid normal" }.to_owned(),
        )
    };
    let notice = if silent > 0 && silent < cards.len() {
        let names: Vec<&str> = cards
            .iter()
            .filter(|c| c.state == State::Silent)
            .map(|c| c.source.name.as_deref().unwrap_or(&c.source.id))
            .collect();
        let text = if pt {
            format!("Sem dados de {silent} sensor(es): {}.", names.join(", "))
        } else {
            format!("No data from {silent} sensor(s): {}.", names.join(", "))
        };
        format!("<div class=\"notice\">{}</div>", escape(&text))
    } else {
        String::new()
    };
    let mut h = String::with_capacity(4096);
    let _ = write!(
        h,
        "<!doctype html><html lang=\"{}\"><head><meta charset=\"utf-8\">\
<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\
<meta http-equiv=\"refresh\" content=\"{REFRESH_S}\"><title>Foreshock: {}</title>\
<style>{STYLE}</style></head><body><main><h1>Foreshock</h1>\
<div class=\"banner {class}\">{}{notice}</div>",
        if pt { "pt-PT" } else { "en" },
        escape(&headline),
        escape(&headline)
    );
    for c in cards {
        let state = match c.state {
            State::Normal => "Normal",
            State::Alert => "Alert",
            State::Silent => "Silent",
            State::Waiting => "Waiting",
        };
        let label = match (&c.state, pt) {
            (State::Normal, _) => "normal",
            (State::Alert, false) => "instability",
            (State::Alert, true) => "instabilidade",
            (State::Silent, false) => "no data",
            (State::Silent, true) => "sem dados",
            (State::Waiting, false) => "starting",
            (State::Waiting, true) => "a arrancar",
        };
        let updated = match (&c.state, c.top) {
            (State::Normal | State::Alert, Some(t)) => format!(
                ", {} {}",
                if pt { "atualizado" } else { "updated" },
                ago(lang, now_us, t.score.t_us)
            ),
            _ => String::new(),
        };
        let score = match (&c.state, c.top) {
            (State::Normal | State::Alert, Some(t)) if business => format!("{:.0}", t.score.score),
            _ => String::new(),
        };
        let why = match (&c.state, c.top) {
            (State::Silent, _) => match (c.source.last_seen_us, pt) {
                (Some(seen), false) => format!(
                    "Last heard from {}: power or connection cut?",
                    ago(lang, now_us, seen)
                ),
                (Some(seen), true) => format!(
                    "Última comunicação {}: corte de energia ou da ligação?",
                    ago(lang, now_us, seen)
                ),
                (None, false) => "Never heard from.".to_owned(),
                (None, true) => "Nunca comunicou.".to_owned(),
            },
            (State::Alert, Some(t)) => plain(lang, t).to_owned(),
            (State::Normal, _) => if pt {
                "Sem sinais de instabilidade."
            } else {
                "No sign of instability."
            }
            .to_owned(),
            _ => if pt {
                "A recolher os primeiros 10 minutos de dados."
            } else {
                "Collecting the first 10 minutes of data."
            }
            .to_owned(),
        };
        let last = match (&c.state, c.last_alert) {
            (State::Waiting, _) => String::new(),
            (_, Some((t, _))) if pt && !business => {
                format!("Último alerta {}.", ago(lang, now_us, t))
            }
            (_, Some((t, _))) if !business => format!("Last alert {}.", ago(lang, now_us, t)),
            (_, Some((t, s))) if pt => {
                format!("Último alerta {} (pontuação {s:.0}).", ago(lang, now_us, t))
            }
            (_, Some((t, s))) => format!("Last alert {} (score {s:.0}).", ago(lang, now_us, t)),
            (_, None) if pt => format!("Sem alertas nos últimos {ALERT_DAYS} dias."),
            (_, None) => format!("No alert in the last {ALERT_DAYS} days."),
        };
        let power: String = power_lines(lang, now_us, c)
            .iter()
            .map(|l| format!("<div class=\"foot\">{}</div>", escape(l)))
            .collect();
        let tag = if c.source.kind == "simulation" {
            format!("<span class=\"tag\">{sim_word}</span>")
        } else {
            String::new()
        };
        let detail = c
            .top
            .filter(|_| business)
            .map(|t| {
                format!(
                    "<details><summary>{}</summary>{}, {} {:.1}: {}</details>",
                    if pt {
                        "Detalhe técnico"
                    } else {
                        "Technical detail"
                    },
                    escape(&c.source.id),
                    escape(&t.score.model),
                    t.score.score,
                    escape(&t.score.reason)
                )
            })
            .unwrap_or_default();
        let ack = match (&c.state, &c.ack, business) {
            (State::Alert, Some((who, t)), true) => format!(
                "<div class=\"foot\">{}</div>",
                escape(&if pt {
                    format!("Confirmado por {who} {}.", ago(lang, now_us, *t))
                } else {
                    format!("Acknowledged by {who} {}.", ago(lang, now_us, *t))
                })
            ),
            (State::Alert, None, true) => format!(
                "<div class=\"foot\"><a href=\"/status/ack?source={}&amp;lang={}\">{}</a></div>",
                escape(&c.source.id),
                if pt { "pt" } else { "en" },
                if pt {
                    "Confirmar que já vi"
                } else {
                    "Acknowledge"
                }
            ),
            _ => String::new(),
        };
        let _ = write!(
            h,
            "<div class=\"card {state}\"><div class=\"top\"><span><span class=\"name\">{}</span>{tag}<br>\
<span class=\"foot\">{label}{updated}</span></span><span class=\"score\">{score}</span></div>\
<div class=\"why\">{}</div><div class=\"foot\">{}</div>{ack}{power}{detail}</div>",
            escape(c.source.name.as_deref().unwrap_or(&c.source.id)),
            escape(&why),
            escape(&last)
        );
    }
    let _ = if !business {
        write!(
            h,
            "<p class=\"foot\">{}</p></main></body></html>",
            if pt {
                format!("Atualiza a cada {REFRESH_S} s.")
            } else {
                format!("Refreshes every {REFRESH_S} s.")
            }
        )
    } else if pt {
        write!(
            h,
            "<p class=\"foot\">Pontuação de 0 a 100 por sensor; {ALERT_AT:.0} ou mais é um alerta. \
Atualiza a cada {REFRESH_S} s. <a href=\"/\">Painel detalhado</a></p></main></body></html>"
        )
    } else {
        write!(
            h,
            "<p class=\"foot\">Score 0–100 per sensor; {ALERT_AT:.0} or more is an alert. \
Refreshes every {REFRESH_S} s. <a href=\"/\">Detailed dashboard</a></p></main></body></html>"
        )
    };
    h
}

pub fn ack_page(source: &Source, lang: Lang) -> String {
    let pt = lang == Lang::Pt;
    let shown = escape(source.name.as_deref().unwrap_or(&source.id));
    format!(
        "<!doctype html><html lang=\"{}\"><head><meta charset=\"utf-8\">\
<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\
<title>Foreshock</title><style>{STYLE}</style></head><body><main><h1>Foreshock</h1>\
<form class=\"card Alert\" method=\"post\" action=\"/status/ack\">\
<div class=\"name\">{}</div><div class=\"why\">{}</div>\
<input type=\"hidden\" name=\"source\" value=\"{}\"><input type=\"hidden\" name=\"lang\" value=\"{}\">\
<input name=\"name\" maxlength=\"40\" required autocomplete=\"name\" placeholder=\"{}\">\
<button>{}</button></form><p class=\"foot\"><a href=\"/status?lang={}\">{}</a></p></main></body></html>",
        if pt { "pt-PT" } else { "en" },
        shown,
        if pt {
            "Registe quem viu este alerta. O nome fica no cartão até ao próximo alerta."
        } else {
            "Record who has seen this alert. The name stays on the card until the next alert."
        },
        escape(&source.id),
        if pt { "pt" } else { "en" },
        if pt { "O seu nome" } else { "Your name" },
        if pt { "Confirmar" } else { "Acknowledge" },
        if pt { "pt" } else { "en" },
        if pt { "Voltar" } else { "Back" }
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::db::Power;
    use crate::db::Score;

    const NOW: i64 = 1_800_000_000_000_000;

    fn source(id: &str, kind: &str, last_seen_us: Option<i64>) -> Source {
        Source {
            id: id.into(),
            name: None,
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
                reason: format!("raised mostly by mode damping <{model}>"),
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
        assert_eq!(considered(&l, "a").len(), 1);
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
                &State::Silent,
                &State::Normal,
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
        let h = render(&cards(&s, &l, NOW), NOW, Lang::En, Profile::Business);
        assert!(h.contains("Instability detected on 1 of 2 sensor(s)<"));
        assert!(h.contains(">64<"));
        assert!(h.contains("dying out too slowly"));
        assert!(h.contains("mode damping &lt;risk&gt;"));
        assert!(!h.contains("<risk>"));
        assert!(h.contains("simulation</span>"));
        assert!(h.contains("updated just now"));
        assert!(h.contains("No alert in the last 30 days."));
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
        assert!(render(&c, NOW, Lang::En, Profile::Business)
            .contains("on 1 of 2 sensor(s) (simulation)"));
    }

    #[test]
    fn a_silent_sensor_is_named_under_a_normal_banner() {
        let mut shed = source("fs-shed", "sensor", Some(NOW - 600_000_000));
        shed.name = Some("Arrecadação".into());
        let s = [source("fs-001", "sensor", Some(NOW)), shed];
        let l = [latest("fs-001", "risk", 10.0)];
        let c = cards(&s, &l, NOW);
        assert_eq!(c[0].source.id, "fs-shed");
        let h = render(&c, NOW, Lang::Pt, Profile::Business);
        assert!(h.contains(
            "Rede normal<div class=\"notice\">Sem dados de 1 sensor(es): Arrecadação.</div>"
        ));
        let all_silent = cards(&s[1..], &[], NOW);
        assert!(!render(&all_silent, NOW, Lang::En, Profile::Business).contains("notice\""));
    }

    #[test]
    fn portuguese_page_with_a_name_and_the_last_alert() {
        let mut kitchen = source("fs-kitchen", "sensor", Some(NOW));
        kitchen.name = Some("Cozinha <1>".into());
        let s = [kitchen];
        let l = [latest("fs-kitchen", "risk", 20.0)];
        let mut c = cards(&s, &l, NOW);
        c[0].last_alert = Some((NOW - 7_200_000_000, 72.4));
        let h = render(&c, NOW, Lang::Pt, Profile::Business);
        assert!(h.contains("lang=\"pt-PT\""));
        assert!(h.contains("Rede normal"));
        assert!(h.contains(">Cozinha &lt;1&gt;<"));
        assert!(h.contains("Sem sinais de instabilidade."));
        assert!(h.contains("Último alerta há 2 h (pontuação 72)."));
        assert!(h.contains("atualizado agora mesmo"));
        assert!(h.contains("Detalhe técnico</summary>fs-kitchen, risk 20.0"));
    }

    #[test]
    fn voltage_and_interruptions_show_on_a_sensor() {
        let s = [source("fs-kitchen", "sensor", Some(NOW))];
        let l = [latest("fs-kitchen", "risk", 20.0)];
        let mut c = cards(&s, &l, NOW);
        let h = render(&c, NOW, Lang::Pt, Profile::Business);
        assert!(h.contains("Sem interrupções nos últimos 30 dias."));
        assert!(!h.contains("Tensão agora"));
        c[0].vrms = Some(198.4);
        c[0].power = vec![
            Power {
                kind: "interruption".into(),
                starts_us: NOW - 7_200_000_000,
                ends_us: NOW - 7_020_000_000,
                value: None,
                cause: None,
            },
            Power {
                kind: "voltage".into(),
                starts_us: NOW - 600_000_000,
                ends_us: NOW - 560_000_000,
                value: Some(196.0),
                cause: None,
            },
        ];
        let h = render(&c, NOW, Lang::Pt, Profile::Business);
        assert!(h.contains("Tensão agora 198 V, fora dos limites (207–253 V)."));
        assert!(h.contains(
            "Última interrupção há 2 h, durante 3 min (corte de energia ou da ligação)."
        ));
        assert!(h.contains("Última tensão fora dos limites há 10 min (196 V, durante 40 s)."));
        let h = render(&c, NOW, Lang::En, Profile::Business);
        assert!(h.contains("Last interruption 2 h ago, for 3 min (power or connection cut)."));
        c[0].power[0].cause = Some("power".into());
        let h = render(&c, NOW, Lang::Pt, Profile::Home);
        assert!(h.contains("Último corte de energia há 2 h, durante 3 min (o sensor reiniciou)."));
        c[0].power[0].cause = Some("connection".into());
        let h = render(&c, NOW, Lang::En, Profile::Home);
        assert!(h.contains(
            "Last data gap 2 h ago, for 3 min (the sensor stayed on; the connection was lost)."
        ));
    }

    #[test]
    fn the_home_profile_hides_scores_and_technical_detail() {
        let s = [source("fs-kitchen", "sensor", Some(NOW))];
        let l = [latest("fs-kitchen", "risk", 20.0)];
        let mut c = cards(&s, &l, NOW);
        c[0].last_alert = Some((NOW - 10_800_000_000, 72.0));
        let h = render(&c, NOW, Lang::Pt, Profile::Home);
        assert!(h.contains("Último alerta há 3 h."));
        assert!(!h.contains("pontuação"));
        assert!(!h.contains("Pontuação"));
        assert!(!h.contains("Detalhe técnico"));
        assert!(!h.contains("<a href=\"/\">"));
        assert!(render(&c, NOW, Lang::Pt, Profile::Business).contains("(pontuação 72)."));
    }

    #[test]
    fn an_alert_can_be_acknowledged_in_the_business_profile() {
        let s = [source("fs-kitchen", "sensor", Some(NOW))];
        let l = [latest("fs-kitchen", "risk", 80.0)];
        let mut c = cards(&s, &l, NOW);
        let h = render(&c, NOW, Lang::Pt, Profile::Business);
        assert!(h.contains(
            "<a href=\"/status/ack?source=fs-kitchen&amp;lang=pt\">Confirmar que já vi</a>"
        ));
        assert!(!render(&c, NOW, Lang::Pt, Profile::Home).contains("/status/ack"));
        c[0].ack = Some(("Ana <b>".into(), NOW - 300_000_000));
        let h = render(&c, NOW, Lang::Pt, Profile::Business);
        assert!(h.contains("Confirmado por Ana &lt;b&gt; há 5 min."));
        assert!(!h.contains("/status/ack"));
        c[0].ack = Some(("Ana".into(), NOW - 2_000_000));
        let h = render(&c, NOW, Lang::Pt, Profile::Business);
        assert!(h.contains("Confirmado por Ana agora mesmo."));
        let page = ack_page(&s[0], Lang::En);
        assert!(page.contains("name=\"source\" value=\"fs-kitchen\""));
        assert!(!page.contains("http-equiv"));
    }

    #[test]
    fn language_follows_the_query_then_the_phone() {
        assert_eq!(Lang::pick(None, Some("pt-PT,pt;q=0.9,en;q=0.8")), Lang::Pt);
        assert_eq!(Lang::pick(None, Some("en-GB,pt;q=0.5")), Lang::En);
        assert_eq!(Lang::pick(Some("en"), Some("pt-BR")), Lang::En);
        assert_eq!(Lang::pick(Some("pt"), None), Lang::Pt);
        assert_eq!(Lang::pick(None, None), Lang::En);
    }

    #[test]
    fn empty_site_says_so() {
        assert!(render(&[], NOW, Lang::En, Profile::Business).contains("No sensors yet"));
        assert!(render(&[], NOW, Lang::Pt, Profile::Business).contains("Ainda sem sensores"));
    }

    #[test]
    fn ages_read_naturally() {
        assert_eq!(ago(Lang::En, NOW, NOW - 42_000_000), "42 s ago");
        assert_eq!(ago(Lang::En, NOW, NOW - 180_000_000), "3 min ago");
        assert_eq!(ago(Lang::Pt, NOW, NOW - 7_200_000_000), "há 2 h");
        assert_eq!(ago(Lang::Pt, NOW, NOW - 345_600_000_000), "há 4 dias");
        assert_eq!(ago(Lang::En, NOW, NOW + 5_000_000), "just now");
        assert_eq!(ago(Lang::Pt, NOW, NOW - 9_000_000), "agora mesmo");
    }
}
