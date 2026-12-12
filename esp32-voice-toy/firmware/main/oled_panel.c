#include <stdio.h>
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "ssd1306.h"
#include "oled_panel.h"

/* 面板状态（静态区，不占栈） */
static panel_wifi_t s_wifi = PANEL_WIFI_WAIT;
static panel_amp_t s_amp = PANEL_AMP_READY;
static panel_state_t s_state = PANEL_ST_IDLE;
static char s_ip[16] = "---";
static uint8_t s_volume = 80;          /* 音量百分比 */
static char s_hint[64] = "";           /* UTF-8 临时提示 */
static int64_t s_hint_until_us = 0;    /* 提示到期时间（esp_timer 微秒） */
static bool s_dirty = true;
static SemaphoreHandle_t s_render_mutex = NULL;  /* 多任务刷新保护 */

/* 阶段 -> 汉字（均为 16x16，2~4 字） */
static const char *state_text(panel_state_t st)
{
    switch (st) {
        case PANEL_ST_LISTEN: return "聆听中";
        case PANEL_ST_ASR:    return "识别中";
        case PANEL_ST_THINK:  return "思考中";
        case PANEL_ST_SPEAK:  return "播报中";
        case PANEL_ST_IDLE:
        default:              return "请按按键";
    }
}

/* 把当前状态画到软件缓冲并刷屏 */
static void render(void)
{
    ssd1306_clear();

    /* page 0-1: 标题 */
    ssd1306_hanzi_text(0, 0, "语音玩具");

    /* page 2: WiFi 状态 + IP */
    char line[32];
    if (s_wifi == PANEL_WIFI_OK) {
        snprintf(line, sizeof(line), "WiFi:OK %s", s_ip);
    } else {
        snprintf(line, sizeof(line), "WiFi: connecting");
    }
    ssd1306_text(2, 0, line);

    /* page 3: 功放状态 + 音量 */
    snprintf(line, sizeof(line), "AMP:%s V%u%%",
             (s_amp == PANEL_AMP_PLAYING) ? "PLAY" : "READY",
             (unsigned)s_volume);
    ssd1306_text(3, 0, line);

    /* page 4-5: 当前阶段 */
    ssd1306_hanzi_text(4, 0, state_text(s_state));

    /* page 6-7: 临时提示（未到期才显示） */
    if (s_hint[0] && esp_timer_get_time() < s_hint_until_us) {
        ssd1306_hanzi_text(6, 0, s_hint);
    }

    ssd1306_flush();
}

/* 带互斥的刷屏：主任务和音量按钮任务都可能触发刷新 */
static void render_locked(void)
{
    if (s_render_mutex != NULL) {
        if (xSemaphoreTake(s_render_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            render();
            xSemaphoreGive(s_render_mutex);
        }
    } else {
        render();
    }
}

bool oled_panel_init(void)
{
    if (!ssd1306_init()) {
        return false;
    }
    s_wifi = PANEL_WIFI_WAIT;
    s_amp = PANEL_AMP_READY;
    s_state = PANEL_ST_IDLE;
    s_hint[0] = '\0';
    s_hint_until_us = 0;
    s_dirty = true;
    if (s_render_mutex == NULL) {
        s_render_mutex = xSemaphoreCreateMutex();
    }
    render_locked();
    return true;
}

void oled_panel_set_wifi(panel_wifi_t wifi, const char *ip)
{
    s_wifi = wifi;
    if (ip) {
        strncpy(s_ip, ip, sizeof(s_ip) - 1);
        s_ip[sizeof(s_ip) - 1] = '\0';
    }
    render_locked(); /* 状态切换不频繁，立即刷屏，避免后续阻塞阶段看不到新状态 */
}

void oled_panel_set_amp(panel_amp_t amp)
{
    if (s_amp != amp) {
        s_amp = amp;
        render_locked();
    }
}

void oled_panel_set_state(panel_state_t st)
{
    if (s_state != st) {
        s_state = st;
        render_locked();
    }
}

void oled_panel_set_volume(uint8_t percent)
{
    s_volume = percent > 100 ? 100 : percent;
    render_locked();
}

void oled_panel_show_hint(const char *utf8, uint32_t duration_ms)
{
    strncpy(s_hint, utf8, sizeof(s_hint) - 1);
    s_hint[sizeof(s_hint) - 1] = '\0';
    s_hint_until_us = esp_timer_get_time() + (int64_t)duration_ms * 1000LL;
    render_locked();
}

void oled_panel_tick(void)
{
    bool hint_expired = s_hint[0] && (esp_timer_get_time() >= s_hint_until_us);
    if (hint_expired) {
        s_hint[0] = '\0';
        s_dirty = true;
    }
    if (s_dirty) {
        render_locked();
        s_dirty = false;
    }
}
