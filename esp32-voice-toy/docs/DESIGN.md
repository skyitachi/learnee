# ESP32 语音大模型玩具 — 详细设计文档

> 版本 v1.0 · 2026-12-03
> 云端方案：DeepSeek 全家桶 API（ASR + 大模型 + TTS）
> 交付阶段：详细设计评审，暂不产出固件代码

---

## 1. 项目定义

做一个能"说话聊天"的桌面小玩具：按一下按钮（或喊唤醒词）说话，松手后设备把语音送到云端，几百毫秒到几秒后从喇叭里听到大模型的回答，同时 OLED 显示状态和字幕。

**设计约束**

- 主控用 ESP32，不接树莓派/PC；不追求离线大模型，云端推理。
- 整机物料成本控制在 150 元以内。
- 云端只用 DeepSeek 一家，API Key 不落到设备固件里。
- 首版做到"能听、能想、能答"，打断、连续对话、外壳造型放二期。

---

## 2. 关键结论（决定了整体设计）

调研后有两条硬约束，必须先讲清楚：

**结论一：DeepSeek 现在能一条龙做完，不用混搭其他厂商。**

2026-11-13 DeepSeek 开放了"全家桶应用 API"，底层能力作为独立接口开放：

| 能力 | 端点 | 说明 |
|---|---|---|
| ASR | `POST https://api.deepseek.com/v1/tools/asr` | 语音转文字 |
| LLM | Chat Completions / Messages / Responses | 文本推理，V4.1-Flash（`deepseek-flash`） |
| TTS | `POST https://api.deepseek.com/v1/tools/tts` | 整段文本合成 |
| TTS 流式 | `wss://api.deepseek.com/v1/tools/tts` | 边生成边出声 |

鉴权统一用 `Authorization: Bearer <API Key>`。所以从录音到出声，全链路都在 DeepSeek 体系内，省掉对接多家服务的格式转换和密钥管理。

**结论二：ASR 不支持流式，必须"说完再传"。**

官方 ASR 文档明确写：整个音频文件一次性上传，返回完整转写文本，**不支持流式识别**。这意味着：

- 设备端必须先收满一整段话，再上传；
- 需要"按键说话"（PTT）或本地静音检测（VAD）来判断一句话结束；
- 无法做到"边说边识别"以及云端 VAD 自动断句。

这一条直接决定了第 6 节的端上状态机设计。

**结论三：必须加一层代理服务。**

理由有三个：API Key 不能烧进固件（固件会被读出）；ASR 要 multipart 文件上传，ESP32 上实现和调试都麻烦；客户端要做格式转换和错误兜底。代理层是一台常开的 Python 服务（本机或一台便宜云主机），对设备只暴露一个简单协议。

---

## 3. 系统架构

```
┌──────────────────── 玩具本体（本地） ────────────────────┐
│  INMP441 麦克风 ──I2S──> ESP32-S3 ──I2S──> MAX98357A ──> 喇叭 │
│                            │  ▲                              │
│                       WiFi │  │ 音频回传                      │
└────────────────────────────┼──┼──────────────────────────────┘
                             │  │  WSS / HTTP（局域网或公网）
┌────────────────────────────▼──┴──────────────────────────────┐
│                    代理服务（Python）                          │
│   收 WAV ─> DeepSeek ASR ─> deepseek-flash ─> DeepSeek TTS    │
└───────────────────────────────────────────────────────────────┘
```

**组件职责**

| 组件 | 职责 | 不负责 |
|---|---|---|
| ESP32-S3 | 音频采集/播放、按键与 LED、本地唤醒词、WiFi、WAV 封装 | 识别、推理、合成、密钥保管 |
| 代理服务 | 协议转换、密钥保管、串联三个 DeepSeek 接口、错误兜底 | 音频采集、UI |
| DeepSeek ASR | 整段音频转文字 | 流式识别、`turn_detection` |
| deepseek-flash | 根据文字生成回答，维护对话上下文 | 语音 IO |
| DeepSeek TTS | 文字转 24kHz PCM 音频 | 情感/语速控制（当前不支持） |

---

## 4. 硬件设计

### 4.1 物料清单（BOM）

