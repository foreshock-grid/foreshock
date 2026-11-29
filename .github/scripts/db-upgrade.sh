#!/usr/bin/env bash
set -euo pipefail

q() { PGOPTIONS="-c client_min_messages=warning" psql -X -q -v ON_ERROR_STOP=1 "$@"; }

q -f infra/db/001_schema.sql
q -f infra/db/002_compression.sql
ts=$(q -tA -c "SELECT count(*) FROM pg_extension WHERE extname = 'timescaledb'")
if [ "$ts" = 1 ]; then
  q -f infra/site/retention.sql
elif [ -n "${CI:-}" ]; then
  echo "TimescaleDB is missing" >&2
  exit 1
fi

q -c "INSERT INTO sources (id, kind, rate_hz) VALUES ('fs-upgrade', 'sensor', 50) ON CONFLICT DO NOTHING"
q -c "INSERT INTO scores (time, source, model, window_s, score, reason)
      SELECT now() - d * interval '1 day', 'fs-upgrade', 'risk', 600, (d * 7) % 100, 'upgrade test'
      FROM generate_series(1, 80) d ON CONFLICT DO NOTHING"
q -c "INSERT INTO samples (time, source, hz, vrms)
      SELECT now() - m * interval '1 minute', 'fs-upgrade', 50, 230
      FROM generate_series(1, 20000) m ON CONFLICT DO NOTHING"
if [ "$ts" = 1 ]; then
  q -c "SELECT count(compress_chunk(c, true)) AS scores_chunks FROM show_chunks('scores', older_than => interval '30 days') c"
  q -c "SELECT count(compress_chunk(c, true)) AS samples_chunks FROM show_chunks('samples', older_than => interval '7 days') c"
fi

for pass in 1 2; do
  for f in infra/db/*.sql; do
    q -f "$f"
  done
  [ "$ts" != 1 ] || q -f infra/site/retention.sql
done

[ "$(q -tA -c "SELECT count(*) FROM pg_indexes WHERE indexname = 'scores_alerts'")" = 1 ]
alerts=$(q -tA -c "SELECT count(*) FROM scores WHERE source = 'fs-upgrade' AND score >= 60")
[ "$alerts" -gt 0 ]
q -c "INSERT INTO power_events (source, kind, starts, ends, cause)
      VALUES ('fs-upgrade', 'interruption', now() - interval '1 hour', now() - interval '59 minutes', 'power')
      ON CONFLICT DO NOTHING"
echo "schema upgrade over existing data: ok ($alerts alert scores, timescaledb $ts)"
