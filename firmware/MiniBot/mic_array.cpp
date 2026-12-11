#include "mic_array.h"
#include "config.h"
#include "audio_out.h"
#include "motors.h"
#include <Wire.h>
#include <math.h>
#include "driver/i2s_tdm.h"
#include "driver/gpio.h"
#include "esp32-hal-rmt.h"

// ====================== ES7210 寄存器（参照商家 idf_SoundCompass） ======================
#define ES7210_RESET_REG00        0x00
#define ES7210_MAINCLK_REG02      0x02
#define ES7210_LRCK_DIVH_REG04    0x04
#define ES7210_LRCK_DIVL_REG05    0x05
#define ES7210_POWER_DOWN_REG06   0x06
#define ES7210_OSR_REG07          0x07
#define ES7210_TIME_CONTROL0_REG09 0x09
#define ES7210_TIME_CONTROL1_REG0A 0x0A
#define ES7210_SDP_INTERFACE1_REG11 0x11
#define ES7210_SDP_INTERFACE2_REG12 0x12
#define ES7210_ADC34_HPF2_REG20   0x20
#define ES7210_ADC34_HPF1_REG21   0x21
#define ES7210_ADC12_HPF2_REG22   0x22
#define ES7210_ADC12_HPF1_REG23   0x23
#define ES7210_ANALOG_REG40       0x40
#define ES7210_MIC12_BIAS_REG41   0x41
#define ES7210_MIC34_BIAS_REG42   0x42
#define ES7210_MIC1_GAIN_REG43    0x43
#define ES7210_MIC1_POWER_REG47   0x47
#define ES7210_MIC12_POWER_REG4B  0x4B
#define ES7210_MIC34_POWER_REG4C  0x4C

static bool esOk = false;

static bool esWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ES7210_I2C_ADDR);
  Wire.write(reg);
  Wire.write(val);
  uint8_t err = Wire.endTransmission(true);
  if (err != 0) Serial.printf("[ES7210] write reg 0x%02X=0x%02X err=%u\n", reg, val, err);
  return err == 0;
}

static int esRead(uint8_t reg) {
  Wire.beginTransmission(ES7210_I2C_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(true) != 0) return -1;
  if (Wire.requestFrom((uint8_t)ES7210_I2C_ADDR, (uint8_t)1) != 1) return -1;
  return Wire.read();
}

// 完全参照商家 audio_in_es7210.c：1xFS TDM, 4slot x 32bit, MCLK = 384*Fs
static bool es7210Init() {
  Wire.setClock(100000);
  delay(2);
  if (esRead(ES7210_RESET_REG00) < 0) {
    Serial.printf("[ES7210] read reg00 failed at 0x%02X\n", ES7210_I2C_ADDR);
    Wire.setClock(I2C_FREQ);
    return false;
  }

  int step = constrain(MIC_GAIN_DB / 3, 0, 14);
  uint8_t gainReg = (uint8_t)(0x10 | step);

  // 软复位（复位瞬间可能不回 ACK，不计入失败）
  Wire.beginTransmission(ES7210_I2C_ADDR);
  Wire.write(ES7210_RESET_REG00);
  Wire.write(0xFF);
  Wire.endTransmission(true);
  delay(20);

  const struct { uint8_t reg, val; } seq[] = {
    {ES7210_RESET_REG00,         0x32},
    {ES7210_TIME_CONTROL0_REG09, 0x30},
    {ES7210_TIME_CONTROL1_REG0A, 0x30},
    {ES7210_ADC12_HPF1_REG23,    0x2A},
    {ES7210_ADC12_HPF2_REG22,    0x0A},
    {ES7210_ADC34_HPF1_REG21,    0x2A},
    {ES7210_ADC34_HPF2_REG20,    0x0A},
    {ES7210_SDP_INTERFACE1_REG11, 0x60},  // I2S 格式，16bit 数据(左对齐在 32bit 槽高 16 位)
    {ES7210_SDP_INTERFACE2_REG12, 0x01},  // 1xFS TDM（4 通道顺序固定为 MIC1, MIC2, MIC3, MIC4）
    {ES7210_ANALOG_REG40,        0xC3},
    {ES7210_MIC12_BIAS_REG41,    0x70},   // 2.87V 偏置
    {ES7210_MIC34_BIAS_REG42,    0x70},
    {ES7210_MIC1_GAIN_REG43 + 0, gainReg},
    {ES7210_MIC1_GAIN_REG43 + 1, gainReg},
    {ES7210_MIC1_GAIN_REG43 + 2, gainReg},
    {ES7210_MIC1_GAIN_REG43 + 3, gainReg},
    {ES7210_MIC1_POWER_REG47 + 0, 0x08},
    {ES7210_MIC1_POWER_REG47 + 1, 0x08},
    {ES7210_MIC1_POWER_REG47 + 2, 0x08},
    {ES7210_MIC1_POWER_REG47 + 3, 0x08},
    {ES7210_OSR_REG07,           0x20},
    {ES7210_MAINCLK_REG02,       0xC1},   // adc_div=1, doubler=1, dll=1
    {ES7210_LRCK_DIVH_REG04,     0x01},   // LRCK = MCLK / 384 = fs
    {ES7210_LRCK_DIVL_REG05,     0x80},
    {ES7210_POWER_DOWN_REG06,    0x04},
    {ES7210_MIC12_POWER_REG4B,   0x0F},
    {ES7210_MIC34_POWER_REG4C,   0x0F},
    {ES7210_RESET_REG00,         0x71},
    {ES7210_RESET_REG00,         0x41},
  };

  bool ok = true;
  for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
    ok &= esWrite(seq[i].reg, seq[i].val);
  }
  Wire.setClock(I2C_FREQ);
  return ok;
}

