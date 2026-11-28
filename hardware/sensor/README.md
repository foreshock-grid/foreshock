# Sensor hardware

Owner: CTO. Target cost about €30–40 per unit.

## Bill of materials

| Part | Example | Notes |
|------|---------|-------|
| Microcontroller | ESP32 dev board | Wi-Fi, ADC |
| Mains transformer | enclosed, CE-marked 230 V → 9 V AC | the only part plugged into the socket |
| Voltage divider + bias | resistors, capacitor | brings 9 V AC into the ADC range, mid-rail bias |
| GPS with PPS | NEO-6M or similar | time sync between sensors |
| Enclosure | closed case | |

Supplier, price and order date per part: fill in when ordered (CTO, Sun 29 Nov).

## Safety (absolute)

- The only thing connected to the socket is the enclosed, CE-marked transformer.
- Nobody works on 230 V directly. All circuitry is on the low-voltage side.

## Files

- `schematic/`: sensor schematic (to add).
