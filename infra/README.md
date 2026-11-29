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

Requirements: Docker, Rust and Node.js. It is safe to repeat: samples already loaded are skipped and scores are replaced. Ctrl+C stops the API; the database keeps running.

## Database

The database schema is [`db/001_schema.sql`](db/001_schema.sql) ([storage contract](../docs/architecture/CONTRACTS.md#2-storage-ingest-data-loaders--engine-dashboard-v1)), and [`db/002_compression.sql`](db/002_compression.sql) compresses samples older than 7 days; both are applied when the database volume is first created. To apply them to an existing volume: `docker compose -f infra/docker-compose.yml exec -T db psql -U foreshock foreshock < infra/db/001_schema.sql`, then the same with `002_compression.sql` (safe to repeat: it creates missing tables and leaves existing ones as they are). After a change to an existing table, recreate the volume with `docker compose -f infra/docker-compose.yml down -v` (this deletes the local data).

Development only: anonymous MQTT and a default database password. Set `POSTGRES_PASSWORD` in `.env` for anything shared.
