#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/* Advertised name; keep <= 17 chars so flags + appearance + tx power + UUID + name fit in 31-byte adv */
#define HID_DEVICE_NAME "ESP32 KB Mouse"

/* Called from the BLE event task when the host disconnects. Must not block or call HID APIs. */
typedef void (*hid_reset_cb_t)(void);

esp_err_t ble_hid_init(hid_reset_cb_t on_disconnect);

bool ble_hid_connected(void);
bool ble_hid_advertising(void);

/* Low-level report senders. Return ESP_ERR_INVALID_STATE when no host is connected. */
esp_err_t ble_hid_send_keyboard(uint8_t modifiers, const uint8_t keys[6]);
esp_err_t ble_hid_send_mouse(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel);
/* Consumer Control report (16-bit usage from the Consumer page, 0 = release). */
esp_err_t ble_hid_send_consumer(uint16_t usage);

esp_err_t ble_hid_disconnect(void);
esp_err_t ble_hid_clear_bonds(void);
