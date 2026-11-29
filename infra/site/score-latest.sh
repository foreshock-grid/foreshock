#!/usr/bin/env bash
set -euo pipefail

source_id=${1:?usage: score-latest.sh SOURCE}
lag_s=${FORESHOCK_ENGINE_LAG_S:-15}
model=${FORESHOCK_ENGINE_MODEL:-risk}
engine=${FORESHOCK_ENGINE_BIN:-/usr/local/bin/foreshock-engine}
end=$(date -u -d "-${lag_s} seconds" +%Y-%m-%dT%H:%M:%SZ)

exec "$engine" --source "$source_id" --from "$end" --to "$end" --model "$model"
