#include "hid_actions.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "ble_hid.h"
#include "keymap.h"

#define SEND_RETRIES          5
#define SEND_RETRY_DELAY_MS   5
#define TEXT_KEY_HOLD_MS      10
#define CLICK_GAP_MS          50
#define MOUSE_CHUNK_DELAY_MS  5
#define MAX_KEYS              6
/* Touch-pad motion stream: send one report per new touch sample; if the BLE stack is busy,
 * motion is coalesced into the next report instead of queueing or blocking. */
#define STREAM_MAX_PENDING    500

/* Serial commands, HTTP commands and the local touch UI all call into this module
 * from different tasks, so every public entry point serialises on s_lock. */
static SemaphoreHandle_t s_lock;
static uint8_t s_kb_mods;
static uint8_t s_kb_keys[MAX_KEYS];
static uint8_t s_kb_key_count;
static uint8_t s_mouse_buttons;
static int s_stream_dx;
static int s_stream_dy;

static void lock(void)   { xSemaphoreTake(s_lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_lock); }

esp_err_t hid_actions_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    return s_lock ? ESP_OK : ESP_ERR_NO_MEM;
}

static void kb_notify(uint8_t mods, const uint8_t keys[MAX_KEYS], esp_err_t *out_err)
{
    esp_err_t err = ESP_FAIL;
    for (int i = 0; i < SEND_RETRIES; i++) {
        err = ble_hid_send_keyboard(mods, keys);
        if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(SEND_RETRY_DELAY_MS));
    }
    if (out_err) {
        *out_err = err;
    }
}

static void mouse_notify(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel, esp_err_t *out_err)
{
    esp_err_t err = ESP_FAIL;
    for (int i = 0; i < SEND_RETRIES; i++) {
        err = ble_hid_send_mouse(buttons, dx, dy, wheel);
        if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(SEND_RETRY_DELAY_MS));
    }
    if (out_err) {
        *out_err = err;
    }
}

static bool key_is_held(uint8_t usage)
{
    for (int i = 0; i < s_kb_key_count; i++) {
        if (s_kb_keys[i] == usage) {
            return true;
        }
    }
    return false;
}

static bool kb_busy_locked(void)
{
    return s_kb_key_count != 0 || s_kb_mods != 0;
}

static int clamp127(int v)
{
    return v > 127 ? 127 : (v < -127 ? -127 : v);
}

static void stream_clear_locked(void)
{
    s_stream_dx = 0;
    s_stream_dy = 0;
}

/* Synchronously send all accumulated stream motion (before click/button/scroll/discrete moves
 * so the cursor never jumps after a click). */
static void stream_flush_all_locked(void)
{
    while (s_stream_dx != 0 || s_stream_dy != 0) {
        int cx = clamp127(s_stream_dx);
        int cy = clamp127(s_stream_dy);
        esp_err_t err;
        mouse_notify(s_mouse_buttons, (int8_t)cx, (int8_t)cy, 0, &err);
        if (err != ESP_OK) {
            break;
        }
        s_stream_dx -= cx;
        s_stream_dy -= cy;
        if (s_stream_dx != 0 || s_stream_dy != 0) {
            vTaskDelay(pdMS_TO_TICKS(MOUSE_CHUNK_DELAY_MS));
        }
    }
    stream_clear_locked();
}

/* One non-blocking attempt to send the oldest chunk of pending motion. If the BLE stack is
 * temporarily out of buffers the delta stays accumulated for the next attempt. */
static void stream_try_send_locked(void)
{
    if (s_stream_dx == 0 && s_stream_dy == 0) {
        return;
    }
    if (!ble_hid_connected()) {
        stream_clear_locked();
        return;
    }
    int cx = clamp127(s_stream_dx);
    int cy = clamp127(s_stream_dy);
    if (ble_hid_send_mouse(s_mouse_buttons, (int8_t)cx, (int8_t)cy, 0) == ESP_OK) {
        s_stream_dx -= cx;
        s_stream_dy -= cy;
    }
}

void hid_actions_mouse_move_stream(int dx, int dy)
{
    lock();
    if (!ble_hid_connected()) {
        stream_clear_locked();
        unlock();
        return;
    }
    s_stream_dx += dx;
    s_stream_dy += dy;
    if (s_stream_dx > STREAM_MAX_PENDING) s_stream_dx = STREAM_MAX_PENDING;
    if (s_stream_dx < -STREAM_MAX_PENDING) s_stream_dx = -STREAM_MAX_PENDING;
    if (s_stream_dy > STREAM_MAX_PENDING) s_stream_dy = STREAM_MAX_PENDING;
    if (s_stream_dy < -STREAM_MAX_PENDING) s_stream_dy = -STREAM_MAX_PENDING;
    stream_try_send_locked();
    unlock();
}

void hid_actions_mouse_flush(void)
{
    lock();
    stream_try_send_locked();
    unlock();
}

