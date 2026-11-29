use crate::message::{Cycles, Status};
use crate::power::PowerEvent;
use anyhow::{Context, Result};
use tokio_postgres::{Client, NoTls, Statement};

const TOUCH_SENSOR: &str = "INSERT INTO sources (id, kind, rate_hz, last_seen, last_seq) \
     VALUES ($1, 'sensor', 50, now(), $2) \
     ON CONFLICT (id) DO UPDATE SET last_seen = now(), \
     last_seq = COALESCE(EXCLUDED.last_seq, sources.last_seq)";

const INSERT_CYCLES: &str = "INSERT INTO samples (time, source, hz, vrms, quality) \
     SELECT 'epoch'::timestamptz + u.t * interval '1 microsecond', $1, u.h, u.v, u.q \
     FROM unnest($2::bigint[], $3::float8[], $4::float4[], $5::int2[]) AS u(t, h, v, q) \
     ON CONFLICT DO NOTHING";

const LAST_SAMPLE: &str = "SELECT (extract(epoch FROM time) * 1000000)::bigint FROM samples \
     WHERE source = $1 ORDER BY time DESC LIMIT 1";

const LAST_SEQ: &str = "SELECT last_seq FROM sources WHERE id = $1";

const INSERT_POWER: &str = "INSERT INTO power_events (source, kind, starts, ends, value, cause) \
     VALUES ($1, $2, 'epoch'::timestamptz + $3::bigint * interval '1 microsecond', \
     'epoch'::timestamptz + $4::bigint * interval '1 microsecond', $5::real, $6) ON CONFLICT DO NOTHING";

const UPSERT_STATUS: &str =
    "INSERT INTO sources (id, kind, rate_hz, lat, lon, firmware, last_seen) \
     VALUES ($1, 'sensor', 50, $2, $3, $4, now()) \
     ON CONFLICT (id) DO UPDATE SET \
     lat = COALESCE(EXCLUDED.lat, sources.lat), \
     lon = COALESCE(EXCLUDED.lon, sources.lon), \
     firmware = EXCLUDED.firmware, last_seen = now()";

pub struct Store {
    client: Client,
    touch_sensor: Statement,
    insert_cycles: Statement,
    upsert_status: Statement,
    last_sample: Statement,
    last_seq: Statement,
    insert_power: Statement,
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
        Ok(Self {
            touch_sensor: client.prepare(TOUCH_SENSOR).await?,
            insert_cycles: client.prepare(INSERT_CYCLES).await?,
            upsert_status: client.prepare(UPSERT_STATUS).await?,
            last_sample: client.prepare(LAST_SAMPLE).await?,
            last_seq: client.prepare(LAST_SEQ).await?,
            insert_power: client.prepare(INSERT_POWER).await?,
            client,
        })
    }

    pub async fn last_sample_us(&self, sensor: &str) -> Result<Option<i64>> {
        let row = self.client.query_opt(&self.last_sample, &[&sensor]).await?;
        Ok(row.and_then(|r| r.get(0)))
    }

    pub async fn last_seq(&self, sensor: &str) -> Result<Option<u32>> {
        let row = self.client.query_opt(&self.last_seq, &[&sensor]).await?;
        Ok(row
            .and_then(|r| r.get::<_, Option<i64>>(0))
            .and_then(|s| u32::try_from(s).ok()))
    }

    pub async fn write_cycles(
        &mut self,
        sensor: &str,
        c: &Cycles,
        events: &[PowerEvent],
        last_seq: Option<u32>,
    ) -> Result<u64> {
        let q: Vec<i16> = c.q.iter().map(|&b| i16::from(b)).collect();
        let seq = last_seq.map(i64::from);
        let tx = self.client.transaction().await?;
        tx.execute(&self.touch_sensor, &[&sensor, &seq]).await?;
        let n = tx
            .execute(&self.insert_cycles, &[&sensor, &c.t_us, &c.hz, &c.vrms, &q])
            .await?;
        for e in events {
            tx.execute(
                &self.insert_power,
                &[
                    &sensor,
                    &e.kind.as_str(),
                    &e.starts_us,
                    &e.ends_us,
                    &e.value,
                    &e.cause.map(|c| c.as_str()),
                ],
            )
            .await?;
        }
        tx.commit().await?;
        Ok(n)
    }

    pub async fn write_status(&self, sensor: &str, s: &Status) -> Result<()> {
        self.client
            .execute(&self.upsert_status, &[&sensor, &s.lat, &s.lon, &s.fw])
            .await?;
        Ok(())
    }

    pub fn is_closed(&self) -> bool {
        self.client.is_closed()
    }
}