| 部件 | 推荐型号 | 参考价 | 关键说明 |
|---|---|---|---|
| 主控 | ESP32-S3-DevKitC-1 **N16R8** | ¥40–70 | 16MB Flash + 8MB PSRAM，**PSRAM 是底线**，音频缓冲放 Flash 里会卡死 |
| 麦克风 | INMP441 | ¥8–15 | I2S 数字 MEMS，比模拟麦省掉 ADC 且抗干扰；认准正品，假货信噪比差会导致端点检测失灵 |
| 功放 | MAX98357A | ¥8–15 | I2S 输入 D 类功放，3W 输出 |
| 喇叭 | 8Ω 3W 小喇叭 | ¥5–10 | 阻抗匹配即可 |
| 显示屏 | 0.91" I2C OLED（SSD1306） | ¥8–15 | 调试期非常有用，能直接看到识别文本和回复 |
| 输入 | 轻触按键 ×1 + 10k 电阻 | ¥2 | 首版用 PTT，比本地唤醒词稳定得多 |
| 指示 | LED ×1 + 限流电阻 | ¥2 | 状态可视化 |
| 供电 | 5V/1A Type-C 电源或 18650 + 升压 | ¥15–30 | 喇叭发声瞬间电流较大 |
| **合计** | | **约 ¥90–160** | |

> 省事替代：ESP32-S3-BOX-3 自带麦克风阵列、功放、屏幕，价格高一些但免焊接。首版如果只想快速验证软件链路，可以考虑。

### 4.2 引脚映射（以 ESP32-S3-DevKitC-1 N16R8 为例）

**INMP441 → ESP32-S3**

| INMP441 引脚 | 接 ESP32-S3 | 备注 |
|---|---|---|
| VDD | 3V3 | |
| GND | GND | |
| L/R | GND | 接地 = 固定左声道，正好符合 ASR 的单声道要求 |
| SCK | GPIO 41 | I2S 位时钟 |
| WS | GPIO 42 | 左右声道选择 |
| SD | GPIO 40 | 麦克风数据输出 |

**MAX98357A → ESP32-S3**

| MAX98357A 引脚 | 接 ESP32-S3 | 备注 |
|---|---|---|
| VIN | 5V | 单独走 5V，别和 ESP32 共用脆弱的 3.3V |
| GND | GND | |
| BCLK | GPIO 12 | 与麦克风分开，用第二个 I2S 外设 |
| LRC | GPIO 13 | |
| DIN | GPIO 14 | ESP32 输出给功放 |

**其他**

| 器件 | GPIO |
|---|---|
| 按键（PTT） | GPIO 4，内部上拉 |
| LED | GPIO 2（板载）或 GPIO 15 |
| OLED I2C SDA / SCL | GPIO 8 / GPIO 9 |

**选型避坑**

- N16R8 模组（8MB PSRAM 为 octal 模式）会占用部分 GPIO，**避开 GPIO 33–37**；同时避开 strapping 脚 GPIO 0 / 3 / 45 / 46，以及 USB 的 GPIO 19 / 20。
- 上面引脚号是常见 DevKitC-1 配置，**下单前一定对照你买到的板子原理图复核**，不同厂商的默认引脚不一样。
- I2S 时钟线尽量短（<5cm），长杜邦线会引入爆音。
- 麦克风和功放供电分开，3.3V 上并 100μF + 0.1μF 电容，否则 WiFi 发射瞬间电源纹波会让录音出现杂音甚至重启。

---

## 5. 云端接口规格

### 5.1 ASR — 整段音频转文字

```
POST https://api.deepseek.com/v1/tools/asr
Authorization: Bearer <API Key>
Content-Type: multipart/form-data
```

- 音频放在 `file` 字段。
- 格式：16-bit PCM WAV 或 Ogg Opus（从文件内容自动识别）。
- WAV 支持采样率 8000 / 16000 / 22050 / 24000 / 32000 / 44100 / 48000 Hz。
- 声道：单声道或立体声；立体声只识别左声道。
- 大小 ≤ 8 MiB，时长 ≤ 120 秒，上传需在 10 分钟内完成。
- **无语言参数**，自动检测；支持中文、粤语、英语等 21 种语言。
- 返回：

```json
{ "request_id": "...", "text": "今天天气怎么样", "duration_ms": 3200 }
```

- **不支持流式识别**，必须整段上传。
- 计价：¥0.39/小时（限时五折，刊例价 ¥0.78/小时），按秒计费，不足 1 秒按 1 秒算。

### 5.2 LLM — 生成回答

用 OpenAI 兼容的 Chat Completions，模型 `deepseek-flash`（V4.1-Flash）。

