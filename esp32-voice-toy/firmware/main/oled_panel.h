#pragma once

#include <stdint.h>
#include <stdbool.h>

/* OLED 状态面板：把 WiFi / 功放 / 工作阶段 / DeepSeek 提示渲染到屏幕。
 * 布局（128x64，8 页）：
 *   page 0-1  标题「语音玩具」（16x16 汉字）
 *   page 2    WiFi 状态 / IP（ASCII 5x7）
 *   page 3    功放状态 + 音量（ASCII 5x7，如 AMP:READY V80%）
 *   page 4-5  当前阶段（16x16 汉字：请按按键/聆听中/识别中/思考中/播报中）
 *   page 6-7  临时提示（16x16 汉字，如「收到回答」，超时后清空）
 */

typedef enum {
    PANEL_WIFI_WAIT = 0,   /* 连接中 */
    PANEL_WIFI_OK,         /* 已连接（含 IP） */
} panel_wifi_t;

typedef enum {
    PANEL_AMP_READY = 0,   /* 功放就绪（未播放） */
    PANEL_AMP_PLAYING,     /* 正在播报 */
} panel_amp_t;

typedef enum {
    PANEL_ST_IDLE = 0,     /* 请按按键 */
    PANEL_ST_LISTEN,       /* 聆听中 */
    PANEL_ST_ASR,          /* 识别中 */
    PANEL_ST_THINK,        /* 思考中 */
    PANEL_ST_SPEAK,        /* 播报中 */
} panel_state_t;

/* 初始化屏幕，显示初始画面。内部会调用 ssd1306_init()。 */
bool oled_panel_init(void);

/* 设置 WiFi 状态；connected 时带 IP 字符串（如 "192.168.0.108"） */
void oled_panel_set_wifi(panel_wifi_t wifi, const char *ip);

/* 设置功放状态 */
void oled_panel_set_amp(panel_amp_t amp);

/* 设置当前工作阶段 */
void oled_panel_set_state(panel_state_t st);

/* 设置音量百分比（0~100），显示在功放同一行 */
void oled_panel_set_volume(uint8_t percent);

/* 显示一条临时提示（UTF-8，最多 5 个汉字），duration_ms 后自动清空。
 * 典型用法：DeepSeek 返回后 oled_panel_show_hint("收到回答", 3000)。 */
void oled_panel_show_hint(const char *utf8, uint32_t duration_ms);

/* 主循环周期调用：处理提示超时并刷新（内部有脏标记，无变化时不刷屏）。 */
void oled_panel_tick(void);
