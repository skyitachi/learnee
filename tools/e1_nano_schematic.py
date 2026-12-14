#!/usr/bin/env python3
"""生成琛光 E1 Nano 飞控系统级电路图（纯 SVG，无第三方依赖）。

用法：
    python3 tools/e1_nano_schematic.py [输出路径]

图中只画原工程已确认的连接关系；未确认的引脚号一律标注"以原工程 P1 为准"。
"""
import sys

W, H = 1280, 920
VBAT, V33, GND, SIG = '#d32f2f', '#ef6c00', '#1565c0', '#2e7d32'
INK, SUB, PANEL = '#1a1a1a', '#666', '#f5f6f3'

o = []


def add(s):
    o.append(s)


def txt(x, y, s, size=13, fill=INK, weight='400', anchor='start'):
    add(f'<text x="{x}" y="{y}" font-size="{size}" font-weight="{weight}" '
        f'fill="{fill}" text-anchor="{anchor}">{s}</text>')


def ln(x1, y1, x2, y2, color=INK, w=2, dash=None):
    d = f' stroke-dasharray="{dash}"' if dash else ''
    add(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" '
        f'stroke-width="{w}"{d}/>')


def box(x, y, w, h, fill='#fff', stroke='#90a4ae', sw=1.5, r=5):
    add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}" '
        f'stroke="{stroke}" stroke-width="{sw}"/>')