bool es7210Detected() { return esOk; }

// ====================== I2S TDM 采集 + GCC-PHAT 声源定位 ======================
static i2s_chan_handle_t rx = nullptr;
static const int CHUNK_FRAMES = 256;
static const int FRAME_LEN    = 2048;     // 48kHz 下 42.67ms，与商家程序一致
static const float PI_F       = 3.14159265358979323846f;
static const float SOUND_SPD  = 343.0f;   // m/s
static const float MIC_DIAG_M = (MIC_RADIUS_MM * 2.0f) / 1000.0f; // 对角间距 0.0415m
static const float FRONT_DEG  = 135.0f;   // 板上 135° 朝向小车正前方

static int32_t rawChunk[CHUNK_FRAMES * 4];
static int16_t* frameBuf = nullptr;       // [FRAME_LEN * 4]
static int16_t* sigBuf   = nullptr;       // [4 * FRAME_LEN]
static float*   winBuf   = nullptr;       // [FRAME_LEN]
static float*   aRe      = nullptr;       // [FRAME_LEN]
static float*   aIm      = nullptr;       // [FRAME_LEN]
static float*   bRe      = nullptr;       // [FRAME_LEN]
static float*   bIm      = nullptr;       // [FRAME_LEN]
static float    peakBuf[33];              // 支持 max_lag <= 16
static int      maxLag   = 7;

static float smX = 1.0f, smY = 0.0f;
static volatile float levelDb = 0, noiseDb = 40, lastAngle = 0;
static volatile uint32_t muteUntil = 0;
static QueueHandle_t evQ = nullptr;

// 录音请求
static int16_t* volatile recBuf = nullptr;
static volatile uint32_t recLen = 0, recPos = 0;
static SemaphoreHandle_t recDone = nullptr;
static SemaphoreHandle_t recMutex = nullptr;
static int decimAcc = 0, decimCnt = 0;

void micMute(uint32_t ms) {
  uint32_t t = millis() + ms;
  if ((int32_t)(t - muteUntil) > 0) muteUntil = t;
}
float micLevelDb() { return levelDb; }
float micNoiseDb() { return noiseDb; }
float micLastAngle() { return lastAngle; }
bool micGetEvent(SoundEvent* ev) { return evQ && xQueueReceive(evQ, ev, 0) == pdTRUE; }

