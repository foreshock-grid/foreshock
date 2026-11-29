CREATE TABLE IF NOT EXISTS power_events (
    source  text NOT NULL REFERENCES sources (id),
    kind    text NOT NULL CHECK (kind IN ('interruption', 'voltage')),
    starts  timestamptz NOT NULL,
    ends    timestamptz NOT NULL CHECK (ends > starts),
    value   real,
    PRIMARY KEY (source, kind, starts)
);
