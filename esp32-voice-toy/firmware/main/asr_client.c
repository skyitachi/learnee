#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

#include "asr_client.h"

#ifdef CONFIG_ASR_DIRECT_MODE
#define ASR_URL "https://api.deepseek.com/v1/tools/asr"
#else
#define ASR_URL CONFIG_ASR_SERVER_URL
#endif

#define BOUNDARY "----ESP32VoiceToyBoundary7d1a"
#define RESP_CAP 4096

static const char *TAG = "asr";

/* 响应收集上下文：通过 cfg.user_data 传给事件回调，避免静态全局，
 * 让 asr_post 可重入/并发调用。 */
typedef struct {
    char *buf;
    int   cap;
    int   len;
} resp_ctx_t;

/* 同步 perform() 模式下 read() 读不到响应体，必须在事件回调里收集。
 * deepseek_chat demo 已验证这一行为。 */
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0 &&
        evt->user_data != NULL) {
        resp_ctx_t *ctx = (resp_ctx_t *)evt->user_data;
        int room = ctx->cap - 1 - ctx->len;
        if (room > 0) {
            int n = evt->data_len < room ? evt->data_len : room;
            memcpy(ctx->buf + ctx->len, evt->data, n);
            ctx->len += n;
            ctx->buf[ctx->len] = '\0';
        }
    }
    return ESP_OK;
}

int asr_post(const uint8_t *wav, size_t wav_len,
             char *out_text, size_t out_text_cap,
             int *out_duration_ms)
{
    int ret = -1;
    char *multipart = NULL;
    char *resp = NULL;
    esp_http_client_handle_t client = NULL;

    if (out_text_cap > 0) {
        out_text[0] = '\0';
    }

    const char *head_fmt =
        "--" BOUNDARY "\r\n"
        "Content-Disposition: form-data; name=\"file\"; filename=\"speech.wav\"\r\n"
        "Content-Type: audio/wav\r\n"
        "\r\n";
    const char *tail_fmt = "\r\n--" BOUNDARY "--\r\n";
    size_t head_len = strlen(head_fmt);
    size_t tail_len = strlen(tail_fmt);
    size_t body_len = head_len + wav_len + tail_len;

    multipart = heap_caps_malloc(body_len, MALLOC_CAP_SPIRAM);
    if (multipart == NULL) {
        ESP_LOGE(TAG, "multipart 缓冲分配失败 (%u)", (unsigned)body_len);
        goto cleanup;
    }
    memcpy(multipart, head_fmt, head_len);
    memcpy(multipart + head_len, wav, wav_len);
    memcpy(multipart + head_len + wav_len, tail_fmt, tail_len);

    resp = heap_caps_malloc(RESP_CAP, MALLOC_CAP_SPIRAM);
    if (resp == NULL) {
        ESP_LOGE(TAG, "响应缓冲分配失败");
        goto cleanup;
    }
    resp[0] = '\0';
    resp_ctx_t ctx = { .buf = resp, .cap = RESP_CAP, .len = 0 };

    esp_http_client_config_t cfg = {
        .url = ASR_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 60000,
        .buffer_size = 2048,
        .buffer_size_tx = 4096,
        .is_async = false,
        .event_handler = http_event_handler,
        .user_data = &ctx,
#ifdef CONFIG_ASR_DIRECT_MODE
        /* 直连公网：用 CA 证书 bundle 校验服务端，防止中间人攻击 */
        .crt_bundle_attach = esp_crt_bundle_attach,
#endif
    };
    client = esp_http_client_init(&cfg);
    if (client == NULL) {
        ESP_LOGE(TAG, "http client 初始化失败");
        goto cleanup;
    }

    char content_type[128];
    snprintf(content_type, sizeof(content_type),
             "multipart/form-data; boundary=%s", BOUNDARY);
    esp_http_client_set_header(client, "Content-Type", content_type);
#ifdef CONFIG_ASR_DIRECT_MODE
    esp_http_client_set_header(client, "Authorization",
                               "Bearer " CONFIG_DEEPSEEK_API_KEY);
#endif
    esp_http_client_set_post_field(client, multipart, (int)body_len);

    ESP_LOGI(TAG, "POST %s (%u 字节)", ASR_URL, (unsigned)body_len);
    esp_err_t err = esp_http_client_perform(client);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP 请求失败: %s", esp_err_to_name(err));
        goto cleanup;
    }

    int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        ESP_LOGE(TAG, "HTTP 状态 %d: %.200s", status, resp);
        goto cleanup;
    }
    if (ctx.len == 0) {
        ESP_LOGE(TAG, "响应为空（HTTP 状态 %d）", status);
        goto cleanup;
    }
    ESP_LOGD(TAG, "响应: %s", resp);

    cJSON *root = cJSON_Parse(resp);
    if (root == NULL) {
        ESP_LOGE(TAG, "响应不是合法 JSON: %.200s", resp);
        goto cleanup;
    }
    cJSON *text = cJSON_GetObjectItemCaseSensitive(root, "text");
    if (!cJSON_IsString(text) || text->valuestring == NULL) {
        ESP_LOGE(TAG, "响应缺少 text 字段: %.200s", resp);
        cJSON_Delete(root);
        goto cleanup;
    }
    snprintf(out_text, out_text_cap, "%s", text->valuestring);

    if (out_duration_ms != NULL) {
        cJSON *dur = cJSON_GetObjectItemCaseSensitive(root, "duration_ms");
        *out_duration_ms = (cJSON_IsNumber(dur) ? (int)dur->valuedouble : 0);
    }

    cJSON_Delete(root);
    ret = 0;

cleanup:
    if (client != NULL) {
        esp_http_client_cleanup(client);
    }
    if (multipart != NULL) {
        heap_caps_free(multipart);
    }
    if (resp != NULL) {
        heap_caps_free(resp);
    }
    return ret;
}
