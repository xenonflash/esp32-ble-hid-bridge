// Minimal pixel/text drawing on top of lcd.h. No heap, one 240x16 strip buffer.
#pragma once

#include <stdint.h>

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
// Panel expects byte-swapped RGB565; everything in gfx/ui works in this order.
#define COLOR(r, g, b) ((uint16_t)((RGB565(r, g, b) >> 8) | (RGB565(r, g, b) << 8)))

#define COL_BG      COLOR(12, 15, 20)
#define COL_PANEL   COLOR(28, 34, 44)
#define COL_KEY     COLOR(44, 54, 70)
#define COL_KEY_HI  COLOR(96, 122, 160)
#define COL_FIELD   COLOR(20, 24, 32)
#define COL_TEXT    COLOR(238, 243, 250)
#define COL_DIM     COLOR(138, 150, 168)
#define COL_ACCENT  COLOR(45, 120, 255)
#define COL_GOOD    COLOR(45, 170, 100)
#define COL_WARN    COLOR(240, 175, 50)
#define COL_BAD     COLOR(225, 80, 75)
#define COL_ENTER   COLOR(30, 140, 85)

void gfx_fill(int x, int y, int w, int h, uint16_t color);
void gfx_clear(uint16_t color);
void gfx_frame(int x, int y, int w, int h, int t, uint16_t color);

// Draw exactly n characters (n < 0: until NUL) with an 8x8 bitmap font, scaled 1..3.
void gfx_text(int x, int y, const char *s, int n, uint16_t fg, uint16_t bg, int scale);
void gfx_text_center(int cx, int y, const char *s, int n, uint16_t fg, uint16_t bg, int scale);
// Draw up to max_chars (and up to the string length), clipped to the right screen edge.
void gfx_text_left(int x, int y, const char *s, int max_chars, uint16_t fg, uint16_t bg, int scale);

// 16x16 1-bit icon (2 bytes per row, MSB = leftmost pixel).
void gfx_icon(int x, int y, const uint8_t icon[32], uint16_t fg, uint16_t bg);

// Filled ring slices hugging the round screen edges. Pixels outside the slice are painted
// with COL_BG, so draw these on a freshly cleared screen (or in an empty region).
// Angle 0 = straight up, positive clockwise, degrees in (-90, 90).
void gfx_fill_arc_top(float r_in, float r_out, float a0_deg, float a1_deg, uint16_t color);
// Ring slice around the bottom edge: |angle from straight down| <= half_angle_deg.
void gfx_fill_arc_bottom(float r_in, float r_out, float half_angle_deg, uint16_t color);
