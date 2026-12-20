// Three-mode touch UI: on-screen keyboard (BLE HID), touchpad (BLE mouse), Wi-Fi config.
// Platform independent so it can be compiled with a host framebuffer for layout previews.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /* BLE HID */
    bool (*hid_connected)(void);
    bool (*hid_advertising)(void);
    void (*hid_key_tap)(uint8_t usage, uint8_t mods);
    /* Consumer Control usage (media / Android navigation keys) */
    void (*hid_consumer)(uint16_t usage);

    /* Mouse (button bits follow HID: 1 = left, 2 = right) */
    void (*mouse_move)(int dx, int dy);
    /* Touch-pad stream: accumulate motion without blocking / drop, flush periodically */
    void (*mouse_move_stream)(int dx, int dy);
    void (*mouse_flush)(void);
    void (*mouse_click)(uint8_t button);
    void (*mouse_button)(uint8_t button, bool down);
    void (*mouse_scroll)(int dy);

    /* Wi-Fi (values match wifi_mgr.h: 0=off 1=scanning 2=idle 3=connecting 4=connected 5=failed) */
    void (*wifi_scan)(void);
    int (*wifi_state)(void);
    int (*wifi_scan_serial)(void);
    int (*wifi_ap_count)(void);
    const char *(*wifi_ap_ssid)(int index);
    int (*wifi_ap_rssi)(int index);
    void (*wifi_connect)(const char *ssid, const char *pass);
    const char *(*wifi_ssid)(void);
    const char *(*wifi_ip)(void);
    const char *(*wifi_error)(void);
    const char *(*wifi_code)(void); /* one-time API code */
} ui_services_t;

void ui_init(const ui_services_t *services);

/* Feed the latest touch sample every ~15 ms. now_ms is a monotonic millisecond clock. */
void ui_on_touch(bool pressed, int x, int y, uint32_t now_ms);

/* Periodic housekeeping (status refresh, async Wi-Fi transitions). */
void ui_tick(uint32_t now_ms);
