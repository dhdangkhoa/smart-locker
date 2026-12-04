#include "custom_keypad.h"
#include <initializer_list>

static const byte ROWS = 4;
static const byte COLS = 4;

static const char hexaKeys[ROWS][COLS] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};

#if KEYPAD_DIRECT_GPIO
// Đấu dây thực tế (đã đối chiếu với kết quả thử phím): hàng 1..4 -> GPIO 4,5,6,7 | cột 1..4 -> GPIO 15,16,17,18
static const uint8_t rowPins[ROWS] = {4, 5, 6, 7};
static const uint8_t colPins[COLS] = {15, 16, 17, 18};
#else
// Chân PCF8574 (0..7 = P0..P7) của từng hàng / từng cột.
// Mặc định: P0..P3 = hàng 1..4, P4..P7 = cột 1..4.
// Nếu dây thực tế khác: chạy lệnh KEYLEARN (Serial Monitor) để máy tự dò rồi chép kết quả vào đây.
static uint8_t s_row_bit[ROWS] = KEYPAD_PCF_ROW_BITS;
static uint8_t s_col_bit[COLS] = KEYPAD_PCF_COL_BITS;
#endif

static uint8_t s_keypad_addr = 0x20;
static bool s_is_connected = false;

#if !KEYPAD_DIRECT_GPIO
// ==============================================================================
// I2C PHẦN MỀM (bit-bang) trên GPIO KEYPAD_I2C_SDA / KEYPAD_I2C_SCL (~80 kHz)
// Lý do: cổng I2C phần cứng thứ 2 (Wire1) bị driver camera dùng cho SCCB (GPIO 4/5),
// nên keypad không dùng Wire1 nữa. Wire (GPIO 3/41, PCA9548A, LCD, ToF) giữ nguyên.
// ==============================================================================
#define SW_I2C_DELAY_US 5

static inline void swLow(uint8_t p)     { digitalWrite(p, LOW); pinMode(p, OUTPUT); }
static inline void swRelease(uint8_t p) { pinMode(p, INPUT_PULLUP); }
static inline void swDelay(void)        { delayMicroseconds(SW_I2C_DELAY_US); }

static void swSclHigh(void) {
    swRelease(KEYPAD_I2C_SCL);
    unsigned long t = micros();
    while (digitalRead(KEYPAD_I2C_SCL) == LOW && (micros() - t) < 1000) { }   // chờ clock stretching
    swDelay();
}

static void swInit(void) {
    swRelease(KEYPAD_I2C_SDA);
    swRelease(KEYPAD_I2C_SCL);
}

static void swStart(void) {
    swRelease(KEYPAD_I2C_SDA);
    swSclHigh();
    swLow(KEYPAD_I2C_SDA);
    swDelay();
    swLow(KEYPAD_I2C_SCL);
    swDelay();
}

static void swStop(void) {
    swLow(KEYPAD_I2C_SDA);
    swDelay();
    swSclHigh();
    swRelease(KEYPAD_I2C_SDA);
    swDelay();
}

// Gửi 1 byte, trả về true nếu thiết bị ACK
static bool swWriteByte(uint8_t b) {
    for (uint8_t i = 0; i < 8; i++) {
        if (b & 0x80) swRelease(KEYPAD_I2C_SDA); else swLow(KEYPAD_I2C_SDA);
        swDelay();
        swSclHigh();
        swLow(KEYPAD_I2C_SCL);
        b <<= 1;
    }
    swRelease(KEYPAD_I2C_SDA);
    swDelay();
    swSclHigh();
    bool ack = (digitalRead(KEYPAD_I2C_SDA) == LOW);
    swLow(KEYPAD_I2C_SCL);
    swDelay();
    return ack;
}

// Đọc 1 byte, rồi gửi ACK (còn byte sau) hoặc NACK (byte cuối)
static uint8_t swReadByte(bool ack) {
    uint8_t v = 0;
    swRelease(KEYPAD_I2C_SDA);
    for (uint8_t i = 0; i < 8; i++) {
        swDelay();
        swSclHigh();
        v = (uint8_t)((v << 1) | (digitalRead(KEYPAD_I2C_SDA) ? 1 : 0));
        swLow(KEYPAD_I2C_SCL);
    }
    if (ack) swLow(KEYPAD_I2C_SDA); else swRelease(KEYPAD_I2C_SDA);
    swDelay();
    swSclHigh();
    swLow(KEYPAD_I2C_SCL);
    swRelease(KEYPAD_I2C_SDA);
    swDelay();
    return v;
}

