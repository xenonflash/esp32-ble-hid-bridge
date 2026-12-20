#include "ble_hid.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_bt.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "esp_hidd.h"

static const char *TAG = "ble_hid";

#define REPORT_ID_KEYBOARD 1
#define REPORT_ID_MOUSE    2
#define REPORT_ID_CONSUMER 3

/* Composite HID report descriptor: keyboard (Report ID 1) + mouse (Report ID 2).
 * Keyboard input report: 8 bytes [modifiers, reserved, key1..key6]
 * Keyboard output report: 1 byte [LEDs]
 * Mouse input report: 4 bytes [buttons, dx, dy, wheel]
 */
static const uint8_t s_report_map[] = {
    /* ---- Keyboard ---- */
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x06,        // Usage (Keyboard)
    0xA1, 0x01,        // Collection (Application)
    0x85, REPORT_ID_KEYBOARD, //   Report ID (1)
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0xE0,        //   Usage Minimum (Left Control)
    0x29, 0xE7,        //   Usage Maximum (Right GUI)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x08,        //   Report Count (8)
    0x81, 0x02,        //   Input (Data, Var, Abs) - modifier byte
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x81, 0x01,        //   Input (Const) - reserved byte
    0x95, 0x05,        //   Report Count (5)
    0x75, 0x01,        //   Report Size (1)
    0x05, 0x08,        //   Usage Page (LEDs)
    0x19, 0x01,        //   Usage Minimum (Num Lock)
    0x29, 0x05,        //   Usage Maximum (Kana)
    0x91, 0x02,        //   Output (Data, Var, Abs) - LEDs
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x03,        //   Report Size (3)
    0x91, 0x01,        //   Output (Const) - LED padding
    0x95, 0x06,        //   Report Count (6)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x65,        //   Logical Maximum (101)
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0x00,        //   Usage Minimum (0)
    0x29, 0x65,        //   Usage Maximum (101)
    0x81, 0x00,        //   Input (Data, Array, Abs) - key array (6KRO)
    0xC0,              // End Collection

    /* ---- Mouse ---- */
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x85, REPORT_ID_MOUSE, //   Report ID (2)
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (Button 1)
    0x29, 0x05,        //     Usage Maximum (Button 5)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x05,        //     Report Count (5)
    0x75, 0x01,        //     Report Size (1)
    0x81, 0x02,        //     Input (Data, Var, Abs) - buttons
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x03,        //     Report Size (3)
    0x81, 0x01,        //     Input (Const) - padding
    0x05, 0x01,        //     Usage Page (Generic Desktop)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data, Var, Rel)
    0xC0,              //   End Collection (Physical)
    0xC0,              // End Collection (Application)

    /* ---- Consumer Control (media keys, Android navigation) ---- */
    0x05, 0x0C,        // Usage Page (Consumer)
    0x09, 0x01,        // Usage (Consumer Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, REPORT_ID_CONSUMER, //   Report ID (3)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x03,  //   Logical Maximum (1023)
    0x19, 0x00,        //   Usage Minimum (0)
    0x2A, 0xFF, 0x03,  //   Usage Maximum (1023)
    0x75, 0x10,        //   Report Size (16)
    0x95, 0x01,        //   Report Count (1)
    0x81, 0x00,        //   Input (Data, Array, Abs) - 16-bit usage, 0 = none
    0xC0,              // End Collection
};

static esp_hid_raw_report_map_t s_report_maps[] = {
    { .data = s_report_map, .len = sizeof(s_report_map) },
};

static esp_hid_device_config_t s_hid_config = {
    .vendor_id = 0x16C0,
    .product_id = 0x05DF,
    .version = 0x0100,
    .device_name = HID_DEVICE_NAME,
    .manufacturer_name = "Espressif",
    .serial_number = "ESP32C3HID",
    .report_maps = s_report_maps,
    .report_maps_len = 1,
};

static esp_hidd_dev_t *s_hid_dev;
static hid_reset_cb_t s_reset_cb;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_advertising;
static uint8_t s_param_try; /* 0 none, 1 tried 11.25ms, 2 tried 15ms */
static struct ble_hs_adv_fields s_adv_fields;
static ble_uuid16_t s_hid_uuid = BLE_UUID16_INIT(0x1812);

void ble_store_config_init(void);

static int gap_event_cb(struct ble_gap_event *event, void *arg);