```json
{
  "model": "deepseek-flash",
  "messages": [
    {"role": "system", "content": "你是一个可爱的桌面玩具，回答控制在两句话以内，口语化，不用 Markdown。"},
    {"role": "user", "content": "<ASR 转写文本>"}
  ],
  "max_tokens": 200,
  "stream": true
}
```

玩具场景建议：

- `system` 里硬性限制回答长度，否则 TTS 会念很长一段，等待感明显。
- 用 `stream: true` 拿到首 token 后就可以开始喂给 TTS WebSocket，把"等整段生成完"的时间省掉。
- 上下文只保留最近 3–5 轮，存在代理进程内存里；设备重启不保留也可接受。
- 计价参考：空闲时段输入约 ¥1/百万 token（缓存未命中）、¥0.02/百万（命中），输出约 ¥4/百万；高峰时段翻倍。**以控制台实时价为准**。

### 5.3 TTS — 文字转语音

**两种模式都要实现：首版用整段 HTTP，二期换 WebSocket 流式。**

整段模式：

```
POST https://api.deepseek.com/v1/tools/tts
Content-Type: application/json

{"text": "今天天气不错。", "voice_id": "stella", "format": "pcm"}
```

- `voice_id`：`stella`（女，默认）或 `tide`（男）。玩具建议 `stella`。
- `format`：`wav`（默认）或 `pcm`。`pcm` 返回 **24kHz 16-bit 单声道裸 PCM**，正好可以直接喂给 I2S 功放，省掉 WAV 头解析。
- `filter_markdown`：默认 `true`，会自动去掉 Markdown 符号，适合 LLM 输出。
- 单次最多 10000 计费字符，请求体 ≤ 64KiB，最多 30 分钟音频。
- 语言自动检测，无 language 参数。
- 不支持语速控制，也不支持断点续传。

流式模式：

```
wss://api.deepseek.com/v1/tools/tts?voice_id=stella&format=pcm
```

- 鉴权：Header `Authorization: Bearer <key>`，或 subprotocol `Sec-WebSocket-Protocol: tts, bearer.<key>`。
- 客户端发 `{"event":"text","text":"..."}` 分块，最后发 `{"event":"finish_text"}`。
- 服务端返回二进制音频帧，最后一条文本消息 `{"event":"finish","code":"success"|...}`。
- 60 秒无文本输入断开，会话最长 30 分钟，服务端每 25 秒发一次 ping（客户端要处理）。
- 计价：¥1.5/万字符（限时五折，刊例价 ¥3/万字符），**一个汉字算 2 个字符**，其他字符算 1 个。

### 5.4 代理服务对外协议

**V1（整段，先跑通）**

```
POST /ask
Content-Type: multipart/form-data   (file = 16kHz 16bit mono WAV)
响应: audio/pcm 裸流，24kHz/16bit/mono
Header:  X-Asr-Text: <识别文本>
         X-Reply-Text: <回答文本>
         X-Duration-Ms: <语音时长>
```

设备拿到响应体直接写 I2S TX，拿到 header 显示到 OLED。一个 HTTP 请求搞定整轮，端上逻辑最简单。

**V2（流式，升级）**

```
WS /stream
设备 → 二进制帧：WAV 文件（一次发完）
设备 ← 文本帧：{"event":"asr","text":"..."}
设备 ← 文本帧：{"event":"llm_delta","text":"..."}
设备 ← 二进制帧：24kHz PCM 音频块，边收边播放
设备 ← 文本帧：{"event":"done"}
```

---

## 6. 端上软件设计

### 6.1 技术栈

| 项 | 选择 | 理由 |
|---|---|---|
| 框架 | **ESP-IDF 5.3+（C）** | 新 I2S 驱动（`i2s_std`）稳定；WebSocket/TLS/multipart 生态完整。Arduino-ESP32 3.x 可作为快速原型备选，但 I2S API 变动大 |
| 音频 | I2S0 RX @16kHz + I2S1 TX @24kHz | 两组独立时钟，收发采样率不同也不用切时钟 |
| 网络 | `esp_http_client` + `esp_websocket_client` | 通过 WiFi 连代理，WSS 加密 |
| JSON | cJSON | 解析代理返回的事件 |
| 唤醒词 | 首版不用；二期接 `esp-sr` | DeepSeek ASR 非流式，先做 PTT 最稳 |

