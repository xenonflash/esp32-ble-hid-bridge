#pragma once

#include <stdbool.h>
#include <stdint.h>

/* HID keyboard modifier bits (byte 0 of the keyboard report) */
#define HID_MOD_LCTRL  0x01
#define HID_MOD_LSHIFT 0x02
#define HID_MOD_LALT   0x04
#define HID_MOD_LGUI   0x08
#define HID_MOD_RCTRL  0x10
#define HID_MOD_RSHIFT 0x20
#define HID_MOD_RALT   0x40
#define HID_MOD_RGUI   0x80

/* US-layout ASCII character -> key usage + required shift modifier. Returns false if unsupported. */
bool keymap_ascii(char c, uint8_t *usage, uint8_t *mods);

/* Named key ("enter", "f1", "up", "kp5", ...) -> key usage. Case-insensitive. */
bool keymap_name(const char *name, uint8_t *usage);

/* Modifier name ("ctrl", "shift", "alt", "gui", ...) -> modifier bit. Case-insensitive. */
bool keymap_modifier(const char *name, uint8_t *bit);
