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
#include "esp_adc/adc_oneshot.h"
#ifdef CONFIG_ASR_DIRECT_MODE
#include "esp_sntp.h"
#endif

#include "board.h"
#include "audio.h"
#include "asr_client.h"
#include "llm_client.h"
#include "tts_client.h"
#include "oled_panel.h"

#define WIFI_CONNECT_TIMEOUT_MS 30000
#define VOL_ADC_CHANNEL ADC_CHANNEL_6   /* GPIO7 = ADC1_CH6 */
#define VOL_SAMPLE_COUNT 8

static const char *TAG = "m1";
static bool s_got_ip = false;
static adc_oneshot_unit_handle_t s_vol_adc = NULL;

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *event_data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "WiFi STA 启动，连接中...");
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_got_ip = false;
        oled_panel_set_wifi(PANEL_WIFI_WAIT, NULL);
        ESP_LOGW(TAG, "WiFi 断开，重连中...");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)event_data;
        s_got_ip = true;
        char ip_str[16];
        snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&e->ip_info.ip));
        oled_panel_set_wifi(PANEL_WIFI_OK, ip_str);
        ESP_LOGI(TAG, "WiFi 已连接，IP: %s", ip_str);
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

    /* 限制最大发射功率到 10dBm（单位 0.25dBm，40=10dBm，是 API 允许的最小值）。
     * 降低 WiFi 发射瞬间的峰值电流，缓解外部供电时电压跌落导致的反复重启。
     * 必须在 esp_wifi_start() 之后调用。 */
    esp_err_t tx_pwr_ret = esp_wifi_set_max_tx_power(40);
    ESP_LOGI(TAG, "WiFi 最大发射功率设为 10dBm (ret=%d)", tx_pwr_ret);

    /* 按新功率重新连接一次，确保本次连接协商即以受限功率发射 */
    esp_wifi_connect();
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

#ifdef CONFIG_ASR_DIRECT_MODE
/* HTTPS 证书校验依赖正确时间：ESP32 断电后时钟从 2016 年起，必须先 NTP 对时 */
static void start_time_sync(void)
{
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_init();
    ESP_LOGI(TAG, "NTP 对时已启动");
}

static bool wait_for_time_sync(void)
{
    int64_t start = esp_timer_get_time();
    while (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) {
        if (esp_timer_get_time() - start > 15000000LL) {  /* 15 秒 */
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    return true;
}
#endif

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

/* 初始化 GPIO7 对应的 ADC1_CH6，用于读取模拟旋钮模块输出电压 */
static void volume_adc_init(void)
{
    adc_oneshot_unit_init_cfg_t init_cfg = {
        .unit_id = ADC_UNIT_1,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_cfg, &s_vol_adc));

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,          /* 模块 VCC 接 3.3V，量程约 0~3.3V */
        .bitwidth = ADC_BITWIDTH_DEFAULT,  /* S3 默认 12bit，0~4095 */
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_vol_adc, VOL_ADC_CHANNEL, &chan_cfg));
}