static void adv_fields_init(void)
{
    memset(&s_adv_fields, 0, sizeof(s_adv_fields));
    s_adv_fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    s_adv_fields.appearance = ESP_HID_APPEARANCE_KEYBOARD;
    s_adv_fields.appearance_is_present = 1;
    s_adv_fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    s_adv_fields.tx_pwr_lvl_is_present = 1;
    s_adv_fields.name = (uint8_t *)HID_DEVICE_NAME;
    s_adv_fields.name_len = strlen(HID_DEVICE_NAME);
    s_adv_fields.name_is_complete = 1;
    s_adv_fields.uuids16 = &s_hid_uuid;
    s_adv_fields.num_uuids16 = 1;
    s_adv_fields.uuids16_is_complete = 1;
}

static esp_err_t adv_start(void)
{
    int rc = ble_gap_adv_set_fields(&s_adv_fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "set adv fields failed: %d", rc);
        return ESP_FAIL;
    }

    struct ble_gap_adv_params params;
    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = BLE_GAP_ADV_ITVL_MS(30);
    params.itvl_max = BLE_GAP_ADV_ITVL_MS(50);

    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER, &params,
                           gap_event_cb, NULL);
    if (rc != 0) {
        ESP_LOGW(TAG, "adv start failed: %d", rc);
        return ESP_FAIL;
    }
    s_advertising = true;
    ESP_LOGI(TAG, "advertising as \"%s\"", HID_DEVICE_NAME);
    return ESP_OK;
}

static void log_conn_params(uint16_t conn_handle, const char *when)
{
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) == 0) {
        ESP_LOGI(TAG, "conn params (%s): interval=%ums latency=%u timeout=%ums", when,
                 (unsigned)((desc.conn_itvl * 125) / 100), (unsigned)desc.conn_latency,
                 (unsigned)(desc.supervision_timeout * 10));
    }
}

static void request_fast_conn_params(void)
{
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    struct ble_gap_upd_params up;
    memset(&up, 0, sizeof(up));
    up.latency = 0;
    if (s_param_try == 0) {
        up.itvl_min = 9;  /* 11.25 ms */
        up.itvl_max = 9;
        up.supervision_timeout = 400; /* 4 s */
        s_param_try = 1;
    } else if (s_param_try == 1) {
        up.itvl_min = 12; /* 15 ms */
        up.itvl_max = 12;
        up.supervision_timeout = 800; /* 8 s */
        s_param_try = 2;
    } else {
        return;
    }
    int rc = ble_gap_update_params(s_conn_handle, &up);
    ESP_LOGI(TAG, "conn param request #%u: interval=%ums latency=0 timeout=%ums (rc=%d)",
             (unsigned)s_param_try, (unsigned)((up.itvl_min * 125) / 100), (unsigned)(up.supervision_timeout * 10), rc);
}

static int gap_event_cb(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_advertising = false;
            ESP_LOGI(TAG, "connected (conn_handle=%u)", s_conn_handle);
            s_param_try = 0;
            log_conn_params(s_conn_handle, "initial");
        } else {
            ESP_LOGW(TAG, "connect failed (status=%d), advertising again", event->connect.status);
            adv_start();
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected (reason=0x%x)", event->disconnect.reason);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        break;

    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(TAG, "encryption change (status=%d)", event->enc_change.status);
        if (event->enc_change.status == 0) {
            /* Link is encrypted: now ask for low-latency parameters (first 11.25 ms, then 15 ms,
             * both with slave latency 0) so pointer motion does not feel sticky. */
            request_fast_conn_params();
        }
        break;

    case BLE_GAP_EVENT_CONN_UPDATE:
        ESP_LOGI(TAG, "conn update (status=%d, try=%u)", event->conn_update.status, (unsigned)s_param_try);
        if (event->conn_update.status == 0) {
            log_conn_params(event->conn_update.conn_handle, "updated");
            struct ble_gap_conn_desc desc;
            if (ble_gap_conn_find(event->conn_update.conn_handle, &desc) == 0 &&
                (desc.conn_latency > 0 || desc.conn_itvl > 24) && s_param_try < 2) {
                request_fast_conn_params(); /* host picked slow/latent params: ask again (once) */
            }
        } else if (s_param_try < 2) {
            request_fast_conn_params(); /* rejected: fall back to the next step */
        }
        break;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* Peer lost its bond and wants to pair again: drop the old bond and retry. */
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_SUBSCRIBE:
        ESP_LOGI(TAG, "subscribe (handle=%u notify=%d indicate=%d)",
                 event->subscribe.attr_handle, event->subscribe.cur_notify, event->subscribe.cur_indicate);
        break;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "MTU updated (%u)", event->mtu.value);
        break;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ESP_LOGI(TAG, "advertising complete (reason=%d)", event->adv_complete.reason);
        s_advertising = false;
        if (event->adv_complete.reason != 0) {
            adv_start();
        }
        break;

    default:
        break;
    }
    return 0;
}

