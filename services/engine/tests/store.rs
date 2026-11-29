use foreshock_engine::model::{Assessment, Mode};
use foreshock_engine::store::Store;
use tokio_postgres::NoTls;

#[tokio::test]
#[ignore = "needs a database with infra/db/001_schema.sql: set FORESHOCK_TEST_DB"]
async fn reads_samples_and_replaces_scores() {
    let url = std::env::var("FORESHOCK_TEST_DB").expect("FORESHOCK_TEST_DB");
    let (check, conn) = tokio_postgres::connect(&url, NoTls).await.unwrap();
    tokio::spawn(conn);
    check
        .batch_execute(
            "DELETE FROM scores WHERE source = 'test:engine'; \
             DELETE FROM samples WHERE source = 'test:engine'; \
             DELETE FROM sources WHERE id = 'test:engine'; \
             INSERT INTO sources (id, kind, rate_hz) VALUES ('test:engine', 'simulation', 1); \
             INSERT INTO samples (time, source, hz) SELECT to_timestamp(1000 + s), 'test:engine', \
             CASE WHEN s = 2 THEN NULL ELSE 50 + s / 1000.0 END FROM generate_series(0, 9) s",
        )
        .await
        .unwrap();

    let store = Store::connect(&url).await.unwrap();
    assert_eq!(store.rate_hz("test:engine").await.unwrap(), 1.0);
    assert!(store.rate_hz("test:none").await.is_err());
    assert_eq!(
        store.to_us("1970-01-01T00:16:41Z").await.unwrap(),
        1_001_000_000
    );

    let s = store
        .samples("test:engine", 1_001_000_000, 1_003_000_000)
        .await
        .unwrap();
    assert_eq!(s.len(), 3);
    assert_eq!(s[0].t_us, 1_001_000_000);
    assert_eq!(s[0].hz, Some(50.001));
    assert_eq!(s[1].hz, None);
    assert_eq!(s[2].vrms, None);
    assert_eq!(
        store.latest_us("test:engine").await.unwrap(),
        Some(1_009_000_000)
    );
    assert_eq!(store.latest_us("test:none").await.unwrap(), None);
    let after = store
        .samples_after("test:engine", 1_007_000_000)
        .await
        .unwrap();
    assert_eq!(after.len(), 2);
    assert_eq!(after[0].t_us, 1_008_000_000);

    let mut a = Assessment {
        score: 12.5,
        reason: "first".into(),
        modes: vec![Mode {
            hz: 0.2,
            damping: 0.03,
            amplitude: 0.01,
        }],
    };
    store
        .write_score("test:engine", "test", 600, 1_009_000_000, &a)
        .await
        .unwrap();
    a.score = 80.0;
    a.reason = "second".into();
    store
        .write_score("test:engine", "test", 600, 1_009_000_000, &a)
        .await
        .unwrap();

    let rows = check
        .query(
            "SELECT score, reason, modes->0->>'damping', extract(epoch FROM time)::bigint \
             FROM scores WHERE source = 'test:engine'",
            &[],
        )
        .await
        .unwrap();
    assert_eq!(rows.len(), 1);
    assert_eq!(rows[0].get::<_, f32>(0), 80.0);
    assert_eq!(rows[0].get::<_, &str>(1), "second");
    assert_eq!(rows[0].get::<_, &str>(2), "0.03");
    assert_eq!(rows[0].get::<_, i64>(3), 1009);

    check
        .batch_execute(
            "DELETE FROM events WHERE id = 'test:engine'; \
             INSERT INTO events VALUES ('test:engine', 'normal', to_timestamp(1005), \
             to_timestamp(1009), 'test', 'test')",
        )
        .await
        .unwrap();
    let events = store.events().await.unwrap();
    let e = events.iter().find(|e| e.id == "test:engine").unwrap();
    assert_eq!(
        (e.label.as_str(), e.starts_us, e.ends_us),
        ("normal", 1_005_000_000, 1_009_000_000)
    );
    let hits = store
        .event_scores("test", 600, e.starts_us, e.ends_us)
        .await
        .unwrap();
    assert_eq!(hits.len(), 1);
    assert_eq!(hits[0].0, "test:engine");
    assert_eq!((hits[0].1.t_us, hits[0].1.score), (1_009_000_000, 80.0));
    assert!(store
        .event_scores("test", 300, e.starts_us, e.ends_us)
        .await
        .unwrap()
        .is_empty());
    assert!(store
        .sampled_sources(e.starts_us, e.ends_us)
        .await
        .unwrap()
        .contains(&"test:engine".to_owned()));

    check
        .batch_execute(
            "DELETE FROM events WHERE id = 'test:engine'; \
             DELETE FROM scores WHERE source = 'test:engine'; \
             DELETE FROM samples WHERE source = 'test:engine'; \
             DELETE FROM sources WHERE id = 'test:engine'",
        )
        .await
        .unwrap();
}
