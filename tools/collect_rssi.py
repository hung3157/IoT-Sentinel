#!/usr/bin/env python3
"""Collect fresh raw RSSI samples from IoT Sentinel over USB Serial."""

import argparse
import csv
import re
import sys
import time
from pathlib import Path

BAUD_RATE = 115200
SAMPLE_COUNT = 8
DISTANCES_M = (1, 2, 3, 4, 5)
STABILIZE_SECONDS = 7
NO_DATA_TIMEOUT_SECONDS = 30
MAX_RECORD_AGE_SECONDS = 20
OUTPUT_FILE = Path("rssi_measured.csv")
DEVICE_FIELD_COUNT = 21
UINT32_MAX = (1 << 32) - 1


def normalize_mac(value):
    compact = value.strip().replace(":", "").replace("-", "")
    if not re.fullmatch(r"[0-9a-fA-F]{12}", compact):
        raise ValueError("MAC/BSSID phải gồm 12 ký tự hex.")
    normalized = ":".join(
        compact[index:index + 2] for index in range(0, 12, 2)).upper()
    octets = bytes.fromhex(compact)
    if not any(octets) or octets[0] & 1:
        raise ValueError("MAC/BSSID phải là địa chỉ unicast hợp lệ.")
    return normalized


def parse_device_record(line):
    """Return (MAC, raw RSSI, SEEN) from the firmware's @DEVICE record."""
    fields = line.strip().split("|")
    if len(fields) != DEVICE_FIELD_COUNT or fields[0] != "@DEVICE":
        return None
    try:
        mac = normalize_mac(fields[3])
        rssi = int(fields[5])
        seen = int(fields[9])
        age = int(fields[10])
    except ValueError:
        return None
    if not -127 <= rssi <= 0 or not 0 <= seen <= UINT32_MAX:
        return None
    if not 0 <= age < MAX_RECORD_AGE_SECONDS:
        return None
    return mac, rssi, seen


