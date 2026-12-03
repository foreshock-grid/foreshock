#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

compose=(docker compose -f infra/docker-compose.yml)
psql=("${compose[@]}" exec -T db psql -q -tA -h 127.0.0.1 -v ON_ERROR_STOP=1 -U foreshock -d foreshock)
speed="${SPEED:-100}"
start="2025-04-28T09:00Z"
end="2025-04-28T10:40Z"
dir="data/raw/energy-charts"
csv="$dir/freq_DE-Freiburg_2025-04-28T0900Z_2025-04-28T1040Z.csv"
from=1745834580
to=1745834880
sensors=(
  "fs-net-near 37.39 -5.98 10 cycles"
  "fs-net-mid 38.72 -9.14 3 cycles"
  "fs-net-far 47.99 7.85 0 cycles"
  "fs-net-near-1s 37.39 -5.98 10 per-second"
)

echo "simulate-network: SIMULATION of four virtual sensors; positions are illustrative and the local mode amplitudes are assumptions"
"${compose[@]}" up -d mqtt db
for _ in $(seq 120); do
  "${psql[@]}" -c "SELECT 1 FROM samples LIMIT 1" >/dev/null 2>&1 && break
  sleep 1
done
if [[ ! -f "$csv" ]]; then
  cmake --preset release >/dev/null && cmake --build build --target fetch-energy-charts >/dev/null && build/bin/fetch-energy-charts --region DE-Freiburg --start "$start" --end "$end" --out "$dir"
fi
cargo build -q --release -p foreshock-ingest -p foreshock-engine
cmake --preset release >/dev/null && cmake --build build --target sensor-sim >/dev/null

./target/release/foreshock-ingest --client-id ingest-fs-net &
ingest=$!
trap 'kill $ingest 2>/dev/null || true' EXIT
sleep 2

for row in "${sensors[@]}"; do
  read -r id lat lon mhz output <<<"$row"
  rate=50
  extra=()
  if [[ "$output" == "per-second" ]]; then
    rate=1
    extra=(--per-second)
  fi
  region="SIMULATION: virtual sensor, illustrative position; Energy-Charts DE-Freiburg replay plus an assumed local 0.63 Hz oscillation of $mhz mHz, 10:03-10:08 UTC; $output"
  "${psql[@]}" -c "INSERT INTO sources (id, kind, region, lat, lon, rate_hz, licence) VALUES ('$id', 'simulation', '$region', $lat, $lon, $rate, 'simulation; input Energy-Charts CC BY 4.0') ON CONFLICT (id) DO UPDATE SET kind = 'simulation', region = EXCLUDED.region, lat = EXCLUDED.lat, lon = EXCLUDED.lon, rate_hz = EXCLUDED.rate_hz;"
  "${psql[@]}" -c "DELETE FROM samples WHERE source = '$id'; DELETE FROM scores WHERE source = '$id';"
  modes=()
  if [[ "$mhz" != "0" ]]; then
    modes=(--mode "0.63:0.01:$mhz:$from:$to")
  fi
  build/bin/sensor-sim --csv "$csv" --sensor "$id" --speed "$speed" --lat="$lat" --lon="$lon" --seed 7 "${modes[@]}" "${extra[@]}"
done

last=-1
while true; do
  sleep 3
  n=$("${psql[@]}" -c "SELECT count(*) FROM samples WHERE source LIKE 'fs-net-%'")
  [[ "$n" == "$last" ]] && break
  last=$n
done
kill "$ingest" 2>/dev/null || true

for row in "${sensors[@]}"; do
  read -r id _ <<<"$row"
  ./target/release/foreshock-engine --source "$id" --from 2025-04-28T09:10Z --to "$end" --step-s 60 --model risk >/dev/null
done

echo "simulate-network: first risk alert (60) and strongest mode in the window ending 10:08 UTC"
"${psql[@]}" -F ' | ' -c "
SELECT s.source,
       to_char(min(s.time) FILTER (WHERE s.score >= 60) AT TIME ZONE 'UTC', 'HH24:MI') AS first_alert,
       round(max(s.score) FILTER (WHERE s.time < '2025-04-28 10:00Z')::numeric, 1) AS max_before_10,
       (SELECT round((m.modes->0->>'hz')::numeric, 3) || ' Hz, ' || round(100 * (m.modes->0->>'damping')::numeric, 1) || ' %, '
               || round(1000 * (m.modes->0->>'amplitude')::numeric, 1) || ' mHz'
          FROM scores m WHERE m.source = s.source AND m.model = 'risk' AND m.time = '2025-04-28 10:08Z') AS mode_at_1008
  FROM scores s
 WHERE s.source LIKE 'fs-net-%' AND s.model = 'risk'
 GROUP BY s.source ORDER BY s.source;"
