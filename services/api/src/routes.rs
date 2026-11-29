use crate::db::{bucket_us, Db, Event, Latest, Score, Series, Source};
use crate::status;
use axum::extract::{Query, State};
use axum::http::{header, HeaderMap, StatusCode};
use axum::response::{Html, IntoResponse, Redirect, Response};
use axum::routing::get;
use axum::{Extension, Form};
use axum::{Json, Router};
use serde::Deserialize;
use std::sync::Arc;

pub enum ApiError {
    BadRequest(String),
    NotFound(String),
    Forbidden(String),
    Internal(anyhow::Error),
}

impl IntoResponse for ApiError {
    fn into_response(self) -> Response {
        match self {
            ApiError::BadRequest(m) => (StatusCode::BAD_REQUEST, m).into_response(),
            ApiError::NotFound(m) => (StatusCode::NOT_FOUND, m).into_response(),
            ApiError::Forbidden(m) => (StatusCode::FORBIDDEN, m).into_response(),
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

pub fn now_us() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |d| d.as_micros() as i64)
}

pub async fn fill(
    db: &Db,
    profile: status::Profile,
    latest: &[Latest],
    cards: &mut [status::Card<'_>],
) -> anyhow::Result<()> {
    for c in cards {
        let models: Vec<String> = status::considered(latest, &c.source.id)
            .iter()
            .map(|l| l.score.model.clone())
            .collect();
        if !models.is_empty() {
            c.last_alert = db.last_alert(&c.source.id, &models).await?;
        }
        (c.vrms, c.power) = db.power(&c.source.id).await?;
        if profile == status::Profile::Business && c.state == status::State::Alert {
            let alerting: Vec<String> = status::considered(latest, &c.source.id)
                .iter()
                .filter(|l| l.score.score >= status::ALERT_AT)
                .map(|l| l.score.model.clone())
                .collect();
            c.ack = db.last_ack(&c.source.id, &alerting).await?;
        }
    }
    Ok(())
}

async fn status(
    State(db): State<Arc<Db>>,
    Extension(profile): Extension<status::Profile>,
    Query(q): Query<StatusQuery>,
    headers: HeaderMap,
) -> std::result::Result<Html<String>, ApiError> {
    let (sources, latest) = (db.sources().await?, db.latest().await?);
    let now_us = now_us();
    let mut cards = status::cards(&sources, &latest, now_us);
    fill(&db, profile, &latest, &mut cards).await?;
    let lang = status::Lang::pick(
        q.lang.as_deref(),
        headers
            .get(header::ACCEPT_LANGUAGE)
            .and_then(|v| v.to_str().ok()),
    );
    Ok(Html(status::render(&cards, now_us, lang, profile)))
}

#[derive(Deserialize)]
pub struct AckForm {
    source: String,
    name: String,
    lang: Option<String>,
}

async fn ack(
    State(db): State<Arc<Db>>,
    Extension(profile): Extension<status::Profile>,
    headers: HeaderMap,
    Form(f): Form<AckForm>,
) -> std::result::Result<Response, ApiError> {
    if profile != status::Profile::Business {
        return Err(ApiError::NotFound(
            "acknowledgement is off in the home profile".into(),
        ));
    }
    let site = headers.get("sec-fetch-site").and_then(|v| v.to_str().ok());
    if site == Some("cross-site") {
        return Err(ApiError::Forbidden("cross-site request".into()));
    }
    let name = f.name.trim();
    if name.is_empty() || name.chars().count() > 40 {
        return Err(ApiError::BadRequest(
            "name must be 1 to 40 characters".into(),
        ));
    }
    if !db.add_ack(&f.source, name).await? {
        return Err(ApiError::NotFound(format!("unknown source {}", f.source)));
    }
    let to = match f.lang.as_deref() {
        Some("pt") => "/status?lang=pt",
        Some("en") => "/status?lang=en",
        _ => "/status",
    };
    Ok(Redirect::to(to).into_response())
}

#[derive(Deserialize)]
pub struct AckQuery {
    source: String,
    lang: Option<String>,
}

async fn ack_form(
    State(db): State<Arc<Db>>,
    Extension(profile): Extension<status::Profile>,
    Query(q): Query<AckQuery>,
    headers: HeaderMap,
) -> std::result::Result<Html<String>, ApiError> {
    if profile != status::Profile::Business {
        return Err(ApiError::NotFound(
            "acknowledgement is off in the home profile".into(),
        ));
    }
    let sources = db.sources().await?;
    let source = sources
        .iter()
        .find(|s| s.id == q.source)
        .ok_or_else(|| ApiError::NotFound(format!("unknown source {}", q.source)))?;
    let lang = status::Lang::pick(
        q.lang.as_deref(),
        headers
            .get(header::ACCEPT_LANGUAGE)
            .and_then(|v| v.to_str().ok()),
    );
    Ok(Html(status::ack_page(source, lang)))
}

pub fn api(db: Arc<Db>, profile: status::Profile) -> Router {
    Router::new()
        .route("/api/sources", get(sources))
        .route("/api/samples", get(samples))
        .route("/api/scores", get(scores))
        .route("/api/latest", get(latest))
        .route("/api/events", get(events))
        .route("/status", get(status))
        .route("/status/ack", get(ack_form).post(ack))
        .layer(Extension(profile))
        .with_state(db)
}
