# Final hardening changelog

This document summarizes the final implementation pass. It does not claim
that physical-board behavior was re-tested.

## Firmware

- Centralized timing, pin, freshness, capacity, calibration, risk, and report
  defaults; used rollover-safe elapsed-time checks for timers.
- Reworked device freshness and presence sessions so stale observations do
  not contribute RSSI/trend/activity/distance/persistence risk; reset signal
  history after a long gap.
- Added RSSI and calibration input validation, safe distance-estimate updates,
  bounded known-device capacity, and transmitter-address parsing for
  management, data, WDS, and supported control frames.
- Added versioned/checksummed settings records, validation and legacy-key
  migration; report write failures and roll back runtime state when a write
  fails. NVS behavior still needs physical-device testing.
- Separated alert state from LED output and removed startup LED flashes;
  startup/initial discovery leaves the LED off.
- Hardened serial command parsing and retained the 21-field `@DEVICE` record.
  Serial reports are paced, and queued human-readable logs wait until a
  machine-readable report is complete.
- Improved channel-hopper error handling and scanner output.

## Host tools and tests

- Hardened the serial terminal's record parsing, input bounds, disconnect
  handling, and partial writes.
- Hardened the RSSI collector's MAC/RSSI/age/SEEN validation, uptime-reset
  handling, fresh-observation logic, immediate CSV flushes, and retry prompts.
- Added `tools/requirements.txt` pinning pyserial 3.5.
- Expanded native and Python regression coverage for stale recovery,
  rollover-safe alerts, settings-record validation, known-MAC limits,
  transmitter-address parsing, malformed/stale serial records, and reboot
  counter resets.
- Updated `make test` and `make check` to include Python tests, host tools, and
  both firmware profiles.

## Verification

`make check` passed:

- Native Unity tests: 18/18.
- RSSI collector unit tests: 8/8.
- Host serial terminal and native simulator compile with `-Wall -Wextra
  -Werror`.
- `esp32dev` build: RAM 81,940 / 327,680 bytes (25.0%); Flash 793,165 /
  1,310,720 bytes (60.5%).
- `esp32dev-scan` build: RAM 81,940 / 327,680 bytes (25.0%); Flash 789,933 /
  1,310,720 bytes (60.3%).

No firmware was flashed during this pass. OLED, buttons, LED, NVS migration
and persistence, Wi-Fi observations, and RSSI calibration were not verified
on physical hardware. The separate final report records group-reported
hardware checks and an indoor 40-sample RSSI experiment; see
[`hardware.md`](hardware.md#reported-40-sample-experiment) for provenance and
limitations.
