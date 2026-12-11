#pragma once

#include <stddef.h>
#include <stdint.h>

/* 初始化 I2S0 RX（INMP441，16kHz/16bit/mono，数据放 PSRAM）。
 * 麦克风缓冲在 PSRAM 中申请，最大 CONFIG_MAX_RECORD_SECONDS 秒。 */
void audio_init(void);

/* TTS 播放期间暂停/恢复 I2S0 RX：S3 上两个 I2S 同时以 master 运行会抢时钟，
 * 导致功放无声（或麦克风读全 0）。播放前 suspend、播完 resume。 */
void audio_rx_suspend(void);
void audio_rx_resume(void);

/* 开始一段录音：复位写指针。 */
void audio_record_start(void);

/* 读一块音频进缓冲，返回本次写入的字节数。
 * 用短超时，未读到数据时返回 0，不阻塞按键检测。 */
size_t audio_read_chunk(void);

/* 结束录音：回填 44 字节 WAV 头，返回完整 WAV 的字节数。 */
size_t audio_record_finish(void);

/* 获取 WAV 数据指针（PSRAM）。 */
uint8_t *audio_get_buffer(void);

/* 当前已录 PCM 字节数（不含 WAV 头）。 */
size_t audio_pcm_bytes(void);
