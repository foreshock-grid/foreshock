#!/usr/bin/env bash
set -euo pipefail

repo=$(cd "$(dirname "$0")/../.." && pwd)
cd "$repo"

target=${1:-}
if [ -n "$target" ]; then
  bin="target/$target/release"
  arch=${target%%-*}
  if [ "$target" = aarch64-unknown-linux-gnu ]; then
    export CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER=${CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER:-aarch64-linux-gnu-gcc}
    export CC_aarch64_unknown_linux_gnu=${CC_aarch64_unknown_linux_gnu:-aarch64-linux-gnu-gcc}
  fi
  cargo build --release --target "$target" -p foreshock-ingest -p foreshock-engine -p foreshock-api
else
  bin="target/release"
  arch=$(uname -m)
  cargo build --release -p foreshock-ingest -p foreshock-engine -p foreshock-api
fi
(cd apps/dashboard && npm ci && npm run build)

out="target/foreshock-site-$arch.tar.gz"
tar -czf "$out" --transform "s,^$bin/,target/release/," --transform 's,^,foreshock-site/,' \
  "$bin/foreshock-ingest" "$bin/foreshock-engine" "$bin/foreshock-api" \
  apps/dashboard/dist infra/db infra/site
echo "bundle: $out ($(du -h "$out" | cut -f1)); on the site box: tar -xzf $(basename "$out") && sudo foreshock-site/infra/site/install.sh SENSOR_ID"
