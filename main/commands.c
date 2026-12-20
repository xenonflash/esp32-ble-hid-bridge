#include "commands.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"
#include "esp_system.h"

#include "auth.h"
#include "ble_hid.h"
#include "hid_actions.h"
#include "keymap.h"
#include "wifi_mgr.h"

#define MAX_MOUSE_DELTA 10000

static cJSON *make_response(const cJSON *req, bool ok)
{
    cJSON *r = cJSON_CreateObject();
    const cJSON *id = req ? cJSON_GetObjectItemCaseSensitive(req, "id") : NULL;
    if (id) {
        cJSON_AddItemToObject(r, "id", cJSON_Duplicate(id, true));
    }
    cJSON_AddBoolToObject(r, "ok", ok);
    return r;
}

static char *finish_response(cJSON *r)
{
    char *json = cJSON_PrintUnformatted(r);
    cJSON_Delete(r);
    if (!json) {
        json = strdup("{\"ok\":false,\"err\":\"out of memory\"}");
    }
    return json;
}

static char *error_response(const cJSON *req, const char *msg)
{
    cJSON *r = make_response(req, false);
    cJSON_AddStringToObject(r, "err", msg);
    return finish_response(r);
}

static char *ok_response(const cJSON *req)
{
    return finish_response(make_response(req, true));
}

static char *result_response(const cJSON *req, esp_err_t err)
{
    if (err == ESP_OK) {
        return ok_response(req);
    }
    const char *msg;
    switch (err) {
    case ESP_ERR_INVALID_STATE: msg = "not connected"; break;
    case ESP_ERR_NO_MEM:        msg = "too many keys held (max 6)"; break;
    case ESP_ERR_INVALID_ARG:   msg = "invalid argument"; break;
    case ESP_ERR_NOT_SUPPORTED: msg = "not supported"; break;
    default:                    msg = "HID report send failed"; break;
    }
    return error_response(req, msg);
}

static bool int_in_range(const cJSON *it, int min, int max, int *out)
{
    if (!cJSON_IsNumber(it) || it->valuedouble != (double)it->valueint) {
        return false;
    }
    if (it->valueint < min || it->valueint > max) {
        return false;
    }
    *out = it->valueint;
    return true;
}

static bool parse_button(const cJSON *jbutton, uint8_t *bit)
{
    if (!jbutton) {
        *bit = HID_MOUSE_BTN_LEFT;
        return true;
    }
    if (!cJSON_IsString(jbutton)) {
        return false;
    }
    const char *name = jbutton->valuestring;
    if (strcasecmp(name, "left") == 0 || strcasecmp(name, "l") == 0) {
        *bit = HID_MOUSE_BTN_LEFT;
    } else if (strcasecmp(name, "right") == 0 || strcasecmp(name, "r") == 0) {
        *bit = HID_MOUSE_BTN_RIGHT;
    } else if (strcasecmp(name, "middle") == 0 || strcasecmp(name, "m") == 0 || strcasecmp(name, "center") == 0) {
        *bit = HID_MOUSE_BTN_MIDDLE;
    } else if (strcasecmp(name, "back") == 0 || strcasecmp(name, "x1") == 0 || strcasecmp(name, "side1") == 0) {
        *bit = HID_MOUSE_BTN_BACK;
    } else if (strcasecmp(name, "forward") == 0 || strcasecmp(name, "x2") == 0 || strcasecmp(name, "side2") == 0) {
        *bit = HID_MOUSE_BTN_FORWARD;
    } else {
        return false;
    }
    return true;
}

static char *cmd_status(const cJSON *req)
{
    cJSON *r = make_response(req, true);
    cJSON_AddStringToObject(r, "name", HID_DEVICE_NAME);
    cJSON_AddStringToObject(r, "version", FW_VERSION);
    cJSON_AddBoolToObject(r, "connected", ble_hid_connected());
    cJSON_AddBoolToObject(r, "advertising", ble_hid_advertising());
    cJSON_AddBoolToObject(r, "wifi_connected", wifi_mgr_connected());
    cJSON_AddStringToObject(r, "ssid", wifi_mgr_connected() ? wifi_mgr_ssid() : "");
    cJSON_AddStringToObject(r, "ip", wifi_mgr_connected() ? wifi_mgr_ip() : "");
    cJSON_AddStringToObject(r, "code", auth_token());
    cJSON_AddNumberToObject(r, "heap", (double)esp_get_free_heap_size());
    return finish_response(r);
}