### 6.2 设备状态机

```
IDLE ──按键按下──> LISTENING ──按键松开/静音超时──> UPLOADING
  ▲                                                    │
  │                                                    ▼
SPEAKING <──首个音频帧── THINKING <──ASR 文本───────────┘
  │
  └──播放完毕──> IDLE
```

| 状态 | LED | OLED 显示 |
|---|---|---|
| IDLE | 白灯常亮 | "按一下说话" |
| LISTENING | 蓝灯闪烁 | 实时音量条 |
| UPLOADING | 蓝灯常亮 | "识别中..." |
| THINKING | 黄灯闪烁 | ASR 识别出的文字 |
| SPEAKING | 绿灯常亮 | 回答文字逐字显示 |
| ERROR | 红灯闪 3 次 | 错误码（网络/ASR/TTS） |

### 6.3 录音与端点检测

- 按键按下开始录音；I2S RX DMA 缓冲 1024 sample，堆到 PSRAM ring buffer。
- 上限 30 秒（16kHz × 2B × 30 = 960KB，PSRAM 完全够）。
- 首版直接用按键松开作为结束点；二期加能量 VAD：RMS 低于阈值持续 600ms 判定结束，避免用户忘了松手。
- 结束后在音频前面补 44 字节 WAV 头：`PCM / 16000Hz / mono / 16bit`，然后上传。
- INMP441 的 L/R 接地输出左声道，直接取左声道数据即可。

### 6.4 播放

- 代理返回的裸 PCM 以 24kHz/16bit/mono 写 I2S1 TX。
- V1 等整块收齐再播；V2 边收边播，维护一个 ~200ms 的 jitter buffer 防抖。
- 播放期间若检测到麦克风有明显声音（V2 阶段），可主动断开实现"打断"，这是二期功能。

### 6.5 错误处理

| 场景 | 处理 |
|---|---|
| WiFi 断连 | 自动重连，LED 红闪，不丢当前录音（上限 30s） |
| ASR 返回 400 | 音频格式错误，检查 WAV 头；提示用户重试 |
| ASR 返回 413/504 | 音频过长或识别超时，截断到 30s 并压缩 |
| LLM/TTS 返回 400 Content Exists Risk | 内容审核命中，代理替换为兜底话术"这个我还不会回答"再合成 |
| TTS 响应中途断开 | 视为失败，不播放半截音频 |
| 429 | 退避重试 1 次，仍失败则播报"我有点忙，等一下再问我" |

---

## 7. 代理服务设计

### 7.1 目录结构（二期代码落位）

```
esp32-voice-toy/
├── docs/DESIGN.md              # 本文档
├── firmware/                   # ESP-IDF 工程（二期）
│   ├── main/
│   └── components/
└── server/                     # Python 代理（二期）
    ├── app.py                  # FastAPI 路由
    ├── deepseek_client.py      # ASR / LLM / TTS 封装
    └── requirements.txt        # fastapi, uvicorn, httpx, websockets
```

### 7.2 处理流程

```
POST /ask (WAV)
  → 调 DeepSeek ASR，拿 text
  → 空文本直接返回兜底音频
  → 调 deepseek-flash（stream），收集回答文本
  → 调 DeepSeek TTS（format=pcm），拿音频
  → 组合响应头 + PCM 返回设备
```

### 7.3 部署

- 开发期：跑在 Mac 上，设备连同一个 WiFi，代理监听 `0.0.0.0:8000`，设备里写 Mac 的局域网 IP。
- 长期：丢到一台便宜云主机（或家里常开的 NAS/软路由），套一层 HTTPS（Caddy/Nginx 自动证书），设备连公网域名。
- API Key 只放代理侧环境变量 `DEEPSEEK_API_KEY`，固件里没有任何密钥。
- 若设备暴露在公网，代理要加设备令牌校验，否则任何人都能刷你的额度。

---

## 8. 延迟与成本预算

### 8.1 单轮延迟（从"说完最后一个字"到"喇叭出声"）

| 阶段 | 预估 | 说明 |
|---|---|---|
| 静音端点检测 | 500–700ms | 可缩短到 300ms，但会误截断 |
| WAV 上传 + ASR | 400–1200ms | 取决于音频长度和网络 |
| LLM 首 token | 300–800ms | `deepseek-flash` 非思考模式 |
| LLM 整段生成 | 800–2500ms | 限制 `max_tokens=200` 后的短回答 |
| TTS 首帧 | 200–500ms | 流式模式下可与 LLM 生成重叠 |
| **合计（V1 整段）** | **约 2.2–5.7s** | 玩具可以接受 |
| **合计（V2 流式）** | **约 1.5–3.5s** | TTS 与 LLM 重叠后 |

