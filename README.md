# IoT Sentinel

IoT Sentinel is ESP32 firmware that observes nearby 2.4 GHz Wi-Fi metadata,
tracks observations by MAC address, and assigns a heuristic priority for
follow-up based on signal strength and observed activity. A practical use is
to inventory nearby Wi-Fi sources and compare their signal trends while
walking around a room. It is not a hidden-camera detector.

The handheld setup uses an ESP32 DevKit V1 / ESP-WROOM-32, a 128×64 SSD1306
I2C OLED, five push buttons, and an alert LED with a series resistor. The OLED
provides a device list and a detail view; NEXT, PREV, INSPECT/MODE, MARK, and
FILTER navigate the tracked MACs, mark familiar addresses, and choose a list
filter. See [Known limitations](#known-limitations) before relying on the
filtered OLED list: its displayed rows do not currently follow the filter.

## Table of contents

- [Quick start](#quick-start)
- [Hardware and wiring](#hardware-and-wiring)
- [Controls and display](#controls-and-display)
- [How it works](#how-it-works)
- [Risk scoring and alerts](#risk-scoring-and-alerts)
- [Calibration and persistent settings](#calibration-and-persistent-settings)
- [Project layout](#project-layout)
- [Build, tests and troubleshooting](#build-tests-and-troubleshooting)
- [Known limitations](#known-limitations)

## Quick start

### Build and upload

Install PlatformIO Core (or the PlatformIO IDE extension), connect the ESP32
with a USB data cable, and run these commands from the repository root:

```sh
make ports
make build
make upload PORT=/dev/ttyUSB0
make monitor PORT=/dev/ttyUSB0
```

Replace `/dev/ttyUSB0` with the port reported by `make ports` (for example,
`/dev/ttyACM0`). `make build` and `make upload` use the `esp32dev` profile by
default; `make upload` builds and uploads the firmware. The serial monitor
runs at 115200 baud. If the board does not enter its bootloader automatically,
hold **BOOT** while upload begins and release it when the uploader starts
connecting.

To select the scan fallback instead, build and upload its profile explicitly:

```sh
pio run -e esp32dev-scan
make upload ENV=esp32dev-scan PORT=/dev/ttyUSB0
```

On startup, the serial output should include:

```text
**** IoT Sentinel started ****
```

The default build first prints `Starting passive WiFi sniffer...`. If sniffer
initialization fails, it reports `Sniffer failed; trying WiFi scanner instead`
and then `Using periodic WiFi scan` if the fallback starts. The OLED may show
`Scanning...` until it has tracked a source.

`make monitor` and `make simulator` both need exclusive access to the board's
USB serial port. Close the serial monitor before starting the interactive
terminal, and close the terminal before reopening the monitor.

### Interactive terminal

The terminal program is separate from the serial monitor. It runs on the host
computer, displays live board data, and sends navigation shortcuts. Compile it
without an ESP32 attached, then connect it to the board:

```sh
make .build/simulator
make simulator PORT=/dev/ttyUSB0
```

`make simulator` auto-selects a single detected `/dev/ttyUSB*` or
`/dev/ttyACM*` port; use `make ports` and set `PORT` explicitly if several
devices are connected. The terminal runs until `q` is entered. Its commands
and the firmware commands carried over serial are documented under
[Controls and display](#controls-and-display).
The terminal clears DTR and RTS after opening the port to avoid triggering
ESP32 auto-reset on adapters that use those control lines. If the board
disappears from `/dev`, reconnect the USB cable and run `make ports` again
rather than assuming the terminal deleted the firmware or the serial device.

## Hardware and wiring

Use an ESP32 DevKit V1 / ESP-WROOM-32, an SSD1306 128×64 I2C OLED, five
momentary push buttons, an LED and current-limiting resistor, jumper wires,
and a USB data cable. The firmware pin defaults are defined in
[`include/config.h`](include/config.h) and used when initializing the
peripherals.

| Component | ESP32 connection | Notes |
|---|---:|---|
| SSD1306 SDA | GPIO 21 | I2C data |
| SSD1306 SCL | GPIO 22 | I2C clock; OLED address defaults to `0x3C` |
| NEXT button | GPIO 32 to GND | Active-low, `INPUT_PULLUP` |
| PREV button | GPIO 26 to GND | Active-low, `INPUT_PULLUP` |
| INSPECT / MODE button | GPIO 33 to GND | Firmware names this input MODE; its action is INSPECT |
| MARK button | GPIO 27 to GND | Active-low, `INPUT_PULLUP` |
| FILTER button | GPIO 18 to GND | Active-low, `INPUT_PULLUP` |
| Alert LED | GPIO 25 through resistor to GND | Observe LED polarity and resistor rating |

For each button, connect one contact to its GPIO and the other to GND. The
internal pull-up reads HIGH while released; pressing connects the input to
GND and reads LOW. Do not connect a button input directly to 3.3 V. See
[hardware integration notes](docs/hardware.md) for additional wiring and
calibration guidance.

## Controls and display

The physical inputs are debounced and produce one action on a press. The
terminal keys below are typed by the user in the host terminal and followed
by Enter. The letter in parentheses is the single-character command that the
terminal sends to the firmware; it is not the key the user types.

| Action | Physical button | Terminal key | Result |
|---|---|---|---|
| Next | NEXT | `3` (`N`) | Select the next MAC in the active filter, wrapping to the first; detail view stays open |
| Previous | PREV | `4` (`P`) | Select the previous MAC, wrapping to the last; detail view stays open |
| Inspect / return | INSPECT / MODE | `2` (`M`); `b` sends `L` to return to the list | Open or close details; `b` returns directly to the list |
| Mark | MARK | `5` (`K`) | Toggle the selected MAC between UNKNOWN and KNOWN and save it to NVS |
| Change filter | FILTER | `f` (`F`) | Cycle ALL → UNKNOWN → KNOWN → ALL; return from detail to the list |
| Refresh report | — | `1` (`R`) | Request an immediate terminal screen report |
| Help / quit terminal | — | `h` / `q` | Show terminal help / exit the host terminal; neither is sent to firmware |

The serial monitor accepts firmware commands directly. For example, `C:-50,2.0`
is a calibration command entered into the monitor, not a key supported by the
interactive terminal. See [Calibration and persistent settings](#calibration-and-persistent-settings).

The OLED list header shows the selected filter and matching count, such as
`UNKNOWN (4)`. It is intended to show up to three rows with a selection marker,
KNOWN/UNKNOWN status, a shortened SSID or MAC suffix, and raw RSSI. Inspect
shows the selected MAC, channel, raw and filtered RSSI, estimated distance,
and risk level/reason. The terminal displays a fuller record, including the
selected MAC, activity, packet counts, and heuristic role/vendor hints.

The filter order is ALL → UNKNOWN → KNOWN → ALL. UNKNOWN means the user has not
marked that MAC as familiar; KNOWN means the user has marked it. The count is
the number of tracked MACs matching that state. Filtering changes navigation
and display state; it does not stop scanning or remove devices from risk
evaluation. The terminal filters its received device records and uses the
firmware's selected MAC address when marking.

**OLED filtered-list limitation:** the current OLED renderer uses a filtered
selection index but iterates the unfiltered device table for its rows. With
UNKNOWN or KNOWN selected, displayed rows can therefore include nonmatching
MACs and the `>` marker can point at a different MAC from the one selected by
the navigation logic. A physical MARK acts on the navigation logic's selected
MAC, not necessarily the row under the OLED marker. Until this is corrected,
use the terminal view for filtered selection and marking, or use ALL on the
OLED.

KNOWN/UNKNOWN is a user-maintained label, not a risk level. LOW/MEDIUM/HIGH is
calculated separately from observations. For example, marking a familiar
router KNOWN removes the unknown-device contribution from its risk score; it
does not make the MAC disappear from ALL or prevent other criteria from
contributing.

When MARK succeeds, the firmware shows a short `Saved: KNOWN` or
`Saved: UNKNOWN` notice without pausing the Wi-Fi loop. When saving fails, it
shows `Save failed` and retains the prior known state. If a mark removes a MAC
from the active filter, navigation selects the item now at the same filtered
position (the next item); if the marked item was last, it selects the new last
item. If none remain, the list is empty and detail mode closes. In ALL, the
marked MAC stays selected because it still matches.

## How it works

The ESP32 receives selected IEEE 802.11 frames, extracts metadata, and creates
an observation containing a transmitter **MAC** address, **RSSI** (received
signal strength, in dBm), Wi-Fi **channel**, timestamp, and available
management-frame metadata such as an **SSID** (network name). The device
manager groups observations by MAC, updates signal and activity statistics,
and expires entries that have not been seen for five minutes. The OLED and
terminal display the tracked records; risk evaluation runs over every tracked
record regardless of the visible filter.

The default `esp32dev` profile uses promiscuous reception for management,
data, and selected control-frame metadata. It hops channels 1–13, dwelling
250 ms per channel. **Channel hopping** means switching the receiver between
Wi-Fi channels in sequence; packets on other channels are not heard during a
dwell. The callback copies metadata into a bounded queue and the main loop
processes it later. The firmware does not decode payloads or collect
credentials.

The `esp32dev-scan` profile uses asynchronous `WiFi.scanNetworks()` scans,
scheduled every five seconds. This is a network scan rather than a view of
individual frames. It primarily reports discoverable access points/BSSIDs;
it does not provide the same client and frame-activity observations as the
promiscuous receiver. The default profile also falls back to this scan if
sniffer initialization fails, so the set and number of tracked MACs can
change with the acquisition mode.

RSSI, channel, frame subtype, and parsed SSID are observations. Filtered RSSI
and packet rate are calculated from observations. The displayed distance is
estimated from RSSI and calibration parameters, not measured by ranging.
Approaching/moving-away is a trend inferred from recent RSSI samples. AP/client
roles in the terminal are guesses based on accumulated beacon, probe-request,
and probe-response counts; a network-name keyword or local manufacturer
lookup is only a clue. None of these derived values confirms device identity,
physical distance, or intent.

On Linux, the terminal can use the local Nmap `nmap-mac-prefixes` database for
a manufacturer hint. Set `NMAP_MAC_PREFIXES` to another local copy if needed.
Locally administered MAC addresses are not looked up because they may be
randomized. A manufacturer hint does not identify a device type.

## Risk scoring and alerts

The risk score is calculated independently for each tracked MAC by
[`RiskEngine`](src/alert/risk_engine.cpp). The current weights and thresholds
come from [`include/config.h`](include/config.h):

| Factor | Exact condition | Points |
|---|---|---:|
| Unknown | MAC is not marked KNOWN | +30 |
| Strong signal | Filtered RSSI is **≥ −55 dBm** | +25 |
| Persistent | At least **30 observations**, **or** at least **60 seconds** since first seen | +20 |
| Approaching | RSSI trend change is **≥ +3 dB** | +15 |
| High activity | Estimated rate is **≥ 60 packets/minute** | +10 |

The score is capped at 100. Level boundaries are inclusive as follows:

| Score | Level |
|---:|---|
| 0–30 | LOW |
| 31–60 | MEDIUM |
| 61–100 | HIGH |

For example, an UNKNOWN MAC with filtered RSSI at least −55 dBm and satisfying
the persistence condition, but with no approaching or high-activity
contribution, scores `30 + 25 + 20 = 75` (HIGH). After the user successfully
marks it KNOWN, the unknown contribution is removed: `25 + 20 = 45` (MEDIUM).
This assumes the other observations and conditions have not changed. The score
is a prioritization heuristic, not a probability of danger. The host tests
exercise selected score and level cases, but do not explicitly test this exact
75-to-45 example.

The LED is a global alert: the firmware scans **all tracked MACs** and turns
the alert condition on when any one reaches HIGH, even if the OLED is filtered
to KNOWN or UNKNOWN. HIGH must persist for 3 seconds before the alert activates.
After no tracked MAC is HIGH for 5 seconds, the alert turns off; the controller
then observes the configured quiet period (60 seconds by default) before
another activation. The LED can be disabled through the persistent settings
command `E0`.

The `PERSISTENT` factor has two alternative triggers. It can be added after 30
observations, but it can also be added solely because 60 seconds have elapsed
since `firstSeen`; repeated observations are not required for the time-based
condition while the MAC remains tracked.

## Calibration and persistent settings

The default RSSI reference is `−50 dBm` at 1 m and the path-loss exponent is
`2.0`. These are placeholders, not measurements from a particular board or
room. Keep the ESP32 and a stable Wi-Fi transmitter in fixed orientations.
Collect repeated RSSI samples at a measured 1 m and use a representative value
as the reference. Repeat at known distances greater than 1 m and estimate the
path-loss exponent for each distance:

```text
n = (RSSI_at_1m - RSSI_at_distance) / (10 * log10(distance_in_meters))
```

Use a representative exponent, update the settings, then repeat measurements
to assess variation from obstructions, antenna orientation, and multipath.
These calculations provide a relative distance estimate only. See the fuller
[RSSI calibration procedure](docs/hardware.md#rssi-calibration-procedure).

Settings are stored in ESP32 NVS and loaded at startup:

- RSSI-at-1-meter reference and path-loss exponent
- Alert quiet period and LED enable/disable state
- Up to 32 KNOWN MAC addresses

The active device table, RSSI samples, timestamps, packet counters, trends,
distance estimates, and risk scores are rebuilt from new observations after
restart. SSID and device role guesses are not persistent user labels. The
runtime table holds up to 32 MACs; entries unseen for five minutes expire,
and table pressure can evict a lower-activity UNKNOWN entry.

Configuration commands are entered in the **PlatformIO serial monitor** at
115200 baud, one line followed by Enter; the interactive terminal does not
pass these parameter strings through. For example:

```text
C:-50,2.0
Q60000
E1
E0
```

`C:<rssi_at_1m>,<path_loss_exponent>` validates and applies the calibration,
then attempts to save it; the handler reports a save error on serial.
`Q<milliseconds>` sets the quiet period, and `E1`/`E0` enable/disable the LED.
Close the monitor before starting `make simulator`, since both programs need
the same serial port. The `Q` and `E` handlers currently do not report an NVS
write failure, so verify those settings after reboot if persistence matters.

## Project layout

```text
src/
  main.cpp                 Firmware setup and main loop
  wifi/                    Wi-Fi reception, scanning, parsing, and channel hopping
  tracking/                MAC tracking, RSSI filtering, distance, and navigation
  alert/                   Risk scoring and LED alert timing
  ui/                      Physical buttons and OLED rendering
  storage/                 Persistent settings and NVS
include/
  config.h                 Shared pin, timing, and risk configuration
  <matching groups>/       Headers organized to match src/
test/                      Native host tests
tools/
  serial_terminal.cpp      Interactive USB serial terminal for a board
docs/
  hardware.md              Wiring and physical calibration notes
platformio.ini             Firmware profiles and native test configuration
Makefile                   Build, upload, test, monitor, and terminal targets
```

To change score rules, start with [`src/alert/risk_engine.cpp`](src/alert/risk_engine.cpp)
and [`include/config.h`](include/config.h); to follow navigation behavior, start
with [`src/tracking/device_navigator.cpp`](src/tracking/device_navigator.cpp).

## Build, tests and troubleshooting

Run the host tests and build the terminal without connecting a board:

```sh
pio test -e native
make .build/simulator
```

Build either firmware profile:

```sh
pio run -e esp32dev
pio run -e esp32dev-scan
```

`make check` runs native tests, builds the terminal, and builds the firmware
for `ENV` (default `esp32dev`). Common targets include `make build`,
`make upload PORT=/dev/ttyUSB0`, `make monitor PORT=/dev/ttyUSB0`,
`make simulator PORT=/dev/ttyUSB0`, `make size`, and `make clean`.
`make simulator` requires a connected board; `make .build/simulator` only
compiles the host program. Host tests exercise portable logic such as tracking,
risk scoring, parsing, and navigation. They do not verify the OLED, physical
buttons, NVS hardware writes, Wi-Fi reception, or LED wiring. No hardware
verification is implied by a successful build or host test.

| Symptom | Check |
|---|---|
| No USB port is listed | Run `make ports`; check that the cable supports data, then select the reported ESP32 port explicitly with `PORT=...`. On Linux, check serial-device group permissions. |
| Terminal cannot open the port or receives no data | Close PlatformIO monitor or any other serial program using that port. Confirm the firmware is uploaded, then run `make simulator PORT=<reported-port>`. |
| OLED stays on `Scanning...` | Check serial startup output for sniffer initialization failure or scanner fallback. `Scanning...` means no trackable entry is currently in the table; it is not proof that no Wi-Fi transmissions exist. |
| Device count changes in scan fallback | This mode reports scan-discoverable networks, mainly access points, rather than the individual client/frame observations collected by promiscuous mode. |
| MARK reports `Save failed` or KNOWN is lost after reboot | Check the serial output for `NVS unavailable`; verify the board is running the current firmware and retry MARK. |

## Known limitations

- The filtered OLED list is not currently rendered from the filtered device
  sequence. In UNKNOWN/KNOWN mode its rows and selection marker can differ
  from the MAC selected by navigation; physical MARK acts on the selected MAC,
  which may not be the row under `>`. The terminal resolves rows using the
  firmware-reported selected MAC and is the safer option for filtered marking.
- When a selected MAC expires, the loop synchronizes navigation to a fallback
  item before processing debounced physical button events. If MARK is accepted
  in that same loop iteration, the fallback MAC may be marked; check the
  selected address in the terminal before marking when a source has just
  disappeared.
- The `PERSISTENT` time rule can add 20 points after 60 seconds from first
  detection even without 30 observations.
- RSSI-derived distance/trend and AP/client role/name clues are approximate;
  randomized MAC addresses, channel hopping, scan visibility, multipath, and
  device behavior affect what can be observed.
- Risk scores are heuristics over metadata and cannot establish that a device
  is a camera, microphone, malicious, or intentionally monitoring anyone.
