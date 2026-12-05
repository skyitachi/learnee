/*
  鱼缸小卫士 —— ESP32-CAM 摄像头浑浊度监测（AI-Thinker / OV2640）
  配套文档：fish-guard/鱼缸小卫士-摄像头浑浊度.md

  原理：缸内壁贴一块黑白棋盘格标定板，摄像头固定拍它。
        浑浊度上升 → 水中颗粒散射 → 黑块被"抬亮" → 黑白对比度下降。
        用 Michelson 对比度 (W-B)/(W+B) 作为读数，对整体亮度变化不敏感。

  关键：必须锁定曝光、增益、白平衡，否则相机会把浑浊度变化补偿掉。

  硬件：AI-Thinker ESP32-CAM（板载 OV2640），5V 独立供电（≥1A）
  网络：AP 模式，手机连 FishGuardCAM 后访问 192.168.4.1
  安全：摄像头和电子部分全在缸外；标定板贴内壁、塑封防水；不接市电、
        不控制市电负载； flashing LED 只用于指示，不作强光照射鱼。
*/

#include "esp_camera.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>

// ---------------- AI-Thinker ESP32-CAM 引脚（不要改） ----------------
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// ---------------- 参数（可改） ----------------
const char* AP_SSID     = "FishGuardCAM";
const char* AP_PASSWORD = "12345678";   // 至少 8 位；改成 "" 则开放网络

const bool USE_FLASH = false;     // true=拍照瞬间开板载补光；鱼怕光就保持 false
const int  FLASH_PIN  = 4;        // AI-Thinker 板载 flash LED（高电平亮）
const int  BUZZER_PIN = 12;       // 外接有源蜂鸣器信号脚（可改 13/14；不用 SD 卡）

const unsigned long SAMPLE_MS       = 15000UL;   // 每 15 秒采一次
const unsigned long ALARM_CONFIRM_MS = 600000UL; // 浑浊持续 10 分钟才报警
const float ALARM_PCT        = 20.0f;   // 对比度比基线低 20% 视为浑浊
const float MIN_BASELINE_C   = 0.10f;   // 基线对比度低于此值视为标定板没拍到

// 标定板 ROI：以画面中心为基准，四个采样块的位置（归一化 0~1）
// 棋盘格假设：左上白、右上黑、左下黑、右下白
struct ROI { float x, y, w, h; };  // 中心 x/y，尺寸 w/h（相对整幅）
ROI whiteROI[2] = {
  {0.35f, 0.32f, 0.12f, 0.12f},   // 左上白块
  {0.65f, 0.68f, 0.12f, 0.12f}    // 右下白块
};
ROI blackROI[2] = {
  {0.65f, 0.32f, 0.12f, 0.12f},   // 右上黑块
  {0.35f, 0.68f, 0.12f, 0.12f}    // 左下黑块
};

// ---------------- 全局状态 ----------------
WebServer server(80);
Preferences prefs;

float contrastNow = 0.0f;
float baselineC   = 0.0f;
int   cloudPct    = 0;
unsigned long turbidSince = 0;
bool  alarmActive = false;
unsigned long mutedUntil = 0;
unsigned long lastSample  = 0;

// 静态 BMP 快照缓存（灰度 8bit + 256 色调色板）
uint8_t* snapBuf = nullptr;
size_t   snapLen = 0;

// ---------------- 摄像头初始化 ----------------
bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_GRAYSCALE;
  config.frame_size   = FRAMESIZE_QVGA;   // 320x240，够用且省内存
  config.jpeg_quality = 12;
  config.fb_count     = 1;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x\n", err);
    return false;
  }

  // ★核心：锁定曝光/增益/白平衡，否则测的是相机自动调整而不是水
  sensor_t* s = esp_camera_sensor_get();
  if (s) {
    s->set_exposure_ctrl(s, 0);   // 0 = 手动曝光
    s->set_aec2(s, 0);            // 关自动曝光算法
    s->set_gain_ctrl(s, 0);       // 0 = 手动增益
    s->set_agc_gain(s, 8);        // 固定增益档位
    s->set_gainceiling(s, (gainceiling_t)2);
    s->set_whitebal(s, 0);        // 关自动白平衡
    s->set_awb_gain(s, 0);
    s->set_wb_mode(s, 1);         // 固定白平衡模式
    s->set_brightness(s, 0);
    s->set_contrast(s, 0);
    s->set_saturation(s, 0);
    s->set_special_effect(s, 0);
  }
  return true;
}