### 8.2 单轮成本（按一次 5 秒语音 + 50 字回答估算）

| 项目 | 计价 | 单次成本 |
|---|---|---|
| ASR | ¥0.39/小时 | ≈ ¥0.0005 |
| LLM | 输入 500 tok + 输出 200 tok（空闲时段） | ≈ ¥0.0013 |
| TTS | ¥1.5/万字符，50 汉字 = 100 字符 | ≈ ¥0.015 |
| **合计** | | **≈ ¥0.017 / 轮** |

每天玩 100 轮 ≈ ¥1.7/天，约 ¥50/月。注意 ASR/TTS 是**限时五折价**，恢复原价后约翻倍。

---

## 9. 风险与对策

| 风险 | 影响 | 对策 |
|---|---|---|
| ASR 非流式 | 无法边说边识别，也不能云端自动断句 | 首版 PTT 按钮；二期本地 VAD 端点检测 |
| 无法打断 | 回答播放期间用户说话不会被响应 | 二期做本地能量检测 + 停止 I2S TX |
| 整段 TTS 首声慢 | 等待感明显 | 二期切 WebSocket 流式，LLM 首 token 后就开始合成 |
| API Key 泄露 | 被盗刷 | 只在代理侧存；公网部署加设备令牌 |
| 内容安全 | 若对外销售需合规 | DeepSeek 有安全校验参数；对外提供服务要承担内容审核、大模型登记、AI 标识义务 |
| 假货 INMP441 | 信噪比不足，VAD 失效 | 从正规渠道采购，到货先录一段频谱验证 |
| 电源纹波 | WiFi 发射时爆音/重启 | 独立供电 + 100μF 电容 + 短线 |
| PSRAM 不足 | 音频缓冲崩溃 | 必须买 N16R8，不要买不带 PSRAM 的版本 |
| 限时折扣结束 | 成本翻倍 | 预算按原价再算一遍，留余量 |

---

## 10. 分阶段实施计划

| 里程碑 | 内容 | 验收标准 |
|---|---|---|
| **M1 最小闭环** | 硬件接线 + 按键录音 + 上传 ASR + 串口打印识别文本 | 说一句话，串口能看到正确文字；不接喇叭 |
| **M2 出声** | 接入 LLM + TTS，代理 `/ask` 接口，I2S 播放 | 按键说话后喇叭能回答，OLED 显示文字 |
| **M3 体验优化** | OLED 状态/字幕、LED 状态、错误兜底话术、VAD 端点检测 | 不用一直按着按钮也能正常断句 |
| **M4 二期能力** | 本地唤醒词 `esp-sr`、TTS WebSocket 流式、打断、连续对话 | 喊唤醒词即可对话，能中途打断 |
| **M5 造型** | 外壳、电池、结构设计 | 可独立摆放使用 |

---

## 11. 待确认事项

1. **代理部署位置**：开发期先跑本机，后续是放云主机还是家里 NAS？影响设备端连接地址和是否需要 HTTPS。
2. **音色选择**：`stella`（女声）还是 `tide`（男声），玩具定位建议女声，可以先两种都生成一段试听。
3. **唤醒方式**：首版 PTT 按钮；二期是否一定要本地唤醒词？（本地唤醒会增加固件复杂度和 CPU 占用）
4. **对话人设**：system prompt 需要你定，是"科普小助手"还是"陪聊玩偶"，直接影响回答长度和风格。
5. **是否对外销售**：若只是自用玩具，合规部分可简化；若对外提供，要提前处理内容安全、大模型登记、AI 标识。

---

## 参考来源

- DeepSeek 全家桶 API 发布公告：https://api-docs.deepseek.com/zh-cn/news/news261113/
- DeepSeek ASR 文档：https://api-docs.deepseek.com/zh-cn/guides/asr
- DeepSeek TTS 文档：https://api-docs.deepseek.com/zh-cn/guides/tts
- 阿里云百炼 Realtime API 概述（备选方案对比用）：https://www.alibabacloud.com/help/zh/doc-detail/3046060.html
