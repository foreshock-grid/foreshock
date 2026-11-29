# Sensor hardware

A grid sensor that anyone can assemble at a desk in about an hour: no soldering, no work on 230 V, off-the-shelf modules on a breadboard. Owner: CTO. Target cost about €30–40 per unit (not yet priced against a parts order).

> [!IMPORTANT]
> The only part connected to the socket is an enclosed, CE-marked plug-in AC adapter (230 V → 9 V AC). Everything else runs at low voltage. Nobody opens the adapter or works on 230 V.

## Highlights

- **No soldering:** modules with pre-soldered pin headers, a solderless breadboard and jumper wires; the adapter connects through a barrel-jack to screw-terminal plug.
- **Safe by design:** the mains side stays inside a certified plug-in adapter.
- **GPS optional:** time from NTP over Wi-Fi is enough to align 0.2–1 Hz oscillations between sites; a GPS module with PPS is a plug-in upgrade where it has a view of the sky. Without a fix the firmware sets quality bit `1` ([contract](../../docs/architecture/CONTRACTS.md#cycles)).
- **Low power:** one USB 5 V supply, well under 1 W for the board (ESP32 with Wi-Fi), so a phone charger is enough.

## Bill of materials

| Part | What to buy | Notes |
|------|-------------|-------|
| Microcontroller | ESP32 dev board with pre-soldered headers | Wi-Fi, ADC, USB power and programming |
| Mains adapter | enclosed, CE-marked plug-in adapter, 230 V → 9 V **AC** output, barrel plug | AC output is required (a DC adapter cannot measure the mains waveform) |
| Barrel connector | female barrel-jack to screw-terminal adapter | connects the adapter without soldering |
| Signal conditioning | solderless breadboard, jumper wires, resistors and capacitor (values in `schematic/`) | divider and mid-rail bias that bring 9 V AC into the ADC range |
| Power | USB cable and a 5 V USB charger | |
| Enclosure | small closed plastic case with cable holes | |
| GPS (optional) | GPS module with PPS output and pre-soldered headers (NEO-6M class) | only where it gets a fix; adds cost and power |

## Assembly

1. Plug the ESP32 into the breadboard; connect the breadboard power rails to its 3.3 V and GND pins.
2. Build the divider and bias from `schematic/` on the breadboard; connect its output to the ADC pin named in the schematic.
3. Connect the adapter's barrel plug to the screw-terminal adapter and its two wires to the divider input.
4. Optional: connect the GPS module (power, GND, TX to RX, PPS to the GPIO in the schematic).
5. Flash the firmware over USB ([firmware/sensor](../../firmware/sensor/README.md)), close the case, plug in the USB charger, then the AC adapter.

## Files

- `schematic/`: divider, bias and pin assignments (to add with the first build).

## Limitations

- Breadboard contacts can loosen; for permanent sites a small ordered PCB with screw terminals replaces the breadboard (same parts, still no soldering if ordered assembled).
- Without GPS, absolute time depends on NTP; per-cycle frequency does not need it.
