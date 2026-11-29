#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "usage: foreshock-pair SENSOR_ID [--code CODE] [--name NAME] | foreshock-pair --remove SENSOR_ID" >&2
  exit 2
}

conf=/etc/mosquitto/conf.d/foreshock.conf
passwd=/etc/mosquitto/foreshock.passwd
acl=/etc/mosquitto/foreshock.acl
env_file=/etc/foreshock/foreshock.env

[ "$(id -u)" -eq 0 ] || { echo "run as root: sudo $0" >&2; exit 1; }

remove=0 sensor="" code="" name=""
while [ $# -gt 0 ]; do
  case "$1" in
    --remove) remove=1 ;;
    --code) [ $# -ge 2 ] || usage; code=$2; shift ;;
    --name) [ $# -ge 2 ] || usage; name=$2; shift ;;
    -*) usage ;;
    *) [ -z "$sensor" ] || usage; sensor=$1 ;;
  esac
  shift
done
[ -n "$sensor" ] || usage
[[ "$sensor" =~ ^[a-z0-9][a-z0-9-]{0,31}$ ]] || { echo "sensor id must be 1 to 32 of a-z, 0-9 and -, not starting with -" >&2; exit 2; }

restart() {
  if [ -d /run/systemd/system ]; then
    systemctl restart mosquitto
    systemctl restart foreshock-ingest.service
  else
    echo "no systemd: restart mosquitto and foreshock-ingest by hand"
  fi
}

if [ "$remove" -eq 1 ]; then
  [ -f "$passwd" ] && mosquitto_passwd -D "$passwd" "$sensor" 2>/dev/null
  restart
  echo "$sensor removed: it can no longer publish"
  exit 0
fi

if [ -z "$code" ]; then
  code=$(head -c 5 /dev/urandom | base32)
fi
[[ "$code" =~ ^[A-Za-z0-9]{6,32}$ ]] || { echo "code must be 6 to 32 letters or digits" >&2; exit 2; }
if [ -n "$name" ] && { [ ${#name} -lt 1 ] || [ ${#name} -gt 40 ]; }; then
  echo "name must be 1 to 40 characters" >&2
  exit 2
fi

[ -f "$passwd" ] || install -m 0600 -o mosquitto -g mosquitto /dev/null "$passwd"
mosquitto_passwd -b "$passwd" "$sensor" "$code" 2>/dev/null

cat > "$acl" <<'EOF'
pattern write foreshock/v1/%u/cycles
pattern write foreshock/v1/%u/status
EOF
chown mosquitto:mosquitto "$acl" "$passwd"
chmod 0600 "$acl" "$passwd"

cat > "$conf" <<EOF
max_queued_messages 0
max_queued_bytes 67108864
per_listener_settings true
listener 1883
allow_anonymous false
password_file $passwd
acl_file $acl
listener 1884 127.0.0.1
allow_anonymous true
EOF

if grep -q '^FORESHOCK_MQTT_PORT=' "$env_file"; then
  sed -i 's/^FORESHOCK_MQTT_PORT=.*/FORESHOCK_MQTT_PORT=1884/' "$env_file"
else
  echo "FORESHOCK_MQTT_PORT=1884" >> "$env_file"
fi

if [ -n "$name" ]; then
  printf '%s\n' "INSERT INTO sources (id, kind, rate_hz, name) VALUES (:'id', 'sensor', 50, :'name') ON CONFLICT (id) DO UPDATE SET name = EXCLUDED.name;" |
    runuser -u foreshock -- psql -X -q -v ON_ERROR_STOP=1 -d foreshock -v id="$sensor" -v name="$name"
fi

restart
echo "$sensor paired. Pairing code: $code"
echo "The sensor connects to port 1883 with user $sensor and this code as password."
