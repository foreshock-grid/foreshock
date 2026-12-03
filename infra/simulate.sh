#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

compose=(docker compose -f infra/docker-compose.yml)
psql=("${compose[@]}" exec -T db psql -q -tA -h 127.0.0.1 -v ON_ERROR_STOP=1 -U foreshock -d foreshock)
sensor="${SENSOR:-fs-sim-001}"
speed="${SPEED:-100}"
start="2025-04-28T09:00Z"
end="2025-04-28T10:40Z"
dir="data/raw/energy-charts"
csv="$dir/freq_DE-Freiburg_2025-04-28T0900Z_2025-04-28T1040Z.csv"
region="SIMULATION: virtual sensor replaying Energy-Charts DE-Freiburg"
modes=()
if [[ "${SCENARIO:-}" == "forced-0.63" ]]; then
  modes=(--mode "0.63:0.01:10:1745834580:1745834880")
  region="SIMULATION: Energy-Charts DE-Freiburg replay plus an assumed 0.63 Hz forced oscillation, 10:03-10:08 UTC"
elif [[ "${SCENARIO:-}" == "overvoltage" ]]; then
  modes=(--voltage "253:1745836080:1745836380")
  region="SIMULATION: Energy-Charts DE-Freiburg replay plus an assumed voltage rise from 230 to 253 V, 10:28-10:33 UTC"
fi

echo "simulate: starting the broker and the database"
"${compose[@]}" up -d mqtt db
for _ in $(seq 120); do
  "${psql[@]}" -c "SELECT 1 FROM samples LIMIT 1" >/dev/null 2>&1 && break
  sleep 1
done

if [[ ! -f "$csv" ]]; then
  echo "simulate: downloading Energy-Charts frequency, $start to $end"
  cmake --preset release >/dev/null && cmake --build build --target fetch-energy-charts >/dev/null && build/bin/fetch-energy-charts --region DE-Freiburg --start "$start" --end "$end" --out "$dir"
fi

cargo build -q --release -p foreshock-ingest -p foreshock-engine
cmake --preset release >/dev/null && cmake --build build --target sensor-sim >/dev/null

echo "simulate: registering $sensor as a simulation source"
"${psql[@]}" -c "INSERT INTO sources (id, kind, region, lat, lon, rate_hz, licence) VALUES ('$sensor', 'simulation', '$region', 47.99, 7.85, 50, 'simulation; input Energy-Charts CC BY 4.0') ON CONFLICT (id) DO UPDATE SET kind = 'simulation', region = EXCLUDED.region;"
"${psql[@]}" -c "DELETE FROM samples WHERE source = '$sensor'; DELETE FROM scores WHERE source = '$sensor';"

./target/release/foreshock-ingest --client-id "ingest-$sensor" &
ingest=$!
trap 'kill $ingest 2>/dev/null || true' EXIT
sleep 2

echo "simulate: replaying 100 minutes at ${speed}x through MQTT"
build/bin/sensor-sim --csv "$csv" --sensor "$sensor" --speed "$speed" --lat 47.99 --lon 7.85 "${modes[@]}"

last=-1
while true; do
  sleep 3
  n=$("${psql[@]}" -c "SELECT count(*) FROM samples WHERE source = '$sensor'")
  [[ "$n" == "$last" ]] && break
  last=$n
done
kill "$ingest" 2>/dev/null || true
echo "simulate: $n simulated cycles stored for $sensor"

echo "simulate: risk score, 10-minute windows every minute"
./target/release/foreshock-engine --source "$sensor" --from 2025-04-28T09:10Z --to "$end" --step-s 60 --model prony >/dev/null
./target/release/foreshock-engine --source "$sensor" --from 2025-04-28T09:10Z --to "$end" --step-s 60 --model voltage >/dev/null
./target/release/foreshock-engine --source "$sensor" --from 2025-04-28T09:10Z --to "$end" --step-s 60 --model risk
echo "simulate: open the dashboard with infra/demo.sh to see $sensor next to the measured source"
