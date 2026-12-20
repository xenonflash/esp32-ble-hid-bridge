#include "wifi_mgr.h"

#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs.h"

#include "auth.h"

static const char *TAG = "wifi_mgr";

#define NVS_NS "wifi"
#define MAX_ATTEMPTS 3

static wifi_state_t s_state = WIFI_ST_OFF;
static bool s_started;
static bool s_scanning;
static bool s_connecting;   // a connect attempt is in progress
static bool s_got_ip;       // link was up (used to detect unexpected drops)
static bool s_link_lost;    // link dropped while up: keep retrying in the background
static int s_attempts;
static bool s_pending_connect;
static int s_retry_ms;
static esp_timer_handle_t s_retry_timer;

static char s_ssid[33];
static char s_pass[65];
static char s_saved_ssid[33];
static char s_saved_pass[65];
static char s_ip[16];
static char s_err[32];

static wifi_ap_t s_aps[WIFI_MAX_APS];
static int s_ap_count;
static int s_scan_serial;

static esp_netif_t *s_netif;

static void load_creds(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = sizeof(s_saved_ssid);
    if (nvs_get_str(h, "ssid", s_saved_ssid, &len) == ESP_OK && s_saved_ssid[0] != '\0') {
        len = sizeof(s_saved_pass);
        if (nvs_get_str(h, "pass", s_saved_pass, &len) != ESP_OK) {
            s_saved_pass[0] = '\0';
        }
        strcpy(s_ssid, s_saved_ssid);
        strcpy(s_pass, s_saved_pass);
        ESP_LOGI(TAG, "loaded saved network \"%s\"", s_saved_ssid);
    }
    nvs_close(h);
}

static void save_creds(void)
{
    if (strcmp(s_ssid, s_saved_ssid) == 0 && strcmp(s_pass, s_saved_pass) == 0) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_str(h, "ssid", s_ssid) == ESP_OK && nvs_set_str(h, "pass", s_pass) == ESP_OK && nvs_commit(h) == ESP_OK) {
        strcpy(s_saved_ssid, s_ssid);
        strcpy(s_saved_pass, s_pass);
        ESP_LOGI(TAG, "saved network \"%s\" to NVS", s_ssid);
    }
    nvs_close(h);
}

static void set_error_from_reason(uint8_t reason)
{
    switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
        strcpy(s_err, "NO AP FOUND");
        break;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
        strcpy(s_err, "AUTH FAILED");
        break;
    case WIFI_REASON_ASSOC_FAIL:
    case WIFI_REASON_ASSOC_EXPIRE:
    case WIFI_REASON_ASSOC_LEAVE:
        strcpy(s_err, "ASSOC FAILED");
        break;
    default:
        snprintf(s_err, sizeof(s_err), "CONN FAILED (%u)", reason);
        break;
    }
}

/* Push s_ssid / s_pass into the Wi-Fi driver (RAM storage, so needed after every boot). */
static esp_err_t apply_sta_config(void)
{
    wifi_config_t wc;
    memset(&wc, 0, sizeof(wc));
    size_t ssid_len = strlen(s_ssid);
    size_t pass_len = strlen(s_pass);
    if (ssid_len > sizeof(wc.sta.ssid)) ssid_len = sizeof(wc.sta.ssid);
    if (pass_len > sizeof(wc.sta.password)) pass_len = sizeof(wc.sta.password);
    memcpy(wc.sta.ssid, s_ssid, ssid_len);
    memcpy(wc.sta.password, s_pass, pass_len);
    wc.sta.threshold.authmode = WIFI_AUTH_OPEN;
    wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    return esp_wifi_set_config(WIFI_IF_STA, &wc);
}

static void start_connect_attempt(void)
{
    s_state = WIFI_ST_CONNECTING;
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_connect failed: %s", esp_err_to_name(err));
        s_connecting = false;
        s_state = WIFI_ST_FAILED;
        strcpy(s_err, "CONNECT FAILED");
    }
}

static void reconnect_attempt(void)
{
    if (!s_link_lost || s_got_ip) {
        return;
    }
    if (s_scanning || !s_started) {
        esp_timer_stop(s_retry_timer);
        esp_timer_start_once(s_retry_timer, 200 * 1000);
        return;
    }
    s_state = WIFI_ST_RECONNECTING;
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "reconnect: esp_wifi_connect failed: %s", esp_err_to_name(err));
        esp_timer_stop(s_retry_timer);
        esp_timer_start_once(s_retry_timer, (uint64_t)s_retry_ms * 1000);
    }
}

