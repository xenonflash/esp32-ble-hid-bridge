#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"

#include "auth.h"
#include "ble_hid.h"
#include "commands.h"
#include "cst816s.h"
#include "hid_actions.h"
#include "http_api.h"
#include "lcd.h"
#include "ui.h"
#include "wifi_mgr.h"

#define LINE_MAX_LEN 1024

static const char *TAG = "hid_bridge";
static SemaphoreHandle_t s_out_mutex;

/* All console output (logs + JSON responses) is emitted as whole lines under one
 * mutex, so a log line can never split a JSON response line. */
static void out_write_wait(const char *buf, size_t len, TickType_t wait)
{
    if (s_out_mutex) {
        xSemaphoreTake(s_out_mutex, portMAX_DELAY);
    }
    usb_serial_jtag_write_bytes(buf, len, wait);
    if (s_out_mutex) {
        xSemaphoreGive(s_out_mutex);
    }
}

static void out_write(const char *buf, size_t len)
{
    out_write_wait(buf, len, pdMS_TO_TICKS(200));
}

static int log_vprintf(const char *fmt, va_list args)
{
    char buf[400];
    int len = vsnprintf(buf, sizeof(buf), fmt, args);
    if (len <= 0) {
        return 0;
    }
    if (len >= (int)sizeof(buf)) {
        /* Keep the line newline-terminated so it cannot swallow the next line. */
        buf[sizeof(buf) - 2] = '\n';
        len = (int)sizeof(buf) - 1;
    }
    /* Never block the caller (UI, BLE event task, HTTP) on a full USB serial TX buffer:
     * if nobody is reading the port, just drop the log line. */
    out_write_wait(buf, (size_t)len, 0);
    return len;
}

static void out_json_line(const char *json)
{
    if (!json) {
        return;
    }
    size_t len = strlen(json);
    char *line = malloc(len + 1);
    if (line) {
        memcpy(line, json, len);
        line[len] = '\n';
        out_write(line, len + 1);
        free(line);
    }
}

static void command_loop(void)
{
    static char line[LINE_MAX_LEN];
    size_t len = 0;
    bool overflow = false;
    uint8_t chunk[256];

    for (;;) {
        int n = usb_serial_jtag_read_bytes(chunk, sizeof(chunk), portMAX_DELAY);
        for (int i = 0; i < n; i++) {
            char c = (char)chunk[i];
            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                if (overflow) {
                    out_json_line("{\"ok\":false,\"err\":\"line too long\"}");
                    overflow = false;
                } else if (len > 0) {
                    line[len] = '\0';
                    char *resp = commands_execute(line);
                    out_json_line(resp);
                    free(resp);
                }
                len = 0;
                continue;
            }
            if (len < sizeof(line) - 1) {
                line[len++] = c;
            } else {
                overflow = true;
            }
        }
    }
}

/* ---------------------------------------------------------------- UI glue */

static bool svc_hid_connected(void) { return ble_hid_connected(); }
static bool svc_hid_advertising(void) { return ble_hid_advertising(); }
static void svc_hid_key_tap(uint8_t usage, uint8_t mods)
{
    hid_actions_key(usage, mods, HID_KEY_TAP, 12);
}
static void svc_hid_consumer(uint16_t usage) { hid_actions_consumer(usage, 30); }
static void svc_mouse_move(int dx, int dy) { hid_actions_mouse_move(dx, dy); }
static void svc_mouse_move_stream(int dx, int dy) { hid_actions_mouse_move_stream(dx, dy); }
static void svc_mouse_flush(void) { hid_actions_mouse_flush(); }
static void svc_mouse_click(uint8_t button) { hid_actions_mouse_click(button, 1, 30); }
static void svc_mouse_button(uint8_t button, bool down) { hid_actions_mouse_button(button, down); }
static void svc_mouse_scroll(int dy) { hid_actions_mouse_scroll(dy); }

