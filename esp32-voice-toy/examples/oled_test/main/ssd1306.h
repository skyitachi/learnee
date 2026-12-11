#pragma once

#include <stdint.h>
#include <stdbool.h>

/* 带中文字库的 8 针 SPI OLED 模块（1.3" 128x64，SH1106/SSD1306 内核）
 * 丝印：GND / VCC / CLK / MOSI / DC / CS1 / FSO / CS2
 *
 * 接线（J1 左排连续四格，从上往下数，避开其它设备）：
 *   GND  -> GND
 *   VCC  -> 3V3
 *   CLK  -> GPIO15  (J1-8,  SPI SCK)
 *   MOSI -> GPIO16  (J1-9,  SPI MOSI / SDI / DIN)
 *   DC   -> GPIO17  (J1-10, 数据/命令选择)
 *   CS1  -> GPIO18  (J1-11, OLED 片选，低有效)
 *   CS2  -> 接 3V3（字库芯片片选拉高=禁用，避免抢 SPI 总线）
 *   FSO  -> 悬空（字库芯片串行数据输出；本驱动不用字库）
 *
 * 模块内置 GT20L16S1Y 中文字库芯片，与 OLED 共用 SPI 总线。
 * 本驱动只用软件 5x7 ASCII 字库，所以 CS2/FSO 不接也能正常显示 ASCII。
 * 若以后要显示中文，需要再实现字库芯片读取（拉低 CS2、从 FSO 读点阵）。
 */

#define OLED_WIDTH   128
#define OLED_HEIGHT  64

/* SH1106 内部显存 132 列，显示窗口从第 2 列开始；
 * 若你的是纯 SSD1306，改成 0 即可（用 2 只会右移 2 像素，不影响阅读）。 */
#define OLED_COL_OFFSET  2

/* 初始化 SPI 总线和屏幕并清屏。成功返回 true */
bool ssd1306_init(void);

/* 软件缓冲填 0（需 flush 才实际显示） */
void ssd1306_clear(void);

/* 在 (page 0~7, col 0~127) 显示一个 ASCII 字符（5x7，占 6 列） */
void ssd1306_putc(uint8_t page, uint8_t col, char c);

/* 在 (page, col) 显示字符串，超出右边界自动截断 */
void ssd1306_text(uint8_t page, uint8_t col, const char *str);

/* 在 (page, col) 显示一个 16x16 汉字，占 2 页高 x 16 列宽（page 需为偶数，0/2/4/6）
 * chr 为 Unicode 码点（如 0x4F60='你'）；字库里没有的字会被跳过 */
void ssd1306_hanzi(uint8_t page, uint8_t col, uint16_t chr);

/* 在 (page, col) 显示 UTF-8 汉字字符串，每字占 16 列，超出右边界截断 */
void ssd1306_hanzi_text(uint8_t page, uint8_t col, const char *utf8);

/* 把软件缓冲刷到屏幕（整屏 8 页） */
void ssd1306_flush(void);

/* 整屏填充固定字节并立即显示（诊断用：0xFF 全亮 / 0x00 全灭） */
void ssd1306_fill(uint8_t pattern);
