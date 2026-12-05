#pragma once

#include <stddef.h>
#include <stdint.h>

/* 把 WAV 上传到代理的 /asr 接口。
 * 成功返回 0，并把识别文字写入 out_text；失败返回 -1。
 * out_duration_ms 可为 NULL。 */
int asr_post(const uint8_t *wav, size_t wav_len,
             char *out_text, size_t out_text_cap,
             int *out_duration_ms);
