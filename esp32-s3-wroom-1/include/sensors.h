#ifndef SENSORS_H
#define SENSORS_H

#include <Arduino.h>
#include <stdint.h>
#include <stdbool.h>
#include "custom_keypad.h"

// ==========================================
// ĐỊNH NGHĨA CHÂN CẢM BIẾN, CÔNG TẮC & NÚT BẤM
// ==========================================
// Cảm biến từ MC-38 x2 nối thẳng GPIO 38 / 39 (một dây vào chân, dây còn lại xuống GND):
//   nam châm gần (cửa ĐÓNG) -> tiếp điểm kín -> LOW | nam châm xa (cửa MỞ) -> HIGH (pull-up nội)
#define PIN_SW_DOOR_1      38   // MC-38 cửa 1: LOW = đóng | HIGH = mở
#define PIN_SW_DOOR_2      39   // MC-38 cửa 2: LOW = đóng | HIGH = mở

// Vị trí nối công tắc cửa:
//   1 = trên PCF8575: P10 = cửa 1, P11 = cửa 2 (công tắc nối chân đó xuống GND)
//   0 = GPIO PIN_SW_DOOR_1 / PIN_SW_DOOR_2 ở trên (GPIO 38 / 39) - MẶC ĐỊNH (MC-38 nối thẳng ESP32)
#ifndef DOOR_SWITCH_ON_EXPANDER
#define DOOR_SWITCH_ON_EXPANDER 0
#endif

// Mức tín hiệu khi cửa MỞ:
//   1 = chân xuống GND (LOW) là cửa mở  - công tắc kiểu "nhấn = mở" (mặc định cũ)
//   0 = chân lên HIGH là cửa mở         - cảm biến từ MC-38 nối GND: nam châm gần (cửa đóng) -> LOW
// MC-38 -> đặt 0 (mặc định hiện tại)
#ifndef DOOR_SWITCH_OPEN_IS_LOW
#define DOOR_SWITCH_OPEN_IS_LOW 0
#endif
// Phát hiện hàng: 2 cảm biến ToF VL53L0X qua PCA9548A (kênh 0 = ngăn 1, kênh 1 = ngăn 2)
// -> xem i2c_mux.h. Khoảng cách đo <= TOF_PARCEL_THRESHOLD_MM thì coi là CÓ HÀNG.
#define TOF_PARCEL_THRESHOLD_MM  50    // Chỉnh theo vị trí gắn cảm biến thực tế
#define TOF_MAX_VALID_MM         1200  // Xa hơn mức này coi như không có vật
#define TOF_SAMPLES              3     // Số lần đo mỗi lần kiểm tra (bỏ phiếu đa số)
#define TOF_WAIT_INTERVAL_MS     500   // Khi chờ mở/đóng cửa (sau khi nhập đúng mật khẩu): đo ToF 500ms/lần

#define PIN_LED_SLOT_1     42   // LED ngăn 1
#define PIN_LED_SLOT_2     2    // LED ngăn 2

// Kiểu đấu LED:
//   0 = GPIO -> điện trở -> LED -> GND   : GPIO HIGH là sáng (mặc định)
//   1 = 3V3 -> điện trở -> LED -> GPIO   : GPIO LOW là sáng (GPIO hút dòng). Dùng 3V3, KHÔNG dùng 5V.
#ifndef LED_ACTIVE_LOW
#define LED_ACTIVE_LOW 0
#endif
#define LED_LEVEL_ON   (LED_ACTIVE_LOW ? LOW : HIGH)
#define LED_LEVEL_OFF  (LED_ACTIVE_LOW ? HIGH : LOW)

// Nút nguồn / đánh thức: TẠM TẮT (đặt 1 để bật lại, nối GPIO 1 -> nút -> GND)
// Khi tắt: hệ thống không vào Light Sleep, luôn thức và chờ QR / keypad.
#define USE_POWER_BUTTON   0
#define PIN_BTN_PWR        1    // Nút nguồn / Đánh thức (LOW: Nhấn)

// Lưu ý: Các chân 14 và 21 trước đây dùng làm nút bấm giả lập QR1, QR2
// nay đã chuyển sang làm I2C SCL (14) và SDA (21) cho mạch mở rộng Keypad.
// Thao tác giao hàng hoặc chọn ngăn tủ hiện được bấm trực tiếp qua bàn phím Keypad (phím '1', '2'...).

#define DEBOUNCE_TIME_MS   30     // Chống dội 30ms
#define DOOR_OPEN_TIMEOUT  10000  // Chờ mở cửa tối đa 10 giây
#define DOOR_CLOSE_TIMEOUT 10000 // Sau khi cửa mở: quá 10 giây tự động khóa chốt rồi kiểm tra hàng
// Cảnh báo sắp khóa chốt: còn bấy nhiêu ms nữa là hết 10 giây thì buzzer kêu 2 tiếng "tút tút" (0 = tắt)
#define DOOR_WARN_BEFORE_MS 2000

// Công tắc cửa (GPIO 38/39):
//   1 = dùng công tắc: chờ báo MỞ rồi ĐÓNG mới khóa chốt và kiểm tra hàng
//   0 = TẠM BỎ QUA công tắc: mở khóa, chờ đúng NO_SWITCH_WAIT_MS để thao tác, rồi tự khóa chốt và kiểm tra ToF
#ifndef USE_DOOR_SWITCH
#define USE_DOOR_SWITCH 1   // đã nối MC-38 vào GPIO 38/39; nếu chưa nối cảm biến thì đặt 0
#endif
#define NO_SWITCH_WAIT_MS  10000

// ==========================================
// CẤU TRÚC DỮ LIỆU TRẠNG THÁI NGĂN TỦ
// ==========================================
typedef enum {
    DOOR_CLOSED = 0,
    DOOR_OPEN   = 1
} DoorState_t;

typedef enum {
    SLOT_EMPTY    = 0,
    SLOT_RESERVED = 1,
    SLOT_OCCUPIED = 2,
    SLOT_FAULT    = 3
} SlotState_t;

typedef struct {
    uint8_t     slot_id;      // 1 hoặc 2
    SlotState_t state;        // EMPTY, RESERVED, OCCUPIED, FAULT
    DoorState_t door;         // DOOR_OPEN hoặc DOOR_CLOSED
    bool        has_parcel;   // true: Có hàng, false: Trống
    bool        led_on;       // true: LED sáng, false: LED tắt
} SlotData_t;

extern SlotData_t g_slots[2];

// ==========================================
// CÁC HÀM XỬ LÝ CẢM BIẾN
// ==========================================
void Sensor_Init(void);
DoorState_t Sensor_GetDoorState(uint8_t slot_id);
bool Sensor_HasParcel(uint8_t slot_id);
int  Sensor_GetDistanceMM(uint8_t slot_id);   // -1: ngoài tầm đo, -2: cảm biến lỗi
void Sensor_SetSlotLED(uint8_t slot_id, bool turn_on);
void Sensor_UpdateAllSlots(void);
uint8_t Sensor_FindLowestEmptySlot(void);
// warn_before_ms > 0: khi còn warn_before_ms nữa là hết timeout thì kêu 2 tiếng báo sắp khóa chốt
bool Sensor_WaitForDoorState(uint8_t slot_id, DoorState_t target_state, uint32_t timeout_ms,
                             uint32_t warn_before_ms = 0);
bool Sensor_IsButtonPressed(uint8_t btn_pin);

#endif // SENSORS_H