static void retry_timer_cb(void *arg)
{
    (void)arg;
    reconnect_attempt();
}

static void schedule_reconnect(int delay_ms)
{
    if (!s_retry_timer) {
        return;
    }
    esp_timer_stop(s_retry_timer);
    esp_timer_start_once(s_retry_timer, (uint64_t)delay_ms * 1000);
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            s_started = true;
            if (s_pending_connect || s_saved_ssid[0] != '\0') {
                if (!s_pending_connect) {
                    /* auto-connect with saved credentials */
                    strcpy(s_ssid, s_saved_ssid);
                    strcpy(s_pass, s_saved_pass);
                }
                s_pending_connect = false;
                s_connecting = true;
                s_attempts = 0;
                s_err[0] = '\0';
                s_ip[0] = '\0';
                if (apply_sta_config() != ESP_OK) {
                    s_connecting = false;
                    s_state = WIFI_ST_FAILED;
                    strcpy(s_err, "SET CONFIG FAILED");
                } else {
                    start_connect_attempt();
                }
            } else {
                s_state = WIFI_ST_IDLE;
            }
            break;

        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
            bool was_up = s_got_ip;
            s_got_ip = false;
            ESP_LOGW(TAG, "disconnected, reason=%u (%s)", ev->reason, was_up ? "link lost" : "connect attempt");

            if (was_up) {
                /* The link was up and dropped (router reboot, out of range, or a scan we started):
                 * remember the credentials are valid and keep reconnecting with backoff. */
                s_connecting = false;
                s_link_lost = true;
                s_attempts = 0;
                s_state = WIFI_ST_RECONNECTING;
                s_retry_ms = 1000;
                s_ip[0] = '\0';
                if (!s_scanning) {
                    schedule_reconnect(300);
                }
                /* if a scan is running, SCAN_DONE will trigger the reconnect */
                break;
            }
            if (s_link_lost) {
                /* background reconnect attempt failed: back off 1s -> 2s -> 4s -> 5s ... */
                s_retry_ms = s_retry_ms * 2;
                if (s_retry_ms > 5000) {
                    s_retry_ms = 5000;
                }
                schedule_reconnect(s_retry_ms);
                break;
            }
            if (s_scanning && !s_connecting) {
                /* scan kicked us off before the link came up; nothing to do */
                break;
            }
            if (!s_connecting) {
                s_state = (s_state == WIFI_ST_SCANNING) ? WIFI_ST_SCANNING : WIFI_ST_IDLE;
                break;
            }
            /* user-initiated or boot-time connect attempt: give up after MAX_ATTEMPTS and show why */
            s_attempts++;
            if (s_attempts < MAX_ATTEMPTS) {
                s_state = WIFI_ST_CONNECTING;
                start_connect_attempt();
            } else {
                s_connecting = false;
                s_state = WIFI_ST_FAILED;
                s_ip[0] = '\0';
                set_error_from_reason(ev->reason);
                ESP_LOGW(TAG, "connect to \"%s\" failed: %s", s_ssid, s_err);
            }
            break;
        }

        case WIFI_EVENT_SCAN_DONE: {
            wifi_ap_record_t *recs = calloc(WIFI_MAX_APS, sizeof(wifi_ap_record_t));
            if (recs) {
                uint16_t num = WIFI_MAX_APS;
                if (esp_wifi_scan_get_ap_records(&num, recs) == ESP_OK) {
                    /* sort by RSSI desc, drop empty/duplicate SSIDs */
                    s_ap_count = 0;
                    for (int i = 0; i < num; i++) {
                        if (recs[i].ssid[0] == '\0') {
                            continue;
                        }
                        int8_t rssi = recs[i].rssi;
                        int pos = s_ap_count;
                        bool dup = false;
                        for (int j = 0; j < s_ap_count; j++) {
                            if (strncmp((const char *)recs[i].ssid, s_aps[j].ssid, 32) == 0) {
                                dup = true;
                                break;
                            }
                        }
                        if (dup) {
                            continue;
                        }
                        while (pos > 0 && s_aps[pos - 1].rssi < rssi) {
                            s_aps[pos] = s_aps[pos - 1];
                            pos--;
                        }
                        memcpy(s_aps[pos].ssid, recs[i].ssid, 32);
                        s_aps[pos].ssid[32] = '\0';
                        s_aps[pos].rssi = rssi;
                        s_ap_count++;
                    }
                    ESP_LOGI(TAG, "scan done: %d networks", s_ap_count);
                }
                free(recs);
            }
            s_scanning = false;
            s_scan_serial++;
            if (s_state == WIFI_ST_SCANNING) {
                s_state = WIFI_ST_IDLE;
            }
            if (s_link_lost) {
                reconnect_attempt(); /* scan-induced drop: reconnect right away */
            }
            break;
        }

        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        s_got_ip = true;
        s_connecting = false;
        s_link_lost = false;
        s_attempts = 0;
        s_retry_ms = 1000;
        s_err[0] = '\0';
        s_state = WIFI_ST_CONNECTED;
        auth_rotate(); /* one-time code is valid for this Wi-Fi session only */
        ESP_LOGI(TAG, "connected to \"%s\", IP " IPSTR ", code %s", s_ssid, IP2STR(&ev->ip_info.ip), auth_token());
        save_creds();
    }
}

