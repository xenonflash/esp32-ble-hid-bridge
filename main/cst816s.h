// CST816S/D capacitive touch driver (I2C addr 0x15) for ESP32-2424S012C.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define PIN_TOUCH_SDA 4
#define PIN_TOUCH_SCL 5
#define CST816S_I2C_ADDR 0x15

typedef struct {
    bool pressed;
    uint16_t x;
    uint16_t y;
    uint8_t gesture;
} cst816s_touch_t;

esp_err_t cst816s_init(void);

// Returns ESP_OK and fills `out` when the bus read succeeded.
esp_err_t cst816s_read(cst816s_touch_t *out);
