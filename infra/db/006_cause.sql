ALTER TABLE sources ADD COLUMN IF NOT EXISTS last_seq bigint;
ALTER TABLE power_events ADD COLUMN IF NOT EXISTS cause text CHECK (cause IN ('power', 'connection'));
