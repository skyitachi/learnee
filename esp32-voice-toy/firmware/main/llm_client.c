#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

#include "llm_client.h"

#define CHAT_URL "https://api.deepseek.com/chat/completions"
#define RESP_CAP (64 * 1024)
#define SYSTEM_PROMPT \
    "你是一个桌面小人偶。用一句口语化的中文回答，不要 Markdown，不超过 30 个字。"

static const char *TAG = "llm";

/* 大缓冲放静态区，不占调用者任务栈（deepseek_chat demo 经验） */
static char s_resp[RESP_CAP];
static int  s_resp_len;

/* 响应必须在事件回调里收集：同步 perform() 之后 read() 读不到响应体 */
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        int room = RESP_CAP - 1 - s_resp_len;
        if (room > 0) {
            int n = evt->data_len < room ? evt->data_len : room;
            memcpy(s_resp + s_resp_len, evt->data, n);
            s_resp_len += n;
            s_resp[s_resp_len] = '\0';
        }
    }
    return ESP_OK;
}

static char *build_request_body(const char *question)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "model", "deepseek-flash");

    cJSON *messages = cJSON_AddArrayToObject(root, "messages");
    cJSON *sys = cJSON_CreateObject();
    cJSON_AddStringToObject(sys, "role", "system");
    cJSON_AddStringToObject(sys, "content", SYSTEM_PROMPT);
    cJSON_AddItemToArray(messages, sys);

    cJSON *usr = cJSON_CreateObject();
    cJSON_AddStringToObject(usr, "role", "user");
    cJSON_AddStringToObject(usr, "content", question);
    cJSON_AddItemToArray(messages, usr);

    cJSON_AddNumberToObject(root, "max_tokens", 100);
    cJSON_AddBoolToObject(root, "stream", cJSON_False);
    /* deepseek-flash 默认开思考模式，reasoning chunk 既慢又撑爆缓冲，明确关掉 */
    cJSON *thinking = cJSON_CreateObject();
    cJSON_AddStringToObject(thinking, "type", "disabled");
    cJSON_AddItemToObject(root, "thinking", thinking);

    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return body;
}

int llm_client_ask(const char *question, char *out_text, size_t out_text_cap)
{
    int ret = -1;
    char *body = NULL;
    esp_http_client_handle_t client = NULL;

    if (out_text_cap > 0) {
        out_text[0] = '\0';
    }
    s_resp_len = 0;
    s_resp[0] = '\0';

    if (question == NULL || *question == '\0') {
        ESP_LOGW(TAG, "问题为空，跳过 LLM");
        goto cleanup;
    }

    body = build_request_body(question);
    if (body == NULL) {
        ESP_LOGE(TAG, "构造请求 JSON 失败");
        goto cleanup;
    }

    esp_http_client_config_t cfg = {
        .url = CHAT_URL,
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
        ESP_LOGE(TAG, "HTTP 状态 %d: %.200s", status, s_resp);
        goto cleanup;
    }
    if (s_resp_len == 0) {
        ESP_LOGE(TAG, "响应为空（HTTP 状态 %d）", status);
        goto cleanup;
    }

    /* 兼容两种返回（deepseek_chat demo 已验证）：
     * 1) 非流式 JSON: {"choices":[{"message":{"content":"..."}}]}
     * 2) SSE 流式:     data: {"choices":[{"delta":{"content":"..."}}]}
     *    即便请求里写了 stream:false，模型仍可能吐 SSE chunk，必须都支持。 */
    if (strstr(s_resp, "data:") != NULL) {
        char *line = strtok(s_resp, "\r\n");
        size_t used = 0;
        int chunks = 0;
        while (line != NULL) {
            char *p = line;
            while (*p == ' ') p++;
            if (strncmp(p, "data:", 5) == 0) {
                p += 5;
                while (*p == ' ') p++;
                if (strncmp(p, "[DONE]", 6) != 0 && *p != '\0') {
                    cJSON *chunk = cJSON_Parse(p);
                    if (chunk != NULL) {
                        cJSON *ch = cJSON_GetObjectItemCaseSensitive(chunk, "choices");
                        cJSON *first = cJSON_IsArray(ch) ? cJSON_GetArrayItem(ch, 0) : NULL;
                        cJSON *delta = first ? cJSON_GetObjectItemCaseSensitive(first, "delta") : NULL;
                        cJSON *piece = delta ? cJSON_GetObjectItemCaseSensitive(delta, "content") : NULL;
                        if (cJSON_IsString(piece) && piece->valuestring != NULL &&
                            used + strlen(piece->valuestring) < out_text_cap - 1) {
                            size_t n = strlen(piece->valuestring);
                            memcpy(out_text + used, piece->valuestring, n);
                            used += n;
                            out_text[used] = '\0';
                            chunks++;
                        }
                        cJSON_Delete(chunk);
                    }
                }
            }
            line = strtok(NULL, "\r\n");
        }
        if (chunks == 0) {
            ESP_LOGE(TAG, "SSE 未提取到内容: 响应 %.200s", s_resp);
            goto cleanup;
        }
        ESP_LOGI(TAG, "流式拼接 %d 个 chunk", chunks);
    } else {
        cJSON *root = cJSON_Parse(s_resp);
        if (root == NULL) {
            ESP_LOGE(TAG, "响应不是合法 JSON: %.200s", s_resp);
            goto cleanup;
        }
        cJSON *choices = cJSON_GetObjectItemCaseSensitive(root, "choices");
        cJSON *first = cJSON_IsArray(choices) ? cJSON_GetArrayItem(choices, 0) : NULL;
        cJSON *msg = first ? cJSON_GetObjectItemCaseSensitive(first, "message") : NULL;
        cJSON *content = msg ? cJSON_GetObjectItemCaseSensitive(msg, "content") : NULL;
        if (!cJSON_IsString(content) || content->valuestring == NULL) {
            ESP_LOGE(TAG, "响应缺少 choices[0].message.content: %.200s", s_resp);
            cJSON_Delete(root);
            goto cleanup;
        }
        snprintf(out_text, out_text_cap, "%s", content->valuestring);
        cJSON_Delete(root);
    }
    ret = 0;

cleanup:
    if (client != NULL) {
        esp_http_client_cleanup(client);
    }
    if (body != NULL) {
        cJSON_free(body);
    }
    return ret;
}
