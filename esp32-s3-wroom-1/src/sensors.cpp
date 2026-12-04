#include "sensors.h"
#include "i2c_mux.h"
#include "lcd.h"
#include "locker_control.h"   // Buzzer_Beep (báo sắp khóa chốt)
#include <Wire.h>
#include <Adafruit_VL53L0X.h>

// 2 cảm biến ToF cùng địa chỉ 0x29, tách riêng bằng các kênh của PCA9548A
static Adafruit_VL53L0X s_tof[2];
static bool s_tof_ok[2] = { false, false };
static int  s_last_mm[2] = { -2, -2 };   // Lần đo gần nhất (để in log chẩn đoán)
static const uint8_t s_tof_ch[2] = { I2C_MUX_CH_TOF_1, I2C_MUX_CH_TOF_2 };

static void ToF_InitAll(void) {
    if (!I2CMux_Init()) {
        Serial.println("[ToF] Khong co PCA9548A -> khong doc duoc cam bien ToF!");
        return;
    }
    for (uint8_t i = 0; i < 2; i++) {
        if (!I2CMux_Select(s_tof_ch[i])) {
            Serial.printf("[ToF] Khong chon duoc kenh %d cua PCA9548A\n", s_tof_ch[i]);
            continue;
        }
        s_tof_ok[i] = s_tof[i].begin(0x29, false, &Wire);
        Serial.printf("[ToF] Ngan %d (kenh %d): %s\n", i + 1, s_tof_ch[i],
                      s_tof_ok[i] ? "OK" : "KHONG TIM THAY VL53L0X");
    }
}

// Trả về mm; -1: ngoài tầm đo; -2: cảm biến không khả dụng / lỗi I2C
// Không dùng rangingTest() của thư viện vì khi I2C lỗi nó lặp rất lâu (làm treo chương trình).
// Ở đây mọi bước đều có giới hạn thời gian.
static bool s_need_reinit[2] = { false, false };

static int ToF_ReadMM(uint8_t idx) {
    if (idx > 1 || !s_tof_ok[idx]) return -2;
    if (!I2CMux_Select(s_tof_ch[idx])) return -2;

    // 1) Cảm biến còn trả lời không? (không thì bỏ qua, tránh kẹt trong thư viện)
    Wire.beginTransmission(0x29);
    if (Wire.endTransmission() != 0) {
        s_need_reinit[idx] = true;     // mất nguồn/reset -> sẽ khởi tạo lại khi nó trả lời
        return -2;
    }

    // 2) Cảm biến trả lời lại sau khi bị mất nguồn -> khởi tạo lại cấu hình
    if (s_need_reinit[idx]) {
        if (!s_tof[idx].begin(0x29, false, &Wire)) return -2;
        s_need_reinit[idx] = false;
        Serial.printf("[ToF] Ngan %d: khoi tao lai sau khi mat ket noi\n", idx + 1);
    }

    // 3) Đo 1 lần, chờ tối đa 80ms
    if (!s_tof[idx].startRange()) return -2;
    unsigned long t0 = millis();
    while (!s_tof[idx].isRangeComplete()) {
        if (millis() - t0 > 80) return -2;
        delay(2);
    }
    uint16_t mm = s_tof[idx].readRangeResult();
    uint8_t status = s_tof[idx].readRangeStatus();
    if (status == 4 || mm > TOF_MAX_VALID_MM) return -1;
    return (int)mm;
}

// Mảng trạng thái của các ngăn tủ
SlotData_t g_slots[2] = {
    { 1, SLOT_EMPTY, DOOR_CLOSED, false, false },
    { 2, SLOT_EMPTY, DOOR_CLOSED, false, false }
};

void Sensor_Init(void) {
    // Pull-up nội: MC-38 nối GND, nam châm gần (cửa đóng) -> LOW; nam châm xa (cửa mở) -> HIGH
#if !DOOR_SWITCH_ON_EXPANDER
    pinMode(PIN_SW_DOOR_1, INPUT_PULLUP);
    pinMode(PIN_SW_DOOR_2, INPUT_PULLUP);
#endif
    ToF_InitAll();

#if USE_POWER_BUTTON
    pinMode(PIN_BTN_PWR, INPUT_PULLUP);
#endif

    pinMode(PIN_LED_SLOT_1, OUTPUT);
    pinMode(PIN_LED_SLOT_2, OUTPUT);
    digitalWrite(PIN_LED_SLOT_1, LED_LEVEL_OFF);
    digitalWrite(PIN_LED_SLOT_2, LED_LEVEL_OFF);

    Sensor_UpdateAllSlots();
}

