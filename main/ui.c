#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "icons.h"
#include "keymap.h"

/* Mouse button bits (must match hid_actions.h / HID report) */
#define UI_BTN_LEFT  0x01
#define UI_BTN_RIGHT 0x02

/* Wi-Fi states (must match wifi_mgr.h) */
#define WS_OFF        0
#define WS_SCANNING   1
#define WS_IDLE       2
#define WS_CONNECTING 3
#define WS_CONNECTED  4
#define WS_FAILED     5
#define WS_RECONNECTING 6

/* ---------------------------------------------------------------- geometry */

#define CX_F 120.0f
#define CY_F 120.0f

/* Top mode tabs: three ring slices hugging the top rim */
#define TAB_R_IN   90.0f
#define TAB_R_OUT  117.0f
static const float s_tab_a0[3] = {-45.0f, -14.0f, 22.0f};
static const float s_tab_a1[3] = {-22.0f, 14.0f, 45.0f};
static const int s_tab_icon_x[3] = {55, 112, 169};
static const int s_tab_icon_y[3] = {26, 9, 26};

/* Space bar: ring slice hugging the bottom rim */
#define SPACE_R_IN   100.0f
#define SPACE_R_OUT  117.0f
#define SPACE_HALF_ANGLE 30.0f

/* Key preview / idle status banner below the centre tab */
#define BANNER_X 76
#define BANNER_Y 13
#define BANNER_W 88
#define BANNER_H 44

#define STATUS_X 80
#define STATUS_Y 43

/* Wi-Fi main status page */
#define WIFI_MAIN_SCAN_X 65
#define WIFI_MAIN_SCAN_Y 178
#define WIFI_MAIN_SCAN_W 110
#define WIFI_MAIN_SCAN_H 30

/* Wi-Fi scan sub-page */
#define AP_ROW_X   22
#define AP_ROW_W   196
#define AP_ROW_H   26
#define AP_ROW_Y0  80
#define AP_ROW_DY  29
#define AP_PER_PAGE 3

#define SCAN_BTN_Y      170
#define SCAN_BTN_H      24
#define SCAN_BTN_PREV_X 32
#define SCAN_BTN_PREV_W 52
#define SCAN_BTN_RESCAN_X 88
#define SCAN_BTN_RESCAN_W 64
#define SCAN_BTN_NEXT_X 156
#define SCAN_BTN_NEXT_W 52

/* Bottom arc "BACK" button on the scan sub-page */
#define BACK_R_IN  100.0f
#define BACK_R_OUT 117.0f
#define BACK_HALF_ANGLE 32.0f
#define SCAN_TIMEOUT_MS 6000

/* Touchpad buttons */
#define PAD_BTN_Y 186
#define PAD_BTN_W 44
#define PAD_BTN_H 26
#define PAD_BTN_R_X 48
#define PAD_BTN_DN_X 98
#define PAD_BTN_UP_X 148

/* Password entry screen */
#define PASS_BACK_X 52
#define PASS_BACK_Y 24
#define PASS_BACK_W 28
#define PASS_BACK_H 24
#define PASS_FIELD_X 36
#define PASS_FIELD_Y 52
#define PASS_FIELD_W 168
#define PASS_FIELD_H 20
#define PASS_MAX_LEN 63
#define PASS_VISIBLE 18

#define PAD_TAP_MAX_MS    400  /* a press shorter than this (with little movement) counts as a tap */
#define PAD_TAP_MAX_MOVE  12
#define PAD_MOVE_START    1    /* stream from the very first pixel of movement (no start dead zone) */
#define PAD_ARM_WINDOW_MS 400  /* after a tap, the next touch within this window starts a drag when moved */

/* ---------------------------------------------------------------- state */

static const ui_services_t *S;

typedef enum { MODE_KBD = 0, MODE_PAD = 1, MODE_WIFI = 2 } ui_mode_t;
typedef enum {
    LAYER_LOWER = 0,
    LAYER_UPPER = 1,
    LAYER_DIGITS = 2,
    LAYER_SYM_A = 3,
    LAYER_SYM_B = 4,
} layer_t;
typedef enum { WSCREEN_MAIN = 0, WSCREEN_SCAN = 1, WSCREEN_PASS = 2 } wifi_screen_t;

static ui_mode_t s_mode = MODE_KBD;
static bool s_touch_down;

/* keyboard */
typedef enum { KBD_MAIN = 0, KBD_EXTRA = 1 } kbd_screen_t;
static kbd_screen_t s_kbd_screen = KBD_MAIN;
static layer_t s_layer = LAYER_LOWER;
static uint8_t s_sticky_mods;
static bool s_key_pressed; /* a key (or space) is currently held: suppress idle status overwrite */
static bool s_ble_c, s_ble_a;

/* touchpad */
static bool s_pad_active;
static bool s_pad_dragging;
static uint32_t s_pad_start_ms;
static int s_pad_last_x, s_pad_last_y;
static int s_pad_moved;
static int s_pad_samples; /* pressed samples in this gesture (debounce phantom 1-sample touches) */
static bool s_pad_armed_drag;    /* this gesture followed a tap quickly: moving starts a drag */
static uint32_t s_pad_arm_until; /* deadline (ms) for starting the drag gesture after a tap */
static int s_pad_acc_x, s_pad_acc_y; /* fixed-point (x100) pointer remainder */
static int s_pad_raw_x, s_pad_raw_y; /* motion accumulated before the move threshold is reached */

/* wifi */
static wifi_screen_t s_wifi_screen = WSCREEN_MAIN;
static char s_ssid[33];
static char s_pass[PASS_MAX_LEN + 1];
static int s_pass_len;
static bool s_connecting;
static char s_pass_err[32];
static int s_page;
static int s_seen_state = -1;
static int s_seen_serial = -1;
static bool s_scan_busy;
static uint32_t s_scan_deadline;

static bool in_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static void polar(int x, int y, float *r, float *ang_deg)
{
    float dx = (float)(x - 120);
    float dy = (float)(y - 120);
    *r = sqrtf(dx * dx + dy * dy);
    *ang_deg = atan2f(dx, -dy) * 57.2957795f;
}

/* ---------------------------------------------------------------- keys */

typedef enum {
    KS_CHAR = 0,
    KS_SHIFT,
    KS_BKSP,
    KS_SPACE,
    KS_ENTER,
    KS_LAYER_NEXT,
    KS_TO_ABC,
    KS_MORE,
    KS_MOD_CTRL,
    KS_MOD_ALT,
    KS_MOD_GUI,
    KS_TAB,
} key_sem_t;

typedef struct {
    key_sem_t sem;
    char ch;
    const char *label;
    const uint8_t *icon;
    int glyph_scale; /* for KS_CHAR */
    uint16_t bg;
    uint16_t fg;
} key_view_t;

static bool is_keypad(layer_t layer)
{
    return layer >= LAYER_DIGITS;
}

/* ---- letters layout ---- */

/* y, height per row; row 4 only in the HID keyboard (not in password entry) */
static const int s_letter_y_full[5] = {58, 90, 122, 154, 185};
static const int s_letter_h_full[5] = {29, 29, 29, 28, 20};
static const int s_letter_y_pass[4] = {76, 107, 138, 169};
static const int s_letter_h_pass[4] = {28, 28, 28, 26};

static int letter_row_cols(bool local, int row)
{
    static const int cols_full[5] = {10, 9, 9, 5, 4};
    static const int cols_pass[4] = {10, 9, 9, 4};
    return local ? cols_pass[row] : cols_full[row];
}

