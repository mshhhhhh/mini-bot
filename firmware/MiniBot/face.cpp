#include "face.h"
#include "config.h"
#include <Wire.h>
#include <U8g2lib.h>

const char* const EMOTION_NAMES[EMO_COUNT] = {
  "neutral", "happy", "sad", "angry", "surprised", "sleepy", "love", "listen", "dizzy"
};

#if OLED_IS_SH1106
static U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(OLED_FLIP ? U8G2_R2 : U8G2_R0, U8X8_PIN_NONE, I2C_SCL, I2C_SDA);
#else
static U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(OLED_FLIP ? U8G2_R2 : U8G2_R0, U8X8_PIN_NONE, I2C_SCL, I2C_SDA);
#endif

static volatile Emotion emo = EMO_NEUTRAL;
static volatile uint32_t emoUntil = 0;
static volatile float lookTX = 0, lookTY = 0;  // 目标视线
static volatile uint32_t lookExtUntil = 0;     // 外部控制视线的有效期
static float lookX = 0, lookY = 0;             // 当前视线（平滑）
static char textBuf[24] = {0};
static volatile uint32_t textUntil = 0;
static portMUX_TYPE textMux = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t i2cMux = nullptr;

bool faceLockI2C(TickType_t wait) {
  return !i2cMux || xSemaphoreTake(i2cMux, wait) == pdTRUE;
}
void faceUnlockI2C() {
  if (i2cMux) xSemaphoreGive(i2cMux);
}

int emotionFromName(const char* name) {
  for (int i = 0; i < EMO_COUNT; i++)
    if (strcasecmp(name, EMOTION_NAMES[i]) == 0) return i;
  return -1;
}

void faceSetEmotion(Emotion e, uint32_t holdMs) {
  emo = e;
  emoUntil = holdMs ? millis() + holdMs : 0;
}
Emotion faceGetEmotion() { return emo; }

void faceLook(float x, float y) {
  lookTX = constrain(x, -1.0f, 1.0f);
  lookTY = constrain(y, -1.0f, 1.0f);
  lookExtUntil = millis() + 2500;
}

void faceShowText(const char* txt, uint32_t ms) {
  portENTER_CRITICAL(&textMux);
  strncpy(textBuf, txt, sizeof(textBuf) - 1);
  textBuf[sizeof(textBuf) - 1] = 0;
  textUntil = millis() + ms;
  portEXIT_CRITICAL(&textMux);
}

// ------------------------------------------------------------------
static void drawHeart(int cx, int cy, int s) {
  u8g2.drawDisc(cx - s / 2, cy - s / 4, s / 2 + 1);
  u8g2.drawDisc(cx + s / 2, cy - s / 4, s / 2 + 1);
  u8g2.drawTriangle(cx - s - 1, cy - s / 8, cx + s + 1, cy - s / 8, cx, cy + s);
}

// 画一只眼睛。left=true 表示屏幕左侧那只
static void drawEye(int cx, int cy, float blink, bool left, Emotion e, uint32_t t) {
  int w = 34, h = 36, r = 9;
  if (e == EMO_SURPRISED) { w = 40; h = 40; r = 19; }
  if (e == EMO_LISTEN)    { h = 26; }
  if (e == EMO_SLEEPY)    { h = 8; r = 3; }

  if (e == EMO_LOVE) {
    float beat = 1.0f + 0.12f * sinf(t * 0.012f);
    drawHeart(cx, cy, (int)(15 * beat));
    return;
  }
  if (e == EMO_DIZZY) {
    for (int rr = 4; rr <= 16; rr += 6) u8g2.drawCircle(cx, cy, rr);
    int a = (t / 60) % 4;
    u8g2.drawLine(cx, cy, cx + (a == 0 ? 16 : a == 2 ? -16 : 0), cy + (a == 1 ? 16 : a == 3 ? -16 : 0));
    return;
  }

  int hh = max(2, (int)(h * blink));
  int x0 = cx - w / 2, y0 = cy - hh / 2;
  u8g2.setDrawColor(1);
  u8g2.drawRBox(x0, y0, w, hh, min(r, hh / 2 - 1 > 0 ? hh / 2 - 1 : 0));
  if (blink < 0.3f) return;

  u8g2.setDrawColor(0);  // 下面用“黑色”切出眼皮形状
  switch (e) {
    case EMO_HAPPY:   // ^ ^ 笑眼：下半部分挖掉一个椭圆
      u8g2.drawFilledEllipse(cx, y0 + hh + 4, w / 2 + 4, hh / 2 + 2);
      break;
    case EMO_SAD:     // 外眼角下垂
      if (left) u8g2.drawTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 - 1, y0 + hh / 2);
      else      u8g2.drawTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 + w + 1, y0 + hh / 2);
      break;
    case EMO_ANGRY:   // 内眼角下压
      if (left) u8g2.drawTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 + w + 1, y0 + hh / 2 + 2);
      else      u8g2.drawTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 - 1, y0 + hh / 2 + 2);
      break;
    case EMO_SURPRISED:
      u8g2.drawDisc(cx + (int)(lookX * 6), cy + (int)(lookY * 6), 6);
      break;
    default: break;
  }
  u8g2.setDrawColor(1);
}

