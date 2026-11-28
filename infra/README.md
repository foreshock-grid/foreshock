# Infrastructure

Local development stack: Mosquitto (MQTT, port 1883) and TimescaleDB (PostgreSQL, port 5432).

```bash
docker compose -f infra/docker-compose.yml up -d
```

Development only: anonymous MQTT and a default database password. Set `POSTGRES_PASSWORD` in `.env` for anything shared.