static bool letter_key_rect(bool local, int row, int col, int *x, int *y, int *w, int *h)
{
    int rows = local ? 4 : 5;
    if (row < 0 || row >= rows || col < 0 || col >= letter_row_cols(local, row)) {
        return false;
    }
    switch (row) {
    case 0:
        *x = 20 + col * 20;
        *w = 19;
        break;
    case 1:
        *x = 8 + col * 25;
        *w = 24;
        break;
    case 2:
        if (local) {
            if (col == 0) {
                *x = 13;
                *w = 30;
            } else if (col == 8) {
                *x = 198;
                *w = 30;
            } else {
                *x = 44 + (col - 1) * 22;
                *w = 21;
            }
        } else {
            if (col == 0) {
                *x = 10;
                *w = 32;
            } else if (col == 8) {
                *x = 197;
                *w = 32;
            } else {
                *x = 43 + (col - 1) * 22;
                *w = 21;
            }
        }
        break;
    case 3:
        if (local) {
            /* password page: 123 , . OK */
            static const int gw[4] = {36, 34, 34, 50};
            int px = 40;
            for (int i = 0; i < col; i++) {
                px += gw[i] + 2;
            }
            *x = px;
            *w = gw[col];
        } else {
            /* KBD page: 123 , . MORE ENT */
            static const int gw[5] = {36, 28, 28, 40, 44};
            int px = 28;
            for (int i = 0; i < col; i++) {
                px += gw[i] + 2;
            }
            *x = px;
            *w = gw[col];
        }
        break;
    default:
        *x = 41 + col * 40;
        *w = 38;
        break;
    }
    *y = local ? s_letter_y_pass[row] : s_letter_y_full[row];
    *h = local ? s_letter_h_pass[row] : s_letter_h_full[row];
    return true;
}

static char letter_char(layer_t layer, int row, int col)
{
    static const char *const rows[3][2] = {
        {"qwertyuiop", "QWERTYUIOP"},
        {"asdfghjkl", "ASDFGHJKL"},
        {"zxcvbnm", "ZXCVBNM"},
    };
    return rows[row][layer == LAYER_UPPER ? 1 : 0][col];
}

/* ---- 3x3 keypad + punctuation column layout (digit / symbol pages) ---- */

static int keypad_row_cols(int row)
{
    return row < 3 ? 4 : 6;
}

static bool keypad_key_rect(bool local, int row, int col, int *x, int *y, int *w, int *h)
{
    if (row < 0 || row > 3) {
        return false;
    }
    /* The password page reserves the top ~74px for its header and input field,
     * so its keypad is shifted down and slightly shorter than in KBD mode. */
    if (row < 3) {
        if (col >= 0 && col <= 2) {
            *x = 28 + col * 47;
            *y = local ? (76 + row * 32) : (58 + row * 38);
            *w = 44;
            *h = local ? 30 : 36;
            return true;
        }
        if (col == 3) {
            *x = 170;
            *y = local ? (76 + row * 24) : (58 + row * 29);
            *w = 42;
            *h = local ? 22 : 27;
            return true;
        }
        return false;
    }
    if (col >= 0 && col <= 4) {
        *x = 33 + col * 35;
        *y = 172;
        *w = 33;
        *h = local ? 24 : 26;
        return true;
    }
    if (col == 5) {
        *x = 170;
        *y = local ? 148 : 145;
        *w = 42;
        *h = local ? 22 : 27;
        return true;
    }
    return false;
}

static int kp_page(layer_t layer)
{
    if (layer == LAYER_DIGITS) return 0;
    if (layer == LAYER_SYM_A) return 1;
    return 2;
}

static char keypad_char(layer_t layer, int row, int col)
{
    static const char *const grid[3] = {
        "123456789",
        "!#$%^&*()",
        "};:'\",<>/",
    };
    static const char *const side[3] = {"@.-_", "=+[]", "?\\|~"};
    static const char *const bottom1[3] = {"0", "{", "`"};
    int page = kp_page(layer);
    if (row < 3) {
        if (col < 3) {
            return grid[page][row * 3 + col];
        }
        return side[page][row];
    }
    if (col == 1) {
        return bottom1[page][0];
    }
    if (col == 5) {
        return side[page][3];
    }
    return 0;
}

static const char *keypad_toggle_label(layer_t layer)
{
    static const char *const labels[3] = {"#+=", "?@#", "123"};
    return labels[kp_page(layer)];
}

static bool kb_key_rect(bool local, layer_t layer, int row, int col, int *x, int *y, int *w, int *h)
{
    if (is_keypad(layer)) {
        return keypad_key_rect(local, row, col, x, y, w, h);
    }
    return letter_key_rect(local, row, col, x, y, w, h);
}

static int kb_row_cols(layer_t layer, bool local, int row)
{
    return is_keypad(layer) ? keypad_row_cols(row) : letter_row_cols(local, row);
}

static int kb_row_count(layer_t layer, bool local)
{
    if (is_keypad(layer)) {
        return 4;
    }
    return local ? 4 : 5;
}

static void key_info(bool local, layer_t layer, int row, int col, key_view_t *kv)
{
    memset(kv, 0, sizeof(*kv));
    kv->sem = KS_CHAR;
    kv->bg = COL_KEY;
    kv->fg = COL_TEXT;

    if (is_keypad(layer)) {
        int gs = local ? ((row < 3 && col < 3) ? 3 : 2) : 3;
        if (row == 3) {
            if (col == 0) {
                kv->sem = KS_TO_ABC;
                kv->label = "ABC";
                kv->bg = COL_PANEL;
            } else if (col == 1) {
                kv->ch = keypad_char(layer, row, col);
                kv->glyph_scale = gs;
            } else if (col == 2) {
                kv->sem = KS_BKSP;
                kv->icon = icon_bksp;
                kv->bg = COL_PANEL;
            } else if (col == 3) {
                kv->sem = KS_ENTER;
                kv->label = local ? "OK" : "ENT";
                kv->bg = COL_ENTER;
            } else if (col == 4) {
                kv->sem = KS_LAYER_NEXT;
                kv->label = keypad_toggle_label(layer);
                kv->bg = COL_PANEL;
            } else { /* col 5: side column bottom key */
                kv->ch = keypad_char(layer, row, col);
                kv->glyph_scale = local ? 2 : 3;
            }
        } else {
            kv->ch = keypad_char(layer, row, col);
            kv->glyph_scale = gs;
        }
        return;
    }

    /* letters layout */
    kv->glyph_scale = 2;
    if (row == 0 || row == 1) {
        kv->ch = letter_char(layer, row, col);
    } else if (row == 2) {
        if (col == 0) {
            kv->sem = KS_SHIFT;
            kv->icon = icon_shift;
            kv->bg = (layer == LAYER_UPPER) ? COL_ACCENT : COL_PANEL;
        } else if (col == 8) {
            kv->sem = KS_BKSP;
            kv->icon = icon_bksp;
            kv->bg = COL_PANEL;
        } else {
            kv->ch = letter_char(layer, 2, col - 1);
        }
    } else if (row == 3) {
        if (col == 0) {
            kv->sem = KS_LAYER_NEXT;
            kv->label = "123";
            kv->bg = COL_PANEL;
        } else if (col == 1) {
            kv->ch = ',';
        } else if (col == 2) {
            kv->ch = '.';
        } else if (!local && col == 3) {
            kv->sem = KS_MORE;
            kv->label = "MORE";
            kv->glyph_scale = 0;
            kv->bg = COL_PANEL;
        } else {
            kv->sem = KS_ENTER;
            kv->label = local ? "OK" : "ENT";
            kv->bg = COL_ENTER;
        }
    } else {
        static const char *const labels[4] = {"Ctrl", "Alt", "Win", "Tab"};
        static const key_sem_t sems[4] = {KS_MOD_CTRL, KS_MOD_ALT, KS_MOD_GUI, KS_TAB};
        static const uint8_t bits[4] = {HID_MOD_LCTRL, HID_MOD_LALT, HID_MOD_LGUI, 0};
        kv->sem = sems[col];
        kv->label = labels[col];
        kv->glyph_scale = 0;
        kv->bg = (bits[col] && (s_sticky_mods & bits[col])) ? COL_ACCENT : COL_PANEL;
    }
}

