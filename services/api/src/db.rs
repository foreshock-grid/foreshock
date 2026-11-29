use anyhow::{Context, Result};
use serde::Serialize;
use std::sync::Arc;
use tokio::sync::RwLock;
use tokio_postgres::{Client, NoTls};

pub const MAX_POINTS: u32 = 10_000;

const TO_US: &str = "SELECT (extract(epoch FROM $1::text::timestamptz) * 1000000)::bigint";

const SOURCES: &str = "SELECT id, kind, region, lat, lon, rate_hz, licence, \
     (extract(epoch FROM last_seen) * 1000000)::bigint, name FROM sources ORDER BY id";

const LAST_ALERT: &str = "SELECT (extract(epoch FROM time) * 1000000)::bigint, score FROM scores \
     WHERE source = $1 AND model = ANY($2) AND score >= 60 AND time > now() - interval '30 days' \
     ORDER BY time DESC LIMIT 1";

const LAST_ACK: &str = "SELECT name, (extract(epoch FROM time) * 1000000)::bigint FROM acks \
     WHERE source = $1 AND time > COALESCE((SELECT max(time) FROM scores \
     WHERE source = $1 AND model = ANY($2) AND score < 60 AND time > now() - interval '30 days'), '-infinity') \
     ORDER BY time DESC LIMIT 1";

const ADD_ACK: &str = "INSERT INTO acks (source, name) SELECT id, $2 FROM sources WHERE id = $1";

const LAST_POWER: &str = "SELECT DISTINCT ON (kind) kind, \
     (extract(epoch FROM starts) * 1000000)::bigint, (extract(epoch FROM ends) * 1000000)::bigint, value, cause \
     FROM power_events WHERE source = $1 AND ends > now() - interval '30 days' \
     ORDER BY kind, starts DESC";

const LAST_VRMS: &str = "SELECT vrms FROM samples \
     WHERE source = $1 AND time > now() - interval '2 minutes' AND vrms IS NOT NULL \
     ORDER BY time DESC LIMIT 1";

const SAMPLES: &str =
    "SELECT (floor((extract(epoch FROM time) * 1000000)::float8 / $4) * $4)::bigint AS b, \
     avg(hz), avg(vrms)::float8 \
     FROM samples \
     WHERE source = $1 \
     AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' \
     AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' \
     GROUP BY b ORDER BY b";

const SAMPLES_1S: &str =
    "SELECT (floor((extract(epoch FROM time) * 1000000)::float8 / $4) * $4)::bigint AS b, \
     sum(hz * n_hz) / nullif(sum(n_hz), 0), sum(vrms * n_vrms) / nullif(sum(n_vrms), 0) \
     FROM samples_1s \
     WHERE source = $1 \
     AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' \
     AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' \
     GROUP BY b ORDER BY b";

const HAS_1S: &str = "SELECT to_regclass('samples_1s') IS NOT NULL";

const SCORES: &str =
    "SELECT (extract(epoch FROM time) * 1000000)::bigint, model, window_s, score, reason, modes \
     FROM scores \
     WHERE source = $1 \
     AND time >= 'epoch'::timestamptz + $2 * interval '1 microsecond' \
     AND time <= 'epoch'::timestamptz + $3 * interval '1 microsecond' \
     AND ($4::text IS NULL OR model = $4) \
     ORDER BY model, window_s, time";

const NEWEST: &str = "SELECT src.id, (extract(epoch FROM newest.time) * 1000000)::bigint \
     FROM sources src CROSS JOIN LATERAL \
     (SELECT time FROM scores WHERE source = src.id ORDER BY time DESC LIMIT 1) newest \
     ORDER BY src.id";

const LATEST: &str = "SELECT DISTINCT ON (model, window_s) \
     (extract(epoch FROM time) * 1000000)::bigint, model, window_s, score, reason, modes \
     FROM scores \
     WHERE source = $1 \
     AND time > 'epoch'::timestamptz + $2 * interval '1 microsecond' - interval '1 day' \
     ORDER BY model, window_s, time DESC";

const EVENTS: &str = "SELECT id, label, (extract(epoch FROM starts) * 1000000)::bigint, \
     (extract(epoch FROM ends) * 1000000)::bigint, description, reference \
     FROM events ORDER BY starts";