static void hidd_event_cb(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_hidd_event_t event = (esp_hidd_event_t)id;
    esp_hidd_event_data_t *param = (esp_hidd_event_data_t *)event_data;

    switch (event) {
    case ESP_HIDD_START_EVENT:
        ESP_LOGI(TAG, "HID device started");
        adv_start();
        break;

    case ESP_HIDD_CONNECT_EVENT:
        ESP_LOGI(TAG, "HID connected");
        break;

    case ESP_HIDD_DISCONNECT_EVENT:
        ESP_LOGI(TAG, "HID disconnected");
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        if (s_reset_cb) {
            s_reset_cb();
        }
        adv_start();
        break;

    case ESP_HIDD_PROTOCOL_MODE_EVENT:
        ESP_LOGI(TAG, "protocol mode: %s", param->protocol_mode.protocol_mode ? "REPORT" : "BOOT");
        break;

    case ESP_HIDD_CONTROL_EVENT:
        ESP_LOGI(TAG, "control point: %s", param->control.control ? "EXIT_SUSPEND" : "SUSPEND");
        break;

    case ESP_HIDD_OUTPUT_EVENT:
        ESP_LOGD(TAG, "output report id=%u len=%u", param->output.report_id, param->output.length);
        break;

    default:
        break;
    }
}

static void host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_hid_init(hid_reset_cb_t on_disconnect)
{
    esp_err_t ret;
    s_reset_cb = on_disconnect;

    ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "nvs init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mem release failed: %s", esp_err_to_name(ret));
        return ret;
    }

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ret = esp_bt_controller_init(&bt_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "bt controller init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "bt controller enable failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_nimble_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "nimble init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    /* Just Works pairing + bonding with LE Secure Connections. The GATT security
     * level (CONFIG_BT_NIMBLE_SM_LVL=2) makes HID characteristics require encryption. */
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    adv_fields_init();

    ret = esp_hidd_dev_init(&s_hid_config, ESP_HID_TRANSPORT_BLE, hidd_event_cb, &s_hid_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "hid device init failed: %s", esp_err_to_name(ret));
        return ret;
    }
    ble_svc_gap_device_name_set(HID_DEVICE_NAME);

    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

bool ble_hid_connected(void)
{
    return s_hid_dev != NULL && esp_hidd_dev_connected(s_hid_dev);
}

bool ble_hid_advertising(void)
{
    return s_advertising;
}

esp_err_t ble_hid_send_keyboard(uint8_t modifiers, const uint8_t keys[6])
{
    if (!ble_hid_connected()) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buf[8];
    buf[0] = modifiers;
    buf[1] = 0;
    memcpy(&buf[2], keys, 6);
    return esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_KEYBOARD, buf, sizeof(buf));
}

esp_err_t ble_hid_send_mouse(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel)
{
    if (!ble_hid_connected()) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buf[4] = {buttons, (uint8_t)dx, (uint8_t)dy, (uint8_t)wheel};
    return esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_MOUSE, buf, sizeof(buf));
}

esp_err_t ble_hid_send_consumer(uint16_t usage)
{
    if (!ble_hid_connected()) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buf[2] = {(uint8_t)(usage & 0xFF), (uint8_t)(usage >> 8)};
    return esp_hidd_dev_input_set(s_hid_dev, 0, REPORT_ID_CONSUMER, buf, sizeof(buf));
}

esp_err_t ble_hid_disconnect(void)
{
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return ESP_ERR_INVALID_STATE;
    }
    int rc = ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t ble_hid_clear_bonds(void)
{
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    int rc = ble_store_clear();
    if (rc != 0) {
        ESP_LOGE(TAG, "bond store clear failed: %d", rc);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "bonds cleared");
    if (!ble_hid_connected() && !s_advertising) {
        adv_start();
    }
    return ESP_OK;
}
