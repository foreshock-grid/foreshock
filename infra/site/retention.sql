SELECT EXISTS (SELECT 1 FROM pg_extension WHERE extname = 'timescaledb') AS timescale \gset
\if :timescale
CREATE MATERIALIZED VIEW IF NOT EXISTS samples_1s
WITH (timescaledb.continuous, timescaledb.materialized_only = false) AS
SELECT time_bucket(interval '1 second', time) AS time,
       source,
       avg(hz) AS hz,
       count(hz)::int AS n_hz,
       avg(vrms)::float8 AS vrms,
       count(vrms)::int AS n_vrms
FROM samples
GROUP BY time_bucket(interval '1 second', time), source
WITH NO DATA;
SELECT add_continuous_aggregate_policy('samples_1s',
    start_offset => interval '3 days',
    end_offset => interval '1 minute',
    schedule_interval => interval '5 minutes',
    if_not_exists => true) \g /dev/null
SELECT NOT compression_enabled AS compress_1s
FROM timescaledb_information.continuous_aggregates WHERE view_name = 'samples_1s' \gset
\if :compress_1s
ALTER MATERIALIZED VIEW samples_1s SET (timescaledb.compress = true);
\endif
SELECT add_compression_policy('samples_1s', compress_after => interval '7 days', if_not_exists => true) \g /dev/null
SELECT NOT compression_enabled AS compress_scores
FROM timescaledb_information.hypertables WHERE hypertable_name = 'scores' \gset
\if :compress_scores
ALTER TABLE scores SET (
    timescaledb.compress,
    timescaledb.compress_segmentby = 'source, model, window_s',
    timescaledb.compress_orderby = 'time'
);
\endif
SELECT add_compression_policy('scores', compress_after => interval '30 days', if_not_exists => true) \g /dev/null
SELECT add_retention_policy('samples', drop_after => interval '30 days', if_not_exists => true) \g /dev/null
\endif
