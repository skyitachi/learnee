# io_config.py
# Scratch Arcade LITE 版固件的引脚配置文件
# 来源：官方固件仓库 https://github.com/ScratchArcade/arcade
#
# 用法：
#   1. 按本文件的 GPIO 接线（见「接线图.html」）
#   2. 如需改引脚/屏幕方向，编辑本文件
#   3. 传给游戏机：
#        mpremote connect /dev/cu.usbmodemXXXX fs cp io_config.py :io_config.py
#        mpremote connect /dev/cu.usbmodemXXXX reset
#   4. 若完全按默认接线，可不传，固件已内置这份配置

# 显示屏 GPIO 默认配置
LCD = {
    # 显示屏背光
    "backlight": 21,
    # 显示屏 SCK
    "sck": 12,
    # 显示屏 MOSI
    "mosi": 11,
    # 显示屏 CS
    "cs": 10,
    # 显示屏 DC
    "dc": 45,
    # 显示屏 RESET
    "reset": 46,
    # 显示屏旋转，可用值【0 - 3】：0 和 2 是竖屏，1 和 3 是横屏
    "rotation": 3,
    # 显示屏颜色反转
    "inversion": True,
    # 显示屏颜色字节高低位交换，部分屏幕需要交换才能正常显示颜色
    "swap_color_bytes": False,
}

# 按键 GPIO 默认配置（按键另一端统一接 GND，使用内部上拉）
Keys = {
    "up": 16,
    "right": 15,
    "down": 14,
    "left": 13,
    "fn": 0,     # 同时是 BOOT 键，刷固件时要按住
    "a": 39,
    "b": 5,
    "x": 9,
    "y": 4,
}

# 声音 GPIO 默认配置（I2S，接 MAX98357A 这类数字功放）
Sound = {
    "sck": 41,
    "ws": 42,
    "data": 1,
}

# 调屏幕的常用组合：
#   画面方向不对       → 改 rotation（0/2 竖屏，1/3 横屏）
#   颜色反了/反色显示  → 改 inversion（True ↔ False）
#   红蓝颠倒/偏色      → 改 swap_color_bytes（False ↔ True）
