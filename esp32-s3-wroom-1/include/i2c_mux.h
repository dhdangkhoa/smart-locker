#ifndef I2C_MUX_H
#define I2C_MUX_H

#include <Arduino.h>
#include <Wire.h>

// ==============================================================================
// BUS I2C CHÍNH (Wire) -> PCA9548A -> CÁC THIẾT BỊ CON
//   ESP32-S3 GPIO 3  (SDA) -> SDA của PCA9548A
//   ESP32-S3 GPIO 41 (SCL) -> SCL của PCA9548A
//   Kênh 0 (SD0/SC0): ToF ngăn 1
//   Kênh 1 (SD1/SC1): ToF ngăn 2
//   Kênh 2 (SD2/SC2): LCD 2004 (module I2C)
// Chân A0/A1/A2 của PCA9548A nối GND -> địa chỉ 0x70 (code tự dò 0x70..0x77)
// ==============================================================================
#define I2C_MUX_SDA        3
#define I2C_MUX_SCL        41
#define I2C_MUX_FREQ       100000

#define I2C_MUX_CH_TOF_1   0
#define I2C_MUX_CH_TOF_2   1
#define I2C_MUX_CH_LCD     2

bool I2CMux_Init(void);               // An toàn khi gọi nhiều lần
bool I2CMux_IsConnected(void);
bool I2CMux_Select(uint8_t channel);  // Chỉ bật đúng 1 kênh (0..7)
void I2CMux_DisableAll(void);

#endif // I2C_MUX_H
