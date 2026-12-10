# IoT Sentinel

ESP32 DevKit V1 / ESP-WROOM-32 firmware for passively observing nearby
2.4 GHz IEEE 802.11 metadata. It tracks MAC addresses, RSSI, channel, selected
management-frame metadata, and signal trends. It does not decode payloads or
collect credentials. `DIST EST` and the 0–100 Risk Score are estimates and
heuristics only; they do not identify a device as a hidden camera or
microphone, or establish intent.

## Build, upload, and monitor

```sh
make help
make build
make ports
make upload PORT=/dev/ttyUSB0
make monitor PORT=/dev/ttyUSB0
```

With one detected USB serial device, `make upload` and `make monitor`
automatically use it. If more than one device is connected, run `make ports`
and select the ESP32 explicitly, for example `make upload PORT=/dev/ttyUSB0`.
On boards that do not enter the bootloader automatically, hold **BOOT** while
upload begins; release it when the uploader starts connecting. On Linux,
serial-port access may also require membership in the system's serial-device
group, followed by logging out and back in. Upload and monitor use the same
`PORT` value.

The default `esp32dev` profile uses passive promiscuous mode and hops channels
1–13 with a 250 ms dwell time. To build the `WiFi.scanNetworks()` fallback,
select the separate `esp32dev-scan` profile. The default profile also falls
back to scanning if sniffer initialization fails.

```sh
pio run -e esp32dev
pio run -e esp32dev-scan
pio test -e native
```

The sniffer uses a callback because the ESP32 Wi-Fi library calls our code
when a packet arrives. That callback only copies packet details into a small
queue; the main loop processes them later. The queue lock prevents both parts
from changing the queue at the same time.

Set `PORT` to your board's serial port when automatic detection does not select
the correct one. `make run` uploads the firmware and opens the serial monitor.

For a debug session, connect a supported JTAG debugger and run
`make debug ENV=esp32dev`.

## Project layout

```text
src/
  main.cpp                 Firmware setup and main loop
  wifi/                    Wi-Fi acquisition, frame parsing, and channel hopping
  tracking/                Device tracking, filtering, distance, and navigation
  alert/                   Risk assessment and alert control
  ui/                      Buttons and OLED display
  storage/                 Persistent settings and NVS
include/
  config.h                 Shared firmware configuration
  <matching groups>/       Headers organized to match src/
test/                      Native host tests
tools/
  serial_terminal.cpp      USB serial terminal for a connected ESP32
docs/
  hardware.md              Wiring and hardware notes
platformio.ini             Firmware and native test build profiles
Makefile                   Build, test, upload, and terminal targets
```

## Wiring defaults

| Part | ESP32 pin |
|---|---:|
| SSD1306 SDA | 21 |
| SSD1306 SCL | 22 |
| NEXT button | 32 |
| INSPECT/MODE button | 33 |
| PREV button | 26 |
| MARK button | 27 |
| FILTER button | 18 |
| Alert LED | 25 |

Buttons connect to ground when pressed. Put a current-limiting resistor in
series with the LED. Check the board and module before wiring.

## Tests and checks

```sh
make test
make check
```

`make test` (or `pio test -e native`) runs Unity host tests and does not need
the ESP32. The core tracking, filtering, distance, risk, and frame-parsing
modules use standard C++ and do not need Arduino stubs.
Connect the ESP32 by USB and upload the current firmware with
`make upload PORT=/dev/ttyUSB0`. Then run `make simulator`; the Makefile
automatically uses the only detected `/dev/ttyUSB*` or `/dev/ttyACM*` port.
If you have more than one board, choose one explicitly with
`make simulator PORT=/dev/ttyUSB0` (use `make ports` to see port names).
The terminal program reads live device observations from the board and sends
button-like commands back to its firmware. Type a key and press Enter:

- `1` refreshes the terminal screen
- `2` switches between the device list and details
- `3` selects the next detected device
- `4` selects the previous detected device
- `b` returns from help or details to the device list
- `5` marks the selected device known or unknown
- `f` cycles ALL -> UNKNOWN -> KNOWN -> ALL
- `h` opens help and keeps it visible until `b` returns to the list; `q` quits

The physical buttons use the same navigation rules: NEXT and PREV wrap within
the active filter, INSPECT opens/closes details, MARK toggles KNOWN/UNKNOWN,
and FILTER cycles ALL, UNKNOWN, and KNOWN. Alert evaluation always covers every
tracked MAC, even when the OLED or terminal is showing a filtered view.

The device list and detail screen include a cautious Wi-Fi role guess. The
firmware counts beacon, probe-request, and probe-response frames over time
instead of changing its guess based only on the latest packet. Beacon and
probe-response evidence suggests an access point; probe requests suggest a
client. A network name may also show a keyword clue such as `camera` or
`printer`, but it can be just the Wi-Fi network name, not the detected
device's model. Role confidence depends on repeated matching frames, and
conflicting frame evidence is shown as mixed activity. On Linux, the
simulator can also show a manufacturer hint from the local Nmap
`nmap-mac-prefixes` database; set `NMAP_MAC_PREFIXES` to use a different local
copy. Locally administered MAC addresses are not looked up because they may be
randomized. A manufacturer is not a device type, and none of these hints
confirms a device's identity.

The firmware keeps scanning while the simulator is open. The terminal display
is a readable version of the board's data; it does not draw exact OLED pixels
or create simulated Wi-Fi devices. `make check` runs host tests, builds the
serial terminal program, and builds the firmware for `ENV` (default
`esp32dev`). `make size` reports memory use, and `make clean` removes generated
build files for `ENV`.

## Persistent settings and alert controls

The firmware stores settings and KNOWN MAC addresses in ESP32 NVS, so they
remain after a reboot:

- RSSI-at-1-meter calibration
- RSSI path-loss exponent
- Alert LED enable/disable
- Alert quiet period
- Known-device MAC addresses

The terminal/simulator serial commands use the existing text protocol:

- `K` toggles the selected device as KNOWN or UNKNOWN
- `F` cycles ALL -> UNKNOWN -> KNOWN -> ALL
- `C:-50,2.0` saves RSSI-at-1-meter and path-loss exponent
- `Q60000` saves the alert quiet period in milliseconds
- `E1` enables the alert LED; `E0` disables it

Risk output includes one primary reason: UNKNOWN, STRONG_RSSI,
PERSISTENT, APPROACHING, or HIGH_ACTIVITY. These reasons explain heuristic
components and do not identify a hidden or malicious device.

## RSSI calibration

The default `RSSI_1m = -50 dBm` and path-loss exponent `n = 2.0` are placeholders,
not measured board results. Calibrate in the environment where the device will
be used:

1. Mount the ESP32 in its intended orientation and use a stable Wi-Fi
   transmitter with a known, measured separation.
2. At 1 m, collect repeated RSSI observations over a fixed interval; use a
   representative average or median as `RSSI_1m`.
3. Repeat at measured distances greater than 1 m (for example 2 m, 3 m, and
   5 m). For each distance `d`, calculate
   `n = (RSSI_1m - RSSI_d) / (10 * log10(d))`, then use a representative
   value across the measurements.
4. Update `kRssiAtOneMeterDbm` and `kPathLossExponent` in
[include/config.h](include/config.h),
   rebuild, and repeat the measurements to document variation due to
   orientation, obstructions, and multipath.

These settings produce only a relative distance estimate; they are not a
precision ranging method. Physical calibration and checks of the OLED,
buttons, and LED remain to be performed on the actual ESP32 assembly.
