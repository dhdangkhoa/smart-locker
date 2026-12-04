#include "camera_init.h"
#include "qrcode_reader.h"
#include "locker_control.h"
#include "custom_keypad.h"
#include "rw_to_flash.h"
#include "lcd.h"

// Chân đánh thức khỏi Light Sleep (Nút nguồn PIN_BTN_PWR - GPIO 1)
#if USE_POWER_BUTTON
#define WAKEUP_PIN PIN_BTN_PWR
#endif
// Bật/tắt camera + quét QR. Kit ESP32-S3 WROOM N16R8 CAM: để 1. Đặt 0 khi board không có camera.
#ifndef USE_CAMERA
#define USE_CAMERA 1
#endif

// Camera chiếm GPIO 4-13, 15-18 nên keypad phải đi qua PCF8574 (KEYPAD_DIRECT_GPIO = 0).
#if USE_CAMERA && KEYPAD_DIRECT_GPIO
#error "USE_CAMERA=1 khong di cung KEYPAD_DIRECT_GPIO=1 (trung chan GPIO 4-7, 15-18)"
#endif

#define SCAN_TIMEOUT_MS 10000 
#define KEYPAD_TIMEOUT_MS 15000

// ==============================================================================
// ĐỊNH NGHĨA CÁC TRẠNG THÁI HỆ THỐNG THEO LƯU ĐỒ (raccoon.drawio)
// ==============================================================================
enum SystemState_t {
    S0_INIT,            // S0: Khởi tạo, đọc flash
    S1_SLEEP,           // S1: Ngủ
    S2_WAIT_INPUT,      // S2: Đánh thức, bật LCD, chờ QR/keypad
    S3_CHECK_DELIVERY,  // S3: Kiểm tra giao hàng (đọc QR, kiểm tra)
    S4_KEYPAD_INPUT,    // S4: Input từ keypad
    S5_DOOR_PROCESS,    // S5: Mở ngăn tủ, chờ đóng cửa
    S6_SAVE_ORDER,      // S6: Lưu đơn và số ngăn
    S7_CLEAR_ORDER      // S7: Xóa đơn hàng đã được lấy, trạng thái ngăn tủ thành trống
};

static SystemState_t currentState = S0_INIT;
static uint8_t currentFlag = 0;       // flag = 0: Gửi hàng | flag = 1: Nhận hàng
static uint8_t currentSlot = 0;       // 1 hoặc 2
static QRCode_Data currentOrder;      // Dữ liệu đơn hàng đang xử lý
static char keypadBuffer[16] = "";    // Bộ đệm chuỗi nhập từ bàn phím
static uint8_t keypadBufLen = 0;

volatile bool isAwake = true;
volatile unsigned long wakeUpTimer = 0;

#if USE_POWER_BUTTON
void setupWakeupPin() {
    pinMode(WAKEUP_PIN, INPUT_PULLUP);
    gpio_wakeup_enable((gpio_num_t)WAKEUP_PIN, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
}
#endif

// S1: Ngủ (Light Sleep) và chờ ngắt đánh thức (IDLE Interrupt)
void enterSleepState() {
#if !USE_POWER_BUTTON
    // Không có nút đánh thức -> không ngủ, chỉ vẽ lại màn hình chờ rồi về S2
    wakeUpTimer = millis();
    LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
    currentState = S2_WAIT_INPUT;
    return;
#else
    isAwake = false;
    QR_SetScanningEnabled(false);

    Serial.println("\n[S1] He thong vao che do NGU (Light Sleep)...");
    Serial.flush(); 

    vTaskDelay(pdMS_TO_TICKS(50));

    LCDClear();
    LCDSetBacklight(false);

    // Chờ người dùng nhả nút đánh thức nếu đang giữ
    while (digitalRead(WAKEUP_PIN) == LOW) {
        vTaskDelay(pdMS_TO_TICKS(10)); 
    }
    vTaskDelay(pdMS_TO_TICKS(50)); 

    // Bắt đầu Light Sleep
    esp_light_sleep_start();

    // === ĐÃ ĐƯỢC ĐÁNH THỨC (IDLE Interrupt -> S2) ===
    Serial.println("\n[S1 -> S2] ESP32-S3 da thuc day boi IDLE Interrupt!");
    isAwake = true;
    QR_SetScanningEnabled(true);
    QR_ClearCode();

    wakeUpTimer = millis();
    LCDSetBacklight(true);
    LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);

    currentState = S2_WAIT_INPUT;
#endif
}

