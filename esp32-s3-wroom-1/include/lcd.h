#ifndef LCD_H
#define LCD_H

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "rw_to_flash.h"
#include "i2c_mux.h"

// LCD 2004 (20 cột x 4 hàng) + module I2C, nối qua kênh 2 của PCA9548A (SD2/SC2)
#define LCD_I2C_ADDR   0x27   // Nếu LCD không lên, thử 0x3F
#define LCD_COLS       20
#define LCD_ROWS       4

extern LiquidCrystal_I2C lcd;

// Dùng 2 hàm này thay cho lcd.clear()/lcd.backlight() trực tiếp (đã tự chọn kênh mux)
void LCDClear(void);
void LCDSetBacklight(bool on);
void LCDShowStatusLine(const char* text);   // Ghi đè dòng 4 (hàng 3) - dùng hiện khoảng cách ToF

void LCDInit(void);
void LCDReady(bool slot1_occupied, bool slot2_occupied);
void LCDShowDeliveryInfo(const QRCode_Data &data, uint8_t slot_id);
void LCDShowKeypadInput(const char* input_buf);
void LCDShowWrongPassword(void);
void LCDShowOpenCabinet(uint8_t slot_id);
void LCDShowDoorAction(uint8_t slot_id, uint8_t flag);
void LCDShowSuccess(uint8_t slot_id, uint8_t flag);
void LCDShowError(const char* line1, const char* line2 = "");
void LCDPrintQR(const char *payload, int len);

#endif // LCD_H