class FreshRSSIReader:
    """Accept an RSSI value only when the firmware's SEEN count advances."""

    def __init__(self, connection, target_mac):
        self.connection = connection
        self.target_mac = target_mac
        self.last_seen = None
        self.last_screen_time = None
        self.target_seen = False

    def process_line(self, line):
        fields = line.strip().split("|")
        if fields and fields[0] == "@SCREEN" and len(fields) == 6:
            try:
                screen_time = int(fields[1])
            except ValueError:
                return None
            if not 0 <= screen_time <= UINT32_MAX:
                return None
            if self.last_screen_time is not None:
                elapsed = (screen_time - self.last_screen_time) & UINT32_MAX
                if elapsed > UINT32_MAX // 2:
                    self.last_seen = None
                    self.target_seen = False
            self.last_screen_time = screen_time
            return None

        record = parse_device_record(line)
        if record is None or record[0] != self.target_mac:
            return None

        _, rssi, seen = record
        self.target_seen = True
        if self.last_seen is None or seen < self.last_seen:
            self.last_seen = seen
            return None
        if seen == self.last_seen:
            return None

        self.last_seen = seen
        return rssi

    def stabilize(self, seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            line = self.connection.readline()
            if line:
                self.process_line(line.decode("ascii", errors="replace"))

    def next_sample(self, timeout):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            line = self.connection.readline()
            if line:
                rssi = self.process_line(
                    line.decode("ascii", errors="replace"))
                if rssi is not None:
                    return rssi
        raise TimeoutError

    def reset_baseline(self):
        self.last_seen = None
        self.target_seen = False
        self.connection.reset_input_buffer()


def choose_port(requested_port, list_ports):
    if requested_port:
        return requested_port

    ports = list(list_ports.comports())
    if not ports:
        raise RuntimeError("Không tìm thấy cổng Serial. Kiểm tra cáp và ESP32.")

    print("Các cổng Serial:")
    for index, port in enumerate(ports, 1):
        print("  {}. {} — {}".format(index, port.device, port.description))
    while True:
        choice = input("Chọn số cổng hoặc nhập tên cổng (COM3, /dev/ttyUSB0): ")
        if choice.isdigit() and 1 <= int(choice) <= len(ports):
            return ports[int(choice) - 1].device
        if choice.strip():
            return choice.strip()
        print("Vui lòng chọn một cổng Serial.")


def choose_mac(requested_mac):
    while True:
        value = requested_mac or input("Nhập MAC/BSSID hotspot iPhone: ")
        try:
            return normalize_mac(value)
        except ValueError as error:
            print(error)
            if requested_mac:
                raise


def confirm_output():
    if not OUTPUT_FILE.exists():
        return True
    answer = input(
        "{} đã tồn tại. Ghi đè? [y/N]: ".format(OUTPUT_FILE))
    return answer.strip().lower() in ("y", "yes")


def collect(connection, target_mac, output):
    reader = FreshRSSIReader(connection, target_mac)
    writer = csv.writer(output)
    writer.writerow(("distance_m", "rssi_dbm"))
    output.flush()
    total_samples = 0

    for distance in DISTANCES_M:
        input(
            "\nĐặt ESP32 cách hotspot {} m rồi nhấn Enter...".format(distance))
        reader.reset_baseline()
        print("Đợi {} giây ổn định...".format(STABILIZE_SECONDS))
        reader.stabilize(STABILIZE_SECONDS)
        if not reader.target_seen:
            print("Chưa thấy BSSID mục tiêu trong bản tin mới; tiếp tục chờ.")

        readings = []
        while len(readings) < SAMPLE_COUNT:
            try:
                rssi = reader.next_sample(NO_DATA_TIMEOUT_SECONDS)
            except TimeoutError:
                print(
                    "Chưa có RSSI mới của {} trong {} giây.".format(
                        target_mac, NO_DATA_TIMEOUT_SECONDS))
                answer = input(
                    "Enter: tiếp tục chờ; r: thử lại mẫu hiện tại; "
                    "q: dừng và giữ CSV hiện có: ").strip().lower()
                if answer == "q":
                    print("Đã dừng; các mẫu đã thu vẫn được lưu.")
                    return total_samples
                if answer == "r":
                    reader.reset_baseline()
                continue

            readings.append(rssi)
            total_samples += 1
            writer.writerow((distance, rssi))
            output.flush()
            print(
                "Khoảng cách {} m: mẫu {}/{} — {} dBm".format(
                    distance, len(readings), SAMPLE_COUNT, rssi))

        average = sum(readings) / len(readings)
        print("Trung bình tại {} m: {:.2f} dBm".format(distance, average))

    print("Hoàn tất: {} mẫu đã lưu vào {}.".format(
        total_samples, OUTPUT_FILE))
    return total_samples


def main():
    parser = argparse.ArgumentParser(
        description="Thu RSSI thô từ ESP32 IoT Sentinel vào CSV.")
    parser.add_argument("--port", help="Cổng Serial, ví dụ COM3 hoặc /dev/ttyUSB0")
    parser.add_argument("--mac", help="MAC/BSSID hotspot cần theo dõi")
    args = parser.parse_args()

    try:
        if not confirm_output():
            print("Đã hủy; file CSV hiện có được giữ nguyên.")
            return 1

        import serial
        from serial.tools import list_ports

        port = choose_port(args.port, list_ports)
        target_mac = choose_mac(args.mac)
        print("Kết nối {} tại {} baud; theo dõi {}.".format(
            port, BAUD_RATE, target_mac))
        with serial.Serial(port, BAUD_RATE, timeout=0.2) as connection:
            with OUTPUT_FILE.open("w", newline="", encoding="utf-8") as output:
                samples = collect(connection, target_mac, output)
        return 0 if samples == SAMPLE_COUNT * len(DISTANCES_M) else 1
    except ImportError:
        print(
            "Thiếu pyserial. Cài bằng: python -m pip install pyserial",
            file=sys.stderr)
    except (OSError, RuntimeError, ValueError) as error:
        print("Lỗi: {}".format(error), file=sys.stderr)
    except KeyboardInterrupt:
        print("\nĐã dừng; các mẫu đã thu được vẫn được lưu.")
        return 130
    return 1


if __name__ == "__main__":
    sys.exit(main())
