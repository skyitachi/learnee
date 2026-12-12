#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "driver/i2s_std.h"

#include "board.h"
#include "audio.h"
#include "tts_client.h"

#define TTS_URL        "https://api.deepseek.com/v1/tools/tts"
#define TTS_SAMPLE_RATE 24000
#define PIN_AMP_BCLK    GPIO_NUM_12
#define PIN_AMP_LRC     GPIO_NUM_13
#define PIN_AMP_DIN     GPIO_NUM_14
#define TTS_PCM_MAX     (600 * 1024)   /* 30 字回答约 2~3 秒 = 100~150KB，留足余量 */
#define CHUNK_FRAMES    240            /* 每次写 I2S 的帧数（10ms @24kHz） */

static const char *TAG = "tts";
static i2s_chan_handle_t s_tx = NULL;

/* 软件音量百分比：0=静音，100=原始音量，默认 80% 避免破音 */
static uint8_t s_volume_percent = 80;

/* 接收缓冲放 PSRAM：音频动辄上百 KB，放栈上会触发 main task 栈溢出 */
static uint8_t *s_pcm = NULL;
static size_t  s_pcm_len = 0;
static size_t  s_pcm_cap = 0;
static bool    s_overflow = false;

void tts_client_set_volume(uint8_t percent)
{
    s_volume_percent = percent > 100 ? 100 : percent;
}

uint8_t tts_client_get_volume(void)
{
    return s_volume_percent;
}

void tts_client_init(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &s_tx, NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(TTS_SAMPLE_RATE),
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
    /* 关键：I2S1 不要一直 enable！S3 上 I2S0/I2S1 同时以 master 运行会共享时钟资源，
     * 导致 I2S0 RX（麦克风）读到全 0。只在 TTS 播放时临时 enable，播完立即 disable。 */
    ESP_LOGI(TAG, "I2S1 TX 就绪（未使能）: BCLK=%d LRC=%d DIN=%d %dHz",
             PIN_AMP_BCLK, PIN_AMP_LRC, PIN_AMP_DIN, TTS_SAMPLE_RATE);
}

/* 响应是二进制 PCM，必须在事件回调里收集（perform 之后 read 读不到） */
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        size_t room = s_pcm_cap - s_pcm_len;
        if ((size_t)evt->data_len <= room) {
            memcpy(s_pcm + s_pcm_len, evt->data, evt->data_len);
            s_pcm_len += evt->data_len;
        } else {
            /* 超出上限：截断并标记失败，不播放半截音频 */
            s_overflow = true;
        }
    }
    return ESP_OK;
}

static char *build_request_body(const char *text)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "text", text);
    cJSON_AddStringToObject(root, "voice_id", "stella");
    cJSON_AddStringToObject(root, "format", "pcm");
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return body;
}

/* 把 mono PCM 复制成 stereo 帧（左=右=同一 mono 样本），分块写 I2S1 */
static int play_pcm(const uint8_t *pcm, size_t len)
{
    if (len < 2) {
        return -1;
    }
    size_t frames = len / 2;                 /* 16bit mono，每样本 2 字节 */
    static int16_t stereo[CHUNK_FRAMES * 2]; /* 静态区，不占栈 */
    const int16_t *src = (const int16_t *)pcm;

    size_t done = 0;
    while (done < frames) {
        size_t n = frames - done;
        if (n > CHUNK_FRAMES) {
            n = CHUNK_FRAMES;
        }
        for (size_t i = 0; i < n; i++) {
            int32_t v = src[done + i];
            v = v * s_volume_percent / 100;   /* 软件音量：线性缩放 */
            if (v > 32767)  v = 32767;        /* 防止超过 int16 范围导致破音/溢出 */
            if (v < -32768) v = -32768;
            stereo[i * 2]     = (int16_t)v;   /* L */
            stereo[i * 2 + 1] = (int16_t)v;   /* R */
        }
        size_t written = 0;
        esp_err_t err = i2s_channel_write(s_tx, stereo, n * 4, &written,
                                          pdMS_TO_TICKS(2000));
        if (err != ESP_OK || written < n * 4) {
            ESP_LOGE(TAG, "I2S 写入失败: err=0x%x, %u/%u",
                     (int)err, (unsigned)written, (unsigned)(n * 4));
            return -1;
        }
        done += n;
    }
    return 0;
}

