#!/usr/bin/env bash
set -euo pipefail

repo=$(cd "$(dirname "$0")/../.." && pwd)
cd "$repo"

[ $# -eq 0 ] || { echo "usage: bundle.sh (builds for this computer's architecture; run it on a computer like the site box)" >&2; exit 1; }
arch=$(uname -m)
cmake -S . -B build/site -G Ninja -DCMAKE_BUILD_TYPE=Release -DFORESHOCK_TESTS=OFF -DFORESHOCK_TOOLS=OFF -DFORESHOCK_WERROR=OFF >/dev/null
cmake --build build/site --target foreshock-ingest foreshock-engine foreshock-api
(cd apps/dashboard && npm ci && npm run build)

out="build/foreshock-site-$arch.tar.gz"
tar -czf "$out" --transform 's,^build/site/bin/,build/bin/,' --transform 's,^,foreshock-site/,' \
  build/site/bin/foreshock-ingest build/site/bin/foreshock-engine build/site/bin/foreshock-api \
  apps/dashboard/dist infra/db infra/site
echo "bundle: $out ($(du -h "$out" | cut -f1)); on the site box: tar -xzf $(basename "$out") && sudo foreshock-site/infra/site/install.sh"
