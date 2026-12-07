# Scratch Arcade 掌上游戏机（DIY）

> 基于 ESP32-S3 的 Scratch 图形化编程游戏机。自制硬件走官方开源方案 `arcade-lite`，配 LITE 版固件；在 make.blockcode.fun 用 Scratch 写游戏，下载到机器上玩。

## 当前进度

- [x] 方案调研与选型（三条路线对比、开源仓库确认）：`docs/DESIGN.md`
- [x] 施工文档（BOM、接线、刷固件、Scratch 编程、排错）：`Scratch街机-施工文档.md`
- [x] 接线图（ESP32-S3 + 屏幕 + 按键 + 音频）：`docs/接线图.html`
- [x] io_config.py 默认 GPIO 配置模板：`docs/io_config.py`
- [ ] 物料到货
- [ ] M1：面包板最小系统（主控 + 屏幕点亮）
- [ ] M2：9 按键 + 声音，刷 LITE 固件跑通
- [ ] M3：第一个 Scratch 游戏（反弹的球）
- [ ] M4：打板 / 外壳，做成 100×38mm 掌机

## 一页速览

| 项 | 内容 |
|---|---|
| 主控 | ESP32-S3，双核 240MHz，**8MB Flash + 8MB PSRAM**（必须带 PSRAM） |
| 屏幕 | 2.0 寸 SPI TFT，320×240，16 位色 |
| 输入 | 9 个轻触键：上/下/左/右 + A/B/X/Y + Fn |
| 声音 | I2S 数字功放 + 小扬声器 |
| 供电 | 单节锂电 + 充电管理 + Type-C，或 5V/USB 电源先验证 |
| 编程 | make.blockcode.fun（网页 / 桌面离线版），Scratch 界面 |
| 预算 | 面包板验证约 ¥120–200；打板成品约 ¥200–350 |
| 难度 | 中等偏上（要刷固件、改配置文件、用 Scratch 写游戏） |

## 关键提醒

1. **标准版固件与 LITE 版固件不兼容**——自己搭的硬件必须刷 LITE 版。
2. **PSRAM 必须有**（选 N16R8 这类），否则图形缓冲不够。
3. Scratch 舞台是 **320×240**，坐标 x∈[-160,160]、y∈[-120,120]；造型只支持位图，声音只支持 wav（≤10s 或 ≤200kB，单声道）。

## 资源链接

- 立创开源硬件（原理图 + PCB）：https://oshwhub.com/blockcodelab/arcade_lite
- 硬件仓库：https://github.com/BlockCodeLab/arcade-lite （Gitee 同名）
- 固件与 io_config.py 说明：https://github.com/ScratchArcade/arcade
- 图形化编程环境：https://make.blockcode.fun/