void hid_actions_reset(void)
{
    lock();
    stream_clear_locked();
    s_kb_mods = 0;
    s_kb_key_count = 0;
    memset(s_kb_keys, 0, sizeof(s_kb_keys));
    s_mouse_buttons = 0;
    unlock();
}

bool hid_actions_kb_busy(void)
{
    lock();
    bool busy = kb_busy_locked();
    unlock();
    return busy;
}

static esp_err_t key_tap_locked(uint8_t usage, uint8_t mods, uint32_t hold_ms)
{
    if (!ble_hid_connected()) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t keys[MAX_KEYS];
    memcpy(keys, s_kb_keys, sizeof(keys));
    if (usage != 0 && !key_is_held(usage)) {
        if (s_kb_key_count >= MAX_KEYS) {
            return ESP_ERR_NO_MEM;
        }
        keys[s_kb_key_count] = usage;
    }

    esp_err_t err;
    kb_notify(s_kb_mods | mods, keys, &err);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(hold_ms));
    kb_notify(s_kb_mods, s_kb_keys, &err);
    return err;
}

esp_err_t hid_actions_key(uint8_t usage, uint8_t mods, hid_key_action_t action, uint32_t hold_ms)
{
    lock();
    esp_err_t ret;
    switch (action) {
    case HID_KEY_TAP:
        ret = key_tap_locked(usage, mods, hold_ms);
        break;

    case HID_KEY_DOWN: {
        if (!ble_hid_connected()) {
            ret = ESP_ERR_INVALID_STATE;
            break;
        }
        if (usage != 0 && !key_is_held(usage) && s_kb_key_count >= MAX_KEYS) {
            ret = ESP_ERR_NO_MEM;
            break;
        }
        uint8_t old_mods = s_kb_mods;
        uint8_t old_count = s_kb_key_count;
        s_kb_mods |= mods;
        if (usage != 0 && !key_is_held(usage)) {
            s_kb_keys[s_kb_key_count++] = usage;
        }
        kb_notify(s_kb_mods, s_kb_keys, &ret);
        if (ret != ESP_OK) {
            s_kb_mods = old_mods;
            s_kb_key_count = old_count;
            s_kb_keys[old_count] = 0;
        }
        break;
    }

    case HID_KEY_UP: {
        if (!ble_hid_connected()) {
            ret = ESP_ERR_INVALID_STATE;
            break;
        }
        uint8_t old_mods = s_kb_mods;
        uint8_t old_keys[MAX_KEYS];
        uint8_t old_count = s_kb_key_count;
        memcpy(old_keys, s_kb_keys, sizeof(old_keys));

        s_kb_mods &= (uint8_t)~mods;
        for (int i = 0; i < s_kb_key_count; i++) {
            if (s_kb_keys[i] == usage) {
                memmove(&s_kb_keys[i], &s_kb_keys[i + 1], s_kb_key_count - i - 1);
                s_kb_key_count--;
                s_kb_keys[s_kb_key_count] = 0;
                break;
            }
        }
        kb_notify(s_kb_mods, s_kb_keys, &ret);
        if (ret != ESP_OK) {
            s_kb_mods = old_mods;
            s_kb_key_count = old_count;
            memcpy(s_kb_keys, old_keys, sizeof(old_keys));
        }
        break;
    }

    default:
        ret = ESP_ERR_INVALID_ARG;
        break;
    }
    unlock();
    return ret;
}

esp_err_t hid_actions_text(const char *text, size_t len, uint32_t delay_ms)
{
    if (!ble_hid_connected()) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Validate everything before typing anything. */
    for (size_t i = 0; i < len; i++) {
        char c = text[i];
        uint8_t usage, mods;
        if (c == '\r') {
            continue;
        }
        if (!keymap_ascii(c, &usage, &mods)) {
            return ESP_ERR_NOT_SUPPORTED;
        }
    }

    static const uint8_t no_keys[MAX_KEYS] = {0};
    size_t last_visible = len;
    for (size_t i = 0; i < len; i++) {
        if (text[i] != '\r') {
            last_visible = i;
        }
    }

    for (size_t i = 0; i < len; i++) {
        char c = text[i];
        if (c == '\r') {
            continue;
        }
        uint8_t usage, mods;
        keymap_ascii(c, &usage, &mods);
        uint8_t keys[MAX_KEYS] = {usage};

        /* Hold the lock only for one keystroke so local touch input stays responsive. */
        lock();
        if (!ble_hid_connected()) {
            unlock();
            return ESP_ERR_INVALID_STATE;
        }
        if (kb_busy_locked()) {
            unlock();
            return ESP_ERR_INVALID_ARG;
        }
        esp_err_t err;
        kb_notify(mods, keys, &err);
        if (err == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(TEXT_KEY_HOLD_MS));
            kb_notify(0, no_keys, &err);
        }
        unlock();
        if (err != ESP_OK) {
            return err;
        }
        if (delay_ms > 0 && i < last_visible) {
            vTaskDelay(pdMS_TO_TICKS(delay_ms));
        }
    }
    return ESP_OK;
}

