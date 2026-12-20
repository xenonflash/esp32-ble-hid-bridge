idf_component_register(SRCS "main.c" "commands.c" "ble_hid.c" "hid_actions.c" "keymap.c"
                            "wifi_mgr.c" "http_api.c" "auth.c"
                            "lcd_esp.c" "gfx.c" "ui.c" "gc9a01.c" "cst816s.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_hid json bt nvs_flash esp_driver_usb_serial_jtag
                                esp_http_server esp_wifi esp_netif esp_event lwip
                                esp_driver_spi esp_driver_i2c esp_driver_ledc esp_driver_gpio esp_timer)