static bool swProbe(uint8_t addr) {
    swStart();
    bool ok = swWriteByte((uint8_t)(addr << 1));
    swStop();
    return ok;
}

// Giá trị cổng 1 (P10..P17) đọc được ở lần đọc gần nhất (chỉ dùng với PCF8575)
static uint8_t s_port1_in = 0xFF;

// Ghi cổng 0 (P0..P7). Với PCF8575 luôn ghi kèm byte 0xFF cho cổng 1 để P10..P17 là ngõ vào (mức cao).
static bool pcfWrite(uint8_t v) {
    swStart();
    if (!swWriteByte((uint8_t)(s_keypad_addr << 1))) { swStop(); return false; }
    bool ok = swWriteByte(v);
#if KEYPAD_EXPANDER_16BIT
    if (ok) ok = swWriteByte(0xFF);
#endif
    swStop();
    return ok;
}

// Đọc cổng 0 (P0..P7). Với PCF8575 đọc luôn cổng 1 và lưu vào s_port1_in.
static bool pcfRead(uint8_t &v) {
    swStart();
    if (!swWriteByte((uint8_t)((s_keypad_addr << 1) | 1))) { swStop(); return false; }
#if KEYPAD_EXPANDER_16BIT
    v = swReadByte(true);
    s_port1_in = swReadByte(false);
#else
    v = swReadByte(false);
#endif
    swStop();
    return true;
}
#endif

// Biến hỗ trợ chống dội (debounce) và chỉ trả về ký tự 1 lần khi nhấn
static char s_last_raw_key = '\0';
static char s_debounced_key = '\0';
static unsigned long s_last_debounce_time = 0;
static bool s_key_released = true;

bool Keypad_IsConnected(void) {
    return s_is_connected;
}

bool Expander_ReadPort1(uint8_t &v) {
#if KEYPAD_DIRECT_GPIO || !KEYPAD_EXPANDER_16BIT
    (void)v;
    return false;
#else
    if (!s_is_connected) return false;
    uint8_t dummy;
    if (!pcfRead(dummy)) return false;
    v = s_port1_in;
    return true;
#endif
}

void Keypad_Init(void) {
#if KEYPAD_DIRECT_GPIO
    for (uint8_t r = 0; r < ROWS; r++) { pinMode(rowPins[r], OUTPUT); digitalWrite(rowPins[r], HIGH); }
    for (uint8_t c = 0; c < COLS; c++) { pinMode(colPins[c], INPUT_PULLUP); }
    s_is_connected = true;
    Serial.println("[Keypad] Che do NOI THANG GPIO: hang 4,5,6,7 | cot 15,16,17,18");
    return;
#else
    // I2C phần mềm trên SDA=21, SCL=14 (không dùng Wire1 để tránh trùng cổng SCCB của camera)
    swInit();

    // Tự động dò địa chỉ I2C của mạch mở rộng (PCF8575 / PCF8574: 0x20..0x27, PCF8574A: 0x38..0x3F)
#if KEYPAD_EXPANDER_16BIT
    // PCF8575 chỉ có dải địa chỉ 0x20..0x27
    const uint8_t candidate_addrs[] = { 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27 };
#else
    const uint8_t candidate_addrs[] = {
        0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
        0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F
    };
#endif

    s_is_connected = false;
    for (uint8_t i = 0; i < sizeof(candidate_addrs); i++) {
        if (swProbe(candidate_addrs[i])) {
            s_keypad_addr = candidate_addrs[i];
            s_is_connected = true;
            break;
        }
    }

    if (s_is_connected) {
        Serial.printf("[Keypad] Da tim thay mach mo rong I2C (%s) tai dia chi: 0x%02X (SDA: %d, SCL: %d, I2C phan mem)\n",
                      KEYPAD_EXPANDER_16BIT ? "PCF8575 16 chan" : "PCF8574 8 chan",
                      s_keypad_addr, KEYPAD_I2C_SDA, KEYPAD_I2C_SCL);
        pcfWrite(0xFF);
    } else {
        Serial.printf("[Keypad] CANH BAO: Khong tim thay mach mo rong I2C tren SDA=%d, SCL=%d!\n",
                      KEYPAD_I2C_SDA, KEYPAD_I2C_SCL);
    }
#endif
}

