# Smart Locker 2 ngăn — ESP32-S3 WROOM N16R8 CAM

Quét QR giao hàng (camera) hoặc nhập mật khẩu bằng keypad để mở ngăn tủ. PlatformIO + Arduino.

## Sơ đồ nối chân

| Thiết bị | GPIO / chân | Ghi chú |
|---|---|---|
| I2C chính (Wire) | SDA 3, SCL 41 | PCA9548A (0x70): kênh 0 = ToF ngăn 1, kênh 1 = ToF ngăn 2, kênh 2 = LCD 2004 |
| Mạch mở rộng PCF8575 | SDA 21, SCL 14 | I2C phần mềm, địa chỉ 0x20..0x27 (A0..A2 = GND -> 0x20) |
| Keypad 4x4 | P0..P7 của PCF8575 | Chân keypad 1..4 -> P0..P3 (hàng), 5..8 -> P4..P7 (cột). Nên có trở kéo lên 10k cho P4..P7 |
| Công tắc cửa | P10 (cửa 1), P11 (cửa 2) | Công tắc/MC-38 nối chân đó xuống GND. Chỉ dùng khi `USE_DOOR_SWITCH=1` |
| Servo khóa | GPIO 48 (ngăn 1), 40 (ngăn 2) | Nguồn 5V riêng, GND chung |
| LED ngăn | GPIO 42 (ngăn 1), 2 (ngăn 2) | Sáng = có hàng |
| Buzzer | GPIO 47 | |
| Camera | GPIO 4-13, 15-18 | Pinout ESP32-S3-EYE, có sẵn trên kit CAM |

## Cờ cấu hình
- `USE_CAMERA` (platformio.ini, mặc định 1): bật camera + quét QR.
- `KEYPAD_DIRECT_GPIO` (mặc định 0): 1 = keypad nối thẳng GPIO 4-7/15-18, chỉ dùng khi `USE_CAMERA=0`.
- `KEYPAD_EXPANDER_16BIT` (mặc định 1): 1 = PCF8575, 0 = PCF8574/8574A.
- `USE_DOOR_SWITCH` (sensors.h, mặc định 0): 0 = bỏ qua công tắc cửa, chờ `NO_SWITCH_WAIT_MS` rồi tự khóa.
- `DOOR_SWITCH_ON_EXPANDER` (mặc định 1): công tắc cửa ở P10/P11; 0 = GPIO 38/39.
- `DOOR_SWITCH_OPEN_IS_LOW` (mặc định 1): 1 = LOW là cửa mở; 0 = HIGH là cửa mở (MC-38 nối GND).

## Lệnh Serial (115200)
`QR MaDH:123 NVGH:NV1 KH:456` · `LIST` · `CLEAR` · `TOF` · `KEYLEARN`

Mã QR đơn hàng: `MaDH:<mã> NVGH:<tên> KH:<mã khách>` — mỗi trường tối đa 15 ký tự, không khoảng trắng/dấu phẩy.
Mật khẩu lấy hàng (keypad): mã đơn hoặc mã khách, bấm `#` xác nhận, `*` xóa.
