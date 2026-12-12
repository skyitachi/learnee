idf_component_register(SRCS "main.c" "audio.c" "asr_client.c" "llm_client.c" "tts_client.c" "ssd1306.c" "oled_panel.c"
                       PRIV_REQUIRES esp_http_client esp_wifi esp_netif nvs_flash esp_driver_i2s esp_driver_gpio esp_driver_spi esp_adc esp_timer mbedtls
                       INCLUDE_DIRS ".")
