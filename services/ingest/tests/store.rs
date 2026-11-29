use foreshock_ingest::message::{Cycles, Status};
use foreshock_ingest::power::{Cause, Kind, PowerEvent};
use foreshock_ingest::store::Store;
use tokio_postgres::NoTls;

#[tokio::test]
#[ignore = "needs a database with infra/db/*.sql: set FORESHOCK_TEST_DB"]
async fn cycles_and_status_are_stored_once() {
    let url = std::env::var("FORESHOCK_TEST_DB").expect("FORESHOCK_TEST_DB");
    let (check, conn) = tokio_postgres::connect(&url, NoTls).await.unwrap();
    tokio::spawn(conn);
    check
        .batch_execute(
            "DELETE FROM power_events WHERE source = 'test-001'; \
             DELETE FROM samples WHERE source = 'test-001'; \
             DELETE FROM sources WHERE id = 'test-001'",
        )
        .await
        .unwrap();

    let mut store = Store::connect(&url).await.unwrap();
    let c = Cycles::parse(
        br#"{"seq":1,"t_us":[1745836380000000,1745836380020001],"hz":[49.98,50.02],"vrms":[231.5,231.0],"q":[0,2]}"#,
    )
    .unwrap();
    let cut = [PowerEvent {
        kind: Kind::Interruption,
        starts_us: 1745836300000000,
        ends_us: 1745836380000000,
        value: None,
        cause: Some(Cause::Power),
    }];
    assert_eq!(store.last_sample_us("test-001").await.unwrap(), None);
    assert_eq!(store.last_seq("test-001").await.unwrap(), None);
    assert_eq!(
        store
            .write_cycles("test-001", &c, &cut, Some(1))
            .await
            .unwrap(),
        2
    );
    assert_eq!(
        store
            .write_cycles("test-001", &c, &cut, None)
            .await
            .unwrap(),
        0
    );
    assert_eq!(store.last_seq("test-001").await.unwrap(), Some(1));
    assert_eq!(
        store.last_sample_us("test-001").await.unwrap(),
        Some(1745836380020001)
    );
    let cuts: i64 = check
        .query_one(
            "SELECT count(*) FROM power_events WHERE source = 'test-001' AND kind = 'interruption' AND cause = 'power'",
            &[],
        )
        .await
        .unwrap()
        .get(0);
    assert_eq!(cuts, 1);
    store
        .write_status(
            "test-001",
            &Status::parse(br#"{"fw":"0.1.0","lat":38.75,"lon":-9.15}"#).unwrap(),
        )
        .await
        .unwrap();
    store
        .write_status("test-001", &Status::parse(br#"{"fw":"0.1.1"}"#).unwrap())
        .await
        .unwrap();

    let rows = check
        .query(
            "SELECT (extract(epoch FROM time) * 1000000)::bigint, hz, vrms, quality \
             FROM samples WHERE source = 'test-001' ORDER BY time",
            &[],
        )
        .await
        .unwrap();
    let got: Vec<(i64, f64, f32, i16)> = rows
        .iter()
        .map(|r| (r.get(0), r.get(1), r.get(2), r.get(3)))
        .collect();
    assert_eq!(
        got,
        vec![
            (1745836380000000, 49.98, 231.5, 0),
            (1745836380020001, 50.02, 231.0, 2)
        ]
    );

    let s = check
        .query_one(
            "SELECT kind, rate_hz, lat, lon, firmware FROM sources WHERE id = 'test-001'",
            &[],
        )
        .await
        .unwrap();
    assert_eq!(s.get::<_, &str>(0), "sensor");
    assert_eq!(s.get::<_, f32>(1), 50.0);
    assert_eq!(s.get::<_, Option<f64>>(2), Some(38.75));
    assert_eq!(s.get::<_, Option<f64>>(3), Some(-9.15));
    assert_eq!(s.get::<_, &str>(4), "0.1.1");
}