bool micRecord(int16_t* out, uint32_t samples, uint32_t timeoutMs) {
  if (!rx || !recMutex || !out || samples == 0) return false;
  if (xSemaphoreTake(recMutex, pdMS_TO_TICKS(100)) != pdTRUE) return false;
  if (recBuf) { xSemaphoreGive(recMutex); return false; }
  xSemaphoreTake(recDone, 0);
  recLen = samples; recPos = 0; decimAcc = 0; decimCnt = 0;
  recBuf = out;
  xSemaphoreGive(recMutex);

  bool ok = xSemaphoreTake(recDone, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;

  xSemaphoreTake(recMutex, portMAX_DELAY);
  recBuf = nullptr;
  xSemaphoreGive(recMutex);
  return ok;
}

// 迭代基 2 FFT（参照商家 sound_localizer.c）
static void fftExec(float* re, float* im, int n, bool inverse) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float tr = re[i]; re[i] = re[j]; re[j] = tr;
      float ti = im[i]; im[i] = im[j]; im[j] = ti;
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    float ang = 2.0f * PI_F / (float)len * (inverse ? 1.0f : -1.0f);
    float wlRe = cosf(ang), wlIm = sinf(ang);
    for (int i = 0; i < n; i += len) {
      float wr = 1.0f, wi = 0.0f;
      for (int j = 0; j < len / 2; j++) {
        int u = i + j, v = u + len / 2;
        float xr = re[v] * wr - im[v] * wi;
        float xi = re[v] * wi + im[v] * wr;
        re[v] = re[u] - xr; im[v] = im[u] - xi;
        re[u] += xr;        im[u] += xi;
        float nwr = wr * wlRe - wi * wlIm;
        wi = wr * wlIm + wi * wlRe;
        wr = nwr;
      }
    }
  }
  if (inverse) {
    float invN = 1.0f / (float)n;
    for (int i = 0; i < n; i++) { re[i] *= invN; im[i] *= invN; }
  }
}

static void fftChannel(int ch, float* re, float* im) {
  const int16_t* p = sigBuf + ch * FRAME_LEN;
  for (int i = 0; i < FRAME_LEN; i++) {
    re[i] = (float)p[i] * winBuf[i];
    im[i] = 0.0f;
  }
  fftExec(re, im, FRAME_LEN, false);
}

// GCC-PHAT 求两通道时延（采样点），同时返回时域归一化互相关置信度
static float pairDelayPhat(int aCh, int bCh, float* conf) {
  fftChannel(aCh, aRe, aIm);
  fftChannel(bCh, bRe, bIm);

  for (int k = 0; k < FRAME_LEN; k++) {
    float ar = aRe[k], ai = aIm[k], br = bRe[k], bi = bIm[k];
    float xr = ar * br + ai * bi;
    float xi = ar * bi - ai * br;
    float mag = sqrtf(xr * xr + xi * xi) + 1e-9f;
    aRe[k] = xr / mag;
    aIm[k] = xi / mag;
  }
  fftExec(aRe, aIm, FRAME_LEN, true);

  int best = -maxLag;
  float bestV = -1e9f;
  int span = 2 * maxLag + 1;
  for (int i = 0; i < span; i++) {
    int lag = -maxLag + i;
    int idx = (lag + FRAME_LEN) % FRAME_LEN;
    peakBuf[i] = aRe[idx];
    if (peakBuf[i] > bestV) { bestV = peakBuf[i]; best = lag; }
  }

  float delta = 0.0f;
  int bi = best + maxLag;
  if (bi > 0 && bi < span - 1) {
    float y0 = peakBuf[bi - 1], y1 = peakBuf[bi], y2 = peakBuf[bi + 1];
    float denom = y0 - 2.0f * y1 + y2;
    if (fabsf(denom) > 1e-9f) {
      delta = constrain(0.5f * (y0 - y2) / denom, -1.0f, 1.0f);
    }
  }

  // 时域归一化互相关作为置信度
  const int16_t* pa = sigBuf + aCh * FRAME_LEN;
  const int16_t* pb = sigBuf + bCh * FRAME_LEN;
  float num = 0.0f, ea = 0.0f, eb = 0.0f;
  for (int i = maxLag; i < FRAME_LEN - maxLag; i++) {
    float va = (float)pa[i], vb = (float)pb[i + best];
    num += va * vb; ea += va * va; eb += vb * vb;
  }
  *conf = constrain(num / (sqrtf(ea * eb) + 1e-6f), -1.0f, 1.0f);
  return (float)best + delta;
}

static bool readFrames(int16_t* dst, int totalFrames) {
  int done = 0;
  while (done < totalFrames) {
    int chunk = min(CHUNK_FRAMES, totalFrames - done);
    size_t want = chunk * 4 * sizeof(int32_t);
    size_t got = 0;
    if (i2s_channel_read(rx, rawChunk, want, &got, pdMS_TO_TICKS(200)) != ESP_OK || got == 0) {
      return false;
    }
    int n = got / (4 * sizeof(int32_t));
    for (int i = 0; i < n * 4; i++) {
      dst[done * 4 + i] = (int16_t)(rawChunk[i] >> 16);
    }
    done += n;
  }
  return true;
}

