# IoT Sentinel — trạng thái và lộ trình

Tài liệu này phản ánh mã nguồn hiện tại, không phải checklist khởi tạo ban
đầu. Các kết quả thử nghiệm vật lý được ghi rõ là do báo cáo nhóm cung cấp;
build và test trong repository không thay thế việc xác minh trên ESP32 thật.

## Đã triển khai

- Thu nhận metadata Wi-Fi 2.4 GHz bằng promiscuous sniffer, channel hopping
  1–13 với dwell danh định 500 ms, cùng profile scanner dự phòng.
- Theo dõi tối đa 64 MAC; lọc RSSI moving average 8 mẫu, ước lượng khoảng
  cách tương đối, quản lý KNOWN/UNKNOWN và thông tin hoạt động.
- OLED, 5 nút nhấn, Risk Engine, alert controller và LED cảnh báo GPIO 25.
- Lưu cấu hình và tối đa 32 MAC KNOWN trong một NVS record có version và
  checksum; hỗ trợ migration từ các key cũ.
- Kiểm tra freshness: sau hơn 20 giây không có quan sát, dữ liệu RSSI/trend,
  activity, distance và persistence không còn đóng góp vào risk; MAC được
  giữ tối đa 5 phút trước khi expire.
- Serial report theo chu kỳ 5 giây, dữ liệu `@DEVICE` có 21 trường; parser
  terminal và RSSI collector xử lý dữ liệu có kiểm tra.
- Host-only OLED/feature simulator và Python collector 40 mẫu (8 mẫu ở mỗi
  khoảng cách 1–5 m).

## Kiểm tra tự động gần nhất

Lệnh `make check` đã hoàn tất thành công trong lần kiểm tra cuối:

- Native Unity tests: 18/18 PASS.
- RSSI collector tests: 8/8 PASS.
- Host serial terminal và simulator: biên dịch thành công.
- Firmware profile `esp32dev` và `esp32dev-scan`: build thành công.
- RAM/Flash được PlatformIO báo cáo:
  - `esp32dev`: 81,940 / 327,680 bytes RAM (25.0%); 793,165 / 1,310,720
    bytes Flash (60.5%).
  - `esp32dev-scan`: 81,940 / 327,680 bytes RAM (25.0%); 789,933 /
    1,310,720 bytes Flash (60.3%).

Các con số trên là build host hiện tại, không phải phép đo tiêu thụ điện hoặc
kiểm thử NVS trên bo mạch.

## Kết quả phần cứng được báo cáo

Báo cáo nhóm ghi nhận nguyên mẫu ESP32 DevKit V1 và 11/11 hạng mục kiểm tra
phần cứng đã hoàn tất; báo cáo cũng phân tích 40 mẫu RSSI từ iPhone 11
Personal Hotspot trong phòng kín, tại 1–5 m. Đây là kết quả do nhóm báo cáo,
không được xác minh lại trong lượt build/test hiện tại. Phân tích offline
không xác nhận calibration đã được ghi và đọc lại từ NVS.

Chi tiết số liệu, sai số và giới hạn phép đo nằm trong
[hardware notes](docs/hardware.md#reported-40-sample-experiment). Không xem
RSSI là phép đo khoảng cách chính xác hoặc bằng chứng nhận diện loại thiết bị.

## Việc cần làm tiếp

1. Nạp cả hai firmware profile lên ESP32 DevKit V1; xác minh OLED, nút,
   channel hopping, scanner fallback và LED trên phần cứng thật.
2. Kiểm tra NVS qua mất nguồn/khởi động lại: cấu hình, migration, dữ liệu
   hỏng và kết quả lưu thất bại.
3. Nếu dùng calibration indoor, xác nhận `CAL:SHOW` sau reboot và ghi lại
   setup, BSSID, hướng anten, thời điểm và điều kiện đo.
4. Lặp phép đo RSSI qua nhiều phiên độc lập; lưu dữ liệu đồng bộ để đánh giá
   độ lặp lại và Moving Average. Bộ CSV lịch sử hiện chỉ có hai cột.
5. Đánh giá mạch LED và thiết kế vỏ; kiểm tra nhiệt, nguồn và ảnh hưởng hướng
   anten trước khi gọi đây là thiết bị cầm tay hoàn chỉnh.

Phạm vi ET2041E mở rộng bằng BJT/MOSFET hoặc mạch characterization chưa được
xác nhận trong mã nguồn hiện tại; cần xem là phần việc riêng nếu yêu cầu môn
học đòi hỏi.

## Tài liệu liên quan

- [README](README.md): cài đặt, build, điều khiển và dùng collector.
- [Final specification](docs/FINAL_SPEC.md): cấu hình, risk, Serial và NVS.
- [Final changelog](docs/FINAL_CHANGELOG.md): các thay đổi và kết quả xác minh.
- [Hardware notes](docs/hardware.md): pinout, calibration và dữ liệu báo cáo.