static char *cmd_key(const cJSON *req)
{
    const cJSON *jcode = cJSON_GetObjectItemCaseSensitive(req, "code");
    const cJSON *jkey = cJSON_GetObjectItemCaseSensitive(req, "key");
    const cJSON *jmods = cJSON_GetObjectItemCaseSensitive(req, "mods");
    const cJSON *jaction = cJSON_GetObjectItemCaseSensitive(req, "action");
    const cJSON *jhold = cJSON_GetObjectItemCaseSensitive(req, "hold_ms");

    uint8_t usage = 0;
    uint8_t mods = 0;
    uint8_t auto_mods = 0;
    hid_key_action_t action = HID_KEY_TAP;
    int hold = HID_DEFAULT_KEY_HOLD_MS;
    char errbuf[128];
    const char *err = NULL;

    if (jcode) {
        int code;
        if (!int_in_range(jcode, 0, 0xFF, &code)) {
            err = "\"code\" must be an integer 0-255";
        } else {
            usage = (uint8_t)code;
        }
    } else if (jkey) {
        if (!cJSON_IsString(jkey) || jkey->valuestring[0] == '\0') {
            err = "\"key\" must be a non-empty string";
        } else if (strlen(jkey->valuestring) == 1) {
            if (!keymap_ascii(jkey->valuestring[0], &usage, &auto_mods)) {
                err = "unknown key";
            }
        } else if (!keymap_name(jkey->valuestring, &usage)) {
            err = "unknown key name";
        }
    }

    if (!err && usage >= 0xE0 && usage <= 0xE7) {
        err = "modifier keys must be given in \"mods\", not as \"key\"";
    }

    if (!err && jmods) {
        if (cJSON_IsString(jmods)) {
            uint8_t bit;
            if (!keymap_modifier(jmods->valuestring, &bit)) {
                snprintf(errbuf, sizeof(errbuf), "unknown modifier \"%s\"", jmods->valuestring);
                err = errbuf;
            } else {
                mods |= bit;
            }
        } else if (cJSON_IsArray(jmods)) {
            const cJSON *m;
            cJSON_ArrayForEach(m, jmods) {
                uint8_t bit;
                if (!cJSON_IsString(m) || !keymap_modifier(m->valuestring, &bit)) {
                    err = "unknown modifier in \"mods\"";
                    break;
                }
                mods |= bit;
            }
        } else {
            err = "\"mods\" must be a string or an array of strings";
        }
    }

    if (!err && jaction) {
        if (!cJSON_IsString(jaction)) {
            err = "\"action\" must be a string";
        } else if (strcmp(jaction->valuestring, "tap") == 0) {
            action = HID_KEY_TAP;
        } else if (strcmp(jaction->valuestring, "down") == 0) {
            action = HID_KEY_DOWN;
        } else if (strcmp(jaction->valuestring, "up") == 0) {
            action = HID_KEY_UP;
        } else {
            err = "\"action\" must be tap, down or up";
        }
    }

    if (!err && jhold && !int_in_range(jhold, 1, 5000, &hold)) {
        err = "\"hold_ms\" must be an integer 1-5000";
    }

    mods |= auto_mods;
    if (!err && usage == 0 && mods == 0) {
        err = "missing \"key\", \"code\" or \"mods\"";
    }

    if (err) {
        return error_response(req, err);
    }
    return result_response(req, hid_actions_key(usage, mods, action, (uint32_t)hold));
}

static char *cmd_text(const cJSON *req)
{
    const cJSON *jtext = cJSON_GetObjectItemCaseSensitive(req, "text");
    const cJSON *jdelay = cJSON_GetObjectItemCaseSensitive(req, "delay_ms");
    int delay = HID_DEFAULT_TEXT_DELAY_MS;
    char errbuf[128];

    if (!cJSON_IsString(jtext)) {
        return error_response(req, "missing \"text\" string");
    }
    if (jdelay && !int_in_range(jdelay, 0, 1000, &delay)) {
        return error_response(req, "\"delay_ms\" must be an integer 0-1000");
    }

    const char *text = jtext->valuestring;
    size_t len = strlen(text);
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)text[i];
        if (ch == '\r') {
            continue;
        }
        uint8_t usage, mods;
        if (ch >= 0x80) {
            snprintf(errbuf, sizeof(errbuf), "non-ASCII text at byte %zu (US layout only)", i);
            return error_response(req, errbuf);
        }
        if (!keymap_ascii((char)ch, &usage, &mods)) {
            snprintf(errbuf, sizeof(errbuf), "unsupported character 0x%02X at byte %zu", ch, i);
            return error_response(req, errbuf);
        }
    }

    if (hid_actions_kb_busy()) {
        return error_response(req, "keys are held; send \"release\" first");
    }
    return result_response(req, hid_actions_text(text, len, (uint32_t)delay));
}

