#include <stdio.h>
#include <string.h>
#include <stdarg.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "ssd1306.h"

static const char *TAG = "oled_test";

/* 屏幕上 4 行日志区（page 4~7），每行最多 20 字符 */
#define LOG_LINES  4
#define LOG_WIDTH  20
static char s_logs[LOG_LINES][LOG_WIDTH + 1];
static uint8_t s_log_head = 0;   /* 下一条写入位置 */

static char s_wifi_status[LOG_WIDTH + 1] = "WiFi: init";
static char s_ip_addr[LOG_WIDTH + 1] = "IP: ---";

/* 写日志到环形缓冲，最新一条在最后一行 */
static void log_line(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_logs[s_log_head], LOG_WIDTH + 1, fmt, ap);
    va_end(ap);
    s_log_head = (s_log_head + 1) % LOG_LINES;
}

/* 汉字验证画面：4 行 16x16 汉字占满 128x64，第 4 行每秒切换证明刷新正常 */
static void render(uint8_t tick)
{
    ssd1306_clear();
    ssd1306_hanzi_text(0, 0, "你好世界");
    ssd1306_hanzi_text(2, 0, "语音识别");
    ssd1306_hanzi_text(4, 0, "播报就绪");
    ssd1306_hanzi_text(6, 0, (tick & 1) ? "聆听中" : "请按按键");
    ssd1306_flush();
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *event_data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        snprintf(s_wifi_status, sizeof(s_wifi_status), "WiFi: connecting");
        log_line("STA start");
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        snprintf(s_wifi_status, sizeof(s_wifi_status), "WiFi: disconnected");
        log_line("WiFi lost, retry");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)event_data;
        snprintf(s_wifi_status, sizeof(s_wifi_status), "WiFi: connected");
        snprintf(s_ip_addr, sizeof(s_ip_addr), "IP: " IPSTR, IP2STR(&e->ip_info.ip));
        log_line("Got IP addr");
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

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_LOGI(TAG, "=== SPI OLED 汉字验证（16x16 软件点阵字库）===");
    ESP_LOGI(TAG, "CLK=GPIO15 MOSI=GPIO16 DC=GPIO17 CS1=GPIO18 (J1 左排 8/9/10/11)");
    ESP_LOGI(TAG, "CS2 接 3V3、FSO 悬空；不依赖硬件字库芯片，汉字点阵离线生成写进固件");

    if (!ssd1306_init()) {
        ESP_LOGE(TAG, "屏幕初始化失败，停止");
        return;
    }

    uint8_t tick = 0;
    render(tick);
    ESP_LOGI(TAG, "汉字画面已显示：你好世界 / 语音识别 / 播报就绪 / (请按按键<->聆听中)");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        render(++tick);
    }
}