static bool kb_hit(bool local, layer_t layer, int x, int y, int *row, int *col)
{
    int rows = kb_row_count(layer, local);
    for (int r = 0; r < rows; r++) {
        int n = kb_row_cols(layer, local, r);
        for (int c = 0; c < n; c++) {
            int kx = 0, ky = 0, kw = 0, kh = 0;
            if (!kb_key_rect(local, layer, r, c, &kx, &ky, &kw, &kh)) {
                continue;
            }
            if (x >= kx && x < kx + kw && y >= ky && y < ky + kh) {
                *row = r;
                *col = c;
                return true;
            }
        }
    }
    return false;
}

static void draw_key(bool local, layer_t layer, int row, int col, bool pressed)
{
    int x, y, w, h;
    if (!kb_key_rect(local, layer, row, col, &x, &y, &w, &h)) {
        return;
    }
    key_view_t kv;
    key_info(local, layer, row, col, &kv);
    uint16_t bg = pressed ? COL_KEY_HI : kv.bg;
    uint16_t fg = pressed ? COL_TEXT : kv.fg;
    gfx_fill(x, y, w, h, bg);
    if (kv.icon) {
        gfx_icon(x + (w - 16) / 2, y + (h - 16) / 2, kv.icon, fg, bg);
    } else if (kv.label) {
        int n = (int)strlen(kv.label);
        gfx_text_center(x + w / 2, y + (h - 8) / 2, kv.label, n, fg, bg, 1);
    } else {
        int sc = kv.glyph_scale;
        int gh = 8 * sc;
        char s[2] = {kv.ch, '\0'};
        gfx_text_center(x + w / 2, y + (h - gh) / 2, s, 1, fg, bg, sc);
    }
}

static void draw_keyboard(bool local, layer_t layer)
{
    int rows = kb_row_count(layer, local);
    for (int r = 0; r < rows; r++) {
        int n = kb_row_cols(layer, local, r);
        for (int c = 0; c < n; c++) {
            draw_key(local, layer, r, c, false);
        }
    }
}

/* ---------------------------------------------------------------- arcs, tabs, space */

static int tab_hit(int x, int y)
{
    float r, a;
    polar(x, y, &r, &a);
    if (r < 87.0f || r > 121.0f) {
        return -1;
    }
    if (a >= -47.0f && a <= -20.0f) return 0;
    if (a >= -15.0f && a <= 15.0f) return 1;
    if (a >= 20.0f && a <= 47.0f) return 2;
    return -1;
}

static void draw_topbar(void)
{
    static const uint8_t *const icons[3] = {icon_kbd, icon_pad, icon_wifi};
    for (int i = 0; i < 3; i++) {
        bool active = (s_mode == (ui_mode_t)i);
        uint16_t bg = active ? COL_ACCENT : COL_KEY;
        uint16_t fg = active ? COL_TEXT : COL_DIM;
        gfx_fill_arc_top(TAB_R_IN, TAB_R_OUT, s_tab_a0[i], s_tab_a1[i], bg);
        gfx_icon(s_tab_icon_x[i], s_tab_icon_y[i], icons[i], fg, bg);
    }
}

static bool space_hit(int x, int y)
{
    float r, a;
    polar(x, y, &r, &a);
    if (r < 94.0f || r > 121.0f) {
        return false;
    }
    return fabsf(a) >= 180.0f - SPACE_HALF_ANGLE - 2.0f;
}

static bool arc_back_hit(int x, int y)
{
    float r, a;
    polar(x, y, &r, &a);
    if (r < 94.0f || r > 121.0f) {
        return false;
    }
    return fabsf(a) >= 180.0f - BACK_HALF_ANGLE - 2.0f;
}

static void draw_space_arc(bool pressed)
{
    uint16_t bg = pressed ? COL_KEY_HI : COL_PANEL;
    uint16_t fg = pressed ? COL_TEXT : COL_DIM;
    gfx_fill_arc_bottom(SPACE_R_IN, SPACE_R_OUT, SPACE_HALF_ANGLE, bg);
    gfx_text_center(120, 223, "SPACE", 5, fg, bg, 1);
}

/* ---------------------------------------------------------------- status / key preview */

static void draw_kbd_status(void)
{
    gfx_fill(STATUS_X, STATUS_Y, 80, 8, COL_BG);
    const char *txt;
    uint16_t col;
    if (S->hid_connected()) {
        txt = "BLE LINKED";
        col = COL_GOOD;
    } else if (S->hid_advertising()) {
        txt = "BLE ADVERT";
        col = COL_WARN;
    } else {
        txt = "BLE OFF";
        col = COL_BAD;
    }
    gfx_text_center(120, STATUS_Y, txt, (int)strlen(txt), col, COL_BG, 1);
}

/* Big feedback banner near the top, far from the finger that is pressing a key.
 * kv may describe the key as it was before the layer changed. */
static void draw_key_preview(const key_view_t *kv, uint8_t sticky_mods)
{
    const char *txt = NULL;
    char one[2] = {0, 0};
    int scale = 2;

    switch (kv->sem) {
    case KS_CHAR:
        one[0] = kv->ch;
        txt = one;
        scale = kv->glyph_scale > 0 ? kv->glyph_scale : 2;
        break;
    case KS_SHIFT:
        txt = "SHIFT";
        break;
    case KS_BKSP:
        txt = "DEL";
        break;
    case KS_SPACE:
        txt = "SPACE";
        break;
    default:
        txt = kv->label;
        break;
    }
    if (!txt) {
        return;
    }

    char modbuf[16] = {0};
    if (sticky_mods & HID_MOD_LCTRL) strcat(modbuf, "CTRL");
    if (sticky_mods & HID_MOD_LALT) {
        if (modbuf[0]) strcat(modbuf, "+");
        strcat(modbuf, "ALT");
    }
    if (sticky_mods & HID_MOD_LGUI) {
        if (modbuf[0]) strcat(modbuf, "+");
        strcat(modbuf, "WIN");
    }
    int modn = (int)strlen(modbuf);

    gfx_fill(BANNER_X, BANNER_Y, BANNER_W, BANNER_H, COL_ACCENT);
    if (modn) {
        gfx_text_center(120, BANNER_Y + 2, modbuf, modn, COL_TEXT, COL_ACCENT, 1);
    }
    int n = (int)strlen(txt);
    int th = 8 * scale;
    int region_top = modn ? (BANNER_Y + 12) : BANNER_Y;
    int region_h = BANNER_H - (modn ? 12 : 0);
    int ty = region_top + (region_h - th) / 2;
    gfx_text_center(120, ty, txt, n, COL_TEXT, COL_ACCENT, scale);
}