#if USE_DOOR_SWITCH
// Đọc mức tín hiệu công tắc cửa (HIGH/LOW) có chống dội. Nếu mạch mở rộng đọc lỗi -> trả mức "cửa đóng".
static int Sensor_ReadDoorLine(uint8_t slot_id) {
#if DOOR_SWITCH_ON_EXPANDER
    const int closed_level = DOOR_SWITCH_OPEN_IS_LOW ? HIGH : LOW;
    const uint8_t mask = (slot_id == 1) ? 0x01 : 0x02;   // P10 / P11
    uint8_t v;
    if (!Expander_ReadPort1(v)) return closed_level;
    int first_read = (v & mask) ? HIGH : LOW;
    delay(DEBOUNCE_TIME_MS);
    if (!Expander_ReadPort1(v)) return closed_level;
    int second_read = (v & mask) ? HIGH : LOW;
    if (first_read == second_read) return second_read;
    if (!Expander_ReadPort1(v)) return closed_level;
    return (v & mask) ? HIGH : LOW;
#else
    uint8_t pin = (slot_id == 1) ? PIN_SW_DOOR_1 : PIN_SW_DOOR_2;
    int first_read = digitalRead(pin);
    delay(DEBOUNCE_TIME_MS);
    int second_read = digitalRead(pin);
    return (first_read == second_read) ? second_read : digitalRead(pin);
#endif
}
#endif

DoorState_t Sensor_GetDoorState(uint8_t slot_id) {
#if !USE_DOOR_SWITCH
    (void)slot_id;
    return DOOR_CLOSED;   // Không dùng công tắc cửa: luôn coi là đóng
#else
    int line = Sensor_ReadDoorLine(slot_id);
    bool is_open = DOOR_SWITCH_OPEN_IS_LOW ? (line == LOW) : (line == HIGH);
    return is_open ? DOOR_OPEN : DOOR_CLOSED;
#endif
}

int Sensor_GetDistanceMM(uint8_t slot_id) {
    return ToF_ReadMM(slot_id - 1);
}

bool Sensor_HasParcel(uint8_t slot_id) {
    uint8_t idx = slot_id - 1;
    if (idx > 1) return false;

    // Cảm biến lỗi: giữ nguyên trạng thái cũ thay vì báo sai
    if (!s_tof_ok[idx]) return g_slots[idx].has_parcel;

    uint8_t hits = 0, valid = 0;
    for (uint8_t i = 0; i < TOF_SAMPLES; i++) {
        int d = ToF_ReadMM(idx);
        s_last_mm[idx] = d;
        if (d == -2) {
            if (!s_need_reinit[idx]) continue;   // lỗi thoáng qua
            break;                               // mất kết nối: không đo tiếp
        }
        valid++;
        if (d >= 0 && d <= TOF_PARCEL_THRESHOLD_MM) hits++;
    }
    // Không đo được lần nào (lỗi I2C): giữ trạng thái cũ, không tự kết luận "trống"
    if (valid == 0) return g_slots[idx].has_parcel;
    return (hits * 2 > valid);
}

void Sensor_SetSlotLED(uint8_t slot_id, bool turn_on) {
    uint8_t led_pin = (slot_id == 1) ? PIN_LED_SLOT_1 : PIN_LED_SLOT_2;
    digitalWrite(led_pin, turn_on ? LED_LEVEL_ON : LED_LEVEL_OFF);
    g_slots[slot_id - 1].led_on = turn_on;
}

void Sensor_UpdateAllSlots(void) {
    for (uint8_t i = 0; i < 2; i++) {
        uint8_t slot_id = i + 1;
        g_slots[i].door       = Sensor_GetDoorState(slot_id);
        g_slots[i].has_parcel = Sensor_HasParcel(slot_id);
        g_slots[i].state      = g_slots[i].has_parcel ? SLOT_OCCUPIED : SLOT_EMPTY;
        Sensor_SetSlotLED(slot_id, g_slots[i].has_parcel);
    }
}

