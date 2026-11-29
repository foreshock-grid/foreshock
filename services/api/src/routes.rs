use crate::db::{bucket_us, Db, Event, Latest, Score, Series, Source};
use crate::status;
use axum::extract::{Query, State};
use axum::http::{header, HeaderMap, StatusCode};
use axum::response::{Html, IntoResponse, Response};
use axum::routing::get;
use axum::Extension;
use axum::{Json, Router};
use serde::Deserialize;
use std::sync::Arc;

pub enum ApiError {
    BadRequest(String),
    NotFound(String),
    Internal(anyhow::Error),
}

impl IntoResponse for ApiError {
    fn into_response(self) -> Response {
        match self {
            ApiError::BadRequest(m) => (StatusCode::BAD_REQUEST, m).into_response(),
            ApiError::NotFound(m) => (StatusCode::NOT_FOUND, m).into_response(),
            ApiError::Internal(e) => {
                eprintln!("api: {e:#}");
                (StatusCode::INTERNAL_SERVER_ERROR, "database error").into_response()
            }
        }
    }
}

impl From<anyhow::Error> for ApiError {
    fn from(e: anyhow::Error) -> Self {
        ApiError::Internal(e)
    }
}

type Result<T> = std::result::Result<Json<T>, ApiError>;

#[derive(Deserialize)]
pub struct Range {
    source: String,
    from: String,
    to: String,
    points: Option<u32>,
    model: Option<String>,
}

async fn range_us(db: &Db, r: &Range) -> std::result::Result<(i64, i64), ApiError> {
    let from = db
        .to_us(&r.from)
        .await?
        .ok_or_else(|| ApiError::BadRequest(format!("not a time: {}", r.from)))?;
    let to = db
        .to_us(&r.to)
        .await?
        .ok_or_else(|| ApiError::BadRequest(format!("not a time: {}", r.to)))?;
    if to < from {
        return Err(ApiError::BadRequest("to is before from".into()));
    }
    Ok((from, to))
}

async fn sources(State(db): State<Arc<Db>>) -> Result<Vec<Source>> {
    Ok(Json(db.sources().await?))
}

async fn samples(State(db): State<Arc<Db>>, Query(r): Query<Range>) -> Result<Series> {
    let rate = db
        .rate_hz(&r.source)
        .await?
        .ok_or_else(|| ApiError::NotFound(format!("unknown source {}", r.source)))?;
    let (from, to) = range_us(&db, &r).await?;
    let bucket = bucket_us(from, to, rate, r.points.unwrap_or(2000));
    Ok(Json(db.samples(&r.source, from, to, bucket).await?))
}

async fn scores(State(db): State<Arc<Db>>, Query(r): Query<Range>) -> Result<Vec<Score>> {
    db.rate_hz(&r.source)
        .await?
        .ok_or_else(|| ApiError::NotFound(format!("unknown source {}", r.source)))?;
    let (from, to) = range_us(&db, &r).await?;
    Ok(Json(
        db.scores(&r.source, from, to, r.model.as_deref()).await?,
    ))
}

async fn latest(State(db): State<Arc<Db>>) -> Result<Vec<Latest>> {
    Ok(Json(db.latest().await?))
}

async fn events(State(db): State<Arc<Db>>) -> Result<Vec<Event>> {
    Ok(Json(db.events().await?))
}

#[derive(Deserialize)]
pub struct StatusQuery {
    lang: Option<String>,
}

async fn status(
    State(db): State<Arc<Db>>,
    Extension(profile): Extension<status::Profile>,
    Query(q): Query<StatusQuery>,
    headers: HeaderMap,
) -> std::result::Result<Html<String>, ApiError> {
    let (sources, latest) = (db.sources().await?, db.latest().await?);
    let now_us = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |d| d.as_micros() as i64);
    let mut cards = status::cards(&sources, &latest, now_us);
    for c in &mut cards {
        let models: Vec<String> = status::considered(&latest, &c.source.id)
            .iter()
            .map(|l| l.score.model.clone())
            .collect();
        if !models.is_empty() {
            c.last_alert = db.last_alert(&c.source.id, &models).await?;
        }
        (c.vrms, c.power) = db.power(&c.source.id).await?;
    }
    let lang = status::Lang::pick(
        q.lang.as_deref(),
        headers
            .get(header::ACCEPT_LANGUAGE)
            .and_then(|v| v.to_str().ok()),
    );
    Ok(Html(status::render(&cards, now_us, lang, profile)))
}

pub fn api(db: Arc<Db>, profile: status::Profile) -> Router {
    Router::new()
        .route("/api/sources", get(sources))
        .route("/api/samples", get(samples))
        .route("/api/scores", get(scores))
        .route("/api/latest", get(latest))
        .route("/api/events", get(events))
        .route("/status", get(status))
        .layer(Extension(profile))
        .with_state(db)
}
