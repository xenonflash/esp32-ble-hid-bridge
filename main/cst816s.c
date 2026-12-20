// CST816S/D capacitive touch driver (I2C addr 0x15) for ESP32-2424S012C.
#include "cst816s.h"

#include "driver/i2c_master.h"

#define I2C_TIMEOUT_MS 50

static i2c_master_dev_handle_t s_dev;

esp_err_t cst816s_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_TOUCH_SDA,
        .scl_io_num = PIN_TOUCH_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &bus);
    if (err != ESP_OK) return err;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = CST816S_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
}

esp_err_t cst816s_read(cst816s_touch_t *out)
{
    // 0x01 gesture, 0x02 finger count, 0x03..0x06 X/Y (high nibble + low byte).
    const uint8_t reg = 0x01;
    uint8_t buf[6] = {0};
    esp_err_t err = i2c_master_transmit_receive(s_dev, &reg, 1, buf, sizeof(buf),
                                                I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        out->pressed = false;
        return err;
    }

    out->gesture = buf[0];
    out->pressed = buf[1] != 0;
    out->x = (uint16_t)(((buf[2] & 0x0F) << 8) | buf[3]);
    out->y = (uint16_t)(((buf[4] & 0x0F) << 8) | buf[5]);
    if (out->x >= 240) out->x = 239;
    if (out->y >= 240) out->y = 239;
    return ESP_OK;
}
