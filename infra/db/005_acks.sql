CREATE TABLE IF NOT EXISTS acks (
    source  text NOT NULL REFERENCES sources (id),
    time    timestamptz NOT NULL DEFAULT now(),
    name    text NOT NULL CHECK (char_length(name) BETWEEN 1 AND 40),
    PRIMARY KEY (source, time)
);
