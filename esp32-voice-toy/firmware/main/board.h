#pragma once

#include "driver/gpio.h"

/* M1 接线（对照 docs/M1接线图.html）
 * INMP441: VDD->3V3(J1-1)  GND->GND(J3-1)  L/R->GND
 *          SCK->GPIO41(J3-7)  WS->GPIO42(J3-6)  SD->GPIO40(J3-8)
 * PTT 按键: 一端->GPIO4(J1-4)  另一端->GND(J1-22)
 * 按键为低电平有效（内部上拉）。
 */
#define PIN_MIC_SCK     GPIO_NUM_41
#define PIN_MIC_WS      GPIO_NUM_42
#define PIN_MIC_SD      GPIO_NUM_40
#define PIN_PTT         GPIO_NUM_4

#define SAMPLE_RATE_HZ  16000
#define PTT_ACTIVE_LEVEL 0
