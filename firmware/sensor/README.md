# Sensor firmware

ESP32 firmware in C++ on ESP-IDF (CTO): frequency every mains cycle from zero crossings, RMS voltage, MQTT publish on [contract v1](../../docs/architecture/CONTRACTS.md#1-sensor-message-firmware--ingest-v1). Hardware: [hardware/sensor](../../hardware/sensor/README.md).

## Design targets

- **Time:** GPS PPS when a module is fitted and has a fix; otherwise SNTP over Wi-Fi with quality bit `1`. Per-cycle frequency uses the local timer and does not depend on either.
- **Network and power:** one batch every 5 s (about 250 cycles; the contract allows up to 500), Wi-Fi modem sleep between batches, `hz` with 4 decimals and `vrms` with 1. This keeps radio wake-ups low with no effect on alert time (the engine scores 60 s steps).
- **No data loss on short outages:** keep unsent batches in RAM and send them in order after reconnecting; `seq` starts at 0 at power-on, so ingest can tell lost batches from a power cut.

No code yet.
