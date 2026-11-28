use foreshock_api::db::{bucket_us, Db};
use tokio_postgres::NoTls;

#[tokio::test]
#[ignore = "needs a database with infra/db/001_schema.sql: set FORESHOCK_TEST_DB"]
async fn reads_buckets_scores_and_sources() {
    let url = std::env::var("FORESHOCK_TEST_DB").expect("FORESHOCK_TEST_DB");
    let (setup, conn) = tokio_postgres::connect(&url, NoTls).await.unwrap();
    tokio::spawn(conn);
    setup
        .batch_execute(
            "DELETE FROM scores WHERE source = 'test:api'; \
             DELETE FROM samples WHERE source = 'test:api'; \
             DELETE FROM sources WHERE id = 'test:api'; \
             INSERT INTO sources (id, kind, rate_hz, licence) VALUES ('test:api', 'simulation', 1, 'none'); \
             INSERT INTO samples (time, source, hz) SELECT to_timestamp(1000 + s), 'test:api', \
             CASE WHEN s IN (2, 3) THEN NULL ELSE 50 + s / 100.0 END FROM generate_series(0, 9) s; \
             DELETE FROM samples WHERE source = 'test:api' AND time = to_timestamp(1006) OR source = 'test:api' AND time = to_timestamp(1007); \
             INSERT INTO scores (time, source, model, window_s, score, reason, modes) \
             VALUES (to_timestamp(1005), 'test:api', 'm', 600, 42, 'r', '[]'), \
             (to_timestamp(1005), 'test:api', 'n', 600, 7, 's', '[]')",
        )
        .await
        .unwrap();

    let db = Db::connect(&url).await.unwrap();
    assert_eq!(db.rate_hz("test:api").await.unwrap(), Some(1.0));
    assert_eq!(db.rate_hz("test:none").await.unwrap(), None);
    assert_eq!(
        db.to_us("1970-01-01T00:16:41Z").await.unwrap(),
        Some(1_001_000_000)
    );
    assert_eq!(db.to_us("not a time").await.unwrap(), None);
    let s = db.sources().await.unwrap();
    let me = s.iter().find(|x| x.id == "test:api").unwrap();
    assert_eq!(me.licence.as_deref(), Some("none"));

    let (from, to) = (1_000_000_000, 1_009_000_000);
    let b = bucket_us(from, to, 1.0, 5);
    assert_eq!(b, 2_000_000);
    let series = db.samples("test:api", from, to, b).await.unwrap();
    assert_eq!(
        series.t_us,
        vec![1_000_000_000, 1_002_000_000, 1_004_000_000, 1_008_000_000]
    );
    assert!((series.hz[0].unwrap() - 50.005).abs() < 1e-9);
    assert_eq!(series.hz[1], None);
    assert_eq!(series.vrms, vec![None; 4]);

    let all = db.scores("test:api", from, to, None).await.unwrap();
    assert_eq!(all.len(), 2);
    let m = db.scores("test:api", from, to, Some("m")).await.unwrap();
    assert_eq!(m.len(), 1);
    assert_eq!((m[0].t_us, m[0].score), (1_005_000_000, 42.0));
}
