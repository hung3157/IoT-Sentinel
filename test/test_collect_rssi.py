import unittest

from tools.collect_rssi import FreshRSSIReader, normalize_mac, parse_device_record


class FakeSerial:
    def __init__(self):
        self.lines = []
        self.reset = False

    def reset_input_buffer(self):
        self.reset = True


def device_record(mac, rssi, seen):
    return (
        "@DEVICE|0|0|{}|iPhoneHotspot|{}|-60.0|6|{}|{}|0|-1.0|STABLE|0|LOW|30|1|8|0|0|0"
    ).format(mac, rssi, seen, seen)


class CollectRssiTests(unittest.TestCase):
    def test_normalizes_colon_and_hyphen_mac(self):
        self.assertEqual(
            "AA:BB:CC:DD:EE:FF", normalize_mac("aa-bb-cc-dd-ee-ff"))

    def test_parses_raw_rssi_and_seen_from_firmware_record(self):
        self.assertEqual(
            ("AA:BB:CC:DD:EE:FF", -57, 14),
            parse_device_record(
                device_record("AA:BB:CC:DD:EE:FF", -57, 14)))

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


if __name__ == "__main__":
    unittest.main()
