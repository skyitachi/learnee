#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "driver/i2s_std.h"

#include "board.h"
#include "audio.h"

#define WAV_HEADER_SIZE 44
#define READ_CHUNK_BYTES 4096

static const char *TAG = "audio";

static i2s_chan_handle_t s_rx_handle = NULL;
static uint8_t *s_buf = NULL;
static size_t s_buf_cap = 0;
static size_t s_written = 0;   /* PCM 字节数（不含 WAV 头） */
static uint8_t s_raw[READ_CHUNK_BYTES];  /* I2S 原始交错数据（内部 RAM） */

typedef struct __attribute__((packed)) {
    char     riff[4];
    uint32_t chunk_size;
    char     wave[4];
    char     fmt[4];
    uint32_t fmt_size;
    uint16_t audio_format;
    uint16_t num_channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    char     data[4];
    uint32_t data_size;
} wav_header_t;

void audio_init(void)
{
    s_buf_cap = (CONFIG_MAX_RECORD_SECONDS + 1) * SAMPLE_RATE_HZ * 2;
    s_buf = heap_caps_malloc(s_buf_cap, MALLOC_CAP_SPIRAM);
    if (s_buf == NULL) {
        ESP_LOGE(TAG, "PSRAM 分配 %u 字节失败，检查是否启用八线 PSRAM", (unsigned)s_buf_cap);
        abort();
    }
    ESP_LOGI(TAG, "录音缓冲 %u 字节（PSRAM）", (unsigned)s_buf_cap);

    /* 用 ESP-IDF 默认 DMA 配置。手设 dma_frame_num=1024 会被驱动调成 1023，
     * 导致 i2s_channel_read() 一直超时读不到数据（mic_test 已验证）。 */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, NULL, &s_rx_handle));

    /* INMP441 是标准 Philips I2S，L/R 接地时数据在左声道。
     * 这里故意用 STEREO 读：ESP-IDF 的 16bit MONO 模式在线上会字节交换，
     * 采成 stereo 后在 audio_read_chunk() 里软件抽左声道，避开这个坑。 */
    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE_HZ),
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

    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx_handle, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(s_rx_handle));
    ESP_LOGI(TAG, "I2S0 RX 就绪: %d Hz / 16bit / stereo 读 -> 软件抽左声道", SAMPLE_RATE_HZ);
}

void audio_rx_suspend(void)
{
    if (s_rx_handle != NULL) {
        i2s_channel_disable(s_rx_handle);
    }
}

void audio_rx_resume(void)
{
    if (s_rx_handle != NULL) {
        i2s_channel_enable(s_rx_handle);
    }
}

void audio_record_start(void)
{
    s_written = 0;
    /* 丢掉 DMA 里残留的旧数据 */
    uint8_t scratch[READ_CHUNK_BYTES];
    size_t got = 0;
    while (i2s_channel_read(s_rx_handle, scratch, sizeof(scratch), &got, 0) == ESP_OK && got > 0) {
        got = 0;
    }
}

size_t audio_read_chunk(void)
{
    size_t room = s_buf_cap - WAV_HEADER_SIZE - s_written;
    if (room < 2) {
        return 0;
    }
    /* 每帧 4 字节（L/R 各 16bit），只读得下 room 字节的帧数 */
    size_t want = READ_CHUNK_BYTES < room * 2 ? READ_CHUNK_BYTES : room * 2;
    want &= ~(size_t)3;
    if (want == 0) {
        return 0;
    }

    size_t got = 0;
    esp_err_t err = i2s_channel_read(s_rx_handle, s_raw, want, &got, pdMS_TO_TICKS(20));
    if (err != ESP_OK) {
        return 0;
    }

    size_t frames = got / 4;
    for (size_t i = 0; i < frames; i++) {
        memcpy(s_buf + WAV_HEADER_SIZE + s_written, s_raw + i * 4, 2);
        s_written += 2;
    }
    return frames * 2;
}

size_t audio_record_finish(void)
{
    wav_header_t h;
    memset(&h, 0, sizeof(h));
    memcpy(h.riff, "RIFF", 4);
    h.chunk_size = 36 + s_written;
    memcpy(h.wave, "WAVE", 4);
    memcpy(h.fmt, "fmt ", 4);
    h.fmt_size = 16;
    h.audio_format = 1;             /* PCM */
    h.num_channels = 1;
    h.sample_rate = SAMPLE_RATE_HZ;
    h.byte_rate = SAMPLE_RATE_HZ * 2;
    h.block_align = 2;
    h.bits_per_sample = 16;
    memcpy(h.data, "data", 4);
    h.data_size = s_written;
    memcpy(s_buf, &h, WAV_HEADER_SIZE);

    /* 音量诊断：判断录音里到底有没有采到人声
     * 参考（mic_test 实测）：安静底噪 RMS≈150~250，说话时 RMS 上千、峰值几千~上万 */
    uint64_t sum_sq = 0;
    int16_t peak = 0;
    size_t samples = s_written / 2;
    const int16_t *pcm = (const int16_t *)(s_buf + WAV_HEADER_SIZE);
    for (size_t i = 0; i < samples; i++) {
        int32_t v = pcm[i];
        sum_sq += (uint64_t)(v * v);
        int16_t av = v < 0 ? (int16_t)-v : v;
        if (av > peak) peak = av;
    }
    uint32_t rms = samples ? (uint32_t)sqrtf((float)((double)sum_sq / samples)) : 0;
    ESP_LOGI(TAG, "录音结束: %u 字节 PCM, %.1f 秒 | 音量诊断 RMS=%u 峰值=%d",
             (unsigned)s_written, (float)s_written / (SAMPLE_RATE_HZ * 2),
             (unsigned)rms, (int)peak);
    return WAV_HEADER_SIZE + s_written;
}

uint8_t *audio_get_buffer(void)
{
    return s_buf;
}

size_t audio_pcm_bytes(void)
{
    return s_written;
}