#if !KEYPAD_DIRECT_GPIO
// Tìm 1 cặp chân P(a)-P(b) đang bị nối với nhau (khi có phím được giữ). a < b.
static bool pcfFindPair(uint8_t &a, uint8_t &b) {
    for (uint8_t i = 0; i < 8; i++) {
        uint8_t in;
        if (!pcfWrite((uint8_t)(0xFF & ~(1 << i))) || !pcfRead(in)) { pcfWrite(0xFF); return false; }
        for (uint8_t j = i + 1; j < 8; j++) {
            if ((in & (1 << j)) == 0) { a = i; b = j; pcfWrite(0xFF); return true; }
        }
    }
    pcfWrite(0xFF);
    return false;
}
#endif

// Quét ma trận phím
static char Keypad_ScanRaw(void) {
    if (!s_is_connected) return '\0';

#if KEYPAD_DIRECT_GPIO
    for (uint8_t r = 0; r < ROWS; r++) {
        digitalWrite(rowPins[r], LOW);
        delayMicroseconds(50);
        for (uint8_t c = 0; c < COLS; c++) {
            if (digitalRead(colPins[c]) == LOW) {
                digitalWrite(rowPins[r], HIGH);
                return hexaKeys[r][c];
            }
        }
        digitalWrite(rowPins[r], HIGH);
    }
    return '\0';
#else
    for (uint8_t r = 0; r < ROWS; r++) {
        // Chỉ kéo chân hàng r xuống LOW, mọi chân khác (kể cả cột) giữ HIGH để làm ngõ vào
        uint8_t in;
        if (!pcfWrite((uint8_t)(0xFF & ~(1 << s_row_bit[r])))) return '\0';
        if (pcfRead(in)) {
            for (uint8_t c = 0; c < COLS; c++) {
                if ((in & (1 << s_col_bit[c])) == 0) {
                    pcfWrite(0xFF);
                    return hexaKeys[r][c];
                }
            }
        }
    }
    pcfWrite(0xFF);
    return '\0';
#endif
}

char Keypad_GetKey(void) {
    char raw = Keypad_ScanRaw();
    unsigned long now = millis();

    // Phát hiện thay đổi trạng thái đọc từ bàn phím
    if (raw != s_last_raw_key) {
        s_last_debounce_time = now;
        s_last_raw_key = raw;
    }

    // Chờ tín hiệu ổn định tối thiểu 20ms để chống dội (debounce)
    if ((now - s_last_debounce_time) >= 20) {
        if (raw != s_debounced_key) {
            s_debounced_key = raw;
            if (s_debounced_key == '\0') {
                s_key_released = true; // Đã nhả phím hoàn toàn
            }
        }
    }

    // Chỉ kích hoạt trả về ký tự 1 lần duy nhất cho mỗi chu kỳ nhấn phím
    if (s_debounced_key != '\0' && s_key_released) {
        s_key_released = false;
        Serial.printf("[Keypad] Phim: %c\n", s_debounced_key);   // Chẩn đoán: chạy ở mọi trạng thái
        return s_debounced_key;
    }

    return '\0';
}

