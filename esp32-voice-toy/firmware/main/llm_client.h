#pragma once

#include <stddef.h>

/* 把一段文字发给 DeepSeek Chat Completions，拿回回答文本。
 * 成功返回 0，并把回答写入 out_text；失败返回 -1。
 * 使用 CONFIG_DEEPSEEK_API_KEY，需先完成 WiFi / SNTP 对时。 */
int llm_client_ask(const char *question, char *out_text, size_t out_text_cap);