/* 读取多次取平均，映射为 0~100% 音量 */
static uint8_t volume_read_percent(void)
{
    int raw = 0;
    int sum = 0;
    for (int i = 0; i < VOL_SAMPLE_COUNT; i++) {
        if (adc_oneshot_read(s_vol_adc, VOL_ADC_CHANNEL, &raw) == ESP_OK) {
            sum += raw;
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
    int avg = sum / VOL_SAMPLE_COUNT;
    int percent = avg * 100 / 4095;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    return (uint8_t)percent;
}

/* 音量旋钮任务：独立于主循环，TTS 阻塞播报期间也能调音量 */
static void volume_knob_task(void *arg)
{
    uint8_t last = tts_client_get_volume();

    while (1) {
        uint8_t v = volume_read_percent();
        if (v != last) {
            /* 旋钮有抖动，变化 1% 就更新；若嫌敏感可把这里改成 >=2 */
            tts_client_set_volume(v);
            oled_panel_set_volume(v);
            printf(">>> 音量旋钮: %u%%\n", (unsigned)v);
            last = v;
        }
        vTaskDelay(pdMS_TO_TICKS(80));
    }
}

void app_main(void)
{
    /* printf 输出默认带缓冲，>>> 状态行可能卡在缓冲里刷不到串口；
     * 设为无缓冲，保证按键/录音/识别/回答各行实时可见。 */
    setvbuf(stdout, NULL, _IONBF, 0);

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_LOGI(TAG, "=== ESP32 语音玩具 M1 ===");
    ESP_LOGI(TAG, "Mic: SCK=GPIO%d WS=GPIO%d SD=GPIO%d", PIN_MIC_SCK, PIN_MIC_WS, PIN_MIC_SD);
    ESP_LOGI(TAG, "PTT: GPIO%d (低电平有效)", PIN_PTT);
    ESP_LOGI(TAG, "音量旋钮: GPIO%d ADC1_CH6 (模块 VCC 必须接 3.3V)", PIN_VOL_ADC);
#ifdef CONFIG_ASR_DIRECT_MODE
    ESP_LOGI(TAG, "ASR: 直连 DeepSeek 公网");
    if (strlen(CONFIG_DEEPSEEK_API_KEY) == 0) {
        ESP_LOGE(TAG, "API Key 未配置！请运行 idf.py menuconfig 填写 DEEPSEEK_API_KEY。");
    }
#else
    ESP_LOGI(TAG, "ASR: 代理 %s", CONFIG_ASR_SERVER_URL);
#endif

    ptt_init();
    volume_adc_init();
    tts_client_set_volume(volume_read_percent());  /* 开机音量跟随旋钮当前位置 */
    audio_init();
    tts_client_init();
    if (!oled_panel_init()) {
        ESP_LOGE(TAG, "OLED 初始化失败（检查 CLK=15 MOSI=16 DC=17 CS=18），状态将只在串口输出");
    }
    oled_panel_set_amp(PANEL_AMP_READY);
    oled_panel_set_volume(tts_client_get_volume());
    oled_panel_set_state(PANEL_ST_IDLE);
    xTaskCreate(volume_knob_task, "vol_knob", 2048, NULL, 5, NULL);
    wifi_init_sta();

    if (!wait_for_ip()) {
        ESP_LOGE(TAG, "WiFi 连接超时。请检查 SSID/密码，或运行 idf.py menuconfig 修改。");
        ESP_LOGE(TAG, "M1 需要联网才能做语音识别。");
    } else {
#ifdef CONFIG_ASR_DIRECT_MODE
        start_time_sync();
        if (!wait_for_time_sync()) {
            ESP_LOGW(TAG, "NTP 对时超时，HTTPS 证书校验可能失败（仍会尝试请求）。");
        } else {
            ESP_LOGI(TAG, "时间同步完成");
        }
#endif
        ESP_LOGI(TAG, "就绪：按住 GPIO%d 按钮说话，松开后上传识别。", PIN_PTT);
    }

    bool prev_pressed = false;
    bool recording = false;
    int64_t press_start_us = 0;
    /* 静态区，不占 main task 栈；sizeof 仍为数组长度 */
    static char asr_text[1024];
    static char llm_answer[512];

    for (;;) {
        bool pressed = (gpio_get_level(PIN_PTT) == PTT_ACTIVE_LEVEL);

        /* 按下：消抖后开始录音 */
        if (pressed && !prev_pressed) {
            vTaskDelay(pdMS_TO_TICKS(40));
            if (gpio_get_level(PIN_PTT) == PTT_ACTIVE_LEVEL) {
                audio_record_start();
                press_start_us = esp_timer_get_time();
                recording = true;
                oled_panel_set_state(PANEL_ST_LISTEN);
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
                oled_panel_set_state(PANEL_ST_ASR);
                printf(">>> 录音结束，上传中...\n");

                if (pcm_bytes < 1600) {
                    printf(">>> 录音太短（<0.05 秒），已丢弃\n");
                    oled_panel_set_state(PANEL_ST_IDLE);
                } else if (!s_got_ip) {
                    printf(">>> WiFi 未连接，已丢弃\n");
                    oled_panel_set_state(PANEL_ST_IDLE);
                } else {
                    int duration_ms = 0;
                    if (asr_post(audio_get_buffer(), wav_len,
                                 asr_text, sizeof(asr_text), &duration_ms) == 0) {
                        printf(">>> 识别结果: %s\n", asr_text);
                        printf(">>> 音频时长: %d ms\n", duration_ms);

                        /* 识别文字交给 DeepSeek，回答打到串口并播报 */
                        oled_panel_set_state(PANEL_ST_THINK);
                        printf(">>> 请求 DeepSeek 回答中...\n");
                        int64_t t0 = esp_timer_get_time();
                        if (llm_client_ask(asr_text, llm_answer, sizeof(llm_answer)) == 0) {
                            printf(">>> DeepSeek 回答: %s\n", llm_answer);
                            printf(">>> LLM 耗时: %d ms\n",
                                   (int)((esp_timer_get_time() - t0) / 1000));

                            /* DeepSeek 有数据返回 -> 屏幕加一条提示（3 秒后消失） */
                            oled_panel_show_hint("收到回答", 3000);

                            /* TTS 合成并播放（同步阻塞到播完）：播报前先刷新面板，
                             * 否则阻塞期间主循环的 tick 跑不到，状态上不了屏 */
                            oled_panel_set_state(PANEL_ST_SPEAK);
                            oled_panel_set_amp(PANEL_AMP_PLAYING);
                            oled_panel_tick();
                            printf(">>> 语音播报中...\n");
                            if (tts_client_speak(llm_answer) == 0) {
                                printf(">>> 播报完成\n");
                            } else {
                                printf(">>> TTS 失败，请查看上面的日志\n");
                            }
                            oled_panel_set_amp(PANEL_AMP_READY);
                        } else {
                            printf(">>> LLM 请求失败，请查看上面的日志\n");
                        }
                    } else {
                        printf(">>> 识别失败，请查看上面的日志\n");
                    }
                    oled_panel_set_state(PANEL_ST_IDLE);
                }
            }
        }

        prev_pressed = pressed;
        oled_panel_tick();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