/* ---------------------------------------------------------------- keyboard mode */

static void draw_kbd_extra(void);

static void draw_kbd_screen(void)
{
    gfx_clear(COL_BG);
    draw_space_arc(false);
    draw_topbar();
    draw_keyboard(false, s_layer);
    draw_kbd_status();
}

static void toggle_layer_next(void)
{
    switch (s_layer) {
    case LAYER_LOWER:
    case LAYER_UPPER:
        s_layer = LAYER_DIGITS;
        break;
    case LAYER_DIGITS:
        s_layer = LAYER_SYM_A;
        break;
    case LAYER_SYM_A:
        s_layer = LAYER_SYM_B;
        break;
    default:
        s_layer = LAYER_DIGITS;
        break;
    }
}

/* Sends one key tap through BLE. May redraw the keyboard (sticky mods consumed / one-shot shift). */
static bool hid_tap_usage(uint8_t usage, uint8_t extra_mods)
{
    if (!S->hid_connected()) {
        return false;
    }
    S->hid_key_tap(usage, (uint8_t)(extra_mods | s_sticky_mods));
    bool redraw = false;
    if (s_sticky_mods) {
        s_sticky_mods = 0;
        redraw = true;
    }
    if (s_layer == LAYER_UPPER) {
        s_layer = LAYER_LOWER; /* one-shot shift */
        redraw = true;
    }
    if (redraw) {
        draw_kbd_screen();
    }
    return redraw;
}

static bool handle_kbd_key(int row, int col)
{
    key_view_t kv;
    key_info(false, s_layer, row, col, &kv);
    switch (kv.sem) {
    case KS_CHAR: {
        uint8_t usage, mods;
        if (keymap_ascii(kv.ch, &usage, &mods)) {
            return hid_tap_usage(usage, mods);
        }
        return false;
    }
    case KS_SPACE:
        return hid_tap_usage(0x2C, 0);
    case KS_BKSP:
        return hid_tap_usage(0x2A, 0);
    case KS_ENTER:
        return hid_tap_usage(0x28, 0);
    case KS_TAB:
        return hid_tap_usage(0x2B, 0);
    case KS_SHIFT:
        s_layer = (s_layer == LAYER_UPPER) ? LAYER_LOWER : LAYER_UPPER;
        draw_kbd_screen();
        return true;
    case KS_LAYER_NEXT:
        toggle_layer_next();
        draw_kbd_screen();
        return true;
    case KS_TO_ABC:
        s_layer = LAYER_LOWER;
        draw_kbd_screen();
        return true;
    case KS_MORE:
        s_kbd_screen = KBD_EXTRA;
        draw_kbd_extra();
        return true;
    case KS_MOD_CTRL:
        s_sticky_mods ^= HID_MOD_LCTRL;
        draw_kbd_screen();
        return true;
    case KS_MOD_ALT:
        s_sticky_mods ^= HID_MOD_LALT;
        draw_kbd_screen();
        return true;
    case KS_MOD_GUI:
        s_sticky_mods ^= HID_MOD_LGUI;
        draw_kbd_screen();
        return true;
    }
    return false;
}

static bool preview_shows_mods(const key_view_t *kv)
{
    return kv->sem == KS_CHAR || kv->sem == KS_SPACE || kv->sem == KS_BKSP ||
           kv->sem == KS_ENTER || kv->sem == KS_TAB;
}

static void kbd_touch_press(int x, int y)
{
    if (space_hit(x, y)) {
        key_view_t kv;
        memset(&kv, 0, sizeof(kv));
        kv.sem = KS_SPACE;
        kv.label = "SPACE";
        uint8_t mods_before = s_sticky_mods;
        s_key_pressed = true;
        hid_tap_usage(0x2C, 0);
        draw_space_arc(true);
        draw_key_preview(&kv, s_sticky_mods ? mods_before : 0);
        return;
    }

    int row, col;
    if (!kb_hit(false, s_layer, x, y, &row, &col)) {
        return;
    }
    key_view_t kv;
    key_info(false, s_layer, row, col, &kv);
    layer_t layer_before = s_layer;
    uint8_t mods_before = s_sticky_mods;
    s_key_pressed = true;

    bool redrawn = handle_kbd_key(row, col);
    if (!redrawn) {
        draw_key(false, layer_before, row, col, true);
    }
    /* For preview: the character of the key that was actually pressed, plus sticky mods only
     * when the tap carried them. */
    draw_key_preview(&kv, preview_shows_mods(&kv) ? mods_before : 0);
}

/* ---------------------------------------------------------------- keyboard extra sub-page */

typedef struct {
    const char *label;
    uint8_t consumer; /* 1 = Consumer Control usage, 0 = keyboard key tap */
    uint16_t code;
    uint8_t mods;
} extra_key_t;

static const extra_key_t s_extra_grid[12] = {
    {"Vol-", 1, 0x00EA, 0},   {"Mute", 1, 0x00E2, 0},  {"Vol+", 1, 0x00E9, 0},   {"Play", 1, 0x00CD, 0},
    {"Prev", 1, 0x00B6, 0},   {"Next", 1, 0x00B5, 0},  {"Stop", 1, 0x00B7, 0},   {"Home", 0, 0x004A, 0},
    {"Back", 1, 0x0224, 0},   {"aHome", 1, 0x0223, 0}, {"Menu", 1, 0x0040, 0},   {"Find", 1, 0x0221, 0},
};

static const extra_key_t s_extra_combo[3] = {
    {"C+A+Del", 0, 0x004C, HID_MOD_LCTRL | HID_MOD_LALT},
    {"Win+L", 0, 0x000F, HID_MOD_LGUI},
    {"Alt+Tab", 0, 0x002B, HID_MOD_LALT},
};

static bool extra_grid_rect(int idx, int *x, int *y, int *w, int *h)
{
    if (idx < 0 || idx >= 12) {
        return false;
    }
    *x = 27 + (idx % 4) * 47;
    *y = 60 + (idx / 4) * 34;
    *w = 44;
    *h = 30;
    return true;
}

static bool extra_combo_rect(int idx, int *x, int *y, int *w, int *h)
{
    static const int xs[3] = {29, 97, 151};
    static const int ws[3] = {64, 50, 60};
    if (idx < 0 || idx >= 3) {
        return false;
    }
    *x = xs[idx];
    *y = 160;
    *w = ws[idx];
    *h = 28;
    return true;
}

static void draw_extra_button(int x, int y, int w, int h, const char *label, bool pressed, uint16_t bg)
{
    uint16_t b = pressed ? COL_KEY_HI : bg;
    gfx_fill(x, y, w, h, b);
    gfx_text_center(x + w / 2, y + (h - 8) / 2, label, (int)strlen(label), COL_TEXT, b, 1);
}

static void draw_extra_banner(const char *label)
{
    int n = (int)strlen(label);
    int bw = n * 16 + 16;
    if (bw < 96) {
        bw = 96;
    }
    gfx_fill(120 - bw / 2, 22, bw, 38, COL_ACCENT);
    gfx_text_center(120, 33, label, n, COL_TEXT, COL_ACCENT, 2);
}