// ---------------- 灰度采样工具 ----------------
void makeBmpSnapshot(const uint8_t* gray, int W, int H);   // 前向声明

static float avgROI(const uint8_t* buf, int W, int H, const ROI& r) {
  int x0 = max(0, (int)(r.x * W - r.w * W / 2));
  int x1 = min(W, (int)(r.x * W + r.w * W / 2));
  int y0 = max(0, (int)(r.y * H - r.h * H / 2));
  int y1 = min(H, (int)(r.y * H + r.h * H / 2));
  long sum = 0; long n = 0;
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      sum += buf[y * W + x]; n++;
    }
  }
  return n ? (float)sum / n : 0.0f;
}

// 采一帧，返回 Michelson 对比度；失败返回 -1
float captureContrast() {
  if (USE_FLASH) digitalWrite(FLASH_PIN, HIGH);
  delay(80);  // 等曝光稳定

  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    if (USE_FLASH) digitalWrite(FLASH_PIN, LOW);
    return -1.0f;
  }
  if (fb->format != PIXFORMAT_GRAYSCALE || fb->len < (size_t)(fb->width * fb->height)) {
    esp_camera_fb_return(fb);
    if (USE_FLASH) digitalWrite(FLASH_PIN, LOW);
    return -1.0f;
  }

  float w = (avgROI(fb->buf, fb->width, fb->height, whiteROI[0]) +
             avgROI(fb->buf, fb->width, fb->height, whiteROI[1])) / 2.0f;
  float b = (avgROI(fb->buf, fb->width, fb->height, blackROI[0]) +
             avgROI(fb->buf, fb->width, fb->height, blackROI[1])) / 2.0f;

  // 生成 BMP 快照（含调色板），供网页看标定板是否对准
  makeBmpSnapshot(fb->buf, fb->width, fb->height);

  esp_camera_fb_return(fb);
  if (USE_FLASH) digitalWrite(FLASH_PIN, LOW);

  float c = (w + b > 1.0f) ? (w - b) / (w + b) : 0.0f;
  if (c < 0) c = 0;
  return c;
}

// ---------------- BMP 快照（灰度 + 256 调色板） ----------------
void makeBmpSnapshot(const uint8_t* gray, int W, int H) {
  const int rowBytes = ((W + 3) / 4) * 4;   // BMP 行必须 4 字节对齐
  const size_t size = 54 + 1024 + (size_t)rowBytes * H;
  if (snapLen != size) {
    free(snapBuf);
    snapBuf = (uint8_t*)malloc(size);
    snapLen = snapBuf ? size : 0;
  }
  if (!snapBuf) return;
  memset(snapBuf, 0, size);

  auto put16 = [&](size_t p, uint16_t v) { snapBuf[p] = v & 0xFF; snapBuf[p+1] = (v>>8)&0xFF; };
  auto put32 = [&](size_t p, uint32_t v) { for (int i=0;i<4;i++) snapBuf[p+i] = (v>>(8*i))&0xFF; };

  snapBuf[0]='B'; snapBuf[1]='M';
  put32(2, (uint32_t)size);
  put32(10, 54 + 1024);
  put32(14, 40);
  put16(26, 1);          // planes
  put16(28, 8);          // 8-bit
  put32(34, (uint32_t)(rowBytes * H));
  put32(18, W); put32(22, H);
  for (int i = 0; i < 256; i++) {
    snapBuf[54 + i*4]     = i;  // B
    snapBuf[54 + i*4 + 1] = i;  // G
    snapBuf[54 + i*4 + 2] = i;  // R
    snapBuf[54 + i*4 + 3] = 0;
  }
  for (int y = 0; y < H; y++) {
    // BMP 自下而上
    uint8_t* dst = snapBuf + 54 + 1024 + (size_t)(H - 1 - y) * rowBytes;
    memcpy(dst, gray + (size_t)y * W, W);
  }
}

