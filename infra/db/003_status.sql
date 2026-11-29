ALTER TABLE sources ADD COLUMN IF NOT EXISTS name text CHECK (char_length(name) BETWEEN 1 AND 40);

CREATE INDEX IF NOT EXISTS scores_alerts ON scores (source, time DESC) WHERE score >= 60;
