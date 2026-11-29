use crate::band_power::BandPower;
use crate::model::{Assessment, Model};
use crate::prony::Prony;
use crate::voltage::Voltage;
use crate::window::Window;

pub struct Risk {
    pub damping: Prony,
    pub band: BandPower,
    pub voltage: Voltage,
    pub damping_weight: f32,
}

impl Default for Risk {
    fn default() -> Self {
        Self {
            damping: Prony::default(),
            band: BandPower::default(),
            voltage: Voltage::default(),
            damping_weight: 0.7,
        }
    }
}

impl Risk {
    pub fn combine(&self, damping: Assessment, band: Assessment) -> Assessment {
        let w = self.damping_weight.clamp(0.0, 1.0);
        let score = (w * damping.score + (1.0 - w) * band.score).clamp(0.0, 100.0);
        let lead = if w * damping.score >= (1.0 - w) * band.score {
            "mode damping"
        } else {
            "band power"
        };
        Assessment {
            score,
            reason: format!(
                "raised mostly by {lead}: {} ({:.0}, weight {:.1}); {} ({:.0}, weight {:.1})",
                damping.reason,
                damping.score,
                w,
                band.reason,
                band.score,
                1.0 - w
            ),
            modes: damping.modes,
        }
    }

    pub fn with_voltage(&self, oscillation: Assessment, voltage: Assessment) -> Assessment {
        if voltage.score <= oscillation.score {
            return oscillation;
        }
        Assessment {
            score: voltage.score,
            reason: format!(
                "raised mostly by voltage: {} ({:.0}); oscillation score {:.0}: {}",
                voltage.reason, voltage.score, oscillation.score, oscillation.reason
            ),
            modes: oscillation.modes,
        }
    }
}

impl Model for Risk {
    fn name(&self) -> &'static str {
        "risk"
    }

    fn assess(&self, w: &Window) -> Assessment {
        let oscillation = self.combine(self.damping.assess(w), self.band.assess(w));
        if w.vrms.is_some() {
            self.with_voltage(oscillation, self.voltage.assess(w))
        } else {
            oscillation
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::model::Mode;
    use std::f64::consts::PI;

    fn part(score: f32, reason: &str) -> Assessment {
        Assessment {
            score,
            reason: reason.into(),
            modes: vec![Mode {
                hz: 0.218,
                damping: 0.016,
                amplitude: 0.001,
            }],
        }
    }

    #[test]
    fn weights_the_two_indicators() {
        let r = Risk::default().combine(part(68.8, "d"), part(13.7, "b"));
        assert!((r.score - 52.27).abs() < 0.01, "{}", r.score);
        assert!(
            r.reason.starts_with("raised mostly by mode damping"),
            "{}",
            r.reason
        );
        assert_eq!(r.modes.len(), 1);
    }

    #[test]
    fn band_power_leads_when_damping_is_quiet() {
        let r = Risk::default().combine(part(0.0, "d"), part(60.0, "b"));
        assert!((r.score - 18.0).abs() < 0.01, "{}", r.score);
        assert!(
            r.reason.starts_with("raised mostly by band power"),
            "{}",
            r.reason
        );
    }

    #[test]
    fn voltage_leads_only_when_it_scores_higher() {
        let m = Risk::default();
        let high = m.with_voltage(part(30.0, "osc"), part(80.0, "volt"));
        assert_eq!(high.score, 80.0);
        assert!(
            high.reason
                .starts_with("raised mostly by voltage: volt (80); oscillation score 30"),
            "{}",
            high.reason
        );
        assert_eq!(high.modes.len(), 1);
        let low = m.with_voltage(part(30.0, "osc"), part(10.0, "volt"));
        assert_eq!(low.score, 30.0);
        assert_eq!(low.reason, "osc");
    }

    #[test]
    fn stays_within_0_and_100() {
        let m = Risk {
            damping_weight: 2.0,
            ..Risk::default()
        };
        assert_eq!(m.combine(part(100.0, "d"), part(100.0, "b")).score, 100.0);
        assert_eq!(m.combine(part(0.0, "d"), part(0.0, "b")).score, 0.0);
    }

    #[test]
    fn lightly_damped_oscillation_scores_above_background() {
        let window = |hz: Vec<f64>| Window {
            source: "x".into(),
            end_us: 0,
            window_s: 600,
            rate_hz: 1.0,
            hz,
            vrms: None,
        };
        let ringing = |damping: f64| -> Vec<f64> {
            (0..600)
                .map(|i| {
                    let t = f64::from(i);
                    let burst = (t % 120.0) * damping;
                    50.0 + 0.01 * (-burst).exp() * (2.0 * PI * 0.217 * t).sin()
                        + 1e-4 * (2.0 * PI * 0.071 * t + 0.3).sin()
                })
                .collect()
        };
        let m = Risk::default();
        let weak = m.assess(&window(ringing(0.002)));
        let strong = m.assess(&window(ringing(0.2)));
        assert!(
            weak.score > strong.score,
            "{} / {}",
            weak.reason,
            strong.reason
        );
    }
}
