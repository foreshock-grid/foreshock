use crate::window::Window;
use serde::Serialize;

#[derive(Debug, Clone, PartialEq, Serialize)]
pub struct Mode {
    pub hz: f64,
    pub damping: f64,
    pub amplitude: f64,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Assessment {
    pub score: f32,
    pub reason: String,
    pub modes: Vec<Mode>,
}

pub trait Model {
    fn name(&self) -> &'static str;
    fn assess(&self, w: &Window) -> Assessment;
}