static void svc_wifi_scan(void) { wifi_mgr_scan(); }
static int svc_wifi_state(void) { return (int)wifi_mgr_state(); }
static int svc_wifi_scan_serial(void) { return wifi_mgr_scan_serial(); }
static int svc_wifi_ap_count(void) { return wifi_mgr_ap_count(); }
static const char *svc_wifi_ap_ssid(int index)
{
    const wifi_ap_t *ap = wifi_mgr_ap(index);
    return ap ? ap->ssid : "";
}
static int svc_wifi_ap_rssi(int index)
{
    const wifi_ap_t *ap = wifi_mgr_ap(index);
    return ap ? ap->rssi : -127;
}
static void svc_wifi_connect(const char *ssid, const char *pass) { wifi_mgr_connect(ssid, pass); }
static const char *svc_wifi_ssid(void) { return wifi_mgr_ssid(); }
static const char *svc_wifi_ip(void) { return wifi_mgr_ip(); }
static const char *svc_wifi_error(void) { return wifi_mgr_error(); }
static const char *svc_wifi_code(void) { return auth_token(); }

static const ui_services_t s_services = {
    .hid_connected = svc_hid_connected,
    .hid_advertising = svc_hid_advertising,
    .hid_key_tap = svc_hid_key_tap,
    .hid_consumer = svc_hid_consumer,
    .mouse_move = svc_mouse_move,
    .mouse_move_stream = svc_mouse_move_stream,
    .mouse_flush = svc_mouse_flush,
    .mouse_click = svc_mouse_click,
    .mouse_button = svc_mouse_button,
    .mouse_scroll = svc_mouse_scroll,
    .wifi_scan = svc_wifi_scan,
    .wifi_state = svc_wifi_state,
    .wifi_scan_serial = svc_wifi_scan_serial,
    .wifi_ap_count = svc_wifi_ap_count,
    .wifi_ap_ssid = svc_wifi_ap_ssid,
    .wifi_ap_rssi = svc_wifi_ap_rssi,
    .wifi_connect = svc_wifi_connect,
    .wifi_ssid = svc_wifi_ssid,
    .wifi_ip = svc_wifi_ip,
    .wifi_error = svc_wifi_error,
    .wifi_code = svc_wifi_code,
};

static void ui_task(void *arg)
{
    ui_init(&s_services);
    bool was_pressed = false;
    int last_x = 0, last_y = 0;

    for (;;) {
        cst816s_touch_t t;
        bool pressed = false;
        int x = last_x, y = last_y;
        if (cst816s_read(&t) == ESP_OK) {
            pressed = t.pressed;
            x = t.x;
            y = t.y;
        }
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        if (pressed || was_pressed) {
            ui_on_touch(pressed, x, y, now);
        }
        ui_tick(now);
        last_x = x;
        last_y = y;
        was_pressed = pressed;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void app_main(void)
{
    s_out_mutex = xSemaphoreCreateMutex();

    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size = 4096;
    cfg.tx_buffer_size = 4096;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&cfg));
    usb_serial_jtag_vfs_use_driver();
    esp_log_set_vprintf(log_vprintf);

    ESP_LOGI(TAG, "ESP32 BLE HID bridge v%s starting", FW_VERSION);

    auth_init();
    ESP_ERROR_CHECK(hid_actions_init());

    if (lcd_init() != 0) {
        ESP_LOGE(TAG, "LCD init failed");
    }
    if (cst816s_init() != ESP_OK) {
        ESP_LOGE(TAG, "touch init failed");
    }

    esp_err_t err = ble_hid_init(hid_actions_reset);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BLE HID init failed: %s", esp_err_to_name(err));
        return;
    }

    err = wifi_mgr_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi init failed: %s", esp_err_to_name(err));
    }

    err = http_api_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP API init failed: %s", esp_err_to_name(err));
    }

    xTaskCreate(ui_task, "ui", 6144, NULL, 4, NULL);

    ESP_LOGI(TAG, "ready: pair with \"%s\"; serial JSON on this port; HTTP :%d once Wi-Fi is connected",
             HID_DEVICE_NAME, HTTP_API_PORT);
    command_loop();
}
