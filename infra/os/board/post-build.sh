#!/bin/sh
set -eu

t=$1
repo=$(cd "$BR2_EXTERNAL_FORESHOCK_PATH/../.." && pwd)
bin=${FORESHOCK_BIN_DIR:-$repo/target/aarch64-unknown-linux-gnu/release}
dash=${FORESHOCK_DASHBOARD_DIR:-$repo/apps/dashboard/dist}
site=$repo/infra/site

for b in foreshock-ingest foreshock-engine foreshock-api; do
  [ -x "$bin/$b" ] || { echo "missing $bin/$b: build it with infra/os/build.sh" >&2; exit 1; }
  install -D -m 0755 "$bin/$b" "$t/usr/local/bin/$b"
done
[ -f "$dash/index.html" ] || { echo "missing $dash/index.html" >&2; exit 1; }
rm -rf "$t/usr/local/share/foreshock/dashboard"
mkdir -p "$t/usr/local/share/foreshock/dashboard"
cp -R "$dash"/. "$t/usr/local/share/foreshock/dashboard/"

install -D -m 0755 "$site/backup.sh" "$t/usr/lib/foreshock/backup"
rm -f "$t/usr/lib/foreshock/score-all" "$t/etc/systemd/system/foreshock-score.service" "$t/etc/systemd/system/foreshock-score.timer" "$t/etc/systemd/system/timers.target.wants/foreshock-score.timer"
install -D -m 0644 "$site/mosquitto.conf" "$t/etc/mosquitto/mosquitto.conf"
for u in foreshock-ingest.service foreshock-engine.service foreshock-api.service foreshock-backup.service foreshock-backup.timer; do
  sed 's|/usr/local/lib/foreshock/|/usr/lib/foreshock/|' "$site/systemd/$u" > "$t/usr/lib/systemd/system/$u"
done
mkdir -p "$t/usr/share/foreshock/db"
cp "$repo"/infra/db/*.sql "$t/usr/share/foreshock/db/"
install -m 0644 "$site/retention.sql" "$t/usr/share/foreshock/retention.sql"
mkdir -p "$t/etc/foreshock"
sed 's|^FORESHOCK_DB=.*|FORESHOCK_DB=host=/run/postgresql user=foreshock dbname=foreshock|' "$site/foreshock.env" > "$t/etc/foreshock/foreshock.env"
printf "PGHOST=/run/postgresql\nFORESHOCK_MQTT_PORT=1884\n" >> "$t/etc/foreshock/foreshock.env"

mkdir -p "$t/mnt/foreshock-backup" "$t/var/lib/pgsql"
grep -q "LABEL=FORESHOCK " "$t/etc/fstab" || echo "LABEL=FORESHOCK /mnt/foreshock-backup auto nofail,noauto,x-systemd.automount,x-systemd.device-timeout=5s,uid=foreshock,gid=foreshock,umask=077 0 0" >> "$t/etc/fstab"

w=$t/etc/systemd/system/multi-user.target.wants
mkdir -p "$w" "$t/etc/systemd/system/timers.target.wants"
for u in foreshock-data.service postgresql.service foreshock-sensors.service mosquitto.service foreshock-setup.service foreshock-ingest.service foreshock-engine.service foreshock-api.service systemd-networkd.service systemd-resolved.service systemd-timesyncd.service; do
  for d in "$t/usr/lib/systemd/system" "$t/etc/systemd/system"; do
    [ -f "$d/$u" ] && ln -sf "${d#"$t"}/$u" "$w/$u" && break
  done
done
for u in foreshock-backup.timer; do
  for d in "$t/usr/lib/systemd/system" "$t/etc/systemd/system"; do
    [ -f "$d/$u" ] && ln -sf "${d#"$t"}/$u" "$t/etc/systemd/system/timers.target.wants/$u" && break
  done
done
if [ -f "$t/usr/lib/systemd/system/wpa_supplicant@.service" ]; then
  ln -sf /etc/systemd/system/foreshock-wifi.service "$w/foreshock-wifi.service"
  ln -sf /usr/lib/systemd/system/wpa_supplicant@.service "$w/wpa_supplicant@wlan0.service"
fi
[ -x "$t/usr/sbin/hostapd" ] && ln -sf /etc/systemd/system/foreshock-ap.service "$w/foreshock-ap.service"
true
