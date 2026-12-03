#!/usr/bin/env bash
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
bin_dir=${BIN_DIR:-$repo/build/bin}
dashboard_dir=${DASHBOARD_DIR:-$repo/apps/dashboard/dist}

[ "$(id -u)" -eq 0 ] || { echo "run as root: sudo $0" >&2; exit 1; }
for b in foreshock-ingest foreshock-engine foreshock-api; do
  [ -x "$bin_dir/$b" ] || { echo "missing $bin_dir/$b: cmake --preset release && cmake --build build --target foreshock-ingest foreshock-engine foreshock-api (or set BIN_DIR)" >&2; exit 1; }
done
[ -f "$dashboard_dir/index.html" ] || { echo "missing $dashboard_dir: cd apps/dashboard && npm ci && npm run build (or set DASHBOARD_DIR)" >&2; exit 1; }

with_systemd=0
[ -d /run/systemd/system ] && with_systemd=1

curl_pkg=libcurl4t64
apt-cache show "$curl_pkg" >/dev/null 2>&1 || curl_pkg=libcurl4
apt-get install -y --no-install-recommends mosquitto postgresql libpq5 "$curl_pkg"
pg_version=$(ls /usr/lib/postgresql | sort -n | tail -1)
timescale_pkg="timescaledb-2-postgresql-$pg_version"
if apt-cache show "$timescale_pkg" >/dev/null 2>&1; then
  apt-get install -y --no-install-recommends "$timescale_pkg"
  echo "shared_preload_libraries = 'timescaledb'" > "/etc/postgresql/$pg_version/main/conf.d/timescaledb.conf"
  timescale=1
else
  timescale=0
fi

if [ "$with_systemd" -eq 1 ]; then
  systemctl restart postgresql
else
  pg_ctlcluster "$pg_version" main restart || pg_ctlcluster "$pg_version" main start
fi

id foreshock >/dev/null 2>&1 || useradd --system --home-dir /var/lib/foreshock --create-home --shell /usr/sbin/nologin foreshock

as_postgres() { runuser -u postgres -- psql -v ON_ERROR_STOP=1 -q "$@"; }
as_postgres -tAc "SELECT 1 FROM pg_roles WHERE rolname = 'foreshock'" | grep -q 1 || as_postgres -c "CREATE ROLE foreshock LOGIN"
as_postgres -tAc "SELECT 1 FROM pg_database WHERE datname = 'foreshock'" | grep -q 1 || as_postgres -c "CREATE DATABASE foreshock OWNER foreshock"
[ "$timescale" -eq 1 ] && as_postgres -d foreshock -c "CREATE EXTENSION IF NOT EXISTS timescaledb"
for f in "$repo"/infra/db/*.sql; do
  runuser -u foreshock -- psql -v ON_ERROR_STOP=1 -q -d foreshock -f "$f"
done
runuser -u foreshock -- psql -X -v ON_ERROR_STOP=1 -q -d foreshock -f "$here/retention.sql"

install -m 0755 "$bin_dir"/foreshock-ingest "$bin_dir"/foreshock-engine "$bin_dir"/foreshock-api /usr/local/bin/
install -D -m 0755 "$here/backup.sh" /usr/local/lib/foreshock/backup
mkdir -p /mnt/foreshock-backup
grep -q "LABEL=FORESHOCK " /etc/fstab || echo "LABEL=FORESHOCK /mnt/foreshock-backup auto nofail,x-systemd.device-timeout=5s,uid=foreshock,gid=foreshock,umask=077 0 0" >> /etc/fstab
mkdir -p /usr/local/share/foreshock/dashboard
cp -R "$dashboard_dir"/. /usr/local/share/foreshock/dashboard/
grep -qs "^password_file" /etc/mosquitto/conf.d/foreshock.conf || install -D -m 0644 "$here/mosquitto.conf" /etc/mosquitto/conf.d/foreshock.conf
install -m 0755 "$here/pair.sh" /usr/local/sbin/foreshock-pair
[ -f /etc/foreshock/foreshock.env ] || install -D -m 0644 "$here/foreshock.env" /etc/foreshock/foreshock.env
for v in FORESHOCK_ENGINE_MODEL FORESHOCK_ENGINE_STEP_S FORESHOCK_PROFILE; do
  grep -q "^$v=" /etc/foreshock/foreshock.env || grep "^$v=" "$here/foreshock.env" >> /etc/foreshock/foreshock.env
done
install -m 0644 "$here"/systemd/* /etc/systemd/system/

if [ "$with_systemd" -eq 1 ]; then
  for l in /etc/systemd/system/timers.target.wants/foreshock-engine@*.timer; do
    [ -L "$l" ] && systemctl disable --now "$(basename "$l")"
  done
  rm -f /etc/systemd/system/foreshock-engine@.service /etc/systemd/system/foreshock-engine@.timer /usr/local/lib/foreshock/score-latest
  systemctl daemon-reload
  systemctl restart mosquitto
  systemctl enable --now foreshock-ingest.service foreshock-engine.service foreshock-api.service foreshock-backup.timer
  systemctl restart foreshock-ingest.service foreshock-engine.service foreshock-api.service
else
  echo "no systemd: files installed, start the services by hand"
fi

echo "installed; TimescaleDB compression: $([ "$timescale" -eq 1 ] && echo on || echo "off ($timescale_pkg not available)")"
echo "dashboard: http://$(hostname -I 2>/dev/null | awk '{print $1}'):8080/"