void setup() {
    Serial.begin(115200);
    Serial.println();  
    Serial.println("==================================================");
    Serial.println("   SMART LOCKER SYSTEM - KHOI DONG (S0_INIT)     ");
    Serial.println("==================================================");

#if USE_POWER_BUTTON
    setupWakeupPin();
#endif

    // 1. Khởi tạo toàn bộ ngoại vi phần cứng
    Locker_Init();
    Keypad_Init();
    LCDInit();

#if USE_CAMERA
    if (!initCamera()) {
        // Không dừng setup: keypad / ToF / servo vẫn dùng được, chỉ không quét được QR
        LCDShowError("Camera loi!", "Xem Serial Monitor");
        delay(2000);
    } else {
        configureSensor();

        // 2. Tạo task quét QR chạy độc lập trên Core 1
        xTaskCreatePinnedToCore(
            qrScannerTask,    // Hàm task
            "qrScannerTask",  // Tên task
            1024 * 24,        // Kích thước stack
            NULL,             // Tham số
            5,                // Độ ưu tiên
            NULL,             // Task handle
            1                 // Chạy trên Core 1
        );
    }
#else
    Serial.println("[Camera] TAT (USE_CAMERA = 0) -> khong quet QR, chi test LCD/ToF/Keypad/Servo.");
#endif

    // 3. S0: Đọc Flash để khôi phục trạng thái các ngăn tủ
    syncSlotsFromFlash();

    Serial.println(">>> S0 hoan tat! Chuyen sang trang thai S2 san sang.");
    isAwake = true;
    QR_SetScanningEnabled(true);
    wakeUpTimer = millis();
    LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);

    currentState = S2_WAIT_INPUT;
}

// ==============================================================================
// LỆNH TEST QUA SERIAL (dùng được cả khi có camera): gõ lệnh vào Serial Monitor (115200, kết thúc bằng Enter)
//   QR MaDH:123 NVGH:NV1 KH:456   -> giả lập quét QR giao hàng
//   KEYLEARN                      -> tự dò dây keypad <-> PCF8574
//   TOF                           -> in 5 lần đo khoảng cách của 2 ToF (chỉnh ngưỡng)
//   LIST                          -> in các đơn đang lưu trong flash
//   CLEAR                         -> xóa toàn bộ đơn trong flash
// ==============================================================================
static void pollSerialCommands() {
    static char line[96];
    static uint8_t len = 0;

    while (Serial.available()) {
        char ch = (char)Serial.read();
        if (ch == '\r') continue;
        if (ch != '\n') {
            if (len < sizeof(line) - 1) line[len++] = ch;
            continue;
        }
        line[len] = '\0';
        len = 0;

        if (strncmp(line, "QR ", 3) == 0) {
            QRCode_Data d = processReadData((const uint8_t*)(line + 3), strlen(line + 3));
            if (strlen(d.MaDH) == 0) {
                Serial.println("[TEST] Sai dinh dang. Vi du: QR MaDH:123 NVGH:NV1 KH:456");
            } else if (currentState == S2_WAIT_INPUT) {
                Serial.printf("[TEST] Gia lap QR: MaDH=%s NVGH=%s KH=%s\n", d.MaDH, d.NVGH, d.KH);
                QR_InjectCode(d);
            } else {
                Serial.println("[TEST] He thong dang ban, thu lai khi o man hinh cho.");
            }
        } else if (strcmp(line, "KEYLEARN") == 0) {
            Keypad_Learn();
        } else if (strcmp(line, "TOF") == 0) {
            for (uint8_t sl = 1; sl <= 2; sl++) {
                Serial.printf("[TEST] ToF Ngan %d:", sl);
                for (uint8_t k = 0; k < 5; k++) Serial.printf(" %d", Sensor_GetDistanceMM(sl));
                Serial.printf(" mm (-1: ngoai tam, -2: cam bien loi; nguong %d mm)\n", TOF_PARCEL_THRESHOLD_MM);
            }
        } else if (strcmp(line, "LIST") == 0) {
            printAllPackageData();
        } else if (strcmp(line, "CLEAR") == 0) {
            clearAllPackageData();
            syncSlotsFromFlash();
            LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
        }
    }
}

