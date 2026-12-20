// GC9A01 240x240 round LCD driver (SPI, write only) for ESP32-2424S012C.
#include "gc9a01.h"

#include <string.h>
#include "esp_attr.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SPI_HOST   SPI2_HOST
#define SPI_CLK_HZ (40 * 1000 * 1000)

static spi_device_handle_t s_dev;

// Async pixel transfer state (one in flight) and its completion callback.
static spi_transaction_t s_pix_trans;
static void (*s_done_cb)(void *user);
static void *s_done_user;

static void cs_low(void)  { gpio_set_level(PIN_LCD_CS, 0); }
static void cs_high(void) { gpio_set_level(PIN_LCD_CS, 1); }

static void IRAM_ATTR gc9a01_post_cb(spi_transaction_t *t)
{
    if (t != &s_pix_trans) return;
    cs_high();
    void (*cb)(void *) = s_done_cb;
    s_done_cb = NULL;
    if (cb) cb(s_done_user);
}

static void send_cmd(uint8_t cmd)
{
    gpio_set_level(PIN_LCD_DC, 0);
    cs_low();
    spi_transaction_t t = { .length = 8, .tx_buffer = &cmd };
    spi_device_polling_transmit(s_dev, &t);
    cs_high();
}

static void send_data(const void *buf, size_t len_bytes)
{
    gpio_set_level(PIN_LCD_DC, 1);
    cs_low();
    spi_transaction_t t = {
        .length = len_bytes * 8,
        .tx_buffer = buf,
    };
    spi_device_polling_transmit(s_dev, &t);
    cs_high();
}

static void send_data_byte(uint8_t b) { send_data(&b, 1); }

static void delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

// Panel init taken from the factory firmware dump (the same sequence the
// vendor's Arduino demo uses), plus the standard SLPOUT / INVON / DISPON tail.
static void panel_init(void)
{
    send_cmd(0xEF);
    send_cmd(0xEB); send_data_byte(0x14);
    send_cmd(0xFE);
    send_cmd(0xEF);
    send_cmd(0xEB); send_data_byte(0x14);
    send_cmd(0x84); send_data_byte(0x40);
    send_cmd(0x85); send_data_byte(0xFF);
    send_cmd(0x86); send_data_byte(0xFF);
    send_cmd(0x87); send_data_byte(0xFF);
    send_cmd(0x88); send_data_byte(0x0A);
    send_cmd(0x89); send_data_byte(0x21);
    send_cmd(0x8A); send_data_byte(0x00);
    send_cmd(0x8B); send_data_byte(0x80);
    send_cmd(0x8C); send_data_byte(0x01);
    send_cmd(0x8D); send_data_byte(0x01);
    send_cmd(0x8E); send_data_byte(0xFF);
    send_cmd(0x8F); send_data_byte(0xFF);
    send_cmd(0xB6); send_data_byte(0x00); send_data_byte(0x20);
    send_cmd(0x3A); send_data_byte(0x05);            // 16-bit RGB565
    send_cmd(0x90);
    send_data_byte(0x08); send_data_byte(0x08); send_data_byte(0x08); send_data_byte(0x08);
    send_cmd(0xBD); send_data_byte(0x06);
    send_cmd(0xBC); send_data_byte(0x00);
    send_cmd(0xFF); send_data_byte(0x60); send_data_byte(0x01); send_data_byte(0x04);
    send_cmd(0xC3); send_data_byte(0x13);
    send_cmd(0xC4); send_data_byte(0x13);
    send_cmd(0xC9); send_data_byte(0x22);
    send_cmd(0xBE); send_data_byte(0x11);
    send_cmd(0xE1); send_data_byte(0x10); send_data_byte(0x0E);
    send_cmd(0xDF); send_data_byte(0x21); send_data_byte(0x0C); send_data_byte(0x02);
    send_cmd(0xF0); send_data_byte(0x45); send_data_byte(0x09); send_data_byte(0x08);
    send_data_byte(0x08); send_data_byte(0x26); send_data_byte(0x2A);
    send_cmd(0xF1); send_data_byte(0x43); send_data_byte(0x70); send_data_byte(0x72);
    send_data_byte(0x36); send_data_byte(0x37); send_data_byte(0x6F);
    send_cmd(0xF2); send_data_byte(0x45); send_data_byte(0x09); send_data_byte(0x08);
    send_data_byte(0x08); send_data_byte(0x26); send_data_byte(0x2A);
    send_cmd(0xF3); send_data_byte(0x43); send_data_byte(0x70); send_data_byte(0x72);
    send_data_byte(0x36); send_data_byte(0x37); send_data_byte(0x6F);
    send_cmd(0xED); send_data_byte(0x1B); send_data_byte(0x0B);
    send_cmd(0xAE); send_data_byte(0x77);
    send_cmd(0xCD); send_data_byte(0x63);
    send_cmd(0x70); send_data_byte(0x07); send_data_byte(0x07); send_data_byte(0x04);
    send_data_byte(0x0E); send_data_byte(0x0F); send_data_byte(0x09); send_data_byte(0x07);
    send_data_byte(0x08); send_data_byte(0x03);
    send_cmd(0xE8); send_data_byte(0x34);
    send_cmd(0x62); send_data_byte(0x18); send_data_byte(0x0D); send_data_byte(0x71);
    send_data_byte(0xED); send_data_byte(0x70); send_data_byte(0x70); send_data_byte(0x18);
    send_data_byte(0x0F); send_data_byte(0x71); send_data_byte(0xEF); send_data_byte(0x70);
    send_data_byte(0x70);
    send_cmd(0x63); send_data_byte(0x18); send_data_byte(0x11); send_data_byte(0x71);
    send_data_byte(0xF1); send_data_byte(0x70); send_data_byte(0x70); send_data_byte(0x18);
    send_data_byte(0x13); send_data_byte(0x71); send_data_byte(0xF3); send_data_byte(0x70);
    send_data_byte(0x70);
    send_cmd(0x64); send_data_byte(0x28); send_data_byte(0x29); send_data_byte(0xF1);
    send_data_byte(0x01); send_data_byte(0xF1); send_data_byte(0x00); send_data_byte(0x07);
    send_cmd(0x66); send_data_byte(0x3C); send_data_byte(0x00); send_data_byte(0xCD);
    send_data_byte(0x67); send_data_byte(0x45); send_data_byte(0x45); send_data_byte(0x10);
    send_data_byte(0x00); send_data_byte(0x00); send_data_byte(0x00);
    send_cmd(0x67); send_data_byte(0x00); send_data_byte(0x3C); send_data_byte(0x00);
    send_data_byte(0x00); send_data_byte(0x00); send_data_byte(0x01); send_data_byte(0x54);
    send_data_byte(0x10); send_data_byte(0x32); send_data_byte(0x98);
    send_cmd(0x74); send_data_byte(0x10); send_data_byte(0x68); send_data_byte(0x80);
    send_data_byte(0x00); send_data_byte(0x00); send_data_byte(0x4E); send_data_byte(0x00);
    send_cmd(0x98); send_data_byte(0x3E); send_data_byte(0x07);

    // MADCTL: BGR. (0x48 = MX|BGR mirrors the image horizontally on this panel.)
    send_cmd(0x36); send_data_byte(0x08);

    send_cmd(0x35); send_data_byte(0x00);   // TEON
    send_cmd(0x21);                          // INVON
    send_cmd(0x11);                          // SLPOUT
    delay_ms(120);
    send_cmd(0x29);                          // DISPON
    delay_ms(20);
}