static void draw_kbd_extra(void)
{
    gfx_clear(COL_BG);
    gfx_text_center(120, 38, "EXTRA KEYS", 10, COL_TEXT, COL_BG, 2);
    for (int i = 0; i < 12; i++) {
        int x, y, w, h;
        extra_grid_rect(i, &x, &y, &w, &h);
        draw_extra_button(x, y, w, h, s_extra_grid[i].label, false, COL_KEY);
    }
    for (int i = 0; i < 3; i++) {
        int x, y, w, h;
        extra_combo_rect(i, &x, &y, &w, &h);
        draw_extra_button(x, y, w, h, s_extra_combo[i].label, false, COL_PANEL);
    }
    gfx_fill_arc_bottom(BACK_R_IN, BACK_R_OUT, BACK_HALF_ANGLE, COL_PANEL);
    gfx_text_center(120, 216, "BACK", 4, COL_TEXT, COL_PANEL, 2);
}

static void kbd_extra_touch_press(int x, int y)
{
    if (arc_back_hit(x, y)) {
        s_kbd_screen = KBD_MAIN;
        s_key_pressed = false;
        draw_kbd_screen();
        return;
    }
    const extra_key_t *key = NULL;
    int kx = 0, ky = 0, kw = 0, kh = 0;
    uint16_t bg = COL_KEY;
    for (int i = 0; i < 12 && !key; i++) {
        if (extra_grid_rect(i, &kx, &ky, &kw, &kh) && in_rect(x, y, kx, ky, kw, kh)) {
            key = &s_extra_grid[i];
        }
    }
    if (!key) {
        bg = COL_PANEL;
        for (int i = 0; i < 3 && !key; i++) {
            if (extra_combo_rect(i, &kx, &ky, &kw, &kh) && in_rect(x, y, kx, ky, kw, kh)) {
                key = &s_extra_combo[i];
            }
        }
    }
    if (!key) {
        return;
    }
    s_key_pressed = true;
    draw_extra_button(kx, ky, kw, kh, key->label, true, bg);
    draw_extra_banner(key->label);
    if (key->consumer) {
        S->hid_consumer(key->code);
    } else {
        S->hid_key_tap((uint8_t)key->code, key->mods);
    }
}

/* ---------------------------------------------------------------- touchpad mode */

static void draw_pad_hints(void)
{
    /* Only the hint band is redrawn while a gesture starts/ends, so touch sampling is not
     * stalled by a full-screen repaint. */
    gfx_fill(60, 74, 120, 40, COL_BG);
    if (s_pad_dragging) {
        gfx_text_center(120, 91, "DRAGGING", 8, COL_ACCENT, COL_BG, 1);
    } else {
        gfx_text_center(120, 78, "TOUCHPAD", 8, COL_DIM, COL_BG, 1);
        gfx_text_center(120, 91, "TAP = CLICK", 11, COL_DIM, COL_BG, 1);
        gfx_text_center(120, 103, "TAP, TAP+DRAG", 13, COL_DIM, COL_BG, 1);
    }
}

static void draw_pad_screen(void)
{
    gfx_clear(COL_BG);
    draw_topbar();
    draw_pad_hints();
    gfx_fill(PAD_BTN_R_X, PAD_BTN_Y, PAD_BTN_W, PAD_BTN_H, COL_PANEL);
    gfx_text_center(PAD_BTN_R_X + PAD_BTN_W / 2, PAD_BTN_Y + (PAD_BTN_H - 16) / 2, "R", 1, COL_TEXT, COL_PANEL, 2);
    gfx_fill(PAD_BTN_DN_X, PAD_BTN_Y, PAD_BTN_W, PAD_BTN_H, COL_PANEL);
    gfx_icon(PAD_BTN_DN_X + (PAD_BTN_W - 16) / 2, PAD_BTN_Y + (PAD_BTN_H - 16) / 2, icon_down, COL_TEXT, COL_PANEL);
    gfx_fill(PAD_BTN_UP_X, PAD_BTN_Y, PAD_BTN_W, PAD_BTN_H, COL_PANEL);
    gfx_icon(PAD_BTN_UP_X + (PAD_BTN_W - 16) / 2, PAD_BTN_Y + (PAD_BTN_H - 16) / 2, icon_up, COL_TEXT, COL_PANEL);
}

/* Scale finger motion into pointer motion: ~2x for slow precise moves, accelerating to 5x
 * for fast swipes (a 240px pad is tiny compared with a desktop). Sub-pixel remainders are
 * kept so slow drags still add up. */
static void pad_move_stream(int dx, int dy)
{
    if (dx == 0 && dy == 0) {
        return;
    }
    int mag = abs(dx) + abs(dy);
    int gain_pct = 300 + mag * 12;
    if (gain_pct > 600) {
        gain_pct = 600;
    }
    s_pad_acc_x += dx * gain_pct;
    s_pad_acc_y += dy * gain_pct;
    int ox = s_pad_acc_x / 100;
    int oy = s_pad_acc_y / 100;
    s_pad_acc_x -= ox * 100;
    s_pad_acc_y -= oy * 100;
    if (ox != 0 || oy != 0) {
        S->mouse_move_stream(ox, oy);
    }
}

static void pad_touch(bool was, bool pressed, int x, int y, uint32_t now_ms)
{
    if (pressed && !was) {
        if (in_rect(x, y, PAD_BTN_R_X, PAD_BTN_Y, PAD_BTN_W, PAD_BTN_H)) {
            s_pad_arm_until = 0;
            S->mouse_click(UI_BTN_RIGHT);
            return;
        }
        if (in_rect(x, y, PAD_BTN_DN_X, PAD_BTN_Y, PAD_BTN_W, PAD_BTN_H)) {
            s_pad_arm_until = 0;
            S->mouse_scroll(-3);
            return;
        }
        if (in_rect(x, y, PAD_BTN_UP_X, PAD_BTN_Y, PAD_BTN_W, PAD_BTN_H)) {
            s_pad_arm_until = 0;
            S->mouse_scroll(3);
            return;
        }
        s_pad_active = true;
        s_pad_dragging = false;
        s_pad_start_ms = now_ms;
        s_pad_last_x = x;
        s_pad_last_y = y;
        s_pad_moved = 0;
        s_pad_samples = 0;
        s_pad_acc_x = 0;
        s_pad_acc_y = 0;
        s_pad_raw_x = 0;
        s_pad_raw_y = 0;
        /* "Tap, then touch again and slide" = drag (the common touchpad gesture). */
        s_pad_armed_drag = (s_pad_arm_until != 0 && now_ms <= s_pad_arm_until);
        s_pad_arm_until = 0;
        return;
    }

    if (!s_pad_active) {
        return;
    }

    if (pressed) {
        int dx = x - s_pad_last_x;
        int dy = y - s_pad_last_y;
        s_pad_last_x = x;
        s_pad_last_y = y;
        s_pad_moved += abs(dx) + abs(dy);
        s_pad_samples++;

        s_pad_raw_x += dx;
        s_pad_raw_y += dy;
        if (!s_pad_dragging && s_pad_armed_drag && s_pad_moved >= PAD_MOVE_START) {
            /* Second touch after a tap started moving: press the left button and drag. */
            s_pad_dragging = true;
            S->mouse_button(UI_BTN_LEFT, true);
            draw_pad_hints();
        }
        if (s_pad_dragging || s_pad_moved >= PAD_MOVE_START) {
            if (s_pad_raw_x != 0 || s_pad_raw_y != 0) {
                /* stream everything accumulated so far, including the first pixels of the gesture */
                pad_move_stream(s_pad_raw_x, s_pad_raw_y);
                s_pad_raw_x = 0;
                s_pad_raw_y = 0;
            }
        }
        return;
    }

    if (s_pad_dragging) {
        S->mouse_button(UI_BTN_LEFT, false); /* flushes pending motion, then releases */
        s_pad_dragging = false;
        s_pad_active = false;
        s_pad_armed_drag = false;
        s_pad_acc_x = 0;
        s_pad_acc_y = 0;
        s_pad_raw_x = 0;
        s_pad_raw_y = 0;
        draw_pad_hints();
    } else {
        uint32_t dur = now_ms - s_pad_start_ms;
        if (s_pad_samples >= 2 && s_pad_moved < PAD_TAP_MAX_MOVE && dur < PAD_TAP_MAX_MS) {
            S->mouse_click(UI_BTN_LEFT); /* flushes pending motion, then clicks */
            s_pad_arm_until = now_ms + PAD_ARM_WINDOW_MS; /* next touch here may start a drag */
        }
        s_pad_active = false;
        s_pad_armed_drag = false;
        s_pad_acc_x = 0;
        s_pad_acc_y = 0;
        s_pad_raw_x = 0;
        s_pad_raw_y = 0;
    }
}