def dot(x, y, color=INK, r=4):
    add(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{color}"/>')


def ground(x, y, color=GND):
    ln(x, y, x, y + 12, color)
    ln(x - 14, y + 12, x + 14, y + 12, color, 2)
    ln(x - 9, y + 18, x + 9, y + 18, color, 2)
    ln(x - 4, y + 24, x + 4, y + 24, color, 2)


# ---------- 画布与图头 ----------
add(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" '
    f'viewBox="0 0 {W} {H}" font-family="-apple-system,\'PingFang SC\','
    f'\'Microsoft YaHei\',sans-serif">')
add(f'<rect width="{W}" height="{H}" fill="#fdfdfb"/>')
txt(640, 34, '琛光 E1 Nano · 飞控电路原理图（系统级）', 23, INK, '700', 'middle')
txt(640, 57, '按立创原工程 P1 的功能模块整理 · 标注「以原工程为准」的项不要凭猜测接线',
    12.5, SUB, '400', 'middle')

# 图例
for x, c, label in [(120, VBAT, 'VBAT 电池正极 3.7V'),
                    (390, V33, '3.3V 稳压输出'),
                    (610, GND, 'GND'),
                    (770, SIG, '控制信号 / PWM')]:
    ln(x, 84, x + 30, 84, c, 3)
    txt(x + 38, 88, label, 12.5, SUB)

# ---------- 三条主轨 ----------
ln(40, 125, 1240, 125, VBAT, 4)
txt(40, 116, 'VBAT · 1S LiPo 3.7V（J1 51005 接口）', 13, VBAT, '700')
ln(330, 172, 1240, 172, V33, 3)
txt(330, 163, '3.3V（U1 ME6118A33PG 输出）', 12.5, V33, '700')
ln(40, 880, 1240, 880, GND, 4)
txt(40, 903, 'GND（电池负极）· 所有接地符号均接此轨', 13, GND, '700')

# ================= ① 电源与采样 =================
box(40, 205, 290, 300, PANEL, '#b0bec5')
txt(55, 228, '① 电源与电池采样', 15, INK, '700')

# 电池座
box(60, 138, 40, 26, '#fff', VBAT)
txt(80, 155, 'J1', 12, VBAT, '700', 'middle')
txt(108, 156, '51005 电池座', 11, SUB)
ln(80, 125, 80, 138, VBAT, 3)
dot(80, 125, VBAT)

# LDO
box(58, 250, 116, 62, '#fff', V33)
txt(116, 275, 'U1', 13, INK, '700', 'middle')
txt(116, 293, 'ME6118A33PG', 11.5, SUB, '400', 'middle')
txt(116, 306, '3.3V LDO / 300mA', 10, SUB, '400', 'middle')
ln(80, 138, 80, 281, VBAT, 2.5)
ln(80, 281, 58, 281, VBAT, 2.5)
ln(174, 281, 330, 281, V33, 2.5)
ln(330, 281, 330, 172, V33, 2.5)
dot(330, 172, V33)

# 输入/输出滤波电容与电源灯（文字块，避免图形拥挤）
txt(58, 335, 'C1 22µF（入）· C2 100nF（出）', 10.5, SUB)
txt(58, 352, 'LED1 + 1kΩ 电源指示', 10.5, SUB)

# 分压
box(180, 365, 130, 135, '#fff', '#90a4ae')
txt(245, 378, '电池电压采样', 12.5, INK, '700', 'middle')
ln(250, 125, 250, 350, VBAT, 2.5)
ln(250, 350, 190, 350, VBAT, 2.5)
ln(190, 350, 190, 411, VBAT, 2.5)
ln(190, 411, 210, 411, VBAT, 2.5)
dot(250, 350, VBAT)
txt(58, 370, 'R10 33kΩ 为上臂（已定）', 9.5, VBAT)
box(210, 400, 80, 22, '#e8cfa6', '#8d6e63')
txt(250, 415, 'R10 33kΩ', 11, '#5d4037', '700', 'middle')
ln(250, 422, 250, 450, SIG, 2.5)
dot(250, 450, SIG)
txt(258, 443, 'ADC 采样点', 10, SIG)
box(210, 462, 80, 22, '#e8cfa6', '#8d6e63')
txt(250, 477, 'R11 10kΩ', 11, '#5d4037', '700', 'middle')
ln(250, 484, 250, 880, GND, 2.5)
txt(245, 496, 'C8 100nF 并联 R11（滤波）', 8.5, SUB, '400', 'middle')
# 采样点 → 主控 GPIO1：先水平出框，避免斜线穿过 R10
ln(250, 450, 325, 450, SIG, 2.5)
ln(325, 450, 380, 300, SIG, 2.5)
txt(352, 372, '→ GPIO1 / ADC_1', 10, SIG)

# ================= ② 主控 =================
box(380, 205, 320, 300, PANEL, '#b0bec5')
txt(395, 228, '② 主控：ESP32-S3 SuperMini', 15, INK, '700')
box(400, 248, 280, 88, '#fff', '#5c6bc0', 2)
txt(540, 278, 'ESP32-S3 SuperMini', 16, '#3949ab', '700', 'middle')
txt(540, 300, 'H1 / H2：两排 1×9P 2.54mm 排针直插', 11.5, SUB, '400', 'middle')
txt(540, 322, 'Wi-Fi AP：Drone_WIFI → 192.168.4.1', 11, SUB, '400', 'middle')

for i, (y, label, c) in enumerate([
    (360, 'GPIO1 = ADC_1（电池采样）', SIG),
    (386, 'PWM1 / PWM2 / PWM3 / PWM4 → 四路电机', SIG),
    (412, 'SPI：SCK / MOSI / MISO / CS / INT（引脚号以原工程为准）', V33),
    (438, '无气压计 / 光流 → 不支持自动定高', SUB),
    (464, '未刷固件时引脚可能默认上拉 → 先单独烧录再焊板', '#c62828'),
]):
    dot(410, y - 4, c, 3.5)
    txt(422, y, label, 11.5, c)

# ================= ③ IMU =================
box(750, 205, 260, 130, PANEL, '#b0bec5')
txt(765, 228, '③ 姿态传感器', 15, INK, '700')
box(765, 245, 230, 72, '#fff', '#5c6bc0')
txt(880, 272, 'U2 · MPU-6500', 14, '#3949ab', '700', 'middle')
txt(880, 292, '6 轴 IMU（加速度 + 陀螺）QFN-24', 10.5, SUB, '400', 'middle')
txt(880, 309, '闭环自稳的核心输入', 10.5, SUB, '400', 'middle')
# SPI 连线
ln(700, 245, 750, 245, V33, 2.5, '6 4')
txt(725, 236, 'SPI', 11, V33, '700', 'middle')
dot(700, 245, V33)

# ================= ④ 接口 =================
box(750, 355, 260, 150, PANEL, '#b0bec5')
txt(765, 378, '④ 外接接口', 15, INK, '700')
txt(765, 406, 'H10 · 1×3P：GND / 5V* / RX', 12, INK, '700')
txt(765, 426, '  外接 ELRS / CRSF / SBUS 接收机', 10.5, SUB)
txt(765, 446, '  * 板上只有 3.3V LDO、无升压芯片；', 10.5, '#c62828')
txt(765, 463, '    该脚实际电压以原工程 + 万用表实测为准', 10.5, '#c62828')
txt(765, 489, 'H9 · 1×3P 预留扩展', 11.5, INK)
ln(700, 420, 750, 420, V33, 2.5)
dot(700, 420, V33)

# ================= ⑤ 四路电机驱动 =================
# VBAT 分配轨与 PWM 总线
ln(1240, 125, 1240, 515, VBAT, 3)
ln(40, 515, 1240, 515, VBAT, 3)
txt(45, 508, 'VBAT 分配轨（四路电机共用）', 11, VBAT, '700')
ln(380, 505, 380, 532, SIG, 2.5)
ln(40, 532, 1240, 532, SIG, 2.5)
txt(45, 526, 'PWM1–PWM4（各路经 47Ω 到栅极，10kΩ 下拉）', 11, SIG, '700')

units = [
    ('FL（左前）', 'PWM4', 'Q4', 'D4', 'LED5'),
    ('FR（右前）', 'PWM1', 'Q1', 'D1', 'LED2'),
    ('RL（左后）', 'PWM3', 'Q3', 'D3', 'LED4'),
    ('RR（右后）', 'PWM2', 'Q2', 'D2', 'LED3'),
]
for idx, (pos, pwm, q, d, led) in enumerate(units):
    x = 40 + idx * 305
    w = 285
    box(x, 545, w, 320, PANEL, '#b0bec5')
    txt(x + 12, 568, f'{pos} · {pwm} · {q} · {led}', 13, INK, '700')

    mx = x + 58
    # 电机
    add(f'<circle cx="{mx}" cy="625" r="24" fill="#fff" stroke="#37474f" stroke-width="2"/>')
    txt(mx, 631, 'M', 16, '#37474f', '700', 'middle')
    txt(mx, 666, '空心杯电机', 10, SUB, '400', 'middle')
    ln(mx, 515, mx, 601, VBAT, 2.5)
    dot(mx, 515, VBAT)

    # MOS 管
    box(x + 24, 700, 92, 62, '#fff', '#37474f')
    txt(x + 70, 722, q, 13, INK, '700', 'middle')
    txt(x + 70, 740, 'AO3416A', 11, SUB, '400', 'middle')
    txt(x + 70, 755, 'N-MOS 低边', 9.5, SUB, '400', 'middle')
    ln(mx, 649, mx, 700, VBAT, 2.5)      # 电机 → 漏极
    ln(mx, 762, mx, 880, GND, 2.5)       # 源极 → GND
    txt(mx + 8, 700, 'D', 10, VBAT)
    txt(mx + 8, 772, 'S', 10, GND)

    # 栅极：PWM → 47Ω → G，10k 下拉
    gx = x + 205
    ln(gx, 532, gx, 612, SIG, 2.5)
    box(gx - 22, 612, 44, 22, '#e8cfa6', '#8d6e63')
    txt(gx, 627, '47Ω', 10.5, '#5d4037', '700', 'middle')
    ln(gx, 634, gx, 730, SIG, 2.5)
    ln(gx, 730, x + 116, 730, SIG, 2.5)
    txt(x + 117, 724, 'G', 10, SIG)
    # 10k 下拉
    ln(gx + 35, 730, gx + 35, 760, SIG, 2)
    box(gx + 15, 760, 40, 20, '#e8cfa6', '#8d6e63')
    txt(gx + 35, 774, '10k', 9.5, '#5d4037', '700', 'middle')
    ln(gx + 35, 780, gx + 35, 880, GND, 2)
    txt(gx + 40, 776, '下拉', 9.5, SUB)

    # 续流二极管（并联在电机两端）
    dx = x + 155
    ln(dx, 515, dx, 592, VBAT, 2)
    ln(dx - 10, 592, dx + 10, 592, V33, 2.5)  # 阴极条朝 VBAT
    add(f'<polygon points="{dx},594 {dx-9},612 {dx+9},612" fill="{V33}"/>')
    ln(dx, 612, dx, 690, VBAT, 2)
    ln(dx, 690, mx, 690, VBAT, 2)
    ln(mx, 690, mx, 700, VBAT, 2)
    txt(dx + 12, 603, f'{d} B5819W', 10, V33, '700')
    txt(dx + 12, 620, '阴极朝 VBAT', 9.5, SUB)

    # 噪声滤波与状态指示
    txt(x + 12, 805, '100nF 并联电机 · 滤电刷噪声', 10, SUB)
    txt(x + 12, 823, f'{led} + 限流电阻 = PWM 状态指示', 10, SUB)
    txt(x + 12, 848, '卡桨时堵塞电流 ≈2.5A，立即收油', 9.5, '#c62828')

add('</svg>')

out = sys.argv[1] if len(sys.argv) > 1 else 'fpv-drone/E1-Nano电路图.svg'
with open(out, 'w', encoding='utf-8') as f:
    f.write('\n'.join(o) + '\n')
print(f'written: {out}')
