#include "locker_control.h"
#include <ESP32Servo.h>

static Servo servo_slot_1;
static Servo servo_slot_2;

void Buzzer_Beep(uint16_t duration_ms) {
    digitalWrite(PIN_BUZZER, HIGH);
    delay(duration_ms);
    digitalWrite(PIN_BUZZER, LOW);
}

void Servo_ControlInit(void) {
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

    // Giữ timer 3 (và kênh LEDC 7) cho XCLK của camera: servo chỉ được dùng timer 0..2
    ESP32PWM::allocateTimer(0);
    ESP32PWM::allocateTimer(1);
    ESP32PWM::allocateTimer(2);
    servo_slot_1.setPeriodHertz(50);
    servo_slot_2.setPeriodHertz(50);

    servo_slot_1.attach(PIN_SERVO_1);
    servo_slot_2.attach(PIN_SERVO_2);

    servo_slot_1.write(SERVO_LOCK_ANGLE);
    servo_slot_2.write(SERVO_LOCK_ANGLE);
}

void Servo_Unlock(uint8_t slot_id) {
    if (slot_id == 1) {
        servo_slot_1.write(SERVO_UNLOCK_ANGLE);
        Serial.printf("[Servo] Mo khoa Ngan 1 (Goc %d do)\n", SERVO_UNLOCK_ANGLE);
    } else if (slot_id == 2) {
        servo_slot_2.write(SERVO_UNLOCK_ANGLE);
        Serial.printf("[Servo] Mo khoa Ngan 2 (Goc %d do)\n", SERVO_UNLOCK_ANGLE);
    }
    Buzzer_Beep(100);
}

void Servo_Lock(uint8_t slot_id) {
    if (slot_id == 1) {
        servo_slot_1.write(SERVO_LOCK_ANGLE);
        Serial.printf("[Servo] Khoa chot Ngan 1 (Goc %d do)\n", SERVO_LOCK_ANGLE);
    } else if (slot_id == 2) {
        servo_slot_2.write(SERVO_LOCK_ANGLE);
        Serial.printf("[Servo] Khoa chot Ngan 2 (Goc %d do)\n", SERVO_LOCK_ANGLE);
    }
    Buzzer_Beep(50);
}

void Locker_Init(void) {
    Sensor_Init();
    Servo_ControlInit();
    Serial.println(">>> Khoi tao he thong Locker (Sensors + Servos + Buzzer) thanh cong!");
}

// S5: Mở ngăn tủ, chờ mở và đóng cửa, kiểm tra cảm biến hàng
bool Locker_ProcessDoor(uint8_t slot_id, uint8_t flag) {
    if (slot_id != 1 && slot_id != 2) return false;

    Serial.printf("\n[S5] Bat dau mo Ngan %d (flag = %d: %s)\n",
                  slot_id, flag, (flag == 0 ? "Giao hang" : "Nhan hang"));

    // 1. Mở chốt servo và hiển thị hướng dẫn trên LCD
    Servo_Unlock(slot_id);
    LCDShowDoorAction(slot_id, flag);

    // 2. Chờ mở cửa (tối đa 10s)
    Serial.printf("[S5] Cho nguoi dung mo CUA %d trong 10s...\n", slot_id);
#if USE_DOOR_SWITCH
    const uint32_t open_wait_ms = DOOR_OPEN_TIMEOUT;
#else
    const uint32_t open_wait_ms = NO_SWITCH_WAIT_MS;
    Serial.printf("[S5] (Tam bo qua cong tac cua) Cho %d giay de thao tac, sau do tu khoa chot.\n",
                  (int)(NO_SWITCH_WAIT_MS / 1000));
#endif
    if (!Sensor_WaitForDoorState(slot_id, DOOR_OPEN, open_wait_ms, DOOR_WARN_BEFORE_MS)) {
        Serial.printf("[S5] Timeout! Khong mo CUA %d trong 10s. Khoa lai chot.\n", slot_id);
        Servo_Lock(slot_id);
        LCDShowError("Qua thoi gian!", "Da khoa lai chot");
        Buzzer_Beep(400);
        delay(2000);
        return false;
    }

    Serial.printf("[S5] CUA %d da MO. Cho thao tac va dong cua lai...\n", slot_id);

    // 3. Chờ đóng cửa lại, tối đa DOOR_CLOSE_TIMEOUT (10s) kể từ lúc cửa mở
#if USE_DOOR_SWITCH
    bool door_closed = Sensor_WaitForDoorState(slot_id, DOOR_CLOSED, DOOR_CLOSE_TIMEOUT, DOOR_WARN_BEFORE_MS);
#else
    bool door_closed = true;   // Không có công tắc: bước chờ ở trên đã là toàn bộ thời gian thao tác
#endif
    Servo_Lock(slot_id);
    if (door_closed) {
        Serial.printf("[S5] CUA %d da DONG. Da khoa chot.\n", slot_id);
    } else {
        Serial.printf("[S5] Het %d giay: tu dong KHOA chot Ngan %d (cua chua dong han).\n",
                      DOOR_CLOSE_TIMEOUT / 1000, slot_id);
        LCDShowError("Het 10 giay!", "Tu dong khoa chot");
        Buzzer_Beep(300);
        delay(1500);
    }

    // 4. Kiểm tra trạng thái hàng trong ngăn
    delay(200); // Đợi hàng/cửa ổn định trước khi đo ToF
    Sensor_UpdateAllSlots();
    bool has_parcel = g_slots[slot_id - 1].has_parcel;
    Serial.printf("[S5] ToF Ngan %d = %d mm (nguong %d mm) -> %s\n", slot_id,
                  Sensor_GetDistanceMM(slot_id), TOF_PARCEL_THRESHOLD_MM,
                  has_parcel ? "CO HANG" : "TRONG");

    if (flag == 0) {
        // Luồng gửi hàng: Sau khi đóng cửa, BẮT BUỘC PHẢI CÓ HÀNG
        if (has_parcel) {
            Serial.printf("[S5] Xac nhan: Da co hang trong Ngan %d.\n", slot_id);
            return true;
        } else {
            Serial.printf("[S5] Loi: Ngan %d van trong (khong bo hang vao)!\n", slot_id);
            LCDShowError("Loi: Ngan trong!", "Chua dat hang!");
            Buzzer_Beep(500);
            delay(2000);
            return false;
        }
    } else {
        // Luồng nhận hàng: Sau khi đóng cửa, BẮT BUỘC PHẢI TRỐNG (đã lấy hàng ra)
        if (!has_parcel) {
            Serial.printf("[S5] Xac nhan: Ngan %d da duoc lay het hang.\n", slot_id);
            return true;
        } else {
            Serial.printf("[S5] Loi: Hang van con trong Ngan %d (quen lay)!\n", slot_id);
            LCDShowError("Hang chua lay!", "Vui long thu lai.");
            Buzzer_Beep(500);
            delay(2000);
            return false;
        }
    }
}

bool Locker_ProcessDelivery(uint8_t slot_id) {
    return Locker_ProcessDoor(slot_id, 0);
}

void Locker_RunSlotDelivery(uint8_t slot_id) {
    Locker_ProcessDoor(slot_id, 0);
}