uint8_t Sensor_FindLowestEmptySlot(void) {
    Sensor_UpdateAllSlots();
    for (uint8_t i = 0; i < 2; i++) {
        Serial.printf("[ToF] Ngan %d: %s %d mm (nguong %d mm) -> %s\n", i + 1,
                      s_tof_ok[i] ? "do" : "CAM BIEN LOI, giu trang thai cu;", s_last_mm[i],
                      TOF_PARCEL_THRESHOLD_MM, g_slots[i].has_parcel ? "CO HANG" : "TRONG");
    }
    for (uint8_t i = 0; i < 2; i++) {
        if (!g_slots[i].has_parcel) {
            return g_slots[i].slot_id; // Trả về 1 hoặc 2
        }
    }
    return 0; // Cả 2 ngăn đều đã có hàng
}

bool Sensor_WaitForDoorState(uint8_t slot_id, DoorState_t target_state, uint32_t timeout_ms,
                             uint32_t warn_before_ms) {
    unsigned long start_time = millis();
    bool warned = false;
    unsigned long last_tof = start_time;
    while (true) {
        // Công tắc cửa kiểm tra liên tục (~50ms) để phản hồi nhanh
        for (uint8_t i = 0; i < 2; i++) {
            g_slots[i].door = Sensor_GetDoorState(i + 1);
        }

        // ToF (cảm biến hàng) chỉ đo mỗi TOF_WAIT_INTERVAL_MS (500ms) vì đọc chậm
        if (millis() - last_tof >= TOF_WAIT_INTERVAL_MS) {
            Sensor_UpdateAllSlots();
            last_tof = millis();

            // Hiện khoảng cách ToF đang đo (Serial + dòng 4 của LCD cho ngăn đang thao tác)
            char d1[16], d2[16];
            for (uint8_t i = 0; i < 2; i++) {
                char* dst = (i == 0) ? d1 : d2;
                if (s_last_mm[i] >= 0)      snprintf(dst, 16, "%d mm", s_last_mm[i]);
                else if (s_last_mm[i] == -1) snprintf(dst, 16, "ngoai tam");
                else                         snprintf(dst, 16, "LOI");
            }
            Serial.printf("[ToF] Ngan 1: %s (%s), cua %s | Ngan 2: %s (%s), cua %s\n",
                          d1, g_slots[0].has_parcel ? "CO HANG" : "TRONG",
                          g_slots[0].door == DOOR_OPEN ? "MO" : "DONG",
                          d2, g_slots[1].has_parcel ? "CO HANG" : "TRONG",
                          g_slots[1].door == DOOR_OPEN ? "MO" : "DONG");

            char lcd_line[24];
            snprintf(lcd_line, sizeof(lcd_line), "ToF: %s %s",
                     (slot_id == 1) ? d1 : d2,
                     g_slots[slot_id - 1].has_parcel ? "CO HANG" : "TRONG");
            LCDShowStatusLine(lcd_line);
        }

#if USE_DOOR_SWITCH
        if (g_slots[slot_id - 1].door == target_state) {
            g_slots[slot_id - 1].door = target_state;
            return true;
        }
#endif
        // Sắp hết giờ: kêu 2 tiếng "tút tút" báo cửa sắp khóa chốt (chỉ báo 1 lần)
        if (!warned && warn_before_ms > 0 && timeout_ms > warn_before_ms &&
            (millis() - start_time) >= (timeout_ms - warn_before_ms)) {
            warned = true;
            Serial.printf("[S5] Con %d giay nua se khoa chot -> buzzer bao 2 tieng.\n",
                          (int)(warn_before_ms / 1000));
            Buzzer_Beep(100);
            delay(100);
            Buzzer_Beep(100);
        }
        if (timeout_ms > 0 && (millis() - start_time >= timeout_ms)) {
#if USE_DOOR_SWITCH
            g_slots[slot_id - 1].state = SLOT_FAULT;
            return false;
#else
            return true;   // Không có công tắc: hết thời gian chờ là xong
#endif
        }
        delay(50);
    }
}

bool Sensor_IsButtonPressed(uint8_t btn_pin) {
    if (btn_pin == 0xFF) return false;
    if (digitalRead(btn_pin) == LOW) {
        delay(DEBOUNCE_TIME_MS);
        if (digitalRead(btn_pin) == LOW) {
            while (digitalRead(btn_pin) == LOW) {
                delay(10);
            }
            return true;
        }
    }
    return false;
}