/* ---------------------------------------------------------------- wifi mode */

static int ap_index_at(int x, int y)
{
    int count = S->wifi_ap_count();
    for (int i = 0; i < AP_PER_PAGE; i++) {
        int ry = AP_ROW_Y0 + i * AP_ROW_DY;
        if (in_rect(x, y, AP_ROW_X, ry, AP_ROW_W, AP_ROW_H)) {
            int idx = s_page * AP_PER_PAGE + i;
            return idx < count ? idx : -1;
        }
    }
    return -1;
}

static bool scan_busy(void)
{
    return s_scan_busy || S->wifi_state() == WS_SCANNING;
}

/* WIFI tab main page: connection status in the middle (big IP + small one-time code) and a
 * SCAN button that opens the scan sub-page. */
static void draw_wifi_main(void)
{
    gfx_clear(COL_BG);
    draw_topbar();
    int st = S->wifi_state();
    char line[48];

    if (st == WS_CONNECTED) {
        snprintf(line, sizeof(line), "SSID: %.18s", S->wifi_ssid());
        gfx_text_center(120, 80, line, -1, COL_DIM, COL_BG, 1);

        /* IP address on ONE line, as large as fits: 24px glyphs for up to 9 chars,
         * 16px glyphs for the usual 10-15 char LAN addresses. */
        const char *ip = S->wifi_ip();
        int len = (int)strlen(ip);
        int sc = (len <= 9) ? 3 : (len <= 15 ? 2 : 1);
        gfx_text_center(120, 114 - 4 * sc, ip, len, COL_TEXT, COL_BG, sc);

        gfx_text_center(120, 134, "ACCESS CODE", 11, COL_DIM, COL_BG, 1);
        const char *code = S->wifi_code();
        int n = (int)strlen(code);
        if (n > 6) {
            n = 6;
        }
        gfx_text_center(120, 146, code, n, COL_WARN, COL_BG, 2);
    } else if (st == WS_RECONNECTING) {
        gfx_text_center(120, 86, "RECONNECTING", 12, COL_WARN, COL_BG, 2);
        gfx_text_center(120, 112, "TAP SCAN TO CHANGE", 18, COL_DIM, COL_BG, 1);
    } else if (st == WS_CONNECTING) {
        gfx_text_center(120, 86, "CONNECTING", 10, COL_WARN, COL_BG, 2);
        gfx_text_center(120, 112, "PLEASE WAIT", 11, COL_DIM, COL_BG, 1);
    } else if (st == WS_FAILED) {
        gfx_text_center(120, 82, "NOT CONNECTED", 13, COL_TEXT, COL_BG, 2);
        const char *err = S->wifi_error();
        gfx_text_center(120, 110, err, (int)strlen(err), COL_BAD, COL_BG, 1);
    } else {
        gfx_text_center(120, 82, "NOT CONNECTED", 13, COL_TEXT, COL_BG, 2);
        gfx_text_center(120, 110, "TAP SCAN TO CONNECT", 19, COL_DIM, COL_BG, 1);
    }

    gfx_fill(WIFI_MAIN_SCAN_X, WIFI_MAIN_SCAN_Y, WIFI_MAIN_SCAN_W, WIFI_MAIN_SCAN_H, COL_ACCENT);
    gfx_text_center(120, WIFI_MAIN_SCAN_Y + 7, "SCAN", 4, COL_TEXT, COL_ACCENT, 2);
}

/* Scan sub-page: network list + PREV/RESCAN/NEXT + bottom-arc BACK button. */
static void draw_wifi_scan(void)
{
    gfx_clear(COL_BG);
    gfx_text_center(120, 44, "SELECT WIFI", 11, COL_TEXT, COL_BG, 2);

    int st = S->wifi_state();
    if (scan_busy()) {
        gfx_text_center(120, 66, "SCANNING...", 11, COL_WARN, COL_BG, 1);
    } else if (st == WS_RECONNECTING) {
        gfx_text_center(120, 66, "RECONNECTING...", 15, COL_DIM, COL_BG, 1);
    } else if (st == WS_CONNECTED) {
        char line[40];
        snprintf(line, sizeof(line), "NOW: %.20s", S->wifi_ssid());
        gfx_text_center(120, 66, line, -1, COL_GOOD, COL_BG, 1);
    }

    int count = S->wifi_ap_count();
    int pages = count > 0 ? (count + AP_PER_PAGE - 1) / AP_PER_PAGE : 1;
    if (s_page >= pages) {
        s_page = pages - 1;
    }
    if (s_page < 0) {
        s_page = 0;
    }

    if (count == 0) {
        if (!scan_busy()) {
            gfx_text_center(120, 122, "NO NETWORKS", 11, COL_DIM, COL_BG, 1);
        }
    } else {
        for (int i = 0; i < AP_PER_PAGE; i++) {
            int idx = s_page * AP_PER_PAGE + i;
            if (idx >= count) {
                break;
            }
            int ry = AP_ROW_Y0 + i * AP_ROW_DY;
            const char *ssid = S->wifi_ap_ssid(idx);
            int rssi = S->wifi_ap_rssi(idx);
            gfx_fill(AP_ROW_X, ry, AP_ROW_W, AP_ROW_H, COL_PANEL);
            gfx_text_left(AP_ROW_X + 8, ry + 9, ssid, 16, COL_TEXT, COL_PANEL, 1);
            char rs[8];
            snprintf(rs, sizeof(rs), "%d", rssi);
            int rn = (int)strlen(rs);
            uint16_t rc = rssi > -60 ? COL_GOOD : (rssi > -75 ? COL_WARN : COL_DIM);
            gfx_text(AP_ROW_X + AP_ROW_W - 8 - rn * 8, ry + 9, rs, rn, rc, COL_PANEL, 1);
        }
    }

    bool busy = scan_busy();
    bool prev_on = s_page > 0 && !busy;
    bool next_on = (s_page + 1) * AP_PER_PAGE < count && !busy;
    gfx_fill(SCAN_BTN_PREV_X, SCAN_BTN_Y, SCAN_BTN_PREV_W, SCAN_BTN_H, COL_PANEL);
    gfx_text_center(SCAN_BTN_PREV_X + SCAN_BTN_PREV_W / 2, SCAN_BTN_Y + 8, "PREV", 4, prev_on ? COL_TEXT : COL_DIM, COL_PANEL, 1);
    gfx_fill(SCAN_BTN_RESCAN_X, SCAN_BTN_Y, SCAN_BTN_RESCAN_W, SCAN_BTN_H, COL_PANEL);
    gfx_text_center(SCAN_BTN_RESCAN_X + SCAN_BTN_RESCAN_W / 2, SCAN_BTN_Y + 8, "RESCAN", 6, busy ? COL_DIM : COL_TEXT, COL_PANEL, 1);
    gfx_fill(SCAN_BTN_NEXT_X, SCAN_BTN_Y, SCAN_BTN_NEXT_W, SCAN_BTN_H, COL_PANEL);
    gfx_text_center(SCAN_BTN_NEXT_X + SCAN_BTN_NEXT_W / 2, SCAN_BTN_Y + 8, "NEXT", 4, next_on ? COL_TEXT : COL_DIM, COL_PANEL, 1);

    /* Bottom-arc BACK button hugging the screen edge */
    gfx_fill_arc_bottom(BACK_R_IN, BACK_R_OUT, BACK_HALF_ANGLE, COL_PANEL);
    gfx_text_center(120, 216, "BACK", 4, COL_TEXT, COL_PANEL, 2);
}