#[derive(Debug, Serialize, PartialEq)]
pub struct Source {
    pub id: String,
    pub name: Option<String>,
    pub kind: String,
    pub region: Option<String>,
    pub lat: Option<f64>,
    pub lon: Option<f64>,
    pub rate_hz: Option<f32>,
    pub licence: Option<String>,
    pub last_seen_us: Option<i64>,
}

#[derive(Debug, Serialize, PartialEq)]
pub struct Series {
    pub bucket_us: i64,
    pub t_us: Vec<i64>,
    pub hz: Vec<Option<f64>>,
    pub vrms: Vec<Option<f64>>,
}

#[derive(Debug, Serialize, PartialEq)]
pub struct Latest {
    pub source: String,
    #[serde(flatten)]
    pub score: Score,
}

#[derive(Debug, Serialize, PartialEq)]
pub struct Score {
    pub t_us: i64,
    pub model: String,
    pub window_s: i32,
    pub score: f32,
    pub reason: String,
    pub modes: serde_json::Value,
}

#[derive(Debug, PartialEq)]
pub struct Power {
    pub kind: String,
    pub starts_us: i64,
    pub ends_us: i64,
    pub value: Option<f32>,
    pub cause: Option<String>,
}

#[derive(Debug, Serialize, PartialEq)]
pub struct Event {
    pub id: String,
    pub label: String,
    pub starts_us: i64,
    pub ends_us: i64,
    pub description: String,
    pub reference: String,
}

pub struct Db {
    url: String,
    client: RwLock<Arc<Client>>,
}

async fn open(url: &str) -> Result<Client> {
    let (client, connection) = tokio_postgres::connect(url, NoTls)
        .await
        .context("cannot connect to the database")?;
    tokio::spawn(async move {
        if let Err(e) = connection.await {
            eprintln!("database connection closed: {e}");
        }
    });
    Ok(client)
}

impl Db {
    pub async fn connect(url: &str) -> Result<Self> {
        Ok(Self {
            url: url.to_owned(),
            client: RwLock::new(Arc::new(open(url).await?)),
        })
    }

    async fn client(&self) -> Result<Arc<Client>> {
        let current = self.client.read().await.clone();
        if !current.is_closed() {
            return Ok(current);
        }
        let mut slot = self.client.write().await;
        if slot.is_closed() {
            *slot = Arc::new(open(&self.url).await?);
        }
        Ok(slot.clone())
    }

    pub async fn to_us(&self, time: &str) -> Result<Option<i64>> {
        match self.client().await?.query_one(TO_US, &[&time]).await {
            Ok(row) => Ok(Some(row.get(0))),
            Err(e) if e.as_db_error().is_some() => Ok(None),
            Err(e) => Err(e.into()),
        }
    }

    pub async fn sources(&self) -> Result<Vec<Source>> {
        let rows = self.client().await?.query(SOURCES, &[]).await?;
        Ok(rows
            .iter()
            .map(|r| Source {
                id: r.get(0),
                kind: r.get(1),
                region: r.get(2),
                lat: r.get(3),
                lon: r.get(4),
                rate_hz: r.get(5),
                licence: r.get(6),
                last_seen_us: r.get(7),
                name: r.get(8),
            })
            .collect())
    }

    pub async fn rate_hz(&self, source: &str) -> Result<Option<f64>> {
        let row = self
            .client()
            .await?
            .query_opt("SELECT rate_hz FROM sources WHERE id = $1", &[&source])
            .await?;
        Ok(row.map(|r| r.get::<_, Option<f32>>(0).map_or(1.0, f64::from)))
    }

    pub async fn samples(
        &self,
        source: &str,
        from_us: i64,
        to_us: i64,
        bucket_us: i64,
    ) -> Result<Series> {
        let client = self.client().await?;
        let query = if bucket_us % 1_000_000 == 0 && client.query_one(HAS_1S, &[]).await?.get(0) {
            SAMPLES_1S
        } else {
            SAMPLES
        };
        let rows = client
            .query(
                query,
                &[
                    &source,
                    &(from_us as f64),
                    &(to_us as f64),
                    &(bucket_us as f64),
                ],
            )
            .await?;
        Ok(Series {
            bucket_us,
            t_us: rows.iter().map(|r| r.get(0)).collect(),
            hz: rows.iter().map(|r| r.get(1)).collect(),
            vrms: rows.iter().map(|r| r.get(2)).collect(),
        })
    }

