// =====================================================================
//  MiniBot —— ESP32-S3 N16R8 桌面小机器人
//  功能：OLED 表情 / 两轮行走转向 / 四麦克风声源定位并转向 / 喇叭说话 / 摄像头图传 / 网页遥控
//  开发板设置见 README.md（ESP32S3 Dev Module, 16MB Flash, OPI PSRAM）
// =====================================================================
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Wire.h>
#include "config.h"
#include "motors.h"
#include "face.h"
#include "audio_out.h"

#include "mic_array.h"
#include "camera.h"
#include "web.h"

enum BState { B_IDLE, B_HEARD, B_TURNING, B_SLEEP };

volatile bool     gFollowSound  = true;
volatile uint32_t gLastManualMs = 0;
volatile uint32_t gLastDriveMs  = 0;

// ---------------- 电池 ----------------
static float batV = 4.0f;
float batteryVoltage() { return batV; }
int batteryPercent() {
  float p = (batV - BAT_EMPTY_V) / (BAT_FULL_V - BAT_EMPTY_V) * 100.0f;
  return constrain((int)p, 0, 100);
}
static void updateBattery() {
#if BAT_PIN >= 0
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  float v = analogReadMilliVolts(BAT_PIN) * BAT_DIVIDER / 1000.0f;
  if (v < 1.0f) return;                // 没接分压电阻
  batV = batV * 0.8f + v * 0.2f;
#endif
}

// ---------------- WiFi ----------------
static void startWiFi() {
  WiFi.setHostname(HOSTNAME);
  bool configured = strcmp(WIFI_SSID, "你的WiFi名称") != 0 && strlen(WIFI_SSID) > 0;
  if (configured) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    Serial.printf("[WiFi] 连接 %s", WIFI_SSID);
    faceShowText("WiFi...", 15000);
    for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print("."); }
    Serial.println();
  }
  if (WiFi.status() == WL_CONNECTED) {
    WiFi.setSleep(false);
    String ip = WiFi.localIP().toString();
    Serial.printf("[WiFi] 已连接, 浏览器打开 http://%s  或 http://%s.local\n", ip.c_str(), HOSTNAME);
    faceShowText(ip.c_str(), 8000);
  } else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASSWORD);
    WiFi.setSleep(false);
    Serial.printf("[WiFi] 热点模式: 连接 WiFi \"%s\" 密码 %s, 浏览器打开 http://192.168.4.1\n", AP_SSID, AP_PASSWORD);
    faceShowText("AP 192.168.4.1", 8000);
  }
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
}

// ---------------- 串口调试命令 ----------------
static void i2cScan() {
  if (!faceLockI2C(pdMS_TO_TICKS(500))) {
    Serial.println("[I2C] 总线忙，跳过扫描");
    return;
  }
  Serial.print("[I2C] 扫描:");
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a);
  }
  Serial.println("   (OLED=0x3C, ES7210=0x40~0x43)");
  faceUnlockI2C();
}

static void handleSerial() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (!line.length()) return;
  char c = line[0];
  String arg = line.length() > 2 ? line.substring(2) : "";
  gLastManualMs = millis();
  switch (c) {
    case 'f': motorsRunFor(70, 70, 800);  Serial.println("前进"); break;
    case 'b': motorsRunFor(-70, -70, 800); Serial.println("后退"); break;
    case 'l': motorsTurnDegrees(90);  Serial.println("左转90"); break;
    case 'r': motorsTurnDegrees(-90); Serial.println("右转90"); break;
    case 't': motorsTurnDegrees(arg.toFloat()); break;
    case 'x': motorsStop(); break;
    case 'e': { int e = emotionFromName(arg.c_str()); if (e >= 0) faceSetEmotion((Emotion)e, 5000); } break;
    case 's': if (!audioSay(arg.c_str())) audioChirp(arg.length() ? arg.c_str() : "hello"); break;
    case 'v': audioSetVolume(arg.toInt()); break;
    case 'm': Serial.printf("音量 %.1f dB  噪声 %.1f dB  最近方向 %.0f°  ES7210:%s\n",
                            micLevelDb(), micNoiseDb(), micLastAngle(), es7210Detected() ? "OK" : "未检测到"); break;
    case 'i': i2cScan(); break;
    case 'a': gFollowSound = !gFollowSound; Serial.printf("自动转向声源: %s\n", gFollowSound ? "开" : "关"); break;
    default:
      Serial.println("命令: f前进 b后退 l左转 r右转 t<角度> x停止 | e <表情> | s <语音名/hello/happy/babble> | v <音量>");
      Serial.println("      m麦克风状态 i扫描I2C a切换自动转向");
      Serial.println("表情: neutral happy sad angry surprised sleepy love listen dizzy");
      Serial.println("语音: hello hi happy what here ok go love sleepy lowbat startup");
  }
}

// ---------------- 行为状态机 ----------------
static BState bstate = B_IDLE;
static uint32_t stateAt = 0, lastEventMs = 0, lastSoundTurn = 0, nextIdleAct = 0, lastLowBatWarn = 0;
static float pendingAngle = 0;

static void setState(BState s) { bstate = s; stateAt = millis(); }