// ---------------- NVS ----------------
void loadBaseline() {
  prefs.begin("fishcam", true);
  baselineC = prefs.getFloat("baseline", 0.0f);
  prefs.end();
  Serial.print("baseline="); Serial.println(baselineC, 4);
}
void saveBaseline() {
  prefs.begin("fishcam", false);
  prefs.putFloat("baseline", baselineC);
  prefs.end();
}

// ---------------- 报警逻辑 ----------------
void updateAlarm(unsigned long now) {
  if (baselineC < MIN_BASELINE_C) { alarmActive = false; return; }
  cloudPct = (int)constrain((1.0f - contrastNow / baselineC) * 100.0f, 0, 100);

  bool cond = (cloudPct > ALARM_PCT);
  if (!cond) {
    turbidSince = 0;
    alarmActive = false;
    return;
  }
  if (turbidSince == 0) turbidSince = now;
  if (now - turbidSince >= ALARM_CONFIRM_MS) alarmActive = true;
}

// ---------------- 蜂鸣器（非阻塞，主循环每轮调用） ----------------
void driveBuzzer(unsigned long now) {
  unsigned long period = 0, on = 0;
  // 静音期间不响，但报警状态照常记录
  if (alarmActive && now >= mutedUntil) {
    period = 2000; on = 200;   // 每 2 秒响 0.2 秒
  }
  if (period == 0) digitalWrite(BUZZER_PIN, LOW);
  else digitalWrite(BUZZER_PIN, (now % period) < on ? HIGH : LOW);
}

// ---------------- Web 页面 ----------------
String htmlPage() {
  String s;
  s.reserve(3000);
  s += "<!DOCTYPE html><html lang='zh'><head><meta charset='utf-8'>";
  s += "<meta http-equiv='refresh' content='15'>";
  s += "<meta name='viewport' content='width=device-width,initial-scale=1'>";
  s += "<title>鱼缸小卫士 · 摄像头浑浊度</title>";
  s += "<style>body{font-family:-apple-system,'PingFang SC',sans-serif;max-width:640px;margin:24px auto;padding:0 16px;color:#222}";
  s += "h1{font-size:20px} .big{font-size:36px;font-weight:600} .ok{color:#1D9E75}.bad{color:#c0392b}";
  s += "table{border-collapse:collapse;width:100%}td,th{padding:6px 8px;border-bottom:1px solid #ddd;text-align:left}";
  s += "button{padding:8px 14px;margin:4px 4px 4px 0;font-size:14px;cursor:pointer}";
  s += ".wrap{position:relative;width:320px;height:240px} .wrap img{width:320px;height:240px;display:block}";
  s += ".roi{position:absolute;border:2px solid;border-radius:2px}.w{border-color:#1D9E75}.b{border-color:#c0392b}";
  s += "</style></head><body>";
  s += "<h1>鱼缸小卫士 · 摄像头浑浊度</h1>";

  s += "<div class='big " + String(alarmActive ? "bad" : "ok") + "'>";
  s += String(cloudPct) + "%</div>";
  s += "<p>" + String(alarmActive ? "水变浑 · 请检查过滤/换水" :
                      (baselineC < MIN_BASELINE_C ? "请先校准基线" : "正常")) + "</p>";

  s += "<table>";
  s += "<tr><th>当前对比度</th><td>" + String(contrastNow, 4) + "</td></tr>";
  s += "<tr><th>清水基线</th><td>" + String(baselineC, 4) + "</td></tr>";
  s += "<tr><th>报警阈值</th><td>低于基线 " + String(ALARM_PCT, 0) + "% · 持续 " + String(ALARM_CONFIRM_MS/60000) + " 分钟</td></tr>";
  s += "<tr><th>静音</th><td>" + String(millis() < mutedUntil ? "中" : "关") + "</td></tr>";
  s += "</table>";

  s += "<h3>标定板取景（绿=白块采样，红=黑块采样）</h3>";
  s += "<div class='wrap'><img src='/snapshot'>";
  auto roiDiv = [&](const ROI& r, const char* cls) {
    s += "<div class='roi " + String(cls) + "' style='left:";
    s += String((r.x - r.w/2)*100, 1) + "%;top:" + String((r.y - r.h/2)*100, 1) + "%;";
    s += "width:" + String(r.w*100, 1) + "%;height:" + String(r.h*100, 1) + "%'></div>";
  };
  for (auto& r : whiteROI) roiDiv(r, "w");
  for (auto& r : blackROI) roiDiv(r, "b");
  s += "</div>";

  s += "<h3>操作</h3>";
  s += "<form action='/calibrate' method='get'><button>把当前清水状态存为基线</button></form>";
  s += "<form action='/mute' method='get'><button>静音 10 分钟</button></form>";
  s += "<p style='font-size:13px;color:#666'>页面每 15 秒自动刷新。首次使用：擦干净玻璃 → 保持正常光照 → 点“存为基线”。";
  s += "若框没对准黑白块，改代码里的 whiteROI / blackROI 后重新上传。</p>";
  s += "</body></html>";
  return s;
}