esp_err_t wifi_mgr_init(void)
{
    load_creds();

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    s_netif = esp_netif_create_default_wifi_sta();
    if (!s_netif) {
        return ESP_FAIL;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        return err;
    }
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL, NULL);

    const esp_timer_create_args_t timer_args = {
        .callback = retry_timer_cb,
        .name = "wifi_retry",
    };
    err = esp_timer_create(&timer_args, &s_retry_timer);
    if (err != ESP_OK) {
        return err;
    }

    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_ps(WIFI_PS_NONE);
    err = esp_wifi_start();
    if (err != ESP_OK) {
        return err;
    }
    s_state = WIFI_ST_IDLE;
    return ESP_OK;
}

wifi_state_t wifi_mgr_state(void)
{
    if (s_state == WIFI_ST_CONNECTED) {
        return WIFI_ST_CONNECTED;
    }
    if (s_link_lost) {
        return WIFI_ST_RECONNECTING;
    }
    if (s_scanning && s_state != WIFI_ST_CONNECTING) {
        return WIFI_ST_SCANNING;
    }
    return s_state;
}

bool wifi_mgr_connected(void)
{
    return s_state == WIFI_ST_CONNECTED;
}

const char *wifi_mgr_ssid(void)
{
    return s_ssid;
}

const char *wifi_mgr_ip(void)
{
    return s_ip;
}

const char *wifi_mgr_error(void)
{
    return s_err;
}

void wifi_mgr_scan(void)
{
    if (!s_started || s_scanning || s_connecting || s_state == WIFI_ST_CONNECTING) {
        return;
    }
    if (s_link_lost) {
        /* User asked to pick a network again: stop the background reconnect loop. */
        s_link_lost = false;
        if (s_retry_timer) {
            esp_timer_stop(s_retry_timer);
        }
        s_ip[0] = '\0';
    }
    if (s_state != WIFI_ST_CONNECTED) {
        s_state = WIFI_ST_SCANNING;
    }
    s_scanning = true;
    esp_err_t err = esp_wifi_scan_start(NULL, false);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan start failed: %s", esp_err_to_name(err));
        s_scanning = false;
        if (s_state == WIFI_ST_SCANNING) {
            s_state = WIFI_ST_IDLE;
        }
    }
}

int wifi_mgr_scan_serial(void)
{
    return s_scan_serial;
}

int wifi_mgr_ap_count(void)
{
    return s_ap_count;
}

const wifi_ap_t *wifi_mgr_ap(int index)
{
    if (index < 0 || index >= s_ap_count) {
        return NULL;
    }
    return &s_aps[index];
}

void wifi_mgr_connect(const char *ssid, const char *password)
{
    strncpy(s_ssid, ssid, sizeof(s_ssid) - 1);
    s_ssid[sizeof(s_ssid) - 1] = '\0';
    strncpy(s_pass, password, sizeof(s_pass) - 1);
    s_pass[sizeof(s_pass) - 1] = '\0';
    s_err[0] = '\0';
    s_ip[0] = '\0';
    s_link_lost = false;
    if (s_retry_timer) {
        esp_timer_stop(s_retry_timer);
    }

    s_connecting = true;
    s_attempts = 0;
    s_state = WIFI_ST_CONNECTING;
    if (apply_sta_config() != ESP_OK) {
        s_connecting = false;
        s_state = WIFI_ST_FAILED;
        strcpy(s_err, "SET CONFIG FAILED");
        return;
    }
    if (!s_started) {
        s_pending_connect = true;
        return;
    }
    start_connect_attempt();
}