static void mouse_move_chunked_locked(int dx, int dy, esp_err_t *out_err)
{
    esp_err_t err = ESP_OK;
    if (dx == 0 && dy == 0) {
        *out_err = ESP_OK;
        return;
    }
    while (dx != 0 || dy != 0) {
        int cx = dx > 127 ? 127 : (dx < -127 ? -127 : dx);
        int cy = dy > 127 ? 127 : (dy < -127 ? -127 : dy);
        mouse_notify(s_mouse_buttons, (int8_t)cx, (int8_t)cy, 0, &err);
        if (err != ESP_OK) {
            break;
        }
        dx -= cx;
        dy -= cy;
        if (dx != 0 || dy != 0) {
            vTaskDelay(pdMS_TO_TICKS(MOUSE_CHUNK_DELAY_MS));
        }
    }
    *out_err = err;
}

esp_err_t hid_actions_mouse_move(int dx, int dy)
{
    lock();
    esp_err_t err;
    if (!ble_hid_connected()) {
        stream_clear_locked();
        err = ESP_ERR_INVALID_STATE;
    } else {
        stream_flush_all_locked();
        mouse_move_chunked_locked(dx, dy, &err);
    }
    unlock();
    return err;
}

esp_err_t hid_actions_mouse_scroll(int dy)
{
    lock();
    esp_err_t err = ESP_OK;
    if (!ble_hid_connected()) {
        stream_clear_locked();
        err = ESP_ERR_INVALID_STATE;
    } else {
        stream_flush_all_locked();
        while (dy != 0) {
            int cy = dy > 127 ? 127 : (dy < -127 ? -127 : dy);
            mouse_notify(s_mouse_buttons, 0, 0, (int8_t)cy, &err);
            if (err != ESP_OK) {
                break;
            }
            dy -= cy;
            if (dy != 0) {
                vTaskDelay(pdMS_TO_TICKS(MOUSE_CHUNK_DELAY_MS));
            }
        }
    }
    unlock();
    return err;
}

esp_err_t hid_actions_mouse_click(uint8_t button, int count, uint32_t hold_ms)
{
    lock();
    esp_err_t err = ESP_OK;
    if (!ble_hid_connected()) {
        stream_clear_locked();
        err = ESP_ERR_INVALID_STATE;
    } else {
        stream_flush_all_locked();
        for (int i = 0; i < count; i++) {
            mouse_notify(s_mouse_buttons | button, 0, 0, 0, &err);
            if (err != ESP_OK) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(hold_ms));
            mouse_notify(s_mouse_buttons, 0, 0, 0, &err);
            if (err != ESP_OK) {
                break;
            }
            if (i + 1 < count) {
                vTaskDelay(pdMS_TO_TICKS(CLICK_GAP_MS));
            }
        }
    }
    unlock();
    return err;
}

esp_err_t hid_actions_consumer(uint16_t usage, uint32_t hold_ms)
{
    lock();
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (ble_hid_connected()) {
        err = ESP_FAIL;
        for (int i = 0; i < SEND_RETRIES; i++) {
            err = ble_hid_send_consumer(usage);
            if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(SEND_RETRY_DELAY_MS));
        }
        if (err == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(hold_ms));
            ble_hid_send_consumer(0); /* release */
        }
    }
    unlock();
    return err;
}

esp_err_t hid_actions_mouse_button(uint8_t button, bool down)
{
    lock();
    esp_err_t err;
    if (!ble_hid_connected()) {
        stream_clear_locked();
        err = ESP_ERR_INVALID_STATE;
    } else {
        stream_flush_all_locked();
        uint8_t old = s_mouse_buttons;
        s_mouse_buttons = down ? (uint8_t)(old | button) : (uint8_t)(old & ~button);
        mouse_notify(s_mouse_buttons, 0, 0, 0, &err);
        if (err != ESP_OK) {
            s_mouse_buttons = old;
        }
    }
    unlock();
    return err;
}

esp_err_t hid_actions_release_all(void)
{
    lock();
    if (ble_hid_connected()) {
        stream_flush_all_locked();
    } else {
        stream_clear_locked();
    }
    s_kb_mods = 0;
    s_kb_key_count = 0;
    memset(s_kb_keys, 0, sizeof(s_kb_keys));
    s_mouse_buttons = 0;
    esp_err_t ret = ESP_OK;
    if (ble_hid_connected()) {
        static const uint8_t no_keys[MAX_KEYS] = {0};
        esp_err_t err1, err2;
        kb_notify(0, no_keys, &err1);
        mouse_notify(0, 0, 0, 0, &err2);
        ret = err1 != ESP_OK ? err1 : err2;
    }
    unlock();
    return ret;
}