static void behavior() {
  uint32_t now = millis();

  // 网页摇杆失联保护：0.6 秒没收到新指令就停车
  if (gLastDriveMs && now - gLastDriveMs > 600 && !motorsBusy()) { motorsStop(); gLastDriveMs = 0; }

  // 低电量提醒
  if (BAT_PIN >= 0 && batV < BAT_EMPTY_V + 0.1f && batV > 2.5f && (lastLowBatWarn == 0 || now - lastLowBatWarn > 300000)) {
    lastLowBatWarn = now;
    faceSetEmotion(EMO_SAD, 4000);
    audioSay("lowbat");
  }

  SoundEvent ev;
  bool got = micGetEvent(&ev);
  if (got) {
    Serial.printf("[MIC] 声源 %.0f°  置信度 %.2f  %.1fdB\n", ev.angleDeg, ev.confidence, ev.levelDb);
    lastEventMs = now;
  }
  bool manual = now - gLastManualMs < 5000;

  switch (bstate) {
    case B_IDLE:
      if (got && ev.confidence > 0.18f && gFollowSound && !manual && now - lastSoundTurn > SOUND_COOLDOWN_MS) {
        pendingAngle = ev.angleDeg;
        faceLook(sinf(pendingAngle * DEG_TO_RAD), 0);    // 先用眼睛看过去（机器人左侧对应正面观看屏幕右侧）
        faceSetEmotion(EMO_SURPRISED, 900);
        setState(B_HEARD);
      } else if (now - lastEventMs > 90000 && !manual && now - stateAt > 90000) {
        faceSetEmotion(EMO_SLEEPY);
        audioChirp("sleep");
        setState(B_SLEEP);
      } else if ((int32_t)(now - nextIdleAct) >= 0 && !manual) {      // 闲着时偶尔做点小动作
        nextIdleAct = now + random(15000, 40000);
        int r = random(10);
        if (r < 3)      faceSetEmotion(EMO_HAPPY, 2500);
        else if (r < 4) { faceSetEmotion(EMO_LOVE, 2000); }
        else if (r < 5) { faceSetEmotion(EMO_LISTEN, 2000); }
        else if (r < 6) { audioChirp("babble"); faceSetEmotion(EMO_HAPPY, 2000); }
        else if (r < 7) { motorsRunFor(-50, 50, 150); }   // 扭一下
      }
      break;

    case B_HEARD:
      if (now - stateAt > 400) {
        lastSoundTurn = now;
        if (fabsf(pendingAngle) > 20) {
          motorsTurnDegrees(pendingAngle);
          setState(B_TURNING);
        } else {
          faceLook(0, 0);
          faceSetEmotion(EMO_HAPPY, 2000);
          audioSay(random(2) ? "what" : "here");
          setState(B_IDLE);
        }
      }
      break;

    case B_TURNING:
      if (!motorsBusy()) {
        faceLook(0, 0);
        faceSetEmotion(EMO_HAPPY, 2000);
        if (random(3) == 0) audioSay("what"); else audioChirp("question");
        setState(B_IDLE);
      }
      break;

    case B_SLEEP:
      if (got || manual) {
        faceSetEmotion(EMO_SURPRISED, 1000);
        audioSay("hi");
        lastEventMs = now;
        setState(B_IDLE);
      }
      break;
  }
}

// =====================================================================
void setup() {
  // 立即熄灭板载 WS2812 RGB 灯（GPIO48），防止常亮发烫
#ifdef RGB_LED_PIN
  rgbLedWrite(RGB_LED_PIN, 0, 0, 0);
#endif
  Serial.begin(115200);
  delay(300);
  Serial.println("\n===== MiniBot 启动 =====");
  Serial.printf("PSRAM: %s  %u KB\n", psramFound() ? "OK" : "未找到(检查 OPI PSRAM 设置)", ESP.getPsramSize() / 1024);

  motorsBegin();
#if BAT_PIN >= 0
  analogSetPinAttenuation(BAT_PIN, ADC_11db);
  float v0 = analogReadMilliVolts(BAT_PIN) * BAT_DIVIDER / 1000.0f;
  if (v0 >= 1.0f) batV = v0;
#endif
  Wire.begin(I2C_SDA, I2C_SCL, I2C_FREQ);
  i2cScan();

  Serial.printf("[SPK] %s\n", audioOutBegin() ? "OK" : "失败");
  Serial.printf("[MIC] ES7210 %s\n", micBegin() ? "OK" : "未检测到（检查 I2C 接线/地址）");
  Serial.printf("[OLED] %s\n", faceBegin() ? "OK" : "失败");
  faceSetEmotion(EMO_SLEEPY);
  Serial.printf("[CAM] %s\n", camBegin() ? "OK" : "失败/未启用");

  startWiFi();
  webBegin();

  faceSetEmotion(EMO_HAPPY, 3000);
  audioChirp("hello");
  audioSay("hello");
  nextIdleAct = millis() + 20000;
  lastEventMs = millis();
  Serial.println("输入 ? 回车 查看串口调试命令");
}

void loop() {
  motorsUpdate();
  updateBattery();
  handleSerial();
  behavior();
  delay(10);
}
