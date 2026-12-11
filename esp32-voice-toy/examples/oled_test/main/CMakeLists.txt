idf_component_register(SRCS "main.c" "ssd1306.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_driver_spi esp_driver_gpio esp_wifi esp_netif esp_event nvs_flash)
