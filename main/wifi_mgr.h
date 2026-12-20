#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    WIFI_ST_OFF = 0,   // not started yet
    WIFI_ST_SCANNING,  // scan in progress (not connected)
    WIFI_ST_IDLE,      // not connected, not scanning
    WIFI_ST_CONNECTING,
    WIFI_ST_CONNECTED,
    WIFI_ST_FAILED,    // last connect attempt failed (see wifi_mgr_error())
    WIFI_ST_RECONNECTING, // link was up, dropped, retrying automatically with backoff
} wifi_state_t;

typedef struct {
    char ssid[33];
    int8_t rssi;
} wifi_ap_t;

#define WIFI_MAX_APS 20

esp_err_t wifi_mgr_init(void);

wifi_state_t wifi_mgr_state(void);
bool wifi_mgr_connected(void);
const char *wifi_mgr_ssid(void);   // SSID of the current/last attempt
const char *wifi_mgr_ip(void);     // "a.b.c.d" when connected, else ""
const char *wifi_mgr_error(void);   // human readable failure reason, else ""

void wifi_mgr_scan(void);
int wifi_mgr_scan_serial(void);    // bumps whenever the AP list is refreshed
int wifi_mgr_ap_count(void);
const wifi_ap_t *wifi_mgr_ap(int index);

// Asynchronous. Credentials are persisted to NVS once the connection succeeds.
void wifi_mgr_connect(const char *ssid, const char *password);
