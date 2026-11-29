use crate::model::{Assessment, Model};
use crate::window::Window;

pub struct Voltage {
    pub nominal_v: f64,
    pub limit: f64,
    pub block_s: f64,
}

impl Default for Voltage {
    fn default() -> Self {
        Self {
            nominal_v: 230.0,
            limit: 0.10,
            block_s: 60.0,
        }
    }
}

impl Voltage {
    pub fn worst_block(&self, vrms: &[f64], rate_hz: f64) -> Option<f64> {
        let n = ((self.block_s * rate_hz).round() as usize).max(1);
        vrms.chunks(n)
            .filter(|c| c.len() * 2 >= n)
            .map(|c| c.iter().sum::<f64>() / c.len() as f64)
            .max_by(|a, b| {
                (a - self.nominal_v)
                    .abs()
                    .total_cmp(&(b - self.nominal_v).abs())
            })
    }
}

impl Model for Voltage {
    fn name(&self) -> &'static str {
        "voltage"
    }

    fn assess(&self, w: &Window) -> Assessment {
        let worst = w
            .vrms
            .as_deref()
            .and_then(|v| self.worst_block(v, w.rate_hz));
        let Some(mean) = worst else {
            return Assessment {
                score: 0.0,
                reason: "no voltage in this window".into(),
                modes: Vec::new(),
            };
        };
        let deviation = (mean - self.nominal_v) / self.nominal_v;
        let score = (100.0 * deviation.abs() / self.limit).clamp(0.0, 100.0) as f32;
        Assessment {
            score,
            reason: format!(
                "furthest {:.0} s mean voltage {:.1} V ({:+.1} % of {:.0} V; EN 50160 limit ±{:.0} %)",
                self.block_s,
                mean,
                100.0 * deviation,
                self.nominal_v,
                100.0 * self.limit
            ),
            modes: Vec::new(),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn window(vrms: Option<Vec<f64>>) -> Window {
        Window {
            source: "x".into(),
            end_us: 0,
            window_s: 600,
            rate_hz: 1.0,
            hz: vec![50.0; 600],
            vrms,
        }
    }

    #[test]
    fn nominal_voltage_scores_zero() {
        let a = Voltage::default().assess(&window(Some(vec![230.0; 600])));
        assert_eq!(a.score, 0.0, "{}", a.reason);
    }

    #[test]
    fn last_minute_overvoltage_raises_the_score() {
        let mut v = vec![230.0; 600];
        for x in v.iter_mut().skip(540) {
            *x = 241.5;
        }
        let a = Voltage::default().assess(&window(Some(v)));
        assert!((a.score - 50.0).abs() < 0.01, "{}", a.score);
        assert!(a.reason.contains("241.5 V (+5.0 %"), "{}", a.reason);
    }

    #[test]
    fn undervoltage_counts_and_score_is_capped() {
        let a = Voltage::default().assess(&window(Some(vec![180.0; 600])));
        assert_eq!(a.score, 100.0);
        assert!(a.reason.contains("-21.7 %"), "{}", a.reason);
    }

    #[test]
    fn missing_voltage_scores_zero() {
        let a = Voltage::default().assess(&window(None));
        assert_eq!(a.score, 0.0);
        assert_eq!(a.reason, "no voltage in this window");
    }
}