/* Plain-text password field: shows the real characters so the user can verify input. */
static void draw_pass_field(void)
{
    gfx_fill(PASS_FIELD_X, PASS_FIELD_Y, PASS_FIELD_W, PASS_FIELD_H, COL_FIELD);
    gfx_frame(PASS_FIELD_X, PASS_FIELD_Y, PASS_FIELD_W, PASS_FIELD_H, 1, COL_KEY);
    char vis[PASS_VISIBLE + 2];
    int n = 0;
    int start = s_pass_len > PASS_VISIBLE ? s_pass_len - PASS_VISIBLE : 0;
    for (int i = start; i < s_pass_len; i++) {
        vis[n++] = s_pass[i];
    }
    vis[n++] = '_';
    gfx_text(PASS_FIELD_X + 6, PASS_FIELD_Y + 6, vis, n, COL_TEXT, COL_FIELD, 1);
}

static void draw_pass_footer(void)
{
    gfx_fill(40, 197, 160, 9, COL_BG);
    if (s_connecting) {
        gfx_text_center(120, 198, "CONNECTING...", 13, COL_WARN, COL_BG, 1);
    } else if (s_pass_err[0] != '\0') {
        gfx_text_center(120, 198, s_pass_err, (int)strlen(s_pass_err), COL_BAD, COL_BG, 1);
    }
}

static void draw_wifi_pass(void)
{
    gfx_clear(COL_BG);
    gfx_fill(PASS_BACK_X, PASS_BACK_Y, PASS_BACK_W, PASS_BACK_H, COL_PANEL);
    gfx_text_center(PASS_BACK_X + PASS_BACK_W / 2, PASS_BACK_Y + 4, "<", 1, COL_TEXT, COL_PANEL, 2);
    gfx_text_left(86, 32, s_ssid, 13, COL_TEXT, COL_BG, 1);

    draw_pass_field();
    draw_space_arc(false);
    draw_keyboard(true, s_layer);
    draw_pass_footer();
}

static void enter_wifi_mode(void)
{
    s_mode = MODE_WIFI;
    s_wifi_screen = WSCREEN_MAIN;
    s_page = 0;
    s_connecting = false;
    s_scan_busy = false;
    s_pass_len = 0;
    s_pass[0] = '\0';
    s_pass_err[0] = '\0';
    s_seen_state = S->wifi_state();
    s_seen_serial = S->wifi_scan_serial();
    draw_wifi_main();
}

static void start_scan(uint32_t now_ms)
{
    int st = S->wifi_state();
    if (st == WS_SCANNING || st == WS_CONNECTING) {
        return;
    }
    s_seen_serial = S->wifi_scan_serial();
    s_seen_state = S->wifi_state();
    S->wifi_scan();
    s_scan_busy = true;
    s_scan_deadline = now_ms + SCAN_TIMEOUT_MS;
    s_seen_state = S->wifi_state();
}

static void open_scan_page(uint32_t now_ms)
{
    s_wifi_screen = WSCREEN_SCAN;
    s_page = 0;
    s_scan_busy = false;
    start_scan(now_ms);
    draw_wifi_scan();
}

static void wifi_main_touch(int x, int y, uint32_t now_ms)
{
    if (in_rect(x, y, WIFI_MAIN_SCAN_X, WIFI_MAIN_SCAN_Y, WIFI_MAIN_SCAN_W, WIFI_MAIN_SCAN_H)) {
        open_scan_page(now_ms);
    }
}

static void wifi_scan_touch(int x, int y, uint32_t now_ms)
{
    if (arc_back_hit(x, y)) {
        s_wifi_screen = WSCREEN_MAIN;
        s_seen_state = S->wifi_state();
        draw_wifi_main();
        return;
    }
    int idx = ap_index_at(x, y);
    if (idx >= 0) {
        const char *ssid = S->wifi_ap_ssid(idx);
        strncpy(s_ssid, ssid, sizeof(s_ssid) - 1);
        s_ssid[sizeof(s_ssid) - 1] = '\0';
        s_pass_len = 0;
        s_pass[0] = '\0';
        s_pass_err[0] = '\0';
        s_connecting = false;
        s_wifi_screen = WSCREEN_PASS;
        s_layer = LAYER_LOWER;
        draw_wifi_pass();
        return;
    }
    if (scan_busy()) {
        return;
    }
    if (in_rect(x, y, SCAN_BTN_PREV_X, SCAN_BTN_Y, SCAN_BTN_PREV_W, SCAN_BTN_H)) {
        if (s_page > 0) {
            s_page--;
            draw_wifi_scan();
        }
        return;
    }
    if (in_rect(x, y, SCAN_BTN_RESCAN_X, SCAN_BTN_Y, SCAN_BTN_RESCAN_W, SCAN_BTN_H)) {
        start_scan(now_ms);
        draw_wifi_scan();
        return;
    }
    if (in_rect(x, y, SCAN_BTN_NEXT_X, SCAN_BTN_Y, SCAN_BTN_NEXT_W, SCAN_BTN_H)) {
        int count = S->wifi_ap_count();
        if ((s_page + 1) * AP_PER_PAGE < count) {
            s_page++;
            draw_wifi_scan();
        }
    }
}

static bool handle_pass_key(int row, int col)
{
    key_view_t kv;
    key_info(true, s_layer, row, col, &kv);
    switch (kv.sem) {
    case KS_CHAR:
    case KS_SPACE: {
        char c = (kv.sem == KS_SPACE) ? ' ' : kv.ch;
        if (s_pass_len < PASS_MAX_LEN) {
            s_pass[s_pass_len++] = c;
            s_pass[s_pass_len] = '\0';
            s_pass_err[0] = '\0';
            draw_pass_field();
            draw_pass_footer();
        }
        return false;
    }
    case KS_BKSP:
        if (s_pass_len > 0) {
            s_pass[--s_pass_len] = '\0';
            draw_pass_field();
        }
        return false;
    case KS_ENTER:
        s_pass_err[0] = '\0';
        s_connecting = true;
        s_seen_state = WS_CONNECTING;
        S->wifi_connect(s_ssid, s_pass);
        draw_wifi_pass(); /* clean screen with "CONNECTING..." in the footer */
        return true;
    case KS_SHIFT:
        s_layer = (s_layer == LAYER_UPPER) ? LAYER_LOWER : LAYER_UPPER;
        draw_keyboard(true, s_layer);
        return true;
    case KS_LAYER_NEXT:
        toggle_layer_next();
        draw_keyboard(true, s_layer);
        return true;
    case KS_TO_ABC:
        s_layer = LAYER_LOWER;
        draw_keyboard(true, s_layer);
        return true;
    default:
        return false;
    }
}

