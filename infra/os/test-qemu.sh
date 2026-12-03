#!/usr/bin/env bash
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
images=${1:-${FORESHOCK_OS_WORK:-$repo/target/os}/qemu/images}
sim=${SENSOR_SIM:-$repo/build/bin/sensor-sim}
tmp=$(mktemp -d)
log=$tmp/serial.log
qemu_pid=

finish() {
  [ -n "$qemu_pid" ] && kill "$qemu_pid" 2>/dev/null || true
  cp "$log" "${FORESHOCK_OS_LOG:-$repo/target/os-qemu-serial.log}" 2>/dev/null || true
  rm -rf "$tmp"
}
trap finish EXIT

[ -x "$sim" ] || (cd "$repo" && cmake --preset release >/dev/null && cmake --build build --target sensor-sim)

root=$images/rootfs.ext4
size=$(( $(stat -L -c %s "$root") / 1048576 ))
mkdir -p "$tmp/boot"
printf 'fs-qemu-001 qemupair42 Test bench\n' > "$tmp/boot/foreshock-sensors.txt"
mke2fs -q -t ext4 -d "$tmp/boot" "$tmp/boot.img" 8M
truncate -s $(( size + 1 + 8 + 512 ))M "$tmp/disk.img"
printf 'start=2048, size=%dMiB, type=83\nsize=8MiB, type=83\n' "$size" | sfdisk -q "$tmp/disk.img"
dd if="$root" of="$tmp/disk.img" bs=1M seek=1 conv=notrunc status=none
dd if="$tmp/boot.img" of="$tmp/disk.img" bs=1M seek=$(( 1 + size )) conv=notrunc status=none

qemu-system-aarch64 -M virt -cpu cortex-a53 -smp 2 -m 512 -nographic \
  -kernel "$images/Image" -append "rootwait root=/dev/vda1 console=ttyAMA0 foreshock.boot=/dev/vda2" \
  -drive file="$tmp/disk.img",if=none,format=raw,id=hd0 -device virtio-blk-device,drive=hd0 \
  -netdev user,id=eth0,hostfwd=tcp:127.0.0.1:18080-:8080,hostfwd=tcp:127.0.0.1:11883-:1883 \
  -device virtio-net-device,netdev=eth0 </dev/null >"$log" 2>&1 &
qemu_pid=$!

wait_for() {
  local what=$1 limit=$2 start=$SECONDS
  shift 2
  until "$@" >/dev/null 2>&1; do
    kill -0 "$qemu_pid" 2>/dev/null || { echo "FAIL: qemu exited while waiting for $what"; tail -n 40 "$log"; exit 1; }
    [ $(( SECONDS - start )) -lt "$limit" ] || { echo "FAIL: $what not seen within ${limit}s"; tail -n 60 "$log"; exit 1; }
    sleep 5
  done
  echo "ok: $what after $(( SECONDS - start ))s"
}

wait_for "dashboard" 1200 curl -fsS -o /dev/null http://127.0.0.1:18080/
grep -q 'foreshock-data: ' "$log" && echo "ok: data partition" || { echo "FAIL: no data partition line"; exit 1; }
grep -q 'foreshock-setup: timescaledb [0-9]' "$log" && echo "ok: $(grep -o 'foreshock-setup: timescaledb [0-9.]*' "$log" | head -n 1)" || { echo "FAIL: no timescaledb"; exit 1; }
grep -q 'foreshock-setup: policies .*policy_refresh_continuous_aggregate,policy_retention' "$log" && echo "ok: $(grep -o 'foreshock-setup: policies [a-z_,]*' "$log" | head -n 1)" || { echo "FAIL: no retention or 1 s aggregate"; exit 1; }

now=$(date +%s)
for i in $(seq 660 -1 1); do echo "$(( now - i )),50.0"; done > "$tmp/hz.csv"
grep -q 'foreshock-sensors: 1 paired sensor' "$log" && echo "ok: 1 paired sensor" || { echo "FAIL: no paired sensor line"; exit 1; }
if "$sim" --csv "$tmp/hz.csv" --sensor fs-qemu-001 --mqtt-host 127.0.0.1 --mqtt-port 11883 --speed 0 >"$tmp/anon.log" 2>&1; then
  echo "FAIL: the broker accepted a sensor without its pairing code"; exit 1
fi
grep -q NotAuthorized "$tmp/anon.log" && echo "ok: sensor without its code refused" || { echo "FAIL: unexpected error"; cat "$tmp/anon.log"; exit 1; }
"$sim" --csv "$tmp/hz.csv" --sensor fs-qemu-001 --pairing-code qemupair42 --mqtt-host 127.0.0.1 --mqtt-port 11883 --speed 0 >"$tmp/sim.log" 2>&1
echo "ok: published 660 s of simulated data with the pairing code"

from=$(date -u -d "@$(( now - 900 ))" +%Y-%m-%dT%H:%M:%SZ)
to=$(date -u -d "@$(( now + 900 ))" +%Y-%m-%dT%H:%M:%SZ)
scored() { curl -fsS "http://127.0.0.1:18080/api/scores?source=fs-qemu-001&from=$from&to=$to" | grep -q '"score"'; }
wait_for "score from the engine" 600 scored
averaged() { curl -fsS "http://127.0.0.1:18080/api/samples?source=fs-qemu-001&from=$from&to=$to&points=100" | grep -q '"hz":\[50'; }
wait_for "1 s aggregate through the API" 60 averaged
curl -fsS http://127.0.0.1:18080/status | grep -q 'Test bench' && echo "ok: sensor name on /status" || { echo "FAIL: no sensor name on /status"; exit 1; }
echo "PASS"
