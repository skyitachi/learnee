/* INMP441 接线验证 demo
 * 不依赖 WiFi / 云端，只读 I2S 数据，把音量统计和原始样本打到串口。
 * 接线（与 docs/M1接线图.html 一致）：
 *   VDD -> 3V3, GND -> GND, L/R -> GND
 *   SCK -> GPIO41, WS -> GPIO42, SD -> GPIO40
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"

#define PIN_MIC_SCK   GPIO_NUM_41
#define PIN_MIC_WS    GPIO_NUM_42
#define PIN_MIC_SD    GPIO_NUM_40
#define PIN_PTT       GPIO_NUM_4
#define SAMPLE_RATE   16000

#define READ_FRAMES   1600               /* 100ms @ 16kHz */
#define READ_BYTES    (READ_FRAMES * 4)  /* stereo: 4 字节/帧 */
#define READS_PER_SEC 10

static const char *TAG = "mic_test";

static void print_bar(int rms)
{
    int bars = rms / 200;               /* 200 为一格，满格 8000 */
    if (bars > 40) {
        bars = 40;
    }
    putchar('|');
    for (int i = 0; i < bars; i++) {
        putchar('#');
    }
    for (int i = bars; i < 40; i++) {
        putchar('-');
    }
    putchar('|');
}

/* PTT 按键检测任务：内部上拉，低电平有效，10ms 轮询 + 40ms 消抖 */
static void ptt_task(void *arg)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_PTT,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));

    ESP_LOGI(TAG, "PTT 已初始化: GPIO%d (内部上拉, 低电平有效)", PIN_PTT);
    ESP_LOGI(TAG, "按下按键应看到 [PTT] 按下 / 松开 成对出现");

    /* 启动时先读实际电平，避免上电误报一次"松开" */
    bool stable = (gpio_get_level(PIN_PTT) != 0);
    bool candidate = stable;
    int candidate_ms = 0;
    int press_count = 0;

    for (;;) {
        bool level = (gpio_get_level(PIN_PTT) != 0);
        if (level != candidate) {
            candidate = level;
            candidate_ms = 0;
        } else if (level != stable) {
            candidate_ms += 10;
            if (candidate_ms >= 40) {
                stable = level;
                candidate_ms = 0;
                if (!stable) {
                    press_count++;
                    printf("[PTT] 按下 #%d (GPIO%d=0)\n", press_count, PIN_PTT);
                } else {
                    printf("[PTT] 松开\n");
                }
                fflush(stdout);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void app_main(void)
{
    xTaskCreate(ptt_task, "ptt_task", 2048, NULL, 5, NULL);

    i2s_chan_handle_t rx = NULL;
    /* 用 ESP-IDF 默认 DMA 配置（6 desc × 240 frame）；手工设 1024 会被驱动
     * 调整成 1023 并导致 read 一直超时读不到数据。 */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, NULL, &rx));

    /* 与 M1 固件完全一致的配置：Philips / 16bit / stereo，软件抽左声道 */
    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                       I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_MIC_SCK,
            .ws   = PIN_MIC_WS,
            .dout = I2S_GPIO_UNUSED,
            .din  = PIN_MIC_SD,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv   = false,
            },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(rx));

    ESP_LOGI(TAG, "=== INMP441 麦克风验证 ===");
    ESP_LOGI(TAG, "SCK=GPIO%d  WS=GPIO%d  SD=GPIO%d  %dHz 16bit stereo(取左声道)",
             PIN_MIC_SCK, PIN_MIC_WS, PIN_MIC_SD, SAMPLE_RATE);
    ESP_LOGI(TAG, "对着麦克风说话或拍手，观察音量条是否跳动");
    ESP_LOGI(TAG, "RMS=0 且样本全 0 -> 接线/供电问题；有底噪且说话时跳动 -> 正常");
    ESP_LOGI(TAG, "退出 monitor: Ctrl+]");

    static int16_t raw[READ_FRAMES * 2];   /* 静态区，不占 main task 栈 */

    int total_reads = 0;
    int empty_reads = 0;
    int reported = 0;
    int32_t max_peak = 0;
    int32_t sum_rms = 0;

    for (;;) {
        size_t got = 0;
        esp_err_t err = i2s_channel_read(rx, raw, READ_BYTES, &got,
                                         pdMS_TO_TICKS(500));
        total_reads++;

        if (err != ESP_OK || got == 0) {
            empty_reads++;
            if (total_reads <= 3) {
                ESP_LOGW(TAG, "I2S 读失败: err=0x%x, got=%u (若未接麦克风属正常)",
                         (int)err, (unsigned)got);
            }
        } else {
            int frames = (int)(got / 4);
            int64_t sum_sq = 0;
            int16_t mn = INT16_MAX, mx = INT16_MIN;
            for (int i = 0; i < frames; i++) {
                int16_t l = raw[i * 2];       /* L/R 接地，左声道即麦克风数据 */
                sum_sq += (int64_t)l * l;
                if (l < mn) mn = l;
                if (l > mx) mx = l;
            }
            int32_t rms = (int32_t)(sum_sq / frames);
            /* 整数平方根，避免依赖浮点库 */
            int32_t x = rms, y = 1;
            while (y <= x / y) {
                y++;
            }
            rms = y - 1;
            int32_t peak = (mx > -mn) ? mx : -mn;
            if (peak > max_peak) {
                max_peak = peak;
            }
            sum_rms += rms;
            reported++;

            /* 只打印一次原始样本，用来快速判断是否有数据 */
            if (total_reads == 1) {
                printf("首批左声道样本:");
                for (int i = 0; i < 12 && i < frames; i++) {
                    printf(" %d", raw[i * 2]);
                }
                printf("\n");
                printf("首批右声道样本:");
                for (int i = 0; i < 12 && i < frames; i++) {
                    printf(" %d", raw[i * 2 + 1]);
                }
                printf("\n");
                fflush(stdout);
            }
        }

        if (total_reads % READS_PER_SEC == 0) {
            int32_t avg_rms = reported ? sum_rms / reported : 0;
            printf("[%4ds] RMS=%5d  峰值=%6d  ", total_reads / READS_PER_SEC,
                   (int)avg_rms, (int)max_peak);
            print_bar(avg_rms);
            printf("  空读=%d/%d\n", empty_reads, total_reads);
            fflush(stdout);
            max_peak = 0;
            sum_rms = 0;
            reported = 0;
        }
    }
}
