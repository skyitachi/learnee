#pragma once

#include <stddef.h>
#include <stdint.h>

/* 初始化 I2S1 TX（GPIO12=BCLK / GPIO13=LRC / GPIO14=DIN），24kHz/16bit。
 * 与麦克风占用的 I2S0 RX 完全独立。调用一次即可，之后可多次 speak。 */
void tts_client_init(void);

/* 把文字交给 DeepSeek TTS，拿回 24kHz/16bit/mono 裸 PCM，通过功放播放。
 * 同步阻塞直到播完；成功返回 0，失败返回 -1。
 * 使用 CONFIG_DEEPSEEK_API_KEY，需先完成 WiFi / SNTP 对时。 */
int tts_client_speak(const char *text);

/* 软件音量：0~100（百分比），默认 80。播放前乘到 PCM 样本上，立即对下一次播放生效；
 * 播放过程中改音量会在下一个 I2S chunk 生效。 */
void tts_client_set_volume(uint8_t percent);
uint8_t tts_client_get_volume(void);
