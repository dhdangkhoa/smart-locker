#include "i2c_mux.h"

static bool    s_inited    = false;
static bool    s_connected = false;
static uint8_t s_mux_addr  = 0x70;

bool I2CMux_IsConnected(void) {
    return s_connected;
}

bool I2CMux_Init(void) {
    if (s_inited) return s_connected;
    s_inited = true;

    Wire.begin(I2C_MUX_SDA, I2C_MUX_SCL, I2C_MUX_FREQ);

    for (uint8_t addr = 0x70; addr <= 0x77; addr++) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            s_mux_addr  = addr;
            s_connected = true;
            break;
        }
    }

    if (s_connected) {
        Serial.printf("[I2C MUX] Tim thay PCA9548A tai 0x%02X (SDA=%d, SCL=%d)\n",
                      s_mux_addr, I2C_MUX_SDA, I2C_MUX_SCL);
        I2CMux_DisableAll();
    } else {
        Serial.printf("[I2C MUX] CANH BAO: Khong tim thay PCA9548A (SDA=%d, SCL=%d)!\n",
                      I2C_MUX_SDA, I2C_MUX_SCL);
    }
    return s_connected;
}

bool I2CMux_Select(uint8_t channel) {
    if (!s_connected || channel > 7) return false;
    Wire.beginTransmission(s_mux_addr);
    Wire.write((uint8_t)(1 << channel));
    return Wire.endTransmission() == 0;
}

void I2CMux_DisableAll(void) {
    if (!s_connected) return;
    Wire.beginTransmission(s_mux_addr);
    Wire.write((uint8_t)0x00);
    Wire.endTransmission();
}
