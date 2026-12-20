// Platform-independent LCD surface used by gfx/ui (implemented by lcd_esp.c on device).
#pragma once

#include <stdint.h>

#define LCD_W 240
#define LCD_H 240

// Returns 0 on success.
int lcd_init(void);

// Copy a rectangle of panel-order (byte-swapped) RGB565 pixels. w*h must be <= 240*24.
void lcd_blit(int x, int y, int w, int h, const uint16_t *pixels);

void lcd_backlight(int percent);