// ====================== 24 颗 WS2812 声源灯环（冰蓝拖尾，无声自动熄灭） ======================
#if defined(MIC_LED_PIN) && (MIC_LED_PIN >= 0)
static bool       ledReady = false;
static rmt_data_t ledSyms[MIC_LED_COUNT * 24 + 1];
static bool       ledIsOn = false;
static uint32_t   ledOffAt = 0;
static uint32_t   ledLastRefreshAt = 0;

static const int  TRAIL_LEN = 4;        // 目标灯 + 3 颗渐暗尾巴
static int        trailHist[4] = {-1, -1, -1, -1};
static int        trailCnt = 0;
static int        trailPrev = -1;
static uint32_t   trailLastMoveAt = 0;

static void ledRingWritePx(const uint8_t px[MIC_LED_COUNT * 3]) {
  if (!ledReady) return;
  size_t pos = 0;
  for (int i = 0; i < MIC_LED_COUNT * 3; i++) {
    for (int bit = 7; bit >= 0; bit--) {
      if (px[i] & (1 << bit)) {
        // '1' 码：T1H=800ns, T1L=500ns
        ledSyms[pos].duration0 = 8; ledSyms[pos].level0 = 1;
        ledSyms[pos].duration1 = 5; ledSyms[pos].level1 = 0;
      } else {
        // '0' 码：T0H=300ns, T0L=900ns（适配 WS2812C-2020，防止误判为 1 导致五颜六色乱亮/闪烁）
        ledSyms[pos].duration0 = 3; ledSyms[pos].level0 = 1;
        ledSyms[pos].duration1 = 9; ledSyms[pos].level1 = 0;
      }
      pos++;
    }
  }
  ledSyms[pos].duration0 = 1500; ledSyms[pos].level0 = 0;
  ledSyms[pos].duration1 = 1500; ledSyms[pos].level1 = 0;
  pos++;
  rmtWrite(MIC_LED_PIN, ledSyms, pos, RMT_WAIT_FOR_EVER);
  ledLastRefreshAt = millis();
}

static void ledRingSendOff() {
  uint8_t px[MIC_LED_COUNT * 3];
  memset(px, 0, sizeof(px));
  ledRingWritePx(px);
}

static void ledRingRenderTrail() {
  uint8_t px[MIC_LED_COUNT * 3];
  memset(px, 0, sizeof(px));
  // 尾巴亮度递减：100%, 60%, 30%, 12%
  static const float kFade[4] = { 1.0f, 0.60f, 0.30f, 0.12f };
  // 从尾到头绘制，确保头部亮度覆盖重叠位置
  for (int k = trailCnt - 1; k >= 0; k--) {
    int idx = trailHist[k];
    if (idx < 0 || idx >= MIC_LED_COUNT) continue;
    float f = kFade[k];
    // GRB 顺序，冰蓝色低功耗显示
    px[idx * 3 + 0] = (uint8_t)(42.0f * f);  // G
    px[idx * 3 + 1] = 0;                     // R
    px[idx * 3 + 2] = (uint8_t)(72.0f * f);  // B
  }
  ledRingWritePx(px);
}

static void ledRingBegin() {
  pinMode(MIC_LED_PIN, OUTPUT);
  digitalWrite(MIC_LED_PIN, LOW);
  gpio_set_drive_capability((gpio_num_t)MIC_LED_PIN, GPIO_DRIVE_CAP_3);
  delay(2);
  ledReady = rmtInit(MIC_LED_PIN, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000);
  if (ledReady) {
    rmtSetEOT(MIC_LED_PIN, LOW);
    ledRingSendOff();
    delay(20);
    ledRingSendOff();  // 连续发两次全灭帧，确保 24 颗 WS2812 彻底熄灭
    ledIsOn = false;
    trailCnt = 0;
    trailPrev = -1;
    Serial.printf("[LED] 24灯环 GPIO %d OK (拖尾模式)\n", MIC_LED_PIN);
  } else {
    Serial.printf("[LED] 24灯环 GPIO %d 初始化失败\n", MIC_LED_PIN);
  }
}

static void ledRingPoint(float boardDeg) {
  int idx = (int)lroundf(boardDeg / (360.0f / (float)MIC_LED_COUNT)) % MIC_LED_COUNT;
  uint32_t now = millis();
  if (!ledIsOn) {
    // 从熄灭状态重新触发，清空旧历史避免跨越式残留
    trailHist[0] = idx;
    trailCnt = 1;
    trailPrev = idx;
    trailLastMoveAt = now;
  } else if (idx != trailPrev) {
    for (int k = TRAIL_LEN - 1; k > 0; k--) {
      trailHist[k] = trailHist[k - 1];
    }
    trailHist[0] = idx;
    if (trailCnt < TRAIL_LEN) trailCnt++;
    trailPrev = idx;
    trailLastMoveAt = now;
  }
  ledRingRenderTrail();
  ledIsOn = true;
  ledOffAt = now + 600;  // 0.6 秒无新声音自动熄灭
}