int tts_client_speak(const char *text)
{
    int ret = -1;
    char *body = NULL;
    esp_http_client_handle_t client = NULL;

    if (text == NULL || *text == '\0') {
        ESP_LOGW(TAG, "文本为空，跳过 TTS");
        return -1;
    }
    if (s_tx == NULL) {
        ESP_LOGE(TAG, "I2S1 未初始化，请先调用 tts_client_init()");
        return -1;
    }

    /* 每次请求重新分配 PSRAM，播完释放；避免长期占用 */
    s_pcm = heap_caps_malloc(TTS_PCM_MAX, MALLOC_CAP_SPIRAM);
    if (s_pcm == NULL) {
        ESP_LOGE(TAG, "PSRAM 分配 %d 字节失败", TTS_PCM_MAX);
        return -1;
    }
    s_pcm_len = 0;
    s_pcm_cap = TTS_PCM_MAX;
    s_overflow = false;

    body = build_request_body(text);
    if (body == NULL) {
        ESP_LOGE(TAG, "构造请求 JSON 失败");
        goto cleanup;
    }

    esp_http_client_config_t cfg = {
        .url = TTS_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 60000,
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_event_handler,
    };
    client = esp_http_client_init(&cfg);
    if (client == NULL) {
        ESP_LOGE(TAG, "http client 初始化失败");
        goto cleanup;
    }
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Authorization",
                               "Bearer " CONFIG_DEEPSEEK_API_KEY);
    esp_http_client_set_post_field(client, body, (int)strlen(body));

    esp_err_t err = esp_http_client_perform(client);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP 请求失败: %s", esp_err_to_name(err));
        goto cleanup;
    }
    int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        ESP_LOGE(TAG, "HTTP 状态 %d: %.200s", status,
                 s_pcm_len > 0 ? (char *)s_pcm : "");
        goto cleanup;
    }
    if (s_overflow) {
        ESP_LOGE(TAG, "音频超过 %d 字节上限，放弃播放", TTS_PCM_MAX);
        goto cleanup;
    }
    if (s_pcm_len < 2) {
        ESP_LOGE(TAG, "响应无音频数据（%u 字节）", (unsigned)s_pcm_len);
        goto cleanup;
    }

    ESP_LOGI(TAG, "收到 PCM %u 字节，%.1f 秒，开始播放",
             (unsigned)s_pcm_len, (float)s_pcm_len / (TTS_SAMPLE_RATE * 2));
    /* 关键：S3 上 I2S0 RX 与 I2S1 TX 同时以 master 运行会抢共享时钟资源，
     * 导致功放无声（日志无错但没声音）。播放前先关掉麦克风 I2S0，
     * 让 I2S1 独占时钟（和 amp_test 验证过的场景一致），播完再恢复麦克风。 */
    audio_rx_suspend();
    ESP_ERROR_CHECK(i2s_channel_enable(s_tx));
    int play_ret = play_pcm(s_pcm, s_pcm_len);
    ESP_ERROR_CHECK(i2s_channel_disable(s_tx));
    audio_rx_resume();
    if (play_ret != 0) {
        goto cleanup;
    }
    ret = 0;

cleanup:
    if (client != NULL) {
        esp_http_client_cleanup(client);
    }
    if (body != NULL) {
        cJSON_free(body);
    }
    if (s_pcm != NULL) {
        heap_caps_free(s_pcm);
        s_pcm = NULL;
    }
    return ret;
}
