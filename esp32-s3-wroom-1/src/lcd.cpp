#include "lcd.h"

LiquidCrystal_I2C lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);

// Mọi thao tác với LCD đều phải chọn kênh 2 của PCA9548A trước
static inline void lcdSelect(void) {
    I2CMux_Select(I2C_MUX_CH_LCD);
}

// In 1 dòng đầy đủ 20 cột (tự xóa phần cũ, không cần lcd.clear() nên không nhấp nháy)
static void lcdLine(uint8_t row, const char* text) {
    char buf[LCD_COLS + 1];
    snprintf(buf, sizeof(buf), "%-20.20s", text ? text : "");
    lcd.setCursor(0, row);
    lcd.print(buf);
}

void LCDInit(void) {
    I2CMux_Init();
    lcdSelect();

    Wire.beginTransmission(LCD_I2C_ADDR);
    if (Wire.endTransmission() != 0) {
        Serial.printf("[LCD] CANH BAO: khong thay LCD tai 0x%02X tren kenh %d cua PCA9548A!\n",
                      LCD_I2C_ADDR, I2C_MUX_CH_LCD);
        Wire.beginTransmission(0x3F);
        if (Wire.endTransmission() == 0) {
            Serial.println("[LCD] Tim thay LCD tai 0x3F -> doi LCD_I2C_ADDR trong lcd.h thanh 0x3F");
        }
    }

    lcd.init();
    lcd.backlight();
    LCDReady(false, false);
}

void LCDClear(void) {
    lcdSelect();
    lcd.clear();
}

void LCDShowStatusLine(const char* text) {
    lcdSelect();
    lcdLine(3, text);
}

void LCDSetBacklight(bool on) {
    lcdSelect();
    if (on) lcd.backlight(); else lcd.noBacklight();
}

// S2: Hiển thị màn hình chờ và trạng thái các ngăn tủ
void LCDReady(bool slot1_occupied, bool slot2_occupied) {
    lcdSelect();
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("SMART LOCKER");

    lcd.setCursor(0, 1);
    lcd.print("Quet QR/Nhap ma");

    lcd.setCursor(0, 2);
    lcd.printf("Ngan 1: [%s]", slot1_occupied ? "CO HANG" : "TRONG");

    lcd.setCursor(0, 3);
    lcd.printf("Ngan 2: [%s]", slot2_occupied ? "CO HANG" : "TRONG");
}

// S3: Hiển thị thông tin đơn hàng khi quét QR
void LCDShowDeliveryInfo(const QRCode_Data &data, uint8_t slot_id) {
    lcdSelect();
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.printf("DH: %s", data.MaDH);

    lcd.setCursor(0, 1);
    lcd.printf("NV: %s", data.NVGH);

    lcd.setCursor(0, 2);
    lcd.printf("KH: %s", data.KH);

    lcd.setCursor(0, 3);
    lcd.printf("Chon Ngan: %d", slot_id);
}

// S4: Màn hình nhập mật khẩu từ Keypad (hiện các số đã bấm)
void LCDShowKeypadInput(const char* input_buf) {
    lcdSelect();
    char line[LCD_COLS + 1];

    lcdLine(0, "NHAP MA NHAN HANG:");   // theo smart-locker-main (bản cũ: "NHAP MAT KHAU:")
    snprintf(line, sizeof(line), "> %s_", input_buf ? input_buf : "");
    lcdLine(1, line);
    lcdLine(2, "[#]: Xac nhan");
    lcdLine(3, "[*]: Xoa/Huy");
}

// Mật khẩu sai
void LCDShowWrongPassword(void) {
    lcdSelect();
    lcd.clear();
    lcdLine(1, "NHAP SAI MAT KHAU");
    lcdLine(2, "Vui long thu lai");
}

// Mật khẩu đúng -> thông báo mở tủ số X
void LCDShowOpenCabinet(uint8_t slot_id) {
    lcdSelect();
    lcd.clear();
    char line[LCD_COLS + 1];
    snprintf(line, sizeof(line), "MO TU %d", slot_id);
    lcdLine(1, line);
    lcdLine(2, "Mat khau dung");
}

// S5: Mở ngăn tủ, hướng dẫn thao tác đóng/mở
void LCDShowDoorAction(uint8_t slot_id, uint8_t flag) {
    lcdSelect();
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.printf("MO NGAN SO: %d", slot_id);   // theo smart-locker-main (bản cũ: "MO TU %d")

    lcd.setCursor(0, 1);
    if (flag == 0) {
        lcd.print("Vui long dat hang");
    } else {
        lcd.print("Vui long lay hang");
    }

    lcd.setCursor(0, 2);
    lcd.print("va dong cua lai!");

    lcd.setCursor(0, 3);
    lcd.print("Cho dong cua...");
}

// S6 & S7: Thông báo giao dịch thành công
void LCDShowSuccess(uint8_t slot_id, uint8_t flag) {
    lcdSelect();
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("== THANH CONG ==");

    lcd.setCursor(0, 1);
    if (flag == 0) {
        lcd.printf("Da giao Ngan %d", slot_id);
    } else {
        lcd.printf("Da lay tu Ngan %d", slot_id);
    }

    lcd.setCursor(0, 2);
    lcd.print("Cam on ban!");
}

// Hiển thị thông báo lỗi
void LCDShowError(const char* line1, const char* line2) {
    lcdSelect();
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("*** THONG BAO ***");

    if (line1) {
        lcd.setCursor(0, 1);
        lcd.print(line1);
    }
    if (line2 && strlen(line2) > 0) {
        lcd.setCursor(0, 2);
        lcd.print(line2);
    }
}

void LCDPrintQR(const char *payload, int len) {
    QRCode_Data data = processReadData((const uint8_t*)payload, len);
    if (strlen(data.MaDH) > 0) {
        LCDShowDeliveryInfo(data, 1);
    }
}
