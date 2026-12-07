# ESP32 语音大模型玩具

## 当前进度

- [x] 详细设计文档：`docs/DESIGN.md`
- [x] 便携化改造方案：`docs/PORTABLE.md`
- [x] M1 接线图（含官方 J1/J3 完整引脚）：`docs/M1接线图.html`
- [x] M1 固件框架：`firmware/`
- [x] M1 最小代理：`server/`
- [ ] M1 实机验证（等硬件到货）
- [ ] M2：LLM + TTS 出声
- [ ] M3：OLED / LED / VAD
- [ ] M4：本地唤醒词 + 流式 TTS + 打断

M1 的目标只有一个：**按住按钮说话，松开后串口打印出识别的文字**。不接喇叭，不接屏幕。

## 目录结构

```
esp32-voice-toy/
├── docs/                   设计文档 + 接线图
├── firmware/               ESP-IDF 工程（M1）
│   ├── CMakeLists.txt
│   ├── sdkconfig.defaults  已打开八线 PSRAM、240MHz
│   └── main/
│       ├── Kconfig.projbuild   WiFi / 代理地址 / 录音时长
│       ├── board.h             引脚定义
│       ├── audio.c             I2S0 RX 录音 → WAV（PSRAM）
│       ├── asr_client.c        multipart POST → JSON 解析
│       └── main.c              WiFi + 按键状态机
└── server/                  Python 代理（M1）
    ├── app.py              /asr 接口
    └── requirements.txt
```

## 一、先起代理

代理保管 DeepSeek API Key，固件里没有密钥。

```bash
cd server
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
export DEEPSEEK_API_KEY=sk-你的key
python app.py
```

验证代理是否正常：

```bash
curl http://127.0.0.1:8000/health
# 应返回 {"ok":true,"stage":"m1",...}
```

设备连的是局域网，所以把 `127.0.0.1` 换成运行代理那台电脑的局域网 IP。`config` 里默认填的是 `http://192.168.1.100:8000/asr`，要按你的实际网络改。

**没有硬件也能验证云端链路**：拿一段 16kHz/16bit/单声道 WAV 直接 POST：

```bash
curl -X POST http://127.0.0.1:8000/asr \
  -F "file=@test.wav;type=audio/wav"
# 应返回 {"text":"...","duration_ms":...,"request_id":"..."}
```

生成测试音频（macOS）：

```bash
say -v Ting-Ting -o test.aiff "今天天气怎么样"
ffmpeg -i test.aiff -ar 16000 -ac 1 -c:a pcm_s16le test.wav
```

## 二、配置固件

需要 ESP-IDF 5.3 或更新版本。先加载环境：

```bash
. $HOME/esp/esp-idf/export.sh      # 按你的实际安装路径
cd firmware
idf.py menuconfig
```

在 `语音玩具 M1 配置` 菜单里填三项：

| 配置项 | 填什么 |
|---|---|
| WiFi 名称 | 2.4GHz 网络的 SSID（ESP32 不支持 5GHz） |
| WiFi 密码 | 密码 |
| ASR 代理地址 | `http://<代理电脑局域网IP>:8000/asr` |

最长录音秒数默认 30，超时的自动结束上传，防止忘松手。

`sdkconfig.defaults` 已经打开了八线 PSRAM（`CONFIG_SPIRAM_MODE_OCT=y`），对应 N16R8 模组；如果换了不带 PSRAM 的板子，这里必须改，否则 1MB 录音缓冲分配会失败。

## 三、编译烧录

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

串口波特率 115200。启动后应该看到：

```
I (xxx) m1: === ESP32 语音玩具 M1 ===
I (xxx) m1: Mic: SCK=41 WS=42 SD=40
I (xxx) m1: PTT: GPIO4 (低电平有效)
I (xxx) asr: ...
I (xxx) m1: WiFi 已连接，IP: 192.168.x.x
I (xxx) m1: 就绪：按住 GPIO4 按钮说话，松开后上传识别。
```

按住按钮说话，松开后：

```
>>> 开始录音（最长 30 秒，松手结束）
>>> 录音结束，上传中...
>>> 识别结果: 今天天气怎么样
>>> 音频时长: 3200 ms
```

## 四、常见问题

| 现象 | 原因与处理 |
|---|---|
| 串口一直打印"WiFi 断开，重连中" | SSID/密码错误，或路由器是 5GHz；`idf.py menuconfig` 重填 |
| 启动就 abort，日志说 PSRAM 分配失败 | 买到了不带 PSRAM 的版本，或 `sdkconfig` 里 SPIRAM 没开 |
| 识别结果为空或乱说 | 录音是静音：查 INMP441 接线，尤其 L/R 必须接地；代码按 Philips 格式以 stereo 读、软件抽左声道，避开 ESP-IDF 16bit mono 的字节交换问题，不建议改回 mono |
| HTTP 502 | 代理没起，或 API Key 没配；先看 `curl /health` |
| 上传很慢 | 30 秒音频约 960KB，局域网应 <1s；检查 WiFi 信号 |
| 识别结果中文乱码 | 串口工具编码设为 UTF-8 |

## 五、M1 验收标准

说一句话，串口能看到正确文字。不接喇叭、不接功放、不接 OLED。

验收通过后进入 M2：代理加 `/ask` 接口串起 ASR → deepseek-flash → TTS，固件加 I2S1 TX 播放 24kHz PCM。
