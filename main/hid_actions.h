#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* Mouse button bits (byte 0 of the mouse report) */
#define HID_MOUSE_BTN_LEFT    0x01
#define HID_MOUSE_BTN_RIGHT   0x02
#define HID_MOUSE_BTN_MIDDLE  0x04
#define HID_MOUSE_BTN_BACK    0x08
#define HID_MOUSE_BTN_FORWARD 0x10

#define HID_DEFAULT_KEY_HOLD_MS   12
#define HID_DEFAULT_TEXT_DELAY_MS 8
#define HID_DEFAULT_CLICK_HOLD_MS 30

typedef enum {
    HID_KEY_TAP = 0,
    HID_KEY_DOWN,
    HID_KEY_UP,
} hid_key_action_t;

/* Create the internal mutex; call once before any other function. */
esp_err_t hid_actions_init(void);

/* Forget all held keys/buttons (host disconnected, nothing to send). */
void hid_actions_reset(void);

bool hid_actions_kb_busy(void);

/* usage == 0 means "modifiers only". Returns:
 *   ESP_ERR_INVALID_STATE - not connected
 *   ESP_ERR_NO_MEM        - 6-key rollover limit reached
 *   ESP_FAIL              - report send failed
 */
esp_err_t hid_actions_key(uint8_t usage, uint8_t mods, hid_key_action_t action, uint32_t hold_ms);

/* Type an ASCII string (already validated). Requires no held keys/modifiers. */
esp_err_t hid_actions_text(const char *text, size_t len, uint32_t delay_ms);

esp_err_t hid_actions_mouse_move(int dx, int dy);

/* Coalesced pointer-motion stream for the touch pad: deltas accumulate and at most one
 * report per pacing interval is sent (+-127 per axis). Never blocks or drops motion. */
void hid_actions_mouse_move_stream(int dx, int dy);
/* Try to send accumulated stream motion; call periodically from the pad loop. */
void hid_actions_mouse_flush(void);
esp_err_t hid_actions_mouse_click(uint8_t button, int count, uint32_t hold_ms);

/* Tap a Consumer Control usage (media / Android navigation keys): press, hold, release. */
esp_err_t hid_actions_consumer(uint16_t usage, uint32_t hold_ms);
esp_err_t hid_actions_mouse_button(uint8_t button, bool down);
esp_err_t hid_actions_mouse_scroll(int dy);
esp_err_t hid_actions_release_all(void);
