/* DeepSeek Chat demo —— ESP32-S3 上纯 C 调用 DeepSeek Chat Completions
 * 上电 -> 连 WiFi -> SNTP 对时 -> 循环提问 -> 串口打印模型回复
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_sntp.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

static const char *TAG = "ds_chat";

#define CHAT_URL       "https://api.deepseek.com/chat/completions"
#define RESP_CAP       (64 * 1024)
#define WIFI_TIMEOUT_MS 30000
#define SNTP_TIMEOUT_MS 30000

static volatile bool s_got_ip = false;
static int s_round = 0;
/* 放大缓冲放静态区，不占 main task 栈 */
static char s_answer[2048];
/* HTTP 响应在事件回调里收集（perform 同步模式下 read() 读不到响应体） */
static char s_resp[RESP_CAP];
static int  s_resp_len;

/* ---------------- WiFi ---------------- */
static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi 断开，重连中...");
        s_got_ip = false;
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "WiFi 已连接，IP: " IPSTR, IP2STR(&event->ip_info.ip));
        s_got_ip = true;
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
                    ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                    IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_cfg = {0};
    snprintf((char *)wifi_cfg.sta.ssid, sizeof(wifi_cfg.sta.ssid),
             "%s", CONFIG_WIFI_SSID);
    snprintf((char *)wifi_cfg.sta.password, sizeof(wifi_cfg.sta.password),
             "%s", CONFIG_WIFI_PASSWORD);
    wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "WiFi STA 启动，SSID=%s", CONFIG_WIFI_SSID);
}

static bool wait_for_ip(void)
{
    int64_t start = esp_timer_get_time();
    while (!s_got_ip) {
        if (esp_timer_get_time() - start > WIFI_TIMEOUT_MS * 1000LL) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return true;
}

/* ---------------- SNTP ---------------- */
/* HTTPS 要校验证书有效期，ESP32 上电时间是 1970，必须先对时 */
static bool wait_for_sntp(void)
{
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_init();

    ESP_LOGI(TAG, "SNTP 对时中...");
    int64_t start = esp_timer_get_time();
    while (esp_sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) {
        if (esp_timer_get_time() - start > SNTP_TIMEOUT_MS * 1000LL) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    time_t now = 0;
    struct tm tm_now = {0};
    time(&now);
    localtime_r(&now, &tm_now);
    ESP_LOGI(TAG, "对时完成: %04d-%02d-%02d %02d:%02d:%02d",
             tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
             tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);
    return true;
}

/* ---------------- Chat ---------------- */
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

static char *build_request_body(int round)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return NULL;
    }
    cJSON_AddStringToObject(root, "model", "deepseek-flash");

    cJSON *messages = cJSON_AddArrayToObject(root, "messages");
    cJSON *sys = cJSON_CreateObject();
    cJSON_AddStringToObject(sys, "role", "system");
    cJSON_AddStringToObject(sys, "content",
                            "你是一个桌面小人偶。用一句口语化的中文回答，不要 Markdown，不超过 30 个字。");
    cJSON_AddItemToArray(messages, sys);

    cJSON *usr = cJSON_CreateObject();
    cJSON_AddStringToObject(usr, "role", "user");
    char question[128];
    snprintf(question, sizeof(question),
             "这是第 %d 次和我说话，请打个招呼并说出这个数字。", round);
    cJSON_AddStringToObject(usr, "content", question);
    cJSON_AddItemToArray(messages, usr);

    cJSON_AddNumberToObject(root, "max_tokens", 100);
    cJSON_AddBoolToObject(root, "stream", cJSON_False);
    /* deepseek-flash 默认开思考模式，会先吐大量 reasoning_content chunk，
       既慢又容易撑爆接收缓冲。玩具场景明确关掉。 */
    cJSON *thinking = cJSON_CreateObject();
    cJSON_AddStringToObject(thinking, "type", "disabled");
    cJSON_AddItemToObject(root, "thinking", thinking);

    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return body;
}

