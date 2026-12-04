#ifndef CAMERA_INIT_H
#define CAMERA_INIT_H

#include "esp_camera.h"
// Select camera model in board_config.h
#include "board_config.h"

// Lật hình nếu QR bị soi gương / ngược (đổi thành 1)
#ifndef CAM_HMIRROR
#define CAM_HMIRROR 0
#endif
#ifndef CAM_VFLIP
#define CAM_VFLIP 0
#endif

bool initCamera();
void configureSensor();

#endif // CAMERA_INIT_H