static void ledRingTick() {
  uint32_t now = millis();
  if (ledIsOn) {
    if ((int32_t)(now - ledOffAt) >= 0) {
      ledRingSendOff();
      ledIsOn = false;
      trailCnt = 0;
      trailPrev = -1;
    } else if (trailCnt > 1 && (uint32_t)(now - trailLastMoveAt) >= 350) {
      // 声音停留在同一方向超过 350ms 时，逐步收回尾巴
      trailCnt--;
      trailLastMoveAt = now;
      ledRingRenderTrail();
    }
  } else if ((uint32_t)(now - ledLastRefreshAt) >= 400) {
    // 静音时定期补发全灭帧，防止高频 MCLK/电源毛刺导致灯珠锁存乱亮
    ledRingSendOff();
  }
}
#else
static void ledRingBegin() {}
static void ledRingPoint(float) {}
static void ledRingTick() {}
#endif

static void micTask(void*) {
  const int decim = MIC_SAMPLE_RATE / 16000;
  uint32_t lastEmitMs = 0;

  for (;;) {
    ledRingTick();
    if (!readFrames(frameBuf, FRAME_LEN)) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }

    // 1. 录音抽取到 16kHz 单声道
    if (recBuf && xSemaphoreTake(recMutex, 0) == pdTRUE) {
      if (recBuf) {
        for (int n = 0; n < FRAME_LEN && recPos < recLen; n++) {
          decimAcc += ((int32_t)frameBuf[n*4] + frameBuf[n*4+1] + frameBuf[n*4+2] + frameBuf[n*4+3]) / 4;
          if (++decimCnt >= decim) {
            recBuf[recPos++] = constrain(decimAcc / decim, -32768, 32767);
            decimAcc = 0; decimCnt = 0;
          }
        }
        if (recPos >= recLen) xSemaphoreGive(recDone);
      }
      xSemaphoreGive(recMutex);
    }

    // 2. 一阶差分预加重 + 统计音量（参照商家 sound_localizer.c）
    double totalE = 0;
    for (int c = 0; c < 4; c++) {
      int16_t* dst = sigBuf + c * FRAME_LEN;
      int16_t prev = frameBuf[c];
      for (int i = 0; i < FRAME_LEN; i++) {
        int16_t cur = frameBuf[i * 4 + c];
        int16_t hp = (int16_t)(cur - prev);
        prev = cur;
        dst[i] = hp;
        totalE += (double)hp * hp;
      }
    }
    float rms = sqrt(totalE / (FRAME_LEN * 4));
    float lv = 20.0f * log10f(rms + 1.0f);
    levelDb = lv;

    // 背景噪声跟踪：快降慢升
    if (lv < noiseDb) noiseDb += (lv - noiseDb) * 0.2f;
    else              noiseDb += (lv - noiseDb) * 0.005f;

    // 自己在说话或电机转动时静音检测，避免自触发
    if (audioBusy() || motorsBusy()) micMute(300);
    if ((int32_t)(millis() - muteUntil) < 0) { vTaskDelay(1); continue; }

    // 只有明显高于背景噪声才做 GCC-PHAT 定位
    if (lv < noiseDb + SOUND_TRIGGER_DB) { vTaskDelay(1); continue; }

    // 3. 商家正交对角双轴 GCC-PHAT（1xFS TDM 模式下：0=MIC1(0°), 1=MIC2(270°), 2=MIC3(90°), 3=MIC4(180°)）
    float conf14 = 0.0f, conf23 = 0.0f;
    float lag14 = pairDelayPhat(0, 3, &conf14);   // cos 轴：MIC1 与 MIC4
    vTaskDelay(1);                                // 主动让出 CPU，防止触发 TG1WDT 看门狗复位
    float lag23 = pairDelayPhat(2, 1, &conf23);   // sin 轴：MIC3 与 MIC2
    vTaskDelay(1);
    float conf = (fabsf(conf14) + fabsf(conf23)) * 0.5f;
    if (conf < 0.15f) continue;

    float scale = SOUND_SPD / (MIC_DIAG_M * (float)MIC_SAMPLE_RATE);
    float cosT = constrain(lag14 * scale, -1.0f, 1.0f);
    float sinT = constrain(lag23 * scale, -1.0f, 1.0f);

    // 圆形平滑
    const float alpha = 0.45f;
    smX = (1.0f - alpha) * smX + alpha * cosT;
    smY = (1.0f - alpha) * smY + alpha * sinT;

    // 商家默认 ANGLE_CLOCKWISE=0（镜像），板上角度 0°=MIC1, 90°=MIC3, 180°=MIC4, 270°=MIC2
    float boardDeg = -atan2f(smY, smX) * 180.0f / PI_F;
    while (boardDeg < 0.0f) boardDeg += 360.0f;
    while (boardDeg >= 360.0f) boardDeg -= 360.0f;

    // 点亮对应方向的灯珠
    ledRingPoint(boardDeg);

    // 换算到小车坐标系（板上 135° 朝向车头正前方，0°=正前，左正右负）
    float carDeg = FRONT_DEG - boardDeg;
    while (carDeg >  180.0f) carDeg -= 360.0f;
    while (carDeg <= -180.0f) carDeg += 360.0f;

    lastAngle = carDeg;

    uint32_t now = millis();
    if (now - lastEmitMs >= 200) {
      lastEmitMs = now;
      SoundEvent ev{carDeg, conf, lv};
      if (evQ) xQueueSend(evQ, &ev, 0);
    }
  }
}

