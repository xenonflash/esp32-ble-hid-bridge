// ESP32-C3 GC9A01 backend for lcd.h.
#include "lcd.h"
#include "gc9a01.h"

int lcd_init(void)
{
    if (gc9a01_init() != ESP_OK) {
        return -1;
    }
    gc9a01_set_backlight(55);
    return 0;
}

void lcd_blit(int x, int y, int w, int h, const uint16_t *pixels)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0) {
        return;
    }
    if (x + w > LCD_W) w = LCD_W - x;
    if (y + h > LCD_H) h = LCD_H - y;
    if (w <= 0 || h <= 0 || (uint32_t)w * h > LCD_BUF_PIXELS) {
        return;
    }
    if (gc9a01_draw_bitmap_async((uint16_t)x, (uint16_t)y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1),
                                 pixels, NULL, NULL) == ESP_OK) {
        gc9a01_wait_done();
    }
}

void lcd_backlight(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    gc9a01_set_backlight((uint8_t)percent);
}
