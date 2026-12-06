/* MAX98357A 功放验证 demo —— 不依赖 WiFi / 云端，只输出测试音
 *
 * 接线（与 docs/M1接线图.html 第 3 页一致）：
 *   BCLK -> GPIO12 (J1-18)
 *   LRC  -> GPIO13 (J1-19)
 *   DIN  -> GPIO14 (J1-20)
 *   VIN  -> 5V (J1-21)，GND -> GND（不可接 3V3）
 *   SPK+ / SPK- 接喇叭，两端都不可接 GND、不可互碰
 *
 * 用 I2S1 TX，与麦克风占用的 I2S0 RX 完全分开。
 * 采样率 24kHz，与 DeepSeek TTS 返回的 PCM 一致。
 * 左右声道填相同数据：无论 SD 脚配成左/右/混合都能出声。
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "driver/i2s_std.h"

#define PIN_AMP_BCLK  GPIO_NUM_12
#define PIN_AMP_LRC   GPIO_NUM_13
#define PIN_AMP_DIN   GPIO_NUM_14
#define SAMPLE_RATE   24000
#define TONE_HZ       440
#define CHUNK_MS      100
#define BEEP_MS       500
#define BEEP_COUNT    5
#define AMPLITUDE     8000          /* 16bit 满量程 32767，留足余量不刺耳 */

#define FRAMES_PER_CHUNK (SAMPLE_RATE * CHUNK_MS / 1000)

static const char *TAG = "amp_test";
static i2s_chan_handle_t s_tx = NULL;
static int16_t s_audio[FRAMES_PER_CHUNK * 2];   /* stereo 交错，静态区不占栈 */

/* 生成 440Hz 正弦波，左右声道同值 */
static void fill_tone(void)
{
    for (int i = 0; i < FRAMES_PER_CHUNK; i++) {
        double phase = 2.0 * 3.141592653589793 * TONE_HZ * i / SAMPLE_RATE;
        int16_t v = (int16_t)(AMPLITUDE * sin(phase));
        s_audio[i * 2]     = v;   /* 左 */
        s_audio[i * 2 + 1] = v;   /* 右 */
    }
}

static void fill_silence(void)
{
    memset(s_audio, 0, sizeof(s_audio));
}

static void play_chunks(int count)
{
    for (int c = 0; c < count; c++) {
        size_t written = 0;
        esp_err_t err = i2s_channel_write(s_tx, s_audio, sizeof(s_audio),
                                          &written, pdMS_TO_TICKS(200));
        if (err != ESP_OK || written < sizeof(s_audio)) {
            ESP_LOGW(TAG, "写 I2S 不完整: err=0x%x, written=%u/%u",
                     (int)err, (unsigned)written, (unsigned)sizeof(s_audio));
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== MAX98357A 功放验证 ===");
    ESP_LOGI(TAG, "BCLK=GPIO%d  LRC=GPIO%d  DIN=GPIO%d  %dHz 16bit stereo",
             PIN_AMP_BCLK, PIN_AMP_LRC, PIN_AMP_DIN, SAMPLE_RATE);
    ESP_LOGI(TAG, "VIN 接 5V；喇叭两端都不接 GND");
    ESP_LOGI(TAG, "3 秒后开始播放 %d 声 %dHz 测试音（每声 %dms）",
             BEEP_COUNT, TONE_HZ, BEEP_MS);

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &s_tx, NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                        I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_AMP_BCLK,
            .ws   = PIN_AMP_LRC,
            .dout = PIN_AMP_DIN,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv   = false,
            },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_tx, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(s_tx));
    ESP_LOGI(TAG, "I2S1 TX 就绪");

    vTaskDelay(pdMS_TO_TICKS(3000));

    fill_tone();
    for (int n = 0; n < BEEP_COUNT; n++) {
        ESP_LOGI(TAG, "嘟 %d/%d", n + 1, BEEP_COUNT);
        play_chunks(BEEP_MS / CHUNK_MS);       /* 发声 */
        fill_silence();
        play_chunks(4);                        /* 400ms 静音间隔 */
        fill_tone();
    }

    ESP_LOGI(TAG, "=== 测试结束，未听到声音请检查：VIN 是否接 5V、喇叭是否接 SPK+/-、SD 脚是否需接 VIN ===");
    i2s_channel_disable(s_tx);
    i2s_del_channel(s_tx);
}