    pub async fn scores(
        &self,
        source: &str,
        from_us: i64,
        to_us: i64,
        model: Option<&str>,
    ) -> Result<Vec<Score>> {
        let rows = self
            .client()
            .await?
            .query(
                SCORES,
                &[&source, &(from_us as f64), &(to_us as f64), &model],
            )
            .await?;
        Ok(rows
            .iter()
            .map(|r| Score {
                t_us: r.get(0),
                model: r.get(1),
                window_s: r.get(2),
                score: r.get(3),
                reason: r.get(4),
                modes: r.get(5),
            })
            .collect())
    }

    pub async fn latest(&self) -> Result<Vec<Latest>> {
        let client = self.client().await?;
        let mut out = Vec::new();
        for newest in client.query(NEWEST, &[]).await? {
            let source: String = newest.get(0);
            let t_us: i64 = newest.get(1);
            for r in client.query(LATEST, &[&source, &(t_us as f64)]).await? {
                out.push(Latest {
                    source: source.clone(),
                    score: Score {
                        t_us: r.get(0),
                        model: r.get(1),
                        window_s: r.get(2),
                        score: r.get(3),
                        reason: r.get(4),
                        modes: r.get(5),
                    },
                });
            }
        }
        Ok(out)
    }

    pub async fn last_alert(&self, source: &str, models: &[String]) -> Result<Option<(i64, f32)>> {
        let row = self
            .client()
            .await?
            .query_opt(LAST_ALERT, &[&source, &models])
            .await?;
        Ok(row.map(|r| (r.get(0), r.get(1))))
    }

    pub async fn last_ack(&self, source: &str, models: &[String]) -> Result<Option<(String, i64)>> {
        let row = self
            .client()
            .await?
            .query_opt(LAST_ACK, &[&source, &models])
            .await?;
        Ok(row.map(|r| (r.get(0), r.get(1))))
    }

    pub async fn add_ack(&self, source: &str, name: &str) -> Result<bool> {
        Ok(self
            .client()
            .await?
            .execute(ADD_ACK, &[&source, &name])
            .await?
            == 1)
    }

    pub async fn power(&self, source: &str) -> Result<(Option<f32>, Vec<Power>)> {
        let client = self.client().await?;
        let vrms = client
            .query_opt(LAST_VRMS, &[&source])
            .await?
            .map(|r| r.get(0));
        let rows = client.query(LAST_POWER, &[&source]).await?;
        Ok((
            vrms,
            rows.iter()
                .map(|r| Power {
                    kind: r.get(0),
                    starts_us: r.get(1),
                    ends_us: r.get(2),
                    value: r.get(3),
                    cause: r.get(4),
                })
                .collect(),
        ))
    }

    pub async fn events(&self) -> Result<Vec<Event>> {
        let rows = self.client().await?.query(EVENTS, &[]).await?;
        Ok(rows
            .iter()
            .map(|r| Event {
                id: r.get(0),
                label: r.get(1),
                starts_us: r.get(2),
                ends_us: r.get(3),
                description: r.get(4),
                reference: r.get(5),
            })
            .collect())
    }
}

pub fn bucket_us(from_us: i64, to_us: i64, rate_hz: f64, points: u32) -> i64 {
    let sample = (1e6 / rate_hz).round().max(1.0) as i64;
    let span = (to_us - from_us).max(0);
    let wanted = (span / i64::from(points.clamp(1, MAX_POINTS))).max(1);
    (wanted + sample - 1) / sample * sample
}

#[cfg(test)]
mod tests {
    use super::bucket_us;

    #[test]
    fn buckets_are_whole_samples() {
        assert_eq!(bucket_us(0, 3_600_000_000, 1.0, 4000), 1_000_000);
        assert_eq!(bucket_us(0, 3_600_000_000, 1.0, 1000), 4_000_000);
        assert_eq!(bucket_us(0, 60_000_000, 50.0, 5000), 20_000);
        assert_eq!(bucket_us(0, 60_000_000, 50.0, 1000), 60_000);
        assert_eq!(bucket_us(0, 0, 1.0, 0), 1_000_000);
    }
}
