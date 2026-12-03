# Infrastructure

Local development stack: Mosquitto (MQTT, port 1883) and TimescaleDB (PostgreSQL, port 5432).

```bash
docker compose -f infra/docker-compose.yml up -d
```

## Demo

One command starts the database, loads 28 April 2025 frequency for Freiburg (downloaded from Energy-Charts if `data/raw/` lacks it), scores it with the engine, builds the dashboard and serves it at http://127.0.0.1:8080:

```bash
infra/demo.sh
```

Requirements: Docker, Node.js and the C/C++ build tools in the [root README](../README.md#installation). It is safe to repeat: samples already loaded are skipped and scores are replaced. Ctrl+C stops the API; the database keeps running.

## Database

The database schema is [`db/001_schema.sql`](db/001_schema.sql) ([storage contract](../docs/architecture/CONTRACTS.md#2-storage-ingest-data-loaders--engine-dashboard-v1)), and [`db/002_compression.sql`](db/002_compression.sql) compresses samples older than 7 days; both are applied when the database volume is first created. To apply them to an existing volume: `docker compose -f infra/docker-compose.yml exec -T db psql -U foreshock foreshock < infra/db/001_schema.sql`, then the same with `002_compression.sql` (safe to repeat: it creates missing tables and leaves existing ones as they are). After a change to an existing table, recreate the volume with `docker compose -f infra/docker-compose.yml down -v` (this deletes the local data).

Development only: anonymous MQTT and a default database password. Set `POSTGRES_PASSWORD` in `.env` for anything shared.

## Site box

The product runs on one small Debian or Ubuntu computer at the site, as native services without Docker: Mosquitto, PostgreSQL, `foreshock-ingest`, `foreshock-api` (which also serves the dashboard) and `foreshock-engine`, which finds every sensor seen in the last two minutes and scores its latest 10-minute window every 10 seconds (`FORESHOCK_ENGINE_STEP_S`). On a Raspberry Pi the same services also come as a ready card image with a minimal operating system: see [os](os/README.md).

On a build computer with the C/C++ build tools and Node.js, `infra/site/bundle.sh` makes one file, `build/foreshock-site-<arch>.tar.gz` (about 1 MB), with the binaries, the dashboard and these scripts, for the build computer's architecture. For a Raspberry Pi (64-bit Raspberry Pi OS or Ubuntu), run it on the Pi itself or on another arm64 computer, or use the [card image](os/README.md). The box needs the same or a newer Debian or Ubuntu release than the build computer. On the box itself nothing else is needed:

```bash
tar -xzf foreshock-site-aarch64.tar.gz
sudo foreshock-site/infra/site/install.sh
```

From a checkout with the binaries and the dashboard already built, `sudo infra/site/install.sh` works too.

The script installs the packages, creates the `foreshock` system user and database (local socket, no password), applies `db/*.sql`, copies the binaries, the dashboard and the [`site/systemd`](site/systemd) units, and enables them. Settings live in `/etc/foreshock/foreshock.env`; an existing file is kept. Compression needs TimescaleDB: add Timescale's apt repository before running the script, otherwise plain PostgreSQL is used and samples stay uncompressed. With TimescaleDB, [`site/retention.sql`](site/retention.sql) keeps raw samples for 30 days and their 1 s means (`samples_1s`, compressed after 7 days) for good, and compresses scores older than 30 days; the development database has no retention, so loaded public datasets stay. A new sensor needs no setup: the engine scores it once it publishes.

Backup: a USB drive formatted FAT32 or exFAT with the label `FORESHOCK` is mounted at `/mnt/foreshock-backup` (the script adds the `/etc/fstab` line; `nofail`, so the box boots without it). Every night at 03:00 `foreshock-backup.timer` writes a full database dump there and keeps the last 3 (`FORESHOCK_BACKUP_KEEP`); with no drive it skips. One simulated sensor-day (4.32 million samples) dumps to 61 MB in about 6.5 s on a desktop computer, so a full nightly dump suits months of data, not years. Restore on a new box after `install.sh` (this replaces its empty database): `sudo systemctl stop foreshock-ingest foreshock-engine foreshock-api && sudo -u postgres dropdb foreshock && sudo -u postgres createdb -O foreshock foreshock && sudo -u foreshock pg_restore -d foreshock /mnt/foreshock-backup/foreshock-<time>.dump`, then start them again (with TimescaleDB, run `SELECT timescaledb_pre_restore();` before and `SELECT timescaledb_post_restore();` after).

MQTT accepts anonymous clients on port 1883 until the first sensor is paired, and the dashboard listens on port 8080: keep the box on the site's own network.

Pairing: `sudo foreshock-pair fs-kitchen --name Kitchen` registers a sensor and prints its pairing code (8 characters; `--code` sets one). From then on port 1883 accepts only paired sensors, each with its id as user and its code as password, and each may publish only under its own `foreshock/v1/<sensor>/` topics; the ingest moves to an anonymous listener on 127.0.0.1:1884 (`FORESHOCK_MQTT_PORT=1884`). `sudo foreshock-pair --remove fs-kitchen` revokes a sensor. Re-running `install.sh` keeps this configuration. The card image pairs sensors from a file on its boot partition instead ([os/README.md](os/README.md#use)).