// ==============================================================================
// KEYLEARN: tự dò dây keypad -> PCF8574. Làm theo hướng dẫn trên Serial Monitor:
// lần lượt bấm giữ các phím 1, 2, 3, A, 4, 7, * (mỗi phím giữ ~1 giây rồi nhả).
// ==============================================================================
#if !KEYPAD_DIRECT_GPIO
static bool learnWaitPair(uint8_t &a, uint8_t &b) {
    unsigned long t0 = millis();
    uint8_t pa = 255, pb = 255, same = 0;
    while (millis() - t0 < 20000) {
        uint8_t x, y;
        if (pcfFindPair(x, y)) {
            if (x == pa && y == pb) same++; else { pa = x; pb = y; same = 1; }
            if (same >= 5) {                       // ổn định ~5 lần quét liên tiếp
                a = pa; b = pb;
                // chờ nhả phím
                unsigned long tr = millis();
                while (millis() - tr < 5000) { uint8_t q, w; if (!pcfFindPair(q, w)) break; delay(20); }
                delay(150);
                return true;
            }
        } else { same = 0; pa = pb = 255; }
        delay(20);
    }
    return false;
}

static int otherPin(uint8_t a, uint8_t b, int known) { return (a == known) ? b : (b == known) ? a : -1; }

void Keypad_Learn(void) {
    if (!s_is_connected) { Serial.println("[KEYLEARN] Khong co PCF8574!"); return; }

    const char order[7] = {'1', '2', '3', 'A', '4', '7', '*'};
    uint8_t pa[7], pb[7];
    Serial.println("\n[KEYLEARN] Bam GIU lan luot cac phim (moi phim ~1 giay roi nha): 1, 2, 3, A, 4, 7, *");
    for (uint8_t i = 0; i < 7; i++) {
        Serial.printf("[KEYLEARN] (%d/7) Bam phim '%c'...\n", i + 1, order[i]);
        if (!learnWaitPair(pa[i], pb[i])) { Serial.println("[KEYLEARN] Het gio, huy."); return; }
        Serial.printf("[KEYLEARN]   thay P%d <-> P%d\n", pa[i], pb[i]);
    }

    // Hàng 1 là chân chung của các phím 1,2,3,A
    int row1 = -1;
    for (int cand : {(int)pa[0], (int)pb[0]}) {
        bool all = true;
        for (uint8_t i = 1; i < 4; i++) if (otherPin(pa[i], pb[i], cand) < 0) all = false;
        if (all) row1 = cand;
    }
    if (row1 < 0) { Serial.println("[KEYLEARN] Khong tim duoc hang 1 (4 phim dau khong chung 1 chan). Kiem tra lai day/ban phim."); return; }

    uint8_t rows[4], cols[4];
    rows[0] = row1;
    for (uint8_t i = 0; i < 4; i++) cols[i] = (uint8_t)otherPin(pa[i], pb[i], row1);
    rows[1] = (uint8_t)otherPin(pa[4], pb[4], cols[0]);   // phim 4 = hang 2, cot 1
    rows[2] = (uint8_t)otherPin(pa[5], pb[5], cols[0]);   // phim 7 = hang 3, cot 1
    rows[3] = (uint8_t)otherPin(pa[6], pb[6], cols[0]);   // phim * = hang 4, cot 1

    uint8_t used = 0;
    for (uint8_t i = 0; i < 4; i++) { used |= 1 << rows[i]; used |= 1 << cols[i]; }
    if (used != 0xFF) { Serial.println("[KEYLEARN] Ket qua khong hop le (8 chan khong khac nhau). Thu lai."); return; }

    for (uint8_t i = 0; i < 4; i++) { s_row_bit[i] = rows[i]; s_col_bit[i] = cols[i]; }
    Serial.printf("[KEYLEARN] XONG! Hang 1..4 = P%d, P%d, P%d, P%d | Cot 1..4 = P%d, P%d, P%d, P%d\n",
                  rows[0], rows[1], rows[2], rows[3], cols[0], cols[1], cols[2], cols[3]);
    Serial.printf("[KEYLEARN] Da ap dung ngay. De giu lai sau khi reset, sua trong custom_keypad.h:\n"
                  "  #define KEYPAD_PCF_ROW_BITS {%d, %d, %d, %d}\n  #define KEYPAD_PCF_COL_BITS {%d, %d, %d, %d}\n",
                  rows[0], rows[1], rows[2], rows[3], cols[0], cols[1], cols[2], cols[3]);
}
#else
void Keypad_Learn(void) { Serial.println("[KEYLEARN] Chi dung cho che do PCF8574 (KEYPAD_DIRECT_GPIO = 0)."); }
#endif
