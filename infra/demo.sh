#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

compose=(docker compose -f infra/docker-compose.yml)
source_id="energy-charts:DE-Freiburg"
start="2025-04-28T09:00Z"
end="2025-04-28T10:40Z"
dir="data/raw/energy-charts"
csv="$dir/freq_DE-Freiburg_2025-04-28T0900Z_2025-04-28T1040Z.csv"

echo "demo: starting the database"
"${compose[@]}" up -d db
wait_for() {
  for _ in $(seq 120); do
    "$@" >/dev/null 2>&1 && return 0
    sleep 1
  done
  echo "demo: the database is not ready after 120 s; see: ${compose[*]} logs db" >&2
  exit 1
}
wait_for "${compose[@]}" exec -T db pg_isready -q -h 127.0.0.1 -U foreshock -d foreshock
wait_for "${compose[@]}" exec -T db psql -q -h 127.0.0.1 -U foreshock -d foreshock -c "SELECT 1 FROM samples LIMIT 1"

if [[ ! -f "$csv" ]]; then
  echo "demo: downloading Energy-Charts frequency, $start to $end"
  cmake --preset release >/dev/null && cmake --build build --target fetch-energy-charts >/dev/null && build/bin/fetch-energy-charts --region DE-Freiburg --start "$start" --end "$end" --out "$dir"
fi

echo "demo: loading $source_id"
{
  echo "INSERT INTO sources (id, kind, region, lat, lon, rate_hz, licence) VALUES ('$source_id', 'energy-charts', 'DE-Freiburg', 47.99, 7.85, 1, 'CC BY 4.0') ON CONFLICT (id) DO UPDATE SET lat = coalesce(sources.lat, EXCLUDED.lat), lon = coalesce(sources.lon, EXCLUDED.lon);"
  echo "CREATE TEMP TABLE load (s bigint, hz float8);"
  echo "COPY load FROM STDIN WITH (FORMAT csv, HEADER true);"
  cat "$csv"
  echo '\.'
  echo "INSERT INTO samples (time, source, hz) SELECT to_timestamp(s), '$source_id', hz FROM load ON CONFLICT DO NOTHING;"
} | "${compose[@]}" exec -T db psql -q -h 127.0.0.1 -v ON_ERROR_STOP=1 -U foreshock -d foreshock

echo "demo: scoring 10-minute windows every 5 minutes"
cmake --preset release >/dev/null && cmake --build build --target foreshock-engine >/dev/null && build/bin/foreshock-engine --source "$source_id" --from 2025-04-28T09:40Z --to "$end" --step-s 300

echo "demo: building the dashboard"
(cd apps/dashboard && { [[ -d node_modules ]] || npm ci --silent; } && npm run -s build >/dev/null)

echo "demo: open http://127.0.0.1:8080 and press Ctrl+C to stop"
cmake --build build --target foreshock-api >/dev/null
exec build/bin/foreshock-api --dashboard apps/dashboard/dist
