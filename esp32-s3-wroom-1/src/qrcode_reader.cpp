#include "qrcode_reader.h"
#include "quirc/quirc.h"

static volatile bool s_qr_available = false;
static QRCode_Data s_latest_qr_data;
static volatile bool s_scanning_enabled = true;

bool QR_HasNewCode(QRCode_Data &outData) {
    if (s_qr_available) {
        outData = s_latest_qr_data;
        s_qr_available = false;
        return true;
    }
    return false;
}

void QR_InjectCode(const QRCode_Data &data) {
    s_latest_qr_data = data;
    s_qr_available = true;
}

void QR_ClearCode(void) {
    s_qr_available = false;
}

void QR_SetScanningEnabled(bool enabled) {
    s_scanning_enabled = enabled;
}

// ==============================================================================
// THUẬT TOÁN QUÉT QR ĐANG DÙNG: lấy theo project smart-locker-main
//   - Chụp 1 khung xám QVGA -> chép vào bộ đệm quirc -> trả khung ngay cho driver camera
//   - quirc_end -> đếm -> trích xuất -> giải mã; thành công thì đẩy sang FSM (S3)
// Khác bản gốc 1 chỗ: quirc_code / quirc_data (~13 KB) để static thay vì đặt trên stack của task
// (stack task chỉ 24 KB, quirc_decode còn dùng thêm stack, để trên stack dễ tràn).
// Thuật toán cũ (có thống kê fps / báo lỗi chi tiết lên Serial) nằm trong khối comment ở cuối file.
// ==============================================================================
void qrScannerTask(void *pvParameters) {
  struct quirc *q = quirc_new();

  if (!q) {
    Serial.println("Quirc allocation failed.");
    vTaskDelete(NULL);
    return;
  }

  // Set quirc size boundaries to match FRAMESIZE_QVGA (320 x 240)
  if (quirc_resize(q, 320, 240) < 0) {
    Serial.println("Quirc buffer resize failure.");
    quirc_destroy(q);
    vTaskDelete(NULL);
    return;
  }

  static struct quirc_code code;
  static struct quirc_data data;

  Serial.println("Direct Grayscale QR Scanning Engine Loop Active.");

  while (1) {
    // Nếu đang ngủ hoặc quét bị tạm dừng, tạm nghỉ task
    if (!isAwake || !s_scanning_enabled) {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    int q_w, q_h;
    uint8_t *q_buf = quirc_begin(q, &q_w, &q_h);

    if (fb->width == q_w && fb->height == q_h) {
      // Sao chép nhanh bộ đệm ảnh grayscale
      memcpy(q_buf, fb->buf, q_w * q_h);

      // Trả ngay frame buffer cho driver camera để tránh EV-VSYNC-OVF
      esp_camera_fb_return(fb);
      fb = NULL;

      quirc_end(q);

      int count = quirc_count(q);
      for (int i = 0; i < count; i++) {
        quirc_extract(q, i, &code);
        quirc_decode_error_t err = quirc_decode(&code, &data);

        if (err == QUIRC_SUCCESS) {
          Serial.printf("[QR CODE DETECTED]: %s\n", data.payload);

          // Reset bộ đếm timeout
          wakeUpTimer = millis();

          QRCode_Data read_data = processReadData(data.payload, data.payload_len);

          if (strlen(read_data.MaDH) > 0) {
            s_latest_qr_data = read_data;
            s_qr_available = true; // Báo cho State Machine chính xử lý S3
          }
        }
      }
    }

    if (fb) {
      esp_camera_fb_return(fb);
      fb = NULL;
    }

    vTaskDelay(pdMS_TO_TICKS(40));
  }

  quirc_destroy(q);
  vTaskDelete(NULL);
}

// ==============================================================================
// THUẬT TOÁN QUÉT QR CŨ (project hiện tại trước khi gộp) - ĐỂ COMMENT.
// Muốn dùng lại: xóa khối comment này và comment/xóa hàm qrScannerTask ở trên.
// Khác bản mới: có thống kê fps / số lần giải mã mỗi 5 giây và báo lỗi chi tiết trên Serial.
// ==============================================================================
/*
// In thống kê quét mỗi 5 giây lên Serial (đặt 0 để tắt)
#ifndef QR_STATS_SERIAL
#define QR_STATS_SERIAL 1
#endif

void qrScannerTask(void *pvParameters) {
  struct quirc *q = quirc_new();

  if (!q) {
    Serial.println("[QR] Quirc allocation failed.");
    vTaskDelete(NULL);
    return;
  }

  // Set quirc size boundaries to match FRAMESIZE_QVGA (320 x 240)
  if (quirc_resize(q, 320, 240) < 0) {
    Serial.println("[QR] Quirc buffer resize failure.");
    quirc_destroy(q);
    vTaskDelete(NULL);
    return;
  }

  // Cấu trúc lớn (~13 KB) để static, không đặt trên stack của task
  static struct quirc_code code;
  static struct quirc_data data;

  uint32_t frames = 0, grids = 0, decoded = 0, failed = 0, fb_fail = 0;
  unsigned long t_stats = millis();
  bool warned_size = false;

  // In thống kê mỗi 5 giây (kể cả khi camera không trả được khung hình)
  auto printStats = [&]() {
#if QR_STATS_SERIAL
    if (millis() - t_stats >= 5000) {
      float fps = frames * 1000.0f / (float)(millis() - t_stats);
      Serial.printf("[QR Stats] %.1f fps | khung co 'hinh QR': %lu | giai ma OK: %lu | loi: %lu | khong lay duoc khung: %lu\n",
                    fps, (unsigned long)grids, (unsigned long)decoded, (unsigned long)failed, (unsigned long)fb_fail);
      if (frames == 0) {
        Serial.println("[QR Stats] CANH BAO: camera KHONG tra khung hinh. Kiem tra cap FPC/chan camera va xung XCLK.");
      }
      t_stats = millis();
      frames = grids = decoded = failed = fb_fail = 0;
    }
#endif
  };

  Serial.println("[QR] Direct Grayscale QR Scanning Engine Loop Active.");

  while (1) {
    // Nếu đang ngủ hoặc quét bị tạm dừng, tạm nghỉ task
    if (!isAwake || !s_scanning_enabled) {
      vTaskDelay(pdMS_TO_TICKS(100));
      t_stats = millis();
      frames = grids = decoded = failed = fb_fail = 0;
      continue;
    }

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      fb_fail++;
      printStats();
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    int q_w, q_h;
    uint8_t *q_buf = quirc_begin(q, &q_w, &q_h);

    if (fb->width == q_w && fb->height == q_h) {
      // Sao chép nhanh bộ đệm ảnh grayscale
      memcpy(q_buf, fb->buf, q_w * q_h);

      // Trả ngay frame buffer cho driver camera để tránh EV-VSYNC-OVF
      esp_camera_fb_return(fb);
      fb = NULL;

      quirc_end(q);
      frames++;

      int count = quirc_count(q);
      if (count > 0) grids++;
      for (int i = 0; i < count; i++) {
        quirc_extract(q, i, &code);
        quirc_decode_error_t err = quirc_decode(&code, &data);

        if (err == QUIRC_SUCCESS) {
          decoded++;
          Serial.printf("[QR CODE DETECTED] (%d byte): %.*s\n",
                        data.payload_len, data.payload_len, (const char *)data.payload);

          // Reset bộ đếm timeout
          wakeUpTimer = millis();

          QRCode_Data read_data = processReadData(data.payload, data.payload_len);

          if (strlen(read_data.MaDH) > 0) {
            s_latest_qr_data = read_data;
            s_qr_available = true; // Báo cho State Machine chính xử lý S3
          } else {
            Serial.println("[QR] Doc duoc QR nhung khong phai don hang (thieu 'MaDH:').");
          }
        } else {
          failed++;
          Serial.printf("[QR] Thay hinh QR nhung giai ma loi: %s\n", quirc_strerror(err));
        }
      }
    } else if (!warned_size) {
      warned_size = true;
      Serial.printf("[QR] Kich thuoc anh %dx%d khac quirc %dx%d!\n", (int)fb->width, (int)fb->height, q_w, q_h);
    }

    if (fb) {
      esp_camera_fb_return(fb);
      fb = NULL;
    }

    printStats();

    vTaskDelay(pdMS_TO_TICKS(40));
  }

  quirc_destroy(q);
  vTaskDelete(NULL);
}
*/
