#include "keymap.h"

#include <strings.h>
#include <string.h>

bool keymap_ascii(char c, uint8_t *usage, uint8_t *mods)
{
    *mods = 0;

    if (c >= 'a' && c <= 'z') {
        *usage = 0x04 + (uint8_t)(c - 'a');
        return true;
    }
    if (c >= 'A' && c <= 'Z') {
        *usage = 0x04 + (uint8_t)(c - 'A');
        *mods = HID_MOD_LSHIFT;
        return true;
    }
    if (c >= '1' && c <= '9') {
        *usage = 0x1E + (uint8_t)(c - '1');
        return true;
    }

    switch (c) {
    case '0': *usage = 0x27; return true;
    case '\n': *usage = 0x28; return true;
    case 0x1B: *usage = 0x29; return true; /* ESC */
    case '\b': *usage = 0x2A; return true;
    case '\t': *usage = 0x2B; return true;
    case ' ': *usage = 0x2C; return true;

    case '-': *usage = 0x2D; return true;
    case '_': *usage = 0x2D; *mods = HID_MOD_LSHIFT; return true;
    case '=': *usage = 0x2E; return true;
    case '+': *usage = 0x2E; *mods = HID_MOD_LSHIFT; return true;
    case '[': *usage = 0x2F; return true;
    case '{': *usage = 0x2F; *mods = HID_MOD_LSHIFT; return true;
    case ']': *usage = 0x30; return true;
    case '}': *usage = 0x30; *mods = HID_MOD_LSHIFT; return true;
    case '\\': *usage = 0x31; return true;
    case '|': *usage = 0x31; *mods = HID_MOD_LSHIFT; return true;
    case ';': *usage = 0x33; return true;
    case ':': *usage = 0x33; *mods = HID_MOD_LSHIFT; return true;
    case '\'': *usage = 0x34; return true;
    case '"': *usage = 0x34; *mods = HID_MOD_LSHIFT; return true;
    case '`': *usage = 0x35; return true;
    case '~': *usage = 0x35; *mods = HID_MOD_LSHIFT; return true;
    case ',': *usage = 0x36; return true;
    case '<': *usage = 0x36; *mods = HID_MOD_LSHIFT; return true;
    case '.': *usage = 0x37; return true;
    case '>': *usage = 0x37; *mods = HID_MOD_LSHIFT; return true;
    case '/': *usage = 0x38; return true;
    case '?': *usage = 0x38; *mods = HID_MOD_LSHIFT; return true;

    case '!': *usage = 0x1E; *mods = HID_MOD_LSHIFT; return true;
    case '@': *usage = 0x1F; *mods = HID_MOD_LSHIFT; return true;
    case '#': *usage = 0x20; *mods = HID_MOD_LSHIFT; return true;
    case '$': *usage = 0x21; *mods = HID_MOD_LSHIFT; return true;
    case '%': *usage = 0x22; *mods = HID_MOD_LSHIFT; return true;
    case '^': *usage = 0x23; *mods = HID_MOD_LSHIFT; return true;
    case '&': *usage = 0x24; *mods = HID_MOD_LSHIFT; return true;
    case '*': *usage = 0x25; *mods = HID_MOD_LSHIFT; return true;
    case '(': *usage = 0x26; *mods = HID_MOD_LSHIFT; return true;
    case ')': *usage = 0x27; *mods = HID_MOD_LSHIFT; return true;

    default:
        return false;
    }
}

typedef struct {
    const char *name;
    uint8_t usage;
} key_name_t;

