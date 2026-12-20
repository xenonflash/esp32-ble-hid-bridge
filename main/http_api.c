#include "http_api.h"

#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"

#include "auth.h"
#include "commands.h"

#define MAX_BODY_LEN 1024

static const char *TAG = "http_api";
static httpd_handle_t s_server;

/* Served on every GET request that is not /status: lets an AI discover and drive the device.
 * Contains no secrets (the one-time code is only shown on the device screen / serial). */
static const char s_api_docs[] =
    "ESP32 BLE HID Bridge - HTTP API (v1.0)\n"
    "======================================\n"
    "This device emulates a Bluetooth keyboard + mouse (BLE HID). Send keyboard/mouse\n"
    "commands over HTTP and it types/clicks on the Bluetooth-connected host.\n"
    "\n"
    "Base URL: http://<device-ip>/   (port 80)\n"
    "The device IP and the one-time access code are shown on the device WIFI screen.\n"
    "\n"
    "Authentication\n"
    "--------------\n"
    "Every request to /status and /cmd needs the 6-digit one-time code:\n"
    "  Header:   X-API-Token: 123456\n"
    "  or query: ?token=123456\n"
    "The code changes after every reboot and every successful Wi-Fi (re)connection.\n"
    "Missing/wrong code => HTTP 401 {\"ok\":false,\"err\":\"unauthorized...\"}.\n"
    "This page (any other GET) is public and never contains secrets.\n"
    "\n"
    "Endpoints\n"
    "---------\n"
    "GET  /            -> this documentation (no auth)\n"
    "GET  /status      -> device status JSON (auth required)\n"
    "POST /cmd         -> run one JSON command, returns JSON reply (auth required)\n"
    "\n"
    "GET /status response fields:\n"
    "  ok, name, version, connected (BLE host linked?), advertising (BLE pairing mode?),\n"
    "  wifi_connected, ssid, ip, code (current one-time code), heap (free heap bytes)\n"
    "\n"
    "POST /cmd\n"
    "  Body: one JSON object, max 1024 bytes. Optional \"id\" is echoed in the reply.\n"
    "  Reply: {\"id\":...,\"ok\":true} or {\"id\":...,\"ok\":false,\"err\":\"reason\"}\n"
    "  Common errors: \"not connected\" (no BLE host), \"unknown cmd\", \"unknown key name\",\n"
    "  \"unknown modifier in \\\"mods\\\"\", \"non-ASCII text at byte N (US layout only)\",\n"
    "  \"missing \\\"key\\\", \\\"code\\\" or \\\"mods\\\"\", \"too many keys held (max 6)\",\n"
    "  \"keys are held; send \\\"release\\\" first\"\n"
    "\n"
    "Commands (field \"cmd\")\n"
    "----------------------\n"
    "status | ping\n"
    "  {\"cmd\":\"status\"}\n"
    "\n"
    "text   type a string (US keyboard layout, printable ASCII 0x20-0x7E plus \\n \\t \\b ESC)\n"
    "  {\"cmd\":\"text\",\"text\":\"hello world\\n\"}    optional \"delay_ms\":0-1000 (default 8)\n"
    "  Non-ASCII text is rejected before anything is typed.\n"
    "\n"
    "key    press a key or combo\n"
    "  {\"cmd\":\"key\",\"key\":\"enter\"}\n"
    "  {\"cmd\":\"key\",\"key\":\"c\",\"mods\":[\"ctrl\"]}\n"
    "  {\"cmd\":\"key\",\"key\":\"a\",\"action\":\"down\"}    then later \"action\":\"up\"\n"
    "  {\"cmd\":\"key\",\"key\":\"f1\",\"action\":\"tap\",\"hold_ms\":12}\n"
    "  {\"cmd\":\"key\",\"mods\":[\"ctrl\",\"shift\"]}    modifiers only\n"
    "  key: single character (\"a\",\"A\",\"!\",\"1\") or name:\n"
    "    enter|return esc|escape backspace|bksp tab space capslock\n"
    "    f1..f24 printscreen scrolllock pause insert home pageup delete end pagedown\n"
    "    left right up down numlock kp0..kp9 kpenter kp. kp+ kp- kp* kp/ menu\n"
    "  or \"code\": HID keyboard usage id 0-255 (224-231 are modifiers: use \"mods\")\n"
    "  mods: ctrl shift alt gui win cmd super meta (left variants; rctrl rshift ralt rgui)\n"
    "        gui = Command on macOS / Win key on Windows; alt = Option on macOS.\n"
    "  action: tap (default) | down | up.  hold_ms: 1-5000 (default 12).\n"
    "\n"
    "mouse  relative mouse\n"
    "  {\"cmd\":\"mouse\",\"action\":\"move\",\"dx\":100,\"dy\":-20}   dx>0 right, dy>0 down, |d|<=10000\n"
    "  {\"cmd\":\"mouse\",\"action\":\"click\",\"button\":\"left\"}  button: left|right|middle|back|forward\n"
    "  {\"cmd\":\"mouse\",\"action\":\"click\",\"button\":\"left\",\"count\":2,\"hold_ms\":30}\n"
    "  {\"cmd\":\"mouse\",\"action\":\"down\",\"button\":\"left\"}  hold button (start dragging)\n"
    "  {\"cmd\":\"mouse\",\"action\":\"up\",\"button\":\"left\"}\n"
    "  {\"cmd\":\"mouse\",\"action\":\"scroll\",\"dy\":3}          positive = scroll up\n"
    "\n"
    "release       release all keys, modifiers and mouse buttons\n"
    "  {\"cmd\":\"release\"}\n"
    "\n"
    "disconnect    drop the current Bluetooth host connection (device advertises again)\n"
    "  {\"cmd\":\"disconnect\"}\n"
    "\n"
    "clear_bonds   delete all BLE bonds and advertise again (use if pairing is broken)\n"
    "  {\"cmd\":\"clear_bonds\"}\n"
    "\n"
    "curl examples\n"
    "-------------\n"
    "IP=192.168.1.50; CODE=123456\n"
    "curl -s -H \"X-API-Token: $CODE\" http://$IP/status\n"
    "curl -s -H \"X-API-Token: $CODE\" -H \"Content-Type: application/json\" \\\n"
    "     -d '{\"cmd\":\"text\",\"text\":\"hello\"}' http://$IP/cmd\n"
    "curl -s -H \"X-API-Token: $CODE\" -d '{\"cmd\":\"key\",\"key\":\"c\",\"mods\":[\"ctrl\"]}' http://$IP/cmd\n"
    "curl -s -H \"X-API-Token: $CODE\" -d '{\"cmd\":\"mouse\",\"action\":\"click\"}' http://$IP/cmd\n"
    "\n"
    "Notes\n"
    "-----\n"
    "- Check status.connected == true first: a host must be paired with \"ESP32 KB Mouse\".\n"
    "- A long text command blocks until typed; other HTTP requests queue meanwhile.\n"
    "- ASCII / US layout only; 6-key rollover; relative mouse (host acceleration applies).\n"
    "- The USB serial port accepts the same JSON line protocol without authentication.\n";