bool micBegin() {
  // 分配 FFT 与帧缓冲区（优先内部 DRAM 保证 FFT 速度，不够则自动回落 PSRAM）
  frameBuf = (int16_t*)calloc(FRAME_LEN * 4, sizeof(int16_t));
  sigBuf   = (int16_t*)calloc(FRAME_LEN * 4, sizeof(int16_t));
  winBuf   = (float*)calloc(FRAME_LEN, sizeof(float));
  aRe      = (float*)calloc(FRAME_LEN, sizeof(float));
  aIm      = (float*)calloc(FRAME_LEN, sizeof(float));
  bRe      = (float*)calloc(FRAME_LEN, sizeof(float));
  bIm      = (float*)calloc(FRAME_LEN, sizeof(float));
  if (!frameBuf || !sigBuf || !winBuf || !aRe || !aIm || !bRe || !bIm) return false;

  for (int i = 0; i < FRAME_LEN; i++) {
    winBuf[i] = 0.5f - 0.5f * cosf(2.0f * PI_F * (float)i / (float)(FRAME_LEN - 1));
  }
  maxLag = constrain((int)ceilf(MIC_DIAG_M * (float)MIC_SAMPLE_RATE / SOUND_SPD) + 1, 2, 16);

  // 启动 I2S0 32-bit 4-slot TDM，MCLK = 384 * Fs（与商家 audio_in_es7210.c 一致）
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chan_cfg.dma_desc_num = 8;
  chan_cfg.dma_frame_num = 256;
  if (i2s_new_channel(&chan_cfg, nullptr, &rx) != ESP_OK) return false;

  i2s_tdm_config_t cfg = {
    .clk_cfg = {
      .sample_rate_hz = MIC_SAMPLE_RATE,
      .clk_src = I2S_CLK_SRC_DEFAULT,
      .mclk_multiple = I2S_MCLK_MULTIPLE_384,
    },
    .slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO,
                (i2s_tdm_slot_mask_t)(I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3)),
    .gpio_cfg = {
      .mclk = (gpio_num_t)MIC_PIN_MCLK,
      .bclk = (gpio_num_t)MIC_PIN_SCLK,
      .ws   = (gpio_num_t)MIC_PIN_LRCK,
      .dout = I2S_GPIO_UNUSED,
      .din  = (gpio_num_t)MIC_PIN_SDOUT,
      .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
    },
  };
  if (i2s_channel_init_tdm_mode(rx, &cfg) != ESP_OK) return false;
  // 先在 I2S MCLK 未输出前完成 I2C 寄存器配置，避免杜邦线串扰
  esOk = es7210Init();
  if (i2s_channel_enable(rx) != ESP_OK) return false;
  delay(10);
  if (!esOk) esOk = es7210Init();

  ledRingBegin();
  evQ = xQueueCreate(4, sizeof(SoundEvent));
  recDone = xSemaphoreCreateBinary();
  recMutex = xSemaphoreCreateMutex();
  // 优先级设为 2（低于 WiFi/系统任务），避免 FFT 计算饿死 Core 0 看门狗
  xTaskCreatePinnedToCore(micTask, "mic", 6144, nullptr, 2, nullptr, 0);
  return esOk;
}
