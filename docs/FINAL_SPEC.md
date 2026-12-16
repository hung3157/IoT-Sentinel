# IoT Sentinel — final implementation specification

This specification describes the firmware and host tools in this repository.
It distinguishes automated checks from hardware results supplied by the
project report.

## Firmware profiles and acquisition

- `esp32dev` uses ESP32 promiscuous mode for Wi-Fi 2.4 GHz metadata.
- `esp32dev-scan` builds the asynchronous `WiFi.scanNetworks()` fallback.
- The default sniffer hops channels 1–13, with 500 ms nominal dwell per
  channel (6.5 seconds per nominal cycle). The scanner interval is 5 seconds.
- The sniffer callback queues bounded observations; the main loop processes
  them. The firmware does not decode frame payloads or collect credentials.
- The scanner primarily reports access-point/BSSID observations. Sniffer MAC
  identity is the transmitter address (Address 2); it is not always the
  source/BSSID address in every frame type.

## Tracking, signal processing, and risk

- Up to 64 MAC addresses are tracked; the NVS KNOWN list holds up to 32.
- Multicast and all-zero MACs, invalid RSSI values, and invalid channels are
  rejected. Accepted RSSI values are in `[-127, 0]` dBm.
- RSSI smoothing uses an 8-sample moving average. Invalid samples do not
  change the filter state. Distance remains an estimate derived from
  calibration parameters.
- An observation age greater than 20 seconds marks a tracked record stale.
  Stale records no longer contribute RSSI strength, persistence, trend, or
  activity; an unmarked MAC can still contribute the UNKNOWN factor. The
  record expires after five minutes without observations.
- Persistence adds 20 points after either at least 30 observations spanning
  at least 15 seconds, or at least two observations spanning at least
  60 seconds in the same presence session. A gap longer than the freshness
  threshold starts a new session.
- Risk weights are UNKNOWN +30, strong filtered RSSI (at least −55 dBm) +25,
  persistence +20, approaching trend (at least +3 dB) +15, and activity
  (at least 60 packets/minute) +10, capped at 100. LOW is 0–30, MEDIUM 31–60,
  HIGH 61–100.
- A HIGH condition must continue for 3 seconds to activate the global alert.
  It clears after 5 seconds without a HIGH device; the quiet period defaults
  to 60 seconds. The GPIO 25 LED is off at boot and blinks at 500 ms intervals
  during an active, enabled alert.

## Hardware defaults

| Function | GPIO / value |
|---|---:|
| SSD1306 SDA / SCL | 21 / 22 |
| OLED I2C address | `0x3C` |
| NEXT / MODE / PREV / MARK / FILTER | 32 / 33 / 26 / 27 / 18 |
| Alert LED | 25, active-high through a current-limiting resistor |
| Serial | 115200 baud |
| Button debounce / OLED refresh | 35 ms / 500 ms |
| Initial discovery screen | 15 seconds |

Buttons are active-low with `INPUT_PULLUP`. GPIO 2 is not used for the alert
LED.

## Calibration and persistence

- Defaults: RSSI at 1 m `−50 dBm`, path-loss exponent `2.0`.
- Accepted ranges: reference `[-120, 0)` dBm; exponent `[0.5, 10]`.
- The `INDOOR` profile is the report-derived candidate
  `A = −45.375 dBm`, `n = 1.6876`; it is not confirmed as the active value on
  physical hardware.
- Settings and up to 32 KNOWN MACs are stored in one versioned, checksummed
  NVS blob. Legacy keys are read for migration. RAM settings are rolled back
  when a requested NVS update fails. Actual flash persistence still requires
  board-level verification.
- Serial commands, entered one per line at 115200 baud:

  | Command | Effect |
  |---|---|
  | `C:<rssi_at_1m>,<n>` | Validate and store custom calibration |
  | `CAL:DEFAULT` | Select default calibration |
  | `CAL:INDOOR` | Select report-derived indoor calibration |
  | `CAL:SHOW` | Display active profile and values |
  | `Q<milliseconds>` | Set alert quiet period |
  | `E1` / `E0` | Enable / disable alert LED |

  Responses report whether each update was saved or failed.

## USB Serial data contract

The firmware emits periodic records at a nominal 5-second interval:
`@SCREEN`, `@FILTER`, optional `@SNIFFER`, one `@DEVICE` per tracked record,
and `@END`. Existing `@DEVICE` records contain 21 pipe-delimited fields:

| Zero-based index | Meaning |
|---:|---|
| 0 | Record marker `@DEVICE` |
| 1 | Device index |
| 2 | KNOWN flag |
| 3 | MAC |
| 4 | Display name |
| 5 | Raw RSSI in dBm |
| 6 | Filtered RSSI |
| 7 | Channel |
| 8 | Packet count |
| 9 | `SEEN` observation count |
| 10 | Age in whole seconds |
| 11 | Estimated distance |
| 12 | RSSI trend |
| 13 | Estimated packets/minute |
| 14 | Risk level |
| 15 | Risk score |
| 16–20 | Frame type/subtype and frame counters |

`SEEN` advances on a new accepted observation, not on repeated status
snapshots. The collector selects the requested MAC, reads raw RSSI at index 5,
and accepts a sample only when index 9 increases. Since age is serialized in
whole seconds, collector records with age 20 or greater are conservatively
ignored. It also rebases on a firmware uptime reset.

## Host tools and validation

- `tools/collect_rssi.py`: interactive USB RSSI collection, eight samples at
  each of 1, 2, 3, 4, and 5 m; waits seven seconds after each placement; writes
  only `distance_m,rssi_dbm` to `rssi_measured.csv` and flushes each sample.
- `tools/serial_terminal.cpp`: host serial display/control terminal.
- `tools/native_simulator.cpp`: host-only OLED/feature simulator; its radio
  observations are fictional and are not measurements.
- Install the pinned collector dependency with
  `python -m pip install -r tools/requirements.txt`.
- `make check` runs native Unity tests, Python collector tests, compiles both
  host tools, and builds `esp32dev` and `esp32dev-scan`.

Automated host tests and firmware compilation do not validate actual Wi-Fi
reception, OLED/button/LED wiring, NVS writes, or RSSI performance on an ESP32.
For reported experimental results and their limitations, see
[`hardware.md`](hardware.md#reported-40-sample-experiment).
