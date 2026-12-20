// GC9A01 240x240 round LCD driver (SPI, no MISO) for Sunton ESP32-2424S012C.
#pragma once

#include <stdint.h>
#include "esp_err.h"

#define LCD_H_RES 240
#define LCD_V_RES 240

// One LVGL draw-buffer chunk in lines; also the max single SPI transfer.
#define LCD_BUF_LINES 24
#define LCD_BUF_PIXELS (LCD_H_RES * LCD_BUF_LINES)

// Wiring of the ESP32-2424S012C (verified against the factory firmware dump).
#define PIN_LCD_SCLK 6
#define PIN_LCD_MOSI 7
#define PIN_LCD_CS   10
#define PIN_LCD_DC   2
#define PIN_LCD_BL   3

esp_err_t gc9a01_init(void);

// Queue a rectangle of RGB565 pixels (already byte-swapped for SPI) to the panel.
// Non-blocking: the pixels are sent by DMA and must stay valid until `on_done`
// is called from the SPI completion callback (ISR context).
esp_err_t gc9a01_draw_bitmap_async(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                                   const uint16_t *pixels,
                                   void (*on_done)(void *user), void *user);

// Block until the most recently queued pixel transfer has completed (bounded ~100 ms).
void gc9a01_wait_done(void);

// 0..100 (LEDC PWM on GPIO3).
void gc9a01_set_backlight(uint8_t percent);