static int chat_once(int round, char *out, size_t out_cap)
{
    int ret = -1;
    char *body = NULL;
    esp_http_client_handle_t client = NULL;

    out[0] = '\0';
    s_resp_len = 0;
    s_resp[0] = '\0';
    body = build_request_body(round);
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
        ESP_LOGE(TAG, "HTTP 状态: %d", status);
        goto cleanup;
    }

    if (s_resp_len == 0) {
        ESP_LOGE(TAG, "响应为空（HTTP 状态 %d）", status);
        goto cleanup;
    }

    /* 兼容两种返回：
     * 1) 非流式 JSON: {"choices":[{"message":{"content":"..."}}]}
     * 2) SSE 流式:     data: {"choices":[{"delta":{"content":"..."}}]}
     *    每个 chunk 的 delta.content 要拼接起来。
     */
    if (strstr(s_resp, "data:") != NULL) {
        /* SSE 流：逐行解析 data: 开头的 JSON，拼接 delta.content */
        /* SSE 行分隔符可能是 \n 或 \r\n，两者都要切分，
           否则多行粘成一个 JSON 会导致 cJSON_Parse 失败 */
        char *line = strtok(s_resp, "\r\n");
        size_t used = 0;
        int chunks = 0;
        int data_lines = 0;
        while (line != NULL) {
            char *p = line;
            while (*p == ' ') p++;
            if (strncmp(p, "data:", 5) == 0) {
                p += 5;
                while (*p == ' ') p++;
                data_lines++;
                if (strncmp(p, "[DONE]", 6) != 0 && *p != '\0') {
                    cJSON *chunk = cJSON_Parse(p);
                    if (chunk != NULL) {
                        cJSON *ch = cJSON_GetObjectItemCaseSensitive(chunk, "choices");
                        cJSON *first = cJSON_IsArray(ch) ? cJSON_GetArrayItem(ch, 0) : NULL;
                        cJSON *delta = first ? cJSON_GetObjectItemCaseSensitive(first, "delta") : NULL;
                        cJSON *piece = delta ? cJSON_GetObjectItemCaseSensitive(delta, "content") : NULL;
                        /* 首个 chunk 常常只有 role 没有 content，属正常，跳过即可 */
                        if (cJSON_IsString(piece) && piece->valuestring != NULL &&
                            used + strlen(piece->valuestring) < out_cap - 1) {
                            size_t n = strlen(piece->valuestring);
                            memcpy(out + used, piece->valuestring, n);
                            used += n;
                            out[used] = '\0';
                            chunks++;
                        }
                        cJSON_Delete(chunk);
                    }
                }
            }
            line = strtok(NULL, "\r\n");
        }
        if (chunks == 0) {
            /* 打印长度和更长的片段，便于区分「空回复」与「流被截断」 */
            ESP_LOGE(TAG, "SSE 未提取到内容: 共 %d 行 data, 响应长度 %d, 内容: %.500s",
                     data_lines, s_resp_len, s_resp);
            goto cleanup;
        }
        ESP_LOGI(TAG, "流式拼接 %d 个 chunk（%d 行 data）", chunks, data_lines);
    } else {
        /* 非流式 JSON */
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
        snprintf(out, out_cap, "%s", content->valuestring);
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

/* ---------------- main ---------------- */
void app_main(void)
{
    ESP_LOGI(TAG, "=== DeepSeek Chat Demo (ESP32-S3) ===");

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    if (strlen(CONFIG_DEEPSEEK_API_KEY) < 8) {
        ESP_LOGE(TAG, "API Key 未配置，请运行 idf.py menuconfig 填写 DEEPSEEK_API_KEY。");
        return;
    }
    ESP_LOGI(TAG, "API Key: %.6s...%s", CONFIG_DEEPSEEK_API_KEY,
             CONFIG_DEEPSEEK_API_KEY + strlen(CONFIG_DEEPSEEK_API_KEY) - 4);

    wifi_init_sta();
    if (!wait_for_ip()) {
        ESP_LOGE(TAG, "WiFi 连接超时，请检查 SSID/密码（仅支持 2.4GHz）。");
        return;
    }
    if (!wait_for_sntp()) {
        ESP_LOGE(TAG, "SNTP 对时超时，HTTPS 证书校验会失败。");
        return;
    }

    /* 只跑一轮：问一次，打印回复，然后结束；失败最多重试 3 次 */
    s_round++;
    ESP_LOGI(TAG, "---------- 提问 ----------");
    int64_t t0 = esp_timer_get_time();
    bool ok = false;
    for (int attempt = 1; attempt <= 3; attempt++) {
        if (chat_once(s_round, s_answer, sizeof(s_answer)) == 0) {
            ok = true;
            break;
        }
        ESP_LOGW(TAG, "第 %d 次尝试失败，重试中...", attempt);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (ok) {
        ESP_LOGI(TAG, "DeepSeek 回复: %s", s_answer);
        ESP_LOGI(TAG, "耗时: %d ms",
                 (int)((esp_timer_get_time() - t0) / 1000));
    } else {
        ESP_LOGE(TAG, "3 次尝试均失败，重启板子可重试。");
    }
    ESP_LOGI(TAG, "=== 演示结束 ===");
}