static bool authorized(httpd_req_t *req)
{
    char tok[16];
    if (httpd_req_get_hdr_value_str(req, "X-API-Token", tok, sizeof(tok)) == ESP_OK && auth_check(tok)) {
        return true;
    }
    char query[64];
    char val[16];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "token", val, sizeof(val)) == ESP_OK && auth_check(val)) {
        return true;
    }
    return false;
}

static esp_err_t send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t deny(httpd_req_t *req)
{
    httpd_resp_set_status(req, "401 Unauthorized");
    return send_json(req, "{\"ok\":false,\"err\":\"unauthorized: send X-API-Token header (code shown on device Wi-Fi screen)\"}");
}

static esp_err_t docs_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/markdown; charset=utf-8");
    return httpd_resp_send(req, s_api_docs, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t status_handler(httpd_req_t *req)
{
    if (!authorized(req)) {
        return deny(req);
    }
    char *resp = commands_execute("{\"cmd\":\"status\"}");
    esp_err_t err = send_json(req, resp ? resp : "{\"ok\":false,\"err\":\"out of memory\"}");
    free(resp);
    return err;
}

static esp_err_t cmd_handler(httpd_req_t *req)
{
    if (!authorized(req)) {
        return deny(req);
    }
    if (req->content_len > MAX_BODY_LEN) {
        httpd_resp_set_status(req, "413 Payload Too Large");
        return send_json(req, "{\"ok\":false,\"err\":\"body too large (max 1024 bytes)\"}");
    }
    size_t len = req->content_len;
    char *body = malloc(len + 1);
    if (!body) {
        return send_json(req, "{\"ok\":false,\"err\":\"out of memory\"}");
    }
    size_t got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, body + got, len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            free(body);
            return ESP_FAIL;
        }
        got += (size_t)r;
    }
    body[len] = '\0';

    char *resp = commands_execute(body);
    free(body);
    esp_err_t err = send_json(req, resp ? resp : "{\"ok\":false,\"err\":\"out of memory\"}");
    free(resp);
    return err;
}

esp_err_t http_api_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = HTTP_API_PORT;
    config.stack_size = 6144;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    config.uri_match_fn = httpd_uri_match_wildcard;

    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Exact routes first, then the wildcard GET handler that serves the docs. */
    static const httpd_uri_t s_uris[] = {
        { .uri = "/status", .method = HTTP_GET, .handler = status_handler },
        { .uri = "/cmd", .method = HTTP_POST, .handler = cmd_handler },
        { .uri = "/*", .method = HTTP_GET, .handler = docs_handler },
    };
    for (size_t i = 0; i < sizeof(s_uris) / sizeof(s_uris[0]); i++) {
        err = httpd_register_uri_handler(s_server, &s_uris[i]);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register %s failed: %s", s_uris[i].uri, esp_err_to_name(err));
            return err;
        }
    }
    ESP_LOGI(TAG, "HTTP API listening on port %d (GET / returns docs)", HTTP_API_PORT);
    return ESP_OK;
}