static char *cmd_mouse(const cJSON *req)
{
    const cJSON *jaction = cJSON_GetObjectItemCaseSensitive(req, "action");
    const cJSON *jbutton = cJSON_GetObjectItemCaseSensitive(req, "button");
    const cJSON *jcount = cJSON_GetObjectItemCaseSensitive(req, "count");
    const cJSON *jhold = cJSON_GetObjectItemCaseSensitive(req, "hold_ms");
    const cJSON *jdx = cJSON_GetObjectItemCaseSensitive(req, "dx");
    const cJSON *jdy = cJSON_GetObjectItemCaseSensitive(req, "dy");

    if (!cJSON_IsString(jaction)) {
        return error_response(req, "missing \"action\" string (move, click, down, up, scroll)");
    }
    const char *action = jaction->valuestring;

    if (strcmp(action, "move") == 0 || strcmp(action, "scroll") == 0) {
        int dx = 0, dy = 0;
        if (jdx && !int_in_range(jdx, -MAX_MOUSE_DELTA, MAX_MOUSE_DELTA, &dx)) {
            return error_response(req, "\"dx\" must be an integer -10000..10000");
        }
        if (jdy && !int_in_range(jdy, -MAX_MOUSE_DELTA, MAX_MOUSE_DELTA, &dy)) {
            return error_response(req, "\"dy\" must be an integer -10000..10000");
        }
        if (strcmp(action, "move") == 0) {
            if (!jdx && !jdy) {
                return error_response(req, "move needs \"dx\" and/or \"dy\"");
            }
            return result_response(req, hid_actions_mouse_move(dx, dy));
        }
        if (jdx) {
            return error_response(req, "horizontal scroll is not supported; use \"dy\" only");
        }
        if (!jdy) {
            return error_response(req, "scroll needs \"dy\"");
        }
        return result_response(req, hid_actions_mouse_scroll(dy));
    }

    if (strcmp(action, "click") == 0 || strcmp(action, "down") == 0 || strcmp(action, "up") == 0) {
        uint8_t button;
        if (!parse_button(jbutton, &button)) {
            return error_response(req, "\"button\" must be left, right, middle, back or forward");
        }
        if (strcmp(action, "click") == 0) {
            int count = 1, hold = HID_DEFAULT_CLICK_HOLD_MS;
            if (jcount && !int_in_range(jcount, 1, 20, &count)) {
                return error_response(req, "\"count\" must be an integer 1-20");
            }
            if (jhold && !int_in_range(jhold, 1, 1000, &hold)) {
                return error_response(req, "\"hold_ms\" must be an integer 1-1000");
            }
            return result_response(req, hid_actions_mouse_click(button, count, (uint32_t)hold));
        }
        return result_response(req, hid_actions_mouse_button(button, strcmp(action, "down") == 0));
    }

    return error_response(req, "\"action\" must be move, click, down, up or scroll");
}

char *commands_execute(const char *json_line)
{
    cJSON *req = cJSON_Parse(json_line);
    if (!req || !cJSON_IsObject(req)) {
        cJSON_Delete(req);
        return error_response(NULL, "invalid JSON");
    }

    char *resp;
    const cJSON *jcmd = cJSON_GetObjectItemCaseSensitive(req, "cmd");
    if (!cJSON_IsString(jcmd)) {
        resp = error_response(req, "missing \"cmd\" string");
    } else {
        const char *cmd = jcmd->valuestring;
        if (strcmp(cmd, "ping") == 0 || strcmp(cmd, "status") == 0) {
            resp = cmd_status(req);
        } else if (strcmp(cmd, "key") == 0) {
            resp = cmd_key(req);
        } else if (strcmp(cmd, "text") == 0) {
            resp = cmd_text(req);
        } else if (strcmp(cmd, "mouse") == 0) {
            resp = cmd_mouse(req);
        } else if (strcmp(cmd, "release") == 0) {
            resp = result_response(req, hid_actions_release_all());
        } else if (strcmp(cmd, "disconnect") == 0) {
            esp_err_t err = ble_hid_disconnect();
            resp = result_response(req, err == ESP_ERR_INVALID_STATE ? ESP_OK : err);
        } else if (strcmp(cmd, "clear_bonds") == 0) {
            resp = result_response(req, ble_hid_clear_bonds());
        } else {
            resp = error_response(req, "unknown cmd");
        }
    }
    cJSON_Delete(req);
    return resp;
}
