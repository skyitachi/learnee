# Scratch Arcade 方案设计说明

> 为什么这么选型、官方生态怎么运作、后续能往哪扩展。施工细节见根目录《Scratch街机-施工文档.md》。

---

## 1. 背景：你看到的那篇文章是什么

DF 创客社区 article-318070（花雕动手做）是一系列**使用成品开发板**的教程：在 make.blockcode.fun 里用 Scratch 画笔积木画螺旋线，下载到 DFRobot 的「Scratch Arcade 创客版 ESP32S3 游戏机开发板」。它展示的是**软件玩法**，不是硬件设计文档。

真正能支撑"自己 DIY"的是项目作者公开的开源版本：

| 资源 | 地址 | 用途 |
|---|---|---|
| 立创开源硬件 | https://oshwhub.com/blockcodelab/arcade_lite | 原理图 + PCB，可直接打板 |
| 硬件仓库 | https://github.com/BlockCodeLab/arcade-lite （Gitee 同名） | 规格、文档、固件下载入口 |
| 固件仓库 | https://github.com/ScratchArcade/arcade | 固件发布 + io_config.py 默认配置 |
| 编程环境 | https://make.blockcode.fun/ | 网页版 / 桌面离线版 Scratch 编程 |

---

## 2. 核心设计判断：不要从零造轮子

作者在开发故事里论证过几条路，都否掉了：

1. **直接跑原生 Scratch**：Scratch 吃 CPU/内存，要跑 Linux 带 UI 的系统，成本 ≥¥200，不如手机 App。
2. **自己写 sb3 解析器**：资源文件几十 MB，改资源就要升级固件，难度和内存要求都高。
3. **最终方案**：保留 Scratch 的编程界面和积木，把「舞台」换成针对硬件的模拟器，程序不必是真正的 sb3。这样教学内容和现有 Scratch 完全一致，硬件成本压到 ¥100 内。

这个判断对我们的意义：**软件生态是现成的、稳定的**，我们只需复刻硬件并适配 `io_config.py`。

---

## 3. 系统架构

```
┌─────────────────────────┐        ┌──────────────────────────┐
│  上位机 make.blockcode.fun │        │  掌机（自制硬件）           │
│  · Scratch 积木编程        │  USB   │  · ESP32-S3 + PSRAM       │
│  · 模拟器调试              │ ─────> │  · LITE 固件（MicroPython）│
│  · 下载程序                │        │  · 320×240 SPI 屏          │
└─────────────────────────┘        │  · 9 按键 + I2S 声音        │
                                    └──────────────────────────┘
```

- **固件分两个版本**：标准版（配教育版成品硬件）和 LITE 版（配开源版自制硬件）。**互不兼容**，自制必须刷 LITE。
- **引脚适配层**是 `io_config.py`：LCD 六根 SPI 脚 + 旋转/反色/字节序，9 个按键，I2S 声音。改这个文件就能适配不同屏幕和按键布局，不用改固件源码。

---

## 4. 硬件规格（开源版）

| 项 | 规格 |
|---|---|
| 芯片 | ESP32-S3，Xtensa 双核 240MHz，8MB SPI Flash + 8MB PSRAM |
| 屏幕 | 2.0 寸 TFT 彩屏，320×240，16 位色（65536 色） |
| 网络 | 802.11b/g/n Wi-Fi，Bluetooth 5 (LE) |
| 按键 | 9 个：上/下/左/右/A/B/X/Y + Fn |
| 声音 | 扬声器 × 1 |
| 尺寸 | 100mm × 38mm |

**PSRAM 是硬要求**：帧缓冲和图形资源靠它；选模组时认准 N16R8（16MB Flash + 8MB PSRAM）这类带 PSRAM 的型号。

---

## 5. Scratch 环境的差异（影响游戏设计）

| 项 | 与原生 Scratch 的差异 |
|---|---|
| 舞台 | 320×240，x ∈ [-160,160]，y ∈ [-120,120] |
| 造型 | 只有位图，不支持矢量；原生 Scratch 的造型可直接使用 |
| 背景 | 位图背景；另有 TileMap（大地图）和 AI 生成背景（部分在开发中） |
| 声音 | 只支持 wav，≤10 秒或 ≤200kB，单声道 |
| 变量 | 不在舞台上直接显示（数据监控功能待更新） |
| 编程方式 | 除 Scratch 外也支持 MicroPython（固件基于 MicroPython 1.2x） |

写游戏时先把这些限制当成边界条件，避免做完才发现资源不兼容。

---

## 6. 为什么选「面包板先验证，再打板」

| 目标 | 面包板/开发板阶段（M1–M3） | 打板阶段（M4） |
|---|---|---|
| 成本 | ¥120–200，元件可复用 | 再花 ¥80–150 |
| 改动成本 | 拔插跳线即可改引脚 | 改 one GPIO 要改 PCB |
| 学习目标 | 搞清固件、io_config、Scratch 链路 | 得到 100×38mm 的成品形态 |
| 风险 | 接线松、体积大，但排错直观 | 焊接贴片、打板周期 |
| 适用 | 验证"这东西真能玩" | 确认长期玩再投入 |

结论：**先用面包板把软件链路跑通**（这是最大的不确定性），确认孩子真的喜欢、游戏写得起来，再做外壳和 PCB。

---

## 7. 后续扩展方向

- **多机互联**：ESP32-S3 带 Wi-Fi/BLE，官方提到支持多台游戏机联网互动。
- **TileMap 大地图**：做横版卷轴游戏。
- **AI 背景**：文字生成位图背景（官方规划中）。
- **MicroPython 进阶**：绕开 Scratch，直接写 Python 控制硬件，做更复杂的游戏和外设。
- **NES 模拟器**：官方标注"稍等片刻"，可关注后续固件。

---

## 8. 参考

- 立创开源硬件：https://oshwhub.com/blockcodelab/arcade_lite
- GitHub：https://github.com/BlockCodeLab/arcade-lite
- Gitee：https://gitee.com/blockcodelab/arcade-lite
- 固件与配置说明：https://github.com/ScratchArcade/arcade
- 编程环境：https://make.blockcode.fun/
- 教育版介绍：https://arcade.blockcode.fun/
- 原型教程：https://mc.dfrobot.com.cn/article-318070.html
