#include "camera_init.h"
#include <Arduino.h>

bool initCamera() {
  camera_config_t config = {};

  // Map pin definitions loaded from board_config.h
  // XCLK của camera dùng LEDC kênh 7 / timer 3. ESP32Servo dùng kênh 0,1 / timer 0..2,
  // nên hai bên không đạp lên nhau (nếu trùng, servo chuyển động sẽ làm camera mất xung XCLK).
  config.ledc_channel = LEDC_CHANNEL_7;
  config.ledc_timer   = LEDC_TIMER_3;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;


  config.xclk_freq_hz = 20000000;
  config.frame_size   = FRAMESIZE_QVGA;
  config.pixel_format = PIXFORMAT_GRAYSCALE;
  config.grab_mode    = CAMERA_GRAB_LATEST;
  config.jpeg_quality = 12;                 
  config.fb_location  = CAMERA_FB_IN_PSRAM;
  config.fb_count     = 2;                  

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[Camera] KHOI TAO THAT BAI: %s (0x%x)\n", esp_err_to_name(err), (unsigned)err);
    Serial.println("[Camera] Kiem tra cap FPC camera (gai khoa nhua den) va chan SCCB GPIO 4/5.");
    return false;
  }
  Serial.println("[Camera] OK (GRAYSCALE QVGA 320x240)");
  return true;
}


void configureSensor() {
  sensor_t *s = esp_camera_sensor_get();
  if (!s) return;
  s->set_framesize(s, FRAMESIZE_QVGA);
  s->set_hmirror(s, CAM_HMIRROR);
  s->set_vflip(s, CAM_VFLIP);
}