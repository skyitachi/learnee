#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "driver/gpio.h"

#include "board.h"
#include "audio.h"
#include "asr_client.h"

#define WIFI_CONNECT_TIMEOUT_MS 30000

static const char *TAG = "m1";
static bool s_got_ip = false;

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *event_data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "WiFi STA 启动，连接中...");
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_got_ip = false;
        ESP_LOGW(TAG, "WiFi 断开，重连中...");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)event_data;
        s_got_ip = true;
        ESP_LOGI(TAG, "WiFi 已连接，IP: " IPSTR, IP2STR(&e->ip_info.ip));
    }
}

static void wifi_init_sta(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &wifi_event_handler,
                                                        NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &wifi_event_handler,
                                                        NULL, NULL));

    wifi_config_t wifi_cfg = {0};
    strncpy((char *)wifi_cfg.sta.ssid, CONFIG_WIFI_SSID,
            sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, CONFIG_WIFI_PASSWORD,
            sizeof(wifi_cfg.sta.password) - 1);
    wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    if (strlen(CONFIG_WIFI_PASSWORD) > 0) {
        wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
}

static bool wait_for_ip(void)
{
    int64_t start = esp_timer_get_time();
    while (!s_got_ip) {
        if (esp_timer_get_time() - start > WIFI_CONNECT_TIMEOUT_MS * 1000LL) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return true;
}

static void ptt_init(void)
{
    gpio_config_t io = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << PIN_PTT),
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_LOGI(TAG, "=== ESP32 语音玩具 M1 ===");
    ESP_LOGI(TAG, "Mic: SCK=GPIO%d WS=GPIO%d SD=GPIO%d", PIN_MIC_SCK, PIN_MIC_WS, PIN_MIC_SD);
    ESP_LOGI(TAG, "PTT: GPIO%d (低电平有效)", PIN_PTT);
    ESP_LOGI(TAG, "ASR: %s", CONFIG_ASR_SERVER_URL);

    ptt_init();
    audio_init();
    wifi_init_sta();

    if (!wait_for_ip()) {
        ESP_LOGE(TAG, "WiFi 连接超时。请检查 SSID/密码，或运行 idf.py menuconfig 修改。");
        ESP_LOGE(TAG, "M1 需要联网才能做语音识别。");
    } else {
        ESP_LOGI(TAG, "就绪：按住 GPIO%d 按钮说话，松开后上传识别。", PIN_PTT);
    }

    bool prev_pressed = false;
    bool recording = false;
    int64_t press_start_us = 0;
    char asr_text[1024];

    for (;;) {
        bool pressed = (gpio_get_level(PIN_PTT) == PTT_ACTIVE_LEVEL);

        /* 按下：消抖后开始录音 */
        if (pressed && !prev_pressed) {
            vTaskDelay(pdMS_TO_TICKS(40));
            if (gpio_get_level(PIN_PTT) == PTT_ACTIVE_LEVEL) {
                audio_record_start();
                press_start_us = esp_timer_get_time();
                recording = true;
                printf("\n>>> 开始录音（最长 %d 秒，松手结束）\n", CONFIG_MAX_RECORD_SECONDS);
            }
        }

        /* 录音中：持续读 I2S；松手或超时则结束并上传 */
        if (recording) {
            audio_read_chunk();
            int64_t held_us = esp_timer_get_time() - press_start_us;
            bool timed_out = held_us > (int64_t)CONFIG_MAX_RECORD_SECONDS * 1000000LL;
            if (!pressed || timed_out) {
                size_t pcm_bytes = audio_pcm_bytes();
                size_t wav_len = audio_record_finish();
                recording = false;
                printf(">>> 录音结束，上传中...\n");

                if (pcm_bytes < 1600) {
                    printf(">>> 录音太短（<0.05 秒），已丢弃\n");
                } else if (!s_got_ip) {
                    printf(">>> WiFi 未连接，已丢弃\n");
                } else {
                    int duration_ms = 0;
                    if (asr_post(audio_get_buffer(), wav_len,
                                 asr_text, sizeof(asr_text), &duration_ms) == 0) {
                        printf(">>> 识别结果: %s\n", asr_text);
                        printf(">>> 音频时长: %d ms\n", duration_ms);
                    } else {
                        printf(">>> 识别失败，请查看上面的日志\n");
                    }
                }
            }
        }

        prev_pressed = pressed;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
