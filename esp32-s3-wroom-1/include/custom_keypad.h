#ifndef CUSTOM_KEYPAD_H
#define CUSTOM_KEYPAD_H

#include <Arduino.h>
#include <Wire.h>

// ==============================================================================
// CẤU HÌNH GIAO TIẾP I2C CHO MẠCH MỞ RỘNG KEYPAD (PCF8575 16 chân, hoặc PCF8574 / PCF8574A 8 chân)
// ==============================================================================
#define KEYPAD_I2C_SDA     21   // Chân I2C SDA nối GPIO 21 của ESP32-S3
#define KEYPAD_I2C_SCL     14   // Chân I2C SCL nối GPIO 14 của ESP32-S3

// ==============================================================================
// SƠ ĐỒ KẾT NỐI BÀN PHÍM MA TRẬN 4x4 VỚI CÁC CHÂN P0 -> P7 TRÊN MẠCH MỞ RỘNG:
// - P0: Hàng 1 (Row 1)
// - P1: Hàng 2 (Row 2)
// - P2: Hàng 3 (Row 3)
// - P3: Hàng 4 (Row 4)
// - P4: Cột 1  (Col 1)
// - P5: Cột 2  (Col 2)
// - P6: Cột 3  (Col 3)
// - P7: Cột 4  (Col 4)
//
// Ma trận phím:
//        P4(C1)  P5(C2)  P6(C3)  P7(C4)
// P0(R1)   '1'     '2'     '3'     'A'
// P1(R2)   '4'     '5'     '6'     'B'
// P2(R3)   '7'     '8'     '9'     'C'
// P3(R4)   '*'     '0'     '#'     'D'
// ==============================================================================

// ==============================================================================
// CHẾ ĐỘ NỐI KEYPAD
//   0 = Qua mạch mở rộng PCF8575 (P0..P3 = hàng, P4..P7 = cột) - MẶC ĐỊNH, dùng với camera.
//         Mạch mở rộng nối SDA = GPIO 21, SCL = GPIO 14. Code giao tiếp bằng I2C PHẦN MỀM (bit-bang)
//         nên KHÔNG chiếm cổng I2C phần cứng thứ 2 (Wire1) - cổng này camera dùng cho SCCB.
//   1 = Nối THẲNG vào GPIO ESP32 (hàng 4,5,6,7 | cột 15,16,17,18).
//         CHỈ dùng khi camera tắt (USE_CAMERA = 0) vì các chân này trùng chân camera.
// ==============================================================================
#ifndef KEYPAD_DIRECT_GPIO
#define KEYPAD_DIRECT_GPIO 0
#endif

// Loại mạch mở rộng:
//   1 = PCF8575 (16 chân P00..P07 + P10..P17, giao tiếp 2 byte)  - MẶC ĐỊNH
//   0 = PCF8574 / PCF8574A (8 chân, giao tiếp 1 byte)
// Với PCF8575: keypad dùng P00..P07 (viết tắt P0..P7). Cổng 1 (P10..P17) là ngõ vào dùng cho
// công tắc cửa: P10 = cửa 1, P11 = cửa 2 (công tắc nối chân đó xuống GND) - xem sensors.h.
#ifndef KEYPAD_EXPANDER_16BIT
#define KEYPAD_EXPANDER_16BIT 1
#endif

// Chân mạch mở rộng (0..7 = P0..P7) của từng hàng/cột. Dùng lệnh KEYLEARN để máy tự dò nếu không chắc.
#define KEYPAD_PCF_ROW_BITS {7, 6, 5, 4}
#define KEYPAD_PCF_COL_BITS {3, 2, 1, 0}

void Keypad_Init(void);
void Keypad_Learn(void);   // Tự dò dây keypad -> mạch mở rộng (lệnh KEYLEARN)
char Keypad_GetKey(void);
bool Keypad_IsConnected(void);

// Đọc cổng 1 (P10..P17) của PCF8575: bit0 = P10, bit1 = P11, ... (1 = mức cao, 0 = nối GND).
// Trả về false nếu không dùng PCF8575 / chưa kết nối / đọc lỗi.
bool Expander_ReadPort1(uint8_t &v);

#endif // CUSTOM_KEYPAD_H