static void wifi_pass_touch(int x, int y)
{
    if (in_rect(x, y, PASS_BACK_X, PASS_BACK_Y, PASS_BACK_W, PASS_BACK_H)) {
        if (!s_connecting) {
            s_wifi_screen = WSCREEN_SCAN;
            s_seen_state = S->wifi_state();
            s_seen_serial = S->wifi_scan_serial();
            draw_wifi_scan();
        }
        return;
    }
    if (s_connecting) {
        return;
    }

    if (space_hit(x, y)) {
        key_view_t kv;
        memset(&kv, 0, sizeof(kv));
        kv.sem = KS_SPACE;
        kv.label = "SPACE";
        s_key_pressed = true;
        if (s_pass_len < PASS_MAX_LEN) {
            s_pass[s_pass_len++] = ' ';
            s_pass[s_pass_len] = '\0';
            s_pass_err[0] = '\0';
            draw_pass_field();
            draw_pass_footer();
        }
        draw_space_arc(true);
        draw_key_preview(&kv, 0);
        return;
    }

    int row, col;
    if (kb_hit(true, s_layer, x, y, &row, &col)) {
        key_view_t kv;
        key_info(true, s_layer, row, col, &kv);
        layer_t layer_before = s_layer;
        s_key_pressed = true;
        bool is_enter = (kv.sem == KS_ENTER);
        bool redrawn = handle_pass_key(row, col);
        if (is_enter) {
            return; /* full screen was redrawn showing "CONNECTING..." */
        }
        if (!redrawn) {
            draw_key(true, layer_before, row, col, true);
        }
        draw_key_preview(&kv, 0);
    }
}

/* ---------------------------------------------------------------- public API */

static void switch_mode(int tab)
{
    if (tab == MODE_KBD) {
        s_mode = MODE_KBD;
        s_kbd_screen = KBD_MAIN;
        s_layer = LAYER_LOWER;
        s_sticky_mods = 0;
        draw_kbd_screen();
    } else if (tab == MODE_PAD) {
        s_mode = MODE_PAD;
        s_pad_active = false;
        s_pad_dragging = false;
        s_pad_armed_drag = false;
        s_pad_arm_until = 0;
        draw_pad_screen();
    } else {
        enter_wifi_mode();
    }
}

void ui_init(const ui_services_t *services)
{
    S = services;
    s_mode = MODE_KBD;
    s_touch_down = false;
    s_kbd_screen = KBD_MAIN;
    s_layer = LAYER_LOWER;
    s_sticky_mods = 0;
    s_key_pressed = false;
    s_pad_active = false;
    s_pad_dragging = false;
    s_wifi_screen = WSCREEN_MAIN;
    s_connecting = false;
    s_scan_busy = false;
    s_scan_deadline = 0;
    s_pass_err[0] = '\0';
    s_pass_len = 0;
    s_page = 0;
    s_seen_state = -1;
    s_seen_serial = -1;
    s_ble_c = S->hid_connected();
    s_ble_a = S->hid_advertising();
    draw_kbd_screen();
}

void ui_on_touch(bool pressed, int x, int y, uint32_t now_ms)
{
    bool was = s_touch_down;
    s_touch_down = pressed;

    if (pressed && !was) {
        bool tabs_visible = (s_mode == MODE_PAD) ||
                            (s_mode == MODE_KBD && s_kbd_screen == KBD_MAIN) ||
                            (s_mode == MODE_WIFI && s_wifi_screen == WSCREEN_MAIN);
        if (tabs_visible) {
            int tab = tab_hit(x, y);
            if (tab >= 0) {
                if (tab != (int)s_mode) {
                    switch_mode(tab);
                }
                return;
            }
        }
        if (s_mode == MODE_PAD) {
            pad_touch(false, true, x, y, now_ms);
            return;
        }
        if (s_mode == MODE_KBD) {
            if (s_kbd_screen == KBD_EXTRA) {
                kbd_extra_touch_press(x, y);
            } else {
                kbd_touch_press(x, y);
            }
        } else if (s_mode == MODE_WIFI) {
            if (s_wifi_screen == WSCREEN_MAIN) {
                wifi_main_touch(x, y, now_ms);
            } else if (s_wifi_screen == WSCREEN_SCAN) {
                wifi_scan_touch(x, y, now_ms);
            } else {
                wifi_pass_touch(x, y);
            }
        }
        return;
    }

    if (s_mode == MODE_PAD) {
        if (was || pressed) {
            pad_touch(was, pressed, x, y, now_ms);
        }
        return;
    }

    if (!pressed && was) {
        s_key_pressed = false;
        if (s_mode == MODE_KBD) {
            if (s_kbd_screen == KBD_EXTRA) {
                draw_kbd_extra();
            } else {
                draw_kbd_screen();
            }
        } else if (s_mode == MODE_WIFI) {
            if (s_wifi_screen == WSCREEN_MAIN) {
                draw_wifi_main();
            } else if (s_wifi_screen == WSCREEN_SCAN) {
                draw_wifi_scan();
            } else if (!s_connecting) {
                draw_wifi_pass();
            }
        }
    }
}

void ui_tick(uint32_t now_ms)
{
    if (s_mode == MODE_PAD) {
        S->mouse_flush();
        return;
    }
    if (s_mode == MODE_KBD) {
        bool c = S->hid_connected();
        bool a = S->hid_advertising();
        if (c != s_ble_c || a != s_ble_a) {
            s_ble_c = c;
            s_ble_a = a;
            if (!s_key_pressed && s_kbd_screen == KBD_MAIN) {
                draw_kbd_status();
            }
        }
    } else if (s_mode == MODE_WIFI) {
        int st = S->wifi_state();
        int ser = S->wifi_scan_serial();
        if (s_wifi_screen == WSCREEN_PASS) {
            if (s_connecting) {
                if (st == WS_CONNECTED) {
                    s_connecting = false;
                    s_wifi_screen = WSCREEN_MAIN;
                    s_seen_state = st;
                    s_seen_serial = ser;
                    draw_wifi_main();
                } else if (st == WS_FAILED) {
                    s_connecting = false;
                    snprintf(s_pass_err, sizeof(s_pass_err), "%s", S->wifi_error());
                    draw_wifi_pass(); /* clears any pressed-key banner, shows the error */
                }
            }
        } else if (s_wifi_screen == WSCREEN_SCAN) {
            bool serial_changed = (ser != s_seen_serial);
            if (s_scan_busy && (int32_t)(now_ms - s_scan_deadline) >= 0) {
                s_scan_busy = false;
                serial_changed = true; /* redraw to drop the SCANNING hint */
            }
            if (serial_changed || st != s_seen_state) {
                if (serial_changed) {
                    s_scan_busy = false;
                }
                s_seen_serial = ser;
                s_seen_state = st;
                draw_wifi_scan();
            }
        } else {
            if (st != s_seen_state) {
                s_seen_state = st;
                draw_wifi_main();
            }
        }
    }
}
