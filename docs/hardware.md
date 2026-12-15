# Hardware integration notes

## Current firmware pin defaults

| Component | ESP32 pin | Notes |
|---|---:|---|
| SSD1306 SDA | GPIO 21 | I2C |
| SSD1306 SCL | GPIO 22 | I2C |
| NEXT button | GPIO 32 | Active-low, `INPUT_PULLUP` |
| MODE button | GPIO 33 | Active-low, `INPUT_PULLUP` |
| PREV button | GPIO 26 | Active-low, `INPUT_PULLUP` |
| MARK button | GPIO 27 | Active-low, `INPUT_PULLUP` |
| FILTER button | GPIO 18 | Active-low, `INPUT_PULLUP` |
| Alert LED | GPIO 25 | Drive through a current-limiting resistor |

The OLED address defaults to `0x3C`. These are firmware defaults; verify the
specific development board and wiring before powering the circuit. Buttons
are active-low and use the ESP32 internal `INPUT_PULLUP`. GPIO 25 is used for
the external alert LED instead of the GPIO 2 strapping/onboard LED pin. The
external LED flashes three times (300 ms per state) during startup, stays on
during the initial 15-second device scan, then indicates active alerts. For
the firmware's active-high output, connect GPIO 25 through a current-limiting
resistor to the LED's anode (long leg), and connect its cathode (short leg) to
GND.

For five-button operation, connect one lead of each button to the listed GPIO
and the other lead to GND:

```text
GPIO 32 ---/ NEXT  \--- GND
GPIO 33 ---/ INSPECT\--- GND
GPIO 26 ---/ PREV  \--- GND
GPIO 27 ---/ MARK  \--- GND
GPIO 18 ---/ FILTER\--- GND
```

NEXT/PREV wrap through the filtered list. INSPECT/MODE opens and closes the
selected MAC details. MARK toggles KNOWN/UNKNOWN and saves it in NVS. FILTER
cycles ALL, UNKNOWN, and KNOWN. GPIO 26, 27, and 18 are ordinary output-capable
GPIOs with internal pull-ups and are not used for UART, OLED I2C, flash, or the
alert LED in this firmware.

The `esp32dev` PlatformIO profile passively observes Wi-Fi metadata in
promiscuous mode and hops channels 1–13 every 250 ms. Use
`pio run -e esp32dev-scan` to build the `WiFi.scanNetworks()` fallback. Neither
mode decodes payloads or collects credentials.

Connect the alert LED through a current-limiting resistor. Test the screen,
buttons, and LED on the actual board before using the handheld UI.

## RSSI calibration procedure

`RSSI_1m = -50 dBm` and `n = 2.0` are uncalibrated defaults in
`include/config.h`; no physical measurements are implied. Keep the ESP32
orientation and transmitter fixed, collect repeated RSSI readings at a
measured 1 m, and use a representative mean or median for `RSSI_1m`. Repeat at
several known distances greater than 1 m and calculate
`n = (RSSI_1m - RSSI_d) / (10 * log10(d))` for each one. Choose a representative
`n`, update the two configuration constants, rebuild, and repeat the
measurements. Record the setup, distances, sample method, and variability;
obstructions and multipath can materially change the estimate.

The displayed `DIST EST` is a relative estimate, not a measured range.
Likewise, Risk Score is a heuristic indicator, not proof of device identity
or intent. The firmware does not label devices as hidden cameras or
microphones.
