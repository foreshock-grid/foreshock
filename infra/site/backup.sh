#!/usr/bin/env bash
set -euo pipefail

dir=${FORESHOCK_BACKUP_DIR:-/mnt/foreshock-backup}
keep=${FORESHOCK_BACKUP_KEEP:-3}

mountpoint -q "$dir" || { echo "backup: no drive mounted at $dir, skipped"; exit 0; }

file="$dir/foreshock-$(date -u +%Y%m%dT%H%M%SZ).dump"
pg_dump --format=custom --dbname=foreshock --file="$file.part"
mv "$file.part" "$file"
ls -1t "$dir"/foreshock-*.dump | tail -n +$((keep + 1)) | xargs -r rm --
echo "backup: $file ($(du -h "$file" | cut -f1))"
