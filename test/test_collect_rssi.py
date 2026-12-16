import csv
import io
import unittest
from contextlib import redirect_stdout
from unittest.mock import patch

from tools.collect_rssi import (
    DISTANCES_M,
    FreshRSSIReader,
    collect,
    normalize_mac,
    parse_device_record,
)


class FakeSerial:
    def __init__(self):
        self.lines = []
        self.reset = False

    def readline(self):
        return self.lines.pop(0) if self.lines else b""

    def reset_input_buffer(self):
        self.reset = True


def device_record(mac, rssi, seen, age=0):
    return (
        "@DEVICE|0|0|{}|iPhoneHotspot|{}|-60.0|6|{}|{}|{}|-1.0|STABLE|0|LOW|30|1|8|0|0|0"
    ).format(mac, rssi, seen, seen, age)


class CollectRssiTests(unittest.TestCase):
    def test_normalizes_colon_and_hyphen_mac(self):
        self.assertEqual(
            "AA:BB:CC:DD:EE:FF", normalize_mac("aa-bb-cc-dd-ee-ff"))

    def test_parses_raw_rssi_and_seen_from_firmware_record(self):
        self.assertEqual(
            ("AA:BB:CC:DD:EE:FF", -57, 14),
            parse_device_record(
                device_record("AA:BB:CC:DD:EE:FF", -57, 14)))

    def test_rejects_stale_malformed_and_invalid_device_records(self):
        mac = "AA:BB:CC:DD:EE:FF"
        self.assertIsNone(parse_device_record(
            device_record(mac, -57, 14, age=20)))
        self.assertIsNone(parse_device_record(
            device_record(mac, -57, 14, age=-1)))
        self.assertIsNone(parse_device_record(
            device_record(mac, 1, 14)))
        self.assertIsNone(parse_device_record(
            device_record("01:BB:CC:DD:EE:FF", -57, 14)))
        self.assertIsNone(parse_device_record("@DEVICE|short"))

    def test_rejects_zero_and_multicast_macs(self):
        for mac in ("00:00:00:00:00:00", "01:00:5E:00:00:01"):
            with self.assertRaises(ValueError):
                normalize_mac(mac)

    def test_only_returns_rssi_when_target_seen_count_advances(self):
        connection = FakeSerial()
        reader = FreshRSSIReader(connection, "AA:BB:CC:DD:EE:FF")
        self.assertIsNone(reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -60, 10)))
        self.assertIsNone(reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -61, 10)))
        self.assertEqual(-58, reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -58, 11)))

    def test_ignores_other_macs_and_rebaselines_after_counter_reset(self):
        reader = FreshRSSIReader(FakeSerial(), "AA:BB:CC:DD:EE:FF")
        self.assertIsNone(reader.process_line(
            device_record("00:11:22:33:44:55", -40, 4)))
        self.assertIsNone(reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -60, 20)))
        self.assertIsNone(reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -60, 1)))
        self.assertEqual(-59, reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -59, 2)))

    def test_rebaselines_when_firmware_uptime_resets(self):
        reader = FreshRSSIReader(FakeSerial(), "AA:BB:CC:DD:EE:FF")
        reader.process_line("@SCREEN|10000|1|0|0|1")
        self.assertIsNone(reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -60, 10)))
        reader.process_line("@SCREEN|500|0|0|0|0")
        self.assertIsNone(reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -59, 1)))
        self.assertEqual(-58, reader.process_line(
            device_record("AA:BB:CC:DD:EE:FF", -58, 2)))

    def test_collection_writes_exactly_two_columns_and_40_samples(self):
        connection = FakeSerial()
        for _distance in DISTANCES_M:
            for seen in range(1, 10):
                line = device_record(
                    "AA:BB:CC:DD:EE:FF", -50 - seen, seen)
                connection.lines.append(line.encode("ascii") + b"\n")

        output = io.StringIO()
        with patch("builtins.input", return_value=""), \
                patch.object(FreshRSSIReader, "stabilize"), \
                redirect_stdout(io.StringIO()):
            count = collect(
                connection, "AA:BB:CC:DD:EE:FF", output)

        rows = list(csv.reader(io.StringIO(output.getvalue())))
        self.assertEqual(40, count)
        self.assertEqual(["distance_m", "rssi_dbm"], rows[0])
        self.assertEqual(41, len(rows))
        self.assertEqual(8, sum(row[0] == "1" for row in rows[1:]))
        self.assertEqual(8, sum(row[0] == "5" for row in rows[1:]))


if __name__ == "__main__":
    unittest.main()