static void faceTask(void*) {
  float blink = 1.0f;
  uint32_t nextBlink = millis() + 2000, nextSaccade = millis() + 1500;
  int blinkPhase = 0;  // 0 睁眼 1 闭合中 2 张开中
  for (;;) {
    uint32_t t = millis();
    if (emoUntil && (int32_t)(t - emoUntil) >= 0) { emoUntil = 0; emo = EMO_NEUTRAL; }
    Emotion e = emo;

    // ---- 自动眨眼 ----
    if (blinkPhase == 0 && (int32_t)(t - nextBlink) >= 0 && e != EMO_SLEEPY) blinkPhase = 1;
    if (blinkPhase == 1) { blink -= 0.35f; if (blink <= 0.05f) { blink = 0.05f; blinkPhase = 2; } }
    else if (blinkPhase == 2) {
      blink += 0.25f;
      if (blink >= 1.0f) { blink = 1.0f; blinkPhase = 0; nextBlink = t + random(1800, 6000); }
    }

    // ---- 自动随机看来看去 ----
    if ((int32_t)(t - lookExtUntil) >= 0 && (int32_t)(t - nextSaccade) >= 0) {
      lookTX = random(-100, 101) / 100.0f * 0.8f;
      lookTY = random(-100, 101) / 100.0f * 0.5f;
      if (random(3) == 0) { lookTX = 0; lookTY = 0; }
      nextSaccade = t + random(1200, 4000);
    }
    lookX += (lookTX - lookX) * 0.35f;
    lookY += (lookTY - lookY) * 0.35f;

    // ---- 绘制 ----
    u8g2.clearBuffer();
    int ox = (int)(lookX * 12), oy = (int)(lookY * 8);
    int bob = (e == EMO_HAPPY) ? (int)(2 * sinf(t * 0.01f)) : 0;
    drawEye(36 + ox, 30 + oy + bob, blink, true, e, t);
    drawEye(92 + ox, 30 + oy + bob, blink, false, e, t);

    if (e == EMO_SLEEPY) {  // 飘 Z
      u8g2.setFont(u8g2_font_6x10_tf);
      int k = (t / 400) % 3;
      u8g2.drawStr(110, 18 - k * 4, "z");
      if (k > 0) u8g2.drawStr(116, 10 - k * 2, "Z");
    }
    if (e == EMO_LISTEN) {  // 声波
      int k = (t / 200) % 3;
      for (int i = 0; i <= k; i++) u8g2.drawCircle(64, 30, 6 + i * 5, U8G2_DRAW_UPPER_RIGHT | U8G2_DRAW_LOWER_RIGHT);
    }

    if ((int32_t)(t - textUntil) < 0) {
      char local[24];
      portENTER_CRITICAL(&textMux);
      memcpy(local, textBuf, sizeof(local));
      portEXIT_CRITICAL(&textMux);
      u8g2.setFont(u8g2_font_6x10_tf);
      int tw = u8g2.getStrWidth(local);
      u8g2.setDrawColor(0);
      u8g2.drawBox(0, 53, 128, 11);
      u8g2.setDrawColor(1);
      u8g2.drawStr((128 - tw) / 2, 62, local);
    }
    if (faceLockI2C(pdMS_TO_TICKS(100))) {
      u8g2.sendBuffer();
      faceUnlockI2C();
    }
    vTaskDelay(pdMS_TO_TICKS(33));
  }
}

bool faceBegin() {
  if (!i2cMux) i2cMux = xSemaphoreCreateMutex();
  u8g2.setBusClock(I2C_FREQ);
  if (!u8g2.begin()) return false;
  u8g2.setContrast(255);
  xTaskCreatePinnedToCore(faceTask, "face", 4096, nullptr, 2, nullptr, 1);
  return true;
}
