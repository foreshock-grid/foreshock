use crate::evaluate::Point;
use crate::model::Assessment;
use crate::window::Sample;
use anyhow::{Context, Result};
use tokio_postgres::{Client, NoTls};

const TO_US: &str = "(extract(epoch FROM $1::text::timestamptz) * 1000000)::bigint";

const SAMPLES: &str = "SELECT (extract(epoch FROM time) * 1000000)::bigint, hz, vrms \
     FROM samples \
     WHERE source = $1 \
     AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' \
     AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' \
     ORDER BY time";

const SAMPLES_AFTER: &str = "SELECT (extract(epoch FROM time) * 1000000)::bigint, hz, vrms \
     FROM samples \
     WHERE source = $1 \
     AND time > 'epoch'::timestamptz + $2 * interval '1 microsecond' \
     ORDER BY time";

const LATEST: &str =
    "SELECT (extract(epoch FROM max(time)) * 1000000)::bigint FROM samples WHERE source = $1";

const LIVE_SENSORS: &str = "SELECT id, rate_hz FROM sources \
     WHERE kind = 'sensor' AND rate_hz IS NOT NULL \
     AND last_seen > now() - interval '2 minutes' \
     ORDER BY id";

const UPSERT_SCORE: &str =
    "INSERT INTO scores (time, source, model, window_s, score, reason, modes) \
     VALUES ('epoch'::timestamptz + $1 * interval '1 microsecond', $2, $3, $4, $5, $6, $7) \
     ON CONFLICT (source, model, window_s, time) DO UPDATE SET \
     score = EXCLUDED.score, reason = EXCLUDED.reason, modes = EXCLUDED.modes";

const EVENTS: &str = "SELECT id, label, (extract(epoch FROM starts) * 1000000)::bigint, \
     (extract(epoch FROM ends) * 1000000)::bigint FROM events ORDER BY starts, id";

const EVENT_SCORES: &str = "SELECT source, (extract(epoch FROM time) * 1000000)::bigint, score \
     FROM scores \
     WHERE model = $1 AND window_s = $2 \
     AND time >= 'epoch'::timestamptz + $3 * interval '1 microsecond' \
     AND time <= 'epoch'::timestamptz + $4 * interval '1 microsecond' \
     ORDER BY source, time";

const SAMPLED: &str = "SELECT DISTINCT source FROM samples \
     WHERE time >= 'epoch'::timestamptz + $1 * interval '1 microsecond' \
     AND time <= 'epoch'::timestamptz + $2 * interval '1 microsecond' \
     ORDER BY source";

pub struct Event {
    pub id: String,
    pub label: String,
    pub starts_us: i64,
    pub ends_us: i64,
}

pub struct Store {
    client: Client,
}

impl Store {
    pub async fn connect(url: &str) -> Result<Self> {
        let (client, connection) = tokio_postgres::connect(url, NoTls)
            .await
            .context("cannot connect to the database")?;
        tokio::spawn(async move {
            if let Err(e) = connection.await {
                eprintln!("database connection closed: {e}");
            }
        });
        Ok(Self { client })
    }

    pub async fn to_us(&self, time: &str) -> Result<i64> {
        let row = self
            .client
            .query_one(&format!("SELECT {TO_US}"), &[&time])
            .await
            .with_context(|| format!("not a time: {time}"))?;
        Ok(row.get(0))
    }

    pub async fn rate_hz(&self, source: &str) -> Result<f64> {
        let row = self
            .client
            .query_opt("SELECT rate_hz FROM sources WHERE id = $1", &[&source])
            .await?
            .with_context(|| format!("unknown source {source}"))?;
        let rate: Option<f32> = row.get(0);
        rate.map(f64::from)
            .with_context(|| format!("source {source} has no rate_hz"))
    }

    pub async fn samples(&self, source: &str, from_us: i64, to_us: i64) -> Result<Vec<Sample>> {
        let rows = self
            .client
            .query(SAMPLES, &[&source, &(from_us as f64), &(to_us as f64)])
            .await?;
        Ok(rows
            .iter()
            .map(|r| Sample {
                t_us: r.get(0),
                hz: r.get(1),
                vrms: r.get(2),
            })
            .collect())
    }

    pub async fn samples_after(&self, source: &str, after_us: i64) -> Result<Vec<Sample>> {
        let rows = self
            .client
            .query(SAMPLES_AFTER, &[&source, &(after_us as f64)])
            .await?;
        Ok(rows
            .iter()
            .map(|r| Sample {
                t_us: r.get(0),
                hz: r.get(1),
                vrms: r.get(2),
            })
            .collect())
    }

    pub async fn latest_us(&self, source: &str) -> Result<Option<i64>> {
        Ok(self.client.query_one(LATEST, &[&source]).await?.get(0))
    }

    pub async fn live_sensors(&self) -> Result<Vec<(String, f64)>> {
        let rows = self.client.query(LIVE_SENSORS, &[]).await?;
        Ok(rows
            .iter()
            .map(|r| (r.get(0), f64::from(r.get::<_, f32>(1))))
            .collect())
    }

    pub async fn events(&self) -> Result<Vec<Event>> {
        let rows = self.client.query(EVENTS, &[]).await?;
        Ok(rows
            .iter()
            .map(|r| Event {
                id: r.get(0),
                label: r.get(1),
                starts_us: r.get(2),
                ends_us: r.get(3),
            })
            .collect())
    }

    pub async fn sampled_sources(&self, from_us: i64, to_us: i64) -> Result<Vec<String>> {
        let rows = self
            .client
            .query(SAMPLED, &[&(from_us as f64), &(to_us as f64)])
            .await?;
        Ok(rows.iter().map(|r| r.get(0)).collect())
    }

    pub async fn event_scores(
        &self,
        model: &str,
        window_s: u32,
        from_us: i64,
        to_us: i64,
    ) -> Result<Vec<(String, Point)>> {
        let window_s = i32::try_from(window_s)?;
        let rows = self
            .client
            .query(
                EVENT_SCORES,
                &[&model, &window_s, &(from_us as f64), &(to_us as f64)],
            )
            .await?;
        Ok(rows
            .iter()
            .map(|r| {
                (
                    r.get(0),
                    Point {
                        t_us: r.get(1),
                        score: r.get(2),
                    },
                )
            })
            .collect())
    }

    pub async fn write_score(
        &self,
        source: &str,
        model: &str,
        window_s: u32,
        end_us: i64,
        a: &Assessment,
    ) -> Result<()> {
        let modes = serde_json::to_value(&a.modes)?;
        let window_s = i32::try_from(window_s)?;
        self.client
            .execute(
                UPSERT_SCORE,
                &[
                    &(end_us as f64),
                    &source,
                    &model,
                    &window_s,
                    &a.score,
                    &a.reason,
                    &modes,
                ],
            )
            .await?;
        Ok(())
    }
}
