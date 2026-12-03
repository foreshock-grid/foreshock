# Site-box OS

A minimal Linux image that boots straight into the Foreshock site box: broker, database, ingest, engine and dashboard, nothing else.

It is a [Buildroot](https://buildroot.org) 2026.02.3 external tree built on top of the stock board configurations. The image has no desktop, no package manager and no root login; the services start on boot and the database lives on its own partition.

## Highlights

- **Plug in and go**: flash the card, power the board, open `http://foreshock.local:8080/` (dashboard) or `http://foreshock.local:8080/status` (one card per sensor for a phone).
- **Only what is needed**: systemd, PostgreSQL with TimescaleDB, Mosquitto and the three Foreshock binaries.
- **Data kept apart**: on first boot the free space on the card becomes a `fsdata` partition for the database.
- **Nightly USB backup**: a stick labelled `FORESHOCK` gets a database dump every night, as on the [site box](../README.md#site-box).
- **Tested by booting**: CI boots the image in an emulator, checks that a sensor without its pairing code is refused, feeds it simulated sensor data and waits for a score.

## Boards

| Board | Config | Network |
|---|---|---|
| Raspberry Pi Zero 2 W | `zero2w` | Wi-Fi |
| Raspberry Pi 4 | `rpi4` | Ethernet or Wi-Fi |
| Emulator (QEMU arm64 virt) | `qemu` | virtual Ethernet, for tests |

Image size and boot time: not measured yet.

## Build

On Linux (the host packages Buildroot needs and Node 22; Buildroot builds its own aarch64 toolchain and compiles the services as the `foreshock` package in [`package/`](package/foreshock)):

```console
$ infra/os/build.sh zero2w
$ infra/os/build.sh qemu && infra/os/test-qemu.sh
```

The image is `build/os/<board>/images/sdcard.img` (`rootfs.ext4` and `Image` for `qemu`). `build.sh <board> config` only writes the configuration. A full build takes an hour or more and several GB of disk. The `OS image` workflow builds all three boards and keeps the card images as artifacts.

## Use

1. Write `sdcard.img` to a card of at least 8 GB.
2. Wi-Fi, on the card's boot partition: `foreshock-wifi.txt` (`ssid=...`, `psk=...`) joins an existing network; or `foreshock-ap.txt` (`ssid=...`, `psk=...` of at least 8 characters, optional `country=`, default `PT`) makes the box its own access point at `192.168.50.1`, so the sensors need no router.
3. Pairing, on the same partition: `foreshock-sensors.txt`, one sensor per line, `SENSOR_ID CODE [NAME]` (for example `fs-kitchen k7Q2mX9p Kitchen`; the code is 6 to 32 letters or digits and is set on the sensor as its MQTT password). With this file port 1883 accepts only the listed sensors, each under its own `foreshock/v1/<sensor>/` topics; without it any sensor may publish. It is read on every boot, so removing a line revokes that sensor.
4. Boot. Sensors publish to port 1883; every live sensor is scored every 10 seconds.

## How it works

1. `foreshock-data` creates and mounts the data partition and puts the database on it.
2. `foreshock-sensors` writes the broker configuration from `foreshock-sensors.txt`; the ingest reads from a local-only listener on 127.0.0.1:1884.
3. PostgreSQL starts with a small-memory configuration and local socket access only.
4. `foreshock-setup` creates the database, applies `infra/db` on every boot (idempotent) and stores the sensor names.
5. Ingest and the API start; `foreshock-engine` scores each sensor seen in the last two minutes every 10 seconds, reading only the samples that are new since its last round.

## Limitations

- Wi-Fi is either client or access point, not both at once; neither mode has been tried on a real board yet.
- Updates mean writing a new image, which erases the card: restore the data from the USB backup.