void loop() {
    pollSerialCommands();
    switch (currentState) {

        // ======================================================================
        // S1: NGỦ (LIGHT SLEEP)
        // ======================================================================
        case S1_SLEEP: {
            enterSleepState();
            break;
        }

        // ======================================================================
        // S2: ĐÁNH THỨC, BẬT LCD, CHỜ QR / KEYPAD
        // ======================================================================
        case S2_WAIT_INPUT: {
            // Kiểm tra Timeout: Quá 10s không có thao tác -> Vào Light Sleep (S2 -> S1)
            if (millis() - wakeUpTimer > SCAN_TIMEOUT_MS) {
#if USE_POWER_BUTTON
                Serial.println("[S2 -> S1] Timeout 10s khong co thao tac. Chuyen sang S1 (Ngu).");
                currentState = S1_SLEEP;
#else
                wakeUpTimer = millis(); // Khong co nut danh thuc -> o lai S2, khong ngu
#endif
                break;
            }

            // Sự kiện 1: Đọc được mã QR từ camera (S2 -> S3)
            if (QR_HasNewCode(currentOrder)) {
                Serial.printf("[S2 -> S3] Phat hien ma QR: %s! Chuyen sang S3.\n", currentOrder.MaDH);
                wakeUpTimer = millis();
                currentState = S3_CHECK_DELIVERY;
                break;
            }

            // Sự kiện 2: Có thao tác bấm phím từ Keypad (S2 -> S4)
            char key = Keypad_GetKey();
            if (key != '\0') {
                Serial.printf("[S2 -> S4] Nhan phim Keypad: %c! Chuyen sang S4.\n", key);
                wakeUpTimer = millis();
                memset(keypadBuffer, 0, sizeof(keypadBuffer));
                keypadBufLen = 0;

                if (key != '*' && key != '#') {
                    keypadBuffer[keypadBufLen++] = key;
                    keypadBuffer[keypadBufLen] = '\0';
                }
                LCDShowKeypadInput(keypadBuffer);
                currentState = S4_KEYPAD_INPUT;
                break;
            }

            delay(30);
            break;
        }

        // ======================================================================
        // S3: KIỂM TRA GIAO HÀNG (ĐỌC QR, KIỂM TRA)
        // ======================================================================
        case S3_CHECK_DELIVERY: {
            Serial.printf("[S3] Kiem tra thong tin don hang: MaDH='%s', NV='%s', KH='%s'\n",
                          currentOrder.MaDH, currentOrder.NVGH, currentOrder.KH);

            // Kiểm tra 1: Mã đơn hàng hợp lệ
            if (strlen(currentOrder.MaDH) == 0) {
                Serial.println("[S3 -> S2] Ma QR khong hop le!");
                LCDShowError("Ma QR khong", "hop le!");
                Buzzer_Beep(300);
                delay(2000);
                wakeUpTimer = millis();
                LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
                currentState = S2_WAIT_INPUT;
                break;
            }

            // Kiểm tra 2: Đơn hàng đã tồn tại trong tủ hay chưa
            if (isOrderCodeExists(currentOrder.MaDH)) {
                Serial.printf("[S3 -> S2] Don hang '%s' da ton tai trong tu!\n", currentOrder.MaDH);
                LCDShowError("Don da ton tai!", currentOrder.MaDH);
                Buzzer_Beep(400);
                delay(2000);
                wakeUpTimer = millis();
                LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
                currentState = S2_WAIT_INPUT;
                break;
            }

            // Kiểm tra 3: Tìm ngăn tủ trống có số nhỏ nhất
            currentSlot = Sensor_FindLowestEmptySlot();
            if (currentSlot == 0) {
                Serial.println("[S3 -> S2] Ca 2 ngan tu deu da CO HANG! Tu da day.");
                LCDShowError("Tu da day!", "Khong con ngan trong");
                for (int i = 0; i < 3; i++) {
                    Buzzer_Beep(100);
                    delay(100);
                }
                delay(1500);
                wakeUpTimer = millis();
                LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
                currentState = S2_WAIT_INPUT;
                break;
            }

            // Mọi điều kiện hợp lệ -> gán flag = 0 (Gửi hàng) và chuyển sang S5
            currentOrder.slot_id = currentSlot;
            currentFlag = 0;
            Serial.printf("[S3 -> S5] Hop le! Chon NGAN %d. flag = 0. Chuyen sang S5.\n", currentSlot);

            LCDShowDeliveryInfo(currentOrder, currentSlot);
            delay(1500);

            currentState = S5_DOOR_PROCESS;
            break;
        }

        // ======================================================================
        // S4: INPUT TỪ KEYPAD (NHẬP MÃ LẤY HÀNG)
        // ======================================================================
        case S4_KEYPAD_INPUT: {
            // Kiểm tra timeout khi đang nhập mã (15s)
            if (millis() - wakeUpTimer > KEYPAD_TIMEOUT_MS) {
                Serial.println("[S4 -> S2] Timeout nhap ma! Chuyen ve S2.");
                LCDShowError("Qua thoi gian!", "Huy thao tac.");
                delay(1500);
                wakeUpTimer = millis();
                LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
                currentState = S2_WAIT_INPUT;
                break;
            }

            char key = Keypad_GetKey();
            if (key != '\0') {
                wakeUpTimer = millis(); // Gia hạn thời gian chờ

                if (key == '#') {
                    // PHÍM ENTER: XÁC NHẬN MÃ NHẬP
                    if (keypadBufLen == 0) {
                        Buzzer_Beep(50);
                        break;
                    }

                    Serial.printf("[S4] Xac nhan ma nhap: '%s'. Dang tim kiem trong Flash...\n", keypadBuffer);

                    // Tìm đơn hàng khớp mã trong Flash
                    bool found = findPackageByCode(keypadBuffer, currentOrder);

                    if (found) {
                        currentSlot = currentOrder.slot_id;
                        currentFlag = 1; // flag = 1: Nhận hàng
                        Serial.printf("[S4 -> S5] Tim thay don '%s' tai Ngan %d! flag = 1. Chuyen sang S5.\n",
                                      currentOrder.MaDH, currentSlot);
                        // Theo smart-locker-main: hiện "Tim thay don!" + mã đơn, không kêu thêm
                        // (Servo_Unlock ở S5 đã kêu 1 tiếng khi mở chốt).
                        LCDShowError("Tim thay don!", currentOrder.MaDH);
                        delay(1200);
                        // Bản cũ:
                        // LCDShowOpenCabinet(currentSlot);   // "MO TU x"
                        // Buzzer_Beep(100);
                        // delay(1500);
                        currentState = S5_DOOR_PROCESS;
                        break;
                    } else {
                        Serial.printf("[S4 -> S2] Khong tim thay don voi ma: '%s'!\n", keypadBuffer);
                        LCDShowError("Sai ma don hang!", "Khong tim thay");   // theo smart-locker-main
                        // Bản cũ: LCDShowWrongPassword();   // "NHAP SAI MAT KHAU"
                        Buzzer_Beep(400);
                        delay(2000);
                        wakeUpTimer = millis();
                        LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
                        currentState = S2_WAIT_INPUT;
                        break;
                    }
                } else if (key == '*') {
                    // PHÍM XÓA / HỦY
                    if (keypadBufLen > 0) {
                        keypadBuffer[--keypadBufLen] = '\0';
                        LCDShowKeypadInput(keypadBuffer);
                    } else {
                        // Nhấn '*' khi rỗng -> Hủy thao tác và quay về S2
                        Serial.println("[S4 -> S2] Nguoi dung bam huy thao tac (*).");
                        LCDShowError("Da huy thao tac!");
                        delay(1000);
                        wakeUpTimer = millis();
                        LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
                        currentState = S2_WAIT_INPUT;
                        break;
                    }
                } else {
                    // CÁC PHÍM KÝ TỰ BÌNH THƯỜNG
                    if (keypadBufLen < (uint8_t)sizeof(keypadBuffer) - 1) {
                        keypadBuffer[keypadBufLen++] = key;
                        keypadBuffer[keypadBufLen] = '\0';
                        LCDShowKeypadInput(keypadBuffer);
                        Buzzer_Beep(30);
                    }
                }
            }

            delay(30);
            break;
        }

        // ======================================================================
        // S5: MỞ NGĂN TỦ, CHỜ ĐÓNG CỬA
        // ======================================================================
        case S5_DOOR_PROCESS: {
            // Tạm dừng quét camera để nhường tài nguyên và tránh nhiễu
            QR_SetScanningEnabled(false);

            // Mở tủ, đợi thao tác mở và đóng cửa, sau đó kiểm tra cảm biến hàng
            bool success = Locker_ProcessDoor(currentSlot, currentFlag);

            QR_SetScanningEnabled(true);

            if (!success) {
                // Timeout không mở cửa hoặc cảm biến hàng không đúng điều kiện
                Serial.println("[S5 -> S2] Thao tac cua hoac cam bien hang that bai! Quay ve S2.");
                wakeUpTimer = millis();
                LCDReady(g_slots[0].has_parcel, g_slots[1].has_parcel);
                currentState = S2_WAIT_INPUT;
            } else {
                // Thao tác thành công:
                // Nếu flag == 0 -> S6 (Lưu đơn)
                // Nếu flag == 1 -> S7 (Xóa đơn)
                if (currentFlag == 0) {
                    Serial.println("[S5 -> S6] flag == 0 (Gui hang hop le). Chuyen sang S6.");
                    currentState = S6_SAVE_ORDER;
                } else {
                    Serial.println("[S5 -> S7] flag == 1 (Nhan hang hop le). Chuyen sang S7.");
                    currentState = S7_CLEAR_ORDER;
                }
            }
            break;
        }

        // ======================================================================
        // S6: LƯU ĐƠN VÀ SỐ NGĂN (KHI flag == 0)
        // ======================================================================
        case S6_SAVE_ORDER: {
            Serial.printf("[S6] Luu don hang '%s' va Ngan %d vao Flash...\n",
                          currentOrder.MaDH, currentSlot);

            // 1. Lưu thông tin đơn vào Flash
            savePackageToSlot(currentSlot, currentOrder);

            // 2. Cập nhật trạng thái bộ nhớ RAM và bật LED ngăn tủ
            g_slots[currentSlot - 1].state = SLOT_OCCUPIED;
            g_slots[currentSlot - 1].has_parcel = true;
            Sensor_SetSlotLED(currentSlot, true);

            // 3. Hiển thị thông báo thành công và phát âm thanh
            LCDShowSuccess(currentSlot, 0);
            Buzzer_Beep(150);
            delay(100);
            Buzzer_Beep(150);

            delay(3000); // Giữ thông báo 3 giây

            // Chuyển sang S1 (Ngủ) theo lưu đồ
            Serial.println("[S6 -> S1] Giao hang thanh cong. Chuyen sang S1 (Ngu).");
            currentState = S1_SLEEP;
            break;
        }

        // ======================================================================
        // S7: XÓA ĐƠN HÀNG ĐÃ LẤY, TRẠNG THÁI NGĂN THÀNH TRỐNG (KHI flag == 1)
        // ======================================================================
        case S7_CLEAR_ORDER: {
            Serial.printf("[S7] Xoa don hang tai Ngan %d khoi Flash...\n", currentSlot);

            // 1. Xóa thông tin đơn khỏi Flash
            removePackageFromSlot(currentSlot);

            // 2. Cập nhật trạng thái bộ nhớ RAM và tắt LED ngăn tủ
            g_slots[currentSlot - 1].state = SLOT_EMPTY;
            g_slots[currentSlot - 1].has_parcel = false;
            Sensor_SetSlotLED(currentSlot, false);

            // 3. Hiển thị thông báo thành công và phát âm thanh
            LCDShowSuccess(currentSlot, 1);
            Buzzer_Beep(150);
            delay(100);
            Buzzer_Beep(150);

            delay(3000); // Giữ thông báo 3 giây

            // Chuyển sang S1 (Ngủ) theo lưu đồ
            Serial.println("[S7 -> S1] Nhan hang thanh cong. Chuyen sang S1 (Ngu).");
            currentState = S1_SLEEP;
            break;
        }

        default:
            currentState = S2_WAIT_INPUT;
            break;
    }
}
