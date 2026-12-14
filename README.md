# learnre

亲子电子项目合集，面向 8 岁左右的孩子。每个项目都配有施工文档、电路图和（可选的）Arduino 代码；基础项目全程低压电池供电，进阶的无人机项目需由成人主导，适合周末亲子一起动手。

## 项目一览

### 1. 可变电阻调光（最简单的入门）

三个元件就能做：220Ω 电阻 + 旋转电位器 + 一颗 LED。拧旋钮改变回路电阻，灯跟着变亮变暗。用来讲透「电阻 → 电流 → 亮度」这条最基础的因果链。

| 文件 | 说明 |
|---|---|
| [可变电阻调光-施工文档.md](led-dimmer/可变电阻调光-施工文档.md) | 原理、材料清单、接线、分步搭建、常见问题、"为什么拧到后面没反应" |
| [可变电阻调光实物图.html](led-dimmer/可变电阻调光实物图.html) | 面包板实物接线图（元件位置 + 跳线走向，按编号插） |

### 2. 魔法小夜灯（光控 LED 灯）

适合第二课：天黑自动亮、有光自动灭的小夜灯。核心元件只有光敏电阻 + 三极管 + LED，用来讲透「传感器 → 电压 → 开关」这条链路。

| 文件 | 说明 |
|---|---|
| [魔法小夜灯-施工文档.md](magic-night-light/魔法小夜灯-施工文档.md) | 原理、材料清单、接线、分步搭建、故障排查、任务卡 |
| [魔法小夜灯电路图.html](magic-night-light/魔法小夜灯电路图.html) | 电路原理图（2N3904 三极管版） |
| [魔法小夜灯实物图.html](magic-night-light/魔法小夜灯实物图.html) | 面包板实物接线图（元件位置 + 跳线走向，按编号插） |
| [魔法小夜灯实物图-10k串联版.html](magic-night-light/魔法小夜灯实物图-10k串联版.html) | 没有 47kΩ 时：5 只 10kΩ 在下半块串成 50kΩ |

### 3. 鱼缸小卫士（水质监测与报警器）

淡水鱼缸的水温、水位、漏水、浑浊度监测。分 Arduino 版和纯面包板版两个变体。

| 文件 | 说明 |
|---|---|
| [鱼缸小卫士-施工文档.md](fish-guard/鱼缸小卫士-施工文档.md) | Arduino 版完整文档（DS18B20 + OLED + 报警 + 串口日志） |
| [fish_guard.ino](fish-guard/arduino/fish_guard/fish_guard.ino) | 鱼缸主程序 |
| [turbidity_test.ino](fish-guard/arduino/turbidity_test/turbidity_test.ino) | 浑浊度光学方案独立测试程序 |
| [鱼缸小卫士-纯面包板浑浊度.md](fish-guard/鱼缸小卫士-纯面包板浑浊度.md) | 不用 Arduino 的浑浊度阈值报警版 |
| [浑浊度电路图.html](fish-guard/浑浊度电路图.html) | LM393 浑浊度检测电路图 |
| [鱼缸小卫士-摄像头浑浊度.md](fish-guard/鱼缸小卫士-摄像头浑浊度.md) | ESP32-CAM 摄像头版：贴黑白标定板，手机看数值和取景，不受缸宽光程限制 |
| [esp32cam_turbidity.ino](fish-guard/arduino/esp32cam_turbidity/esp32cam_turbidity.ino) | 摄像头方案主程序（AP 模式 + 锁曝光 + 对比度算法） |
| [ESP32-CAM接线图.html](fish-guard/ESP32-CAM接线图.html) | 烧录接线（USB-TTL ↔ 模块）+ 运行接线（电源 + 蜂鸣器） |
| [摄像头方案-成品效果图.html](fish-guard/摄像头方案-成品效果图.html) | 60cm 缸的实际安装效果：摄像头、标定板、电子盒、手机界面 |

### 4. Scratch 街机掌机（ESP32-S3 图形化编程游戏机）

用 ESP32-S3 + 320×240 彩屏 + 9 按键自己搭一台游戏机，在 make.blockcode.fun 用 Scratch 写游戏直接下载到机器上玩。走官方开源硬件 `arcade-lite` 路线：先面包板验证，再打板做外壳。

| 文件 | 说明 |
|---|---|
| [scratch-arcade/README.md](scratch-arcade/README.md) | 项目概览、进度清单、关键提醒与资源链接 |
| [Scratch街机-施工文档.md](scratch-arcade/Scratch街机-施工文档.md) | BOM、逐针接线、刷 LITE 固件、传 io_config.py、Scratch 编程、排错 |
| [docs/DESIGN.md](scratch-arcade/docs/DESIGN.md) | 方案设计：三条路线对比、系统架构、Scratch 环境差异、扩展方向 |
| [接线图.html](scratch-arcade/docs/接线图.html) | ESP32-S3 + 屏幕 + 按键 + 音频接线图（官方默认 GPIO） |
| [io_config.py](scratch-arcade/docs/io_config.py) | 引脚配置模板（LCD/按键/声音默认映射，可直接改后上传） |

