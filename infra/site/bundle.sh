#!/usr/bin/env bash
set -euo pipefail

repo=$(cd "$(dirname "$0")/../.." && pwd)
cd "$repo"

cargo build --release -p foreshock-ingest -p foreshock-engine -p foreshock-api
(cd apps/dashboard && npm ci && npm run build)

out="target/foreshock-site-$(uname -m).tar.gz"
tar -czf "$out" --transform 's,^,foreshock-site/,' \
  target/release/foreshock-ingest target/release/foreshock-engine target/release/foreshock-api \
  apps/dashboard/dist infra/db infra/site
echo "bundle: $out ($(du -h "$out" | cut -f1)); on the site box: tar -xzf $(basename "$out") && sudo foreshock-site/infra/site/install.sh SENSOR_ID"
