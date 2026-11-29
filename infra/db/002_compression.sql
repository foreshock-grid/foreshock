DO $$
BEGIN
    IF EXISTS (SELECT 1 FROM pg_extension WHERE extname = 'timescaledb') THEN
        ALTER TABLE samples SET (
            timescaledb.compress,
            timescaledb.compress_segmentby = 'source',
            timescaledb.compress_orderby = 'time'
        );
        PERFORM add_compression_policy('samples', compress_after => interval '7 days', if_not_exists => true);
    END IF;
END
$$;