void handleRoot()   { server.send(200, "text/html", htmlPage()); }
void handleSnapshot() {
  if (!snapBuf) { server.send(404, "text/plain", "no snapshot"); return; }
  // send_P 带长度，二进制安全；ESP32 上 RAM 指针同样适用
  server.send_P(200, "image/bmp", (const char*)snapBuf, snapLen);
}
void handleCalibrate() {
  float c = captureContrast();
  if (c >= MIN_BASELINE_C) {
    baselineC = c;
    saveBaseline();
    alarmActive = false;
    Serial.print("CAL saved baseline="); Serial.println(baselineC, 4);
  } else {
    Serial.println("CAL too dark / check board");
  }
  server.sendHeader("Location", "/");
  server.send(302);
}
void handleMute() {
  mutedUntil = millis() + 600000UL;
  server.sendHeader("Location", "/");
  server.send(302);
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(9600);
  delay(200);

  pinMode(FLASH_PIN, OUTPUT);
  digitalWrite(FLASH_PIN, LOW);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  if (!initCamera()) {
    Serial.println("FATAL: camera init failed");
    while (1) delay(1000);
  }
  delay(500);
  captureContrast();           // 丢弃前两帧（初次曝光不稳）
  captureContrast();

  loadBaseline();

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  Serial.print("AP IP: "); Serial.println(WiFi.softAPIP());

  server.on("/", handleRoot);
  server.on("/snapshot", handleSnapshot);
  server.on("/calibrate", handleCalibrate);
  server.on("/mute", handleMute);
  server.begin();

  Serial.println("sec,contrast,baseline,cloudPct,alarm");
}

void loop() {
  server.handleClient();
  unsigned long now = millis();
  driveBuzzer(now);

  if (now - lastSample >= SAMPLE_MS) {
    lastSample = now;
    contrastNow = captureContrast();
    updateAlarm(now);

    float logC = contrastNow;
    Serial.print(now / 1000); Serial.print(',');
    Serial.print(logC, 4); Serial.print(',');
    Serial.print(baselineC, 4); Serial.print(',');
    Serial.print(cloudPct); Serial.print(',');
    Serial.println(alarmActive);
  }
}
