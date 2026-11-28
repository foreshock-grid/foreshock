CREATE TABLE IF NOT EXISTS sources (
    id         text PRIMARY KEY CHECK (id ~ '^[a-z0-9][A-Za-z0-9:._-]{0,63}$'),
    kind       text NOT NULL CHECK (kind IN ('sensor', 'energy-charts', 'kit', 'neso', 'gridradar', 'simulation')),
    region     text,
    lat        double precision CHECK (lat BETWEEN -90 AND 90),
    lon        double precision CHECK (lon BETWEEN -180 AND 180),
    rate_hz    real CHECK (rate_hz > 0),
    licence    text,
    firmware   text,
    last_seen  timestamptz
);

CREATE TABLE IF NOT EXISTS samples (
    time     timestamptz NOT NULL,
    source   text NOT NULL REFERENCES sources (id),
    hz       double precision,
    vrms     real,
    quality  smallint NOT NULL DEFAULT 0,
    PRIMARY KEY (source, time)
);

CREATE TABLE IF NOT EXISTS scores (
    time      timestamptz NOT NULL,
    source    text NOT NULL REFERENCES sources (id),
    model     text NOT NULL,
    window_s  integer NOT NULL CHECK (window_s > 0),
    score     real NOT NULL CHECK (score BETWEEN 0 AND 100),
    reason    text NOT NULL,
    modes     jsonb NOT NULL DEFAULT '[]',
    PRIMARY KEY (source, model, window_s, time)
);

CREATE TABLE IF NOT EXISTS events (
    id           text PRIMARY KEY,
    label        text NOT NULL CHECK (label IN ('instability', 'normal')),
    starts       timestamptz NOT NULL,
    ends         timestamptz NOT NULL CHECK (ends > starts),
    description  text NOT NULL,
    reference    text NOT NULL
);

DO $$
BEGIN
    IF EXISTS (SELECT 1 FROM pg_available_extensions WHERE name = 'timescaledb') THEN
        CREATE EXTENSION IF NOT EXISTS timescaledb;
        PERFORM create_hypertable('samples', 'time', chunk_time_interval => interval '1 day', if_not_exists => true);
        PERFORM create_hypertable('scores', 'time', chunk_time_interval => interval '7 days', if_not_exists => true);
    END IF;
END
$$;