esp_err_t gc9a01_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_LCD_CS) | (1ULL << PIN_LCD_DC),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    cs_high();
    gpio_set_level(PIN_LCD_DC, 1);

    spi_bus_config_t bus = {
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,               // panel has no SDO wired
        .sclk_io_num = PIN_LCD_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_BUF_PIXELS * 2,
    };
    esp_err_t err = spi_bus_initialize(SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) return err;

    spi_device_interface_config_t dev = {
        .clock_speed_hz = SPI_CLK_HZ,
        .mode = 0,
        .spics_io_num = -1,              // CS driven manually
        .queue_size = 1,
        .post_cb = gc9a01_post_cb,
    };
    err = spi_bus_add_device(SPI_HOST, &dev, &s_dev);
    if (err != ESP_OK) return err;

    panel_init();

    // Backlight on LEDC PWM so it can be dimmed later.
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_num = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ledc_channel_config_t ch = {
        .gpio_num = PIN_LCD_BL,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
    gc9a01_set_backlight(100);
    return ESP_OK;
}

void gc9a01_set_backlight(uint8_t percent)
{
    if (percent > 100) percent = 100;
    uint32_t duty = (1023 * percent) / 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void gc9a01_wait_done(void)
{
    spi_transaction_t *res = NULL;
    if (s_dev) {
        (void)spi_device_get_trans_result(s_dev, &res, pdMS_TO_TICKS(100));
    }
}

static void set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    uint8_t ca[4] = { x1 >> 8, x1 & 0xFF, x2 >> 8, x2 & 0xFF };
    uint8_t ra[4] = { y1 >> 8, y1 & 0xFF, y2 >> 8, y2 & 0xFF };
    send_cmd(0x2A);
    send_data(ca, sizeof(ca));
    send_cmd(0x2B);
    send_data(ra, sizeof(ra));
    send_cmd(0x2C);
}

esp_err_t gc9a01_draw_bitmap_async(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                                   const uint16_t *pixels,
                                   void (*on_done)(void *user), void *user)
{
    if (x2 >= LCD_H_RES) x2 = LCD_H_RES - 1;
    if (y2 >= LCD_V_RES) y2 = LCD_V_RES - 1;

    // Reclaim the result of the previous pixel transfer (frees any temporary
    // DMA bounce buffer and the single queue slot).
    spi_transaction_t *prev = NULL;
    while (spi_device_get_trans_result(s_dev, &prev, 0) == ESP_OK) {}

    uint32_t total = (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);

    // Window commands use the same polling + CS-per-command style as before.
    set_window(x1, y1, x2, y2);

    // Pixel payload goes out via DMA so LVGL can render into the other draw
    // buffer while we transmit. CS is released in the completion callback.
    gpio_set_level(PIN_LCD_DC, 1);
    cs_low();
    // Rebuild the descriptor every time: the SPI driver writes the effective
    // rxlength back into it, which would break reuse with a smaller length.
    s_pix_trans = (spi_transaction_t){
        .length = total * 16,
        .tx_buffer = pixels,
    };
    s_done_cb = on_done;
    s_done_user = user;
    esp_err_t err = spi_device_queue_trans(s_dev, &s_pix_trans, portMAX_DELAY);
    if (err != ESP_OK) {
        s_done_cb = NULL;
        cs_high();
    }
    return err;
}
