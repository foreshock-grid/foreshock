# Infrastructure

Local development stack: Mosquitto (MQTT, port 1883) and TimescaleDB (PostgreSQL, port 5432).

```bash
docker compose -f infra/docker-compose.yml up -d
```

The database schema is [`db/001_schema.sql`](db/001_schema.sql) ([storage contract](../docs/architecture/CONTRACTS.md#2-storage-ingest-data-loaders--engine-dashboard-v1)); it is applied when the database volume is first created. To apply it to an existing volume: `docker compose -f infra/docker-compose.yml exec -T db psql -U foreshock foreshock < infra/db/001_schema.sql` (safe to repeat: it creates missing tables and leaves existing ones as they are). After a change to an existing table, recreate the volume with `docker compose -f infra/docker-compose.yml down -v` (this deletes the local data).

Development only: anonymous MQTT and a default database password. Set `POSTGRES_PASSWORD` in `.env` for anything shared.