### 5. 开源微型无人机与 FPV 穿越机（进阶：硬件复刻 & 3.5 寸装机）

面向对飞行器原理与硬件制作感兴趣的家长和进阶玩家，包含两条互补路线：一条从零看懂 ESP32-S3 飞控原理图、嘉立创打板、手焊贴片并刷写开源固件；另一条按 4 周计划从模拟器、焊接特训到组装 3.5 寸 4S 模拟图传穿越机并用 Python 分析黑匣子数据。本组项目涉及高温焊接、高倍率锂电池与高速桨叶，须由成人主导实操。

| 文件 | 说明 |
|---|---|
| [琛光E1-Nano复刻指南.md](fpv-drone/琛光E1-Nano复刻指南.md) | 1S 微型 ESP32-S3 开源无人机复刻全流程：原理图精读、1.2mm 嘉立创打板、BOM、QFN 焊接体检、固件烧录与校准排错 |
| [E1-Nano电路图.svg](fpv-drone/E1-Nano电路图.svg) | 整机电路原理图（电源/采样、主控、IMU、四路电机驱动），可直接打开或嵌入文档 |
| [电路仿真与上电验证.md](fpv-drone/电路仿真与上电验证.md) | 分压接法、LDO 余量、MOS 与续流二极管的核算与仿真方案，上电前体检表、电机三级筛查 |
| [FPV无人机DIY入门指南.md](fpv-drone/FPV无人机DIY入门指南.md) | 3.5 寸 4S 模拟图传分体穿越机 4 周入门计划：分批采购 BOM、电气接线、Betaflight 调参、Python 频谱分析与安全法规 |

## 目录结构

```
learnee/
├── README.md
├── tools/                          # 电路图/实物图生成器
│   ├── breadboard_mockup.py        # 用法：python3 tools/breadboard_mockup.py [night|night10k|dimmer] [out.html]
│   └── e1_nano_schematic.py        # 用法：python3 tools/e1_nano_schematic.py [out.svg]
├── led-dimmer/                     # 可变电阻调光（电位器 + LED）
│   ├── 可变电阻调光-施工文档.md
│   └── 可变电阻调光实物图.html
├── magic-night-light/              # 魔法小夜灯（光控 LED 灯）
│   ├── 魔法小夜灯-施工文档.md
│   ├── 魔法小夜灯电路图.html
│   ├── 魔法小夜灯实物图.html
│   └── 魔法小夜灯实物图-10k串联版.html
├── fish-guard/                     # 鱼缸小卫士（水质监测与报警器）
│   ├── 鱼缸小卫士-施工文档.md
│   ├── 鱼缸小卫士-纯面包板浑浊度.md
│   ├── 鱼缸小卫士-摄像头浑浊度.md
│   ├── ESP32-CAM接线图.html
│   ├── 摄像头方案-成品效果图.html
│   ├── 浑浊度电路图.html
│   └── arduino/
│       ├── fish_guard/
│       │   └── fish_guard.ino
│       ├── turbidity_test/
│       │   └── turbidity_test.ino
│       └── esp32cam_turbidity/
│           └── esp32cam_turbidity.ino
├── scratch-arcade/                 # Scratch 街机掌机（ESP32-S3 图形化编程游戏机）
│   ├── README.md
│   ├── Scratch街机-施工文档.md
│   └── docs/
│       ├── DESIGN.md
│       ├── 接线图.html
│       └── io_config.py
└── fpv-drone/                      # 开源微型无人机与 FPV 穿越机（进阶）
    ├── 琛光E1-Nano复刻指南.md
    ├── E1-Nano电路图.svg
    ├── 电路仿真与上电验证.md
    └── FPV无人机DIY入门指南.md
```

## 安全提示

- 基础面包板项目（项目 1~3）全程低压电池（4.5V）或 5V 充电宝供电，**不接市电、不用电烙铁**（亲子场景）。
- 只有密封的传感器（如 DS18B20 防水探头、浮球开关）可以入水，其余元件一律在缸外。
- 鱼缸项目中的 pH、氨氮、亚硝酸盐等化学指标仍需用试剂检测，电子设备只负责物理量报警。
- 8 岁以下或幼儿参与时，注意 LED、三极管等小零件的吞咽风险。
- Scratch 街机掌机难度更高：面包板阶段仍只用 5V，但最后的打板/焊接外壳环节需要成人操作电烙铁；屏幕一律 3.3V，不要接 5V。
- 无人机项目（项目 5）属于高阶成人主导项目：涉及高温加热台/热风枪/电烙铁、含铅焊锡、高倍率 1S/4S 航模锂电池与高速旋转桨叶；**焊接、通电检测与电池充电必须由成人操作**，室内通电调参严禁装桨，飞行前按法规完成 UOM 实名登记并选择安全空域。