static const key_name_t s_key_names[] = {
    {"enter", 0x28}, {"return", 0x28},
    {"esc", 0x29}, {"escape", 0x29},
    {"backspace", 0x2A}, {"bksp", 0x2A},
    {"tab", 0x2B},
    {"space", 0x2C},
    {"capslock", 0x39}, {"caps", 0x39},
    {"f1", 0x3A}, {"f2", 0x3B}, {"f3", 0x3C}, {"f4", 0x3D},
    {"f5", 0x3E}, {"f6", 0x3F}, {"f7", 0x40}, {"f8", 0x41},
    {"f9", 0x42}, {"f10", 0x43}, {"f11", 0x44}, {"f12", 0x45},
    {"printscreen", 0x46}, {"prtsc", 0x46},
    {"scrolllock", 0x47},
    {"pause", 0x48},
    {"insert", 0x49}, {"ins", 0x49},
    {"home", 0x4A},
    {"pageup", 0x4B}, {"pgup", 0x4B},
    {"delete", 0x4C}, {"del", 0x4C},
    {"end", 0x4D},
    {"pagedown", 0x4E}, {"pgdn", 0x4E},
    {"right", 0x4F}, {"left", 0x50}, {"down", 0x51}, {"up", 0x52},
    {"numlock", 0x53},
    {"kp/", 0x54}, {"kp*", 0x55}, {"kp-", 0x56}, {"kp+", 0x57}, {"kpenter", 0x58},
    {"kp1", 0x59}, {"kp2", 0x5A}, {"kp3", 0x5B}, {"kp4", 0x5C}, {"kp5", 0x5D},
    {"kp6", 0x5E}, {"kp7", 0x5F}, {"kp8", 0x60}, {"kp9", 0x61}, {"kp0", 0x62}, {"kp.", 0x63},
    {"menu", 0x65}, {"application", 0x65}, {"app", 0x65},
    {"f13", 0x68}, {"f14", 0x69}, {"f15", 0x6A}, {"f16", 0x6B},
    {"f17", 0x6C}, {"f18", 0x6D}, {"f19", 0x6E}, {"f20", 0x6F},
    {"f21", 0x70}, {"f22", 0x71}, {"f23", 0x72}, {"f24", 0x73},
};

bool keymap_name(const char *name, uint8_t *usage)
{
    for (size_t i = 0; i < sizeof(s_key_names) / sizeof(s_key_names[0]); i++) {
        if (strcasecmp(name, s_key_names[i].name) == 0) {
            *usage = s_key_names[i].usage;
            return true;
        }
    }
    return false;
}

typedef struct {
    const char *name;
    uint8_t bit;
} mod_name_t;

static const mod_name_t s_mod_names[] = {
    {"ctrl", HID_MOD_LCTRL}, {"control", HID_MOD_LCTRL}, {"lctrl", HID_MOD_LCTRL}, {"leftctrl", HID_MOD_LCTRL},
    {"shift", HID_MOD_LSHIFT}, {"lshift", HID_MOD_LSHIFT}, {"leftshift", HID_MOD_LSHIFT},
    {"alt", HID_MOD_LALT}, {"option", HID_MOD_LALT}, {"opt", HID_MOD_LALT}, {"lalt", HID_MOD_LALT}, {"leftalt", HID_MOD_LALT},
    {"gui", HID_MOD_LGUI}, {"win", HID_MOD_LGUI}, {"cmd", HID_MOD_LGUI}, {"command", HID_MOD_LGUI},
    {"super", HID_MOD_LGUI}, {"meta", HID_MOD_LGUI}, {"lgui", HID_MOD_LGUI},
    {"rctrl", HID_MOD_RCTRL}, {"rightctrl", HID_MOD_RCTRL},
    {"rshift", HID_MOD_RSHIFT}, {"rightshift", HID_MOD_RSHIFT},
    {"ralt", HID_MOD_RALT}, {"roption", HID_MOD_RALT}, {"rightalt", HID_MOD_RALT},
    {"rgui", HID_MOD_RGUI}, {"rwin", HID_MOD_RGUI}, {"rcmd", HID_MOD_RGUI}, {"rightgui", HID_MOD_RGUI},
};

bool keymap_modifier(const char *name, uint8_t *bit)
{
    for (size_t i = 0; i < sizeof(s_mod_names) / sizeof(s_mod_names[0]); i++) {
        if (strcasecmp(name, s_mod_names[i].name) == 0) {
            *bit = s_mod_names[i].bit;
            return true;
        }
    }
    return false;
}
