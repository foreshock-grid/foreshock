#!/bin/sh
set -eu

lag_s=${FORESHOCK_ENGINE_LAG_S:-15}
model=${FORESHOCK_ENGINE_MODEL:-risk}
engine=${FORESHOCK_ENGINE_BIN:-/usr/local/bin/foreshock-engine}

psql -X -q -tA -F ' ' -d foreshock -c "
  SELECT s.id, to_char(((SELECT max(time) FROM samples WHERE source = s.id) - make_interval(secs => $lag_s)) AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"')
  FROM sources s
  WHERE s.kind = 'sensor' AND s.last_seen > now() - interval '2 minutes'" |
while read -r source end; do
  [ -n "$end" ] || continue
  "$engine" --source "$source" --from "$end" --to "$end" --model "$model" || echo "score: $source failed"
done
