#include "audio_out.h"
#include "config.h"
#include "voice_clips.h"
#include "driver/i2s_std.h"
#include "freertos/stream_buffer.h"

enum JobType : uint8_t { JOB_TONE, JOB_SWEEP, JOB_PCM, JOB_SILENCE };
struct Job { JobType type; uint16_t f0, f1, ms; const int16_t* pcm; uint32_t n; };

static i2s_chan_handle_t tx = nullptr;
static QueueHandle_t jobQ = nullptr;
static StreamBufferHandle_t streamBuf = nullptr;
static volatile int volume = SPK_VOLUME;
static volatile bool playing = false;
static volatile bool stopFlag = false;
static volatile bool streamHasCarry = false;
static uint8_t streamCarryByte = 0;
static const int BUF_N = 256;

static inline int16_t scale(int32_t s) {
  // 音量曲线：平方近似，听感更线性
  int32_t v = volume * volume;            // 0..10000
  s = s * v / 10000;
  if (s > 32767) s = 32767; if (s < -32768) s = -32768;
  return (int16_t)s;
}

static void writeBuf(int16_t* buf, int n) {
  size_t wr;
  i2s_channel_write(tx, buf, n * sizeof(int16_t), &wr, portMAX_DELAY);
}

static void playSweep(uint16_t f0, uint16_t f1, uint16_t ms) {
  int16_t buf[BUF_N];
  uint32_t total = (uint32_t)SPK_SAMPLE_RATE * ms / 1000;
  float phase = 0;
  uint32_t i = 0;
  while (i < total && !stopFlag) {
    int n = min<uint32_t>(BUF_N, total - i);
    for (int k = 0; k < n; k++, i++) {
      float f = f0 + (float)(f1 - f0) * i / total;
      phase += 2 * PI * f / SPK_SAMPLE_RATE;
      if (phase > 2 * PI) phase -= 2 * PI;
      // 简单包络防止“咔哒”声
      float env = 1.0f;
      uint32_t edge = SPK_SAMPLE_RATE / 200;  // 5ms
      if (i < edge) env = (float)i / edge;
      else if (total - i < edge) env = (float)(total - i) / edge;
      int32_t s = (f0 == 0) ? 0 : (int32_t)(sinf(phase) * 14000 * env);
      buf[k] = scale(s);
    }
    writeBuf(buf, n);
  }
}

static void playPcm(const int16_t* pcm, uint32_t total) {
  int16_t buf[BUF_N];
  uint32_t i = 0;
  while (i < total && !stopFlag) {
    int n = min<uint32_t>(BUF_N, total - i);
    for (int k = 0; k < n; k++) buf[k] = scale(pcm[i + k]);
    i += n;
    writeBuf(buf, n);
  }
}

static void audioTask(void*) {
  Job j;
  int16_t sbuf[BUF_N];
  for (;;) {
    if (xQueueReceive(jobQ, &j, pdMS_TO_TICKS(5)) == pdTRUE) {
      playing = true;
      switch (j.type) {
        case JOB_TONE:    playSweep(j.f0, j.f0, j.ms); break;
        case JOB_SWEEP:   playSweep(j.f0, j.f1, j.ms); break;
        case JOB_PCM:     playPcm(j.pcm, j.n); break;
        case JOB_SILENCE: playSweep(0, 0, j.ms); break;
      }
      if (stopFlag && uxQueueMessagesWaiting(jobQ) == 0) stopFlag = false;
      playing = uxQueueMessagesWaiting(jobQ) > 0;
      continue;
    }
    // 网络推流的 PCM（保留奇数字节余数，防止 16-bit 采样高低字节错位）
    uint8_t* rawPtr = (uint8_t*)sbuf;
    size_t offset = streamHasCarry ? 1 : 0;
    if (offset) rawPtr[0] = streamCarryByte;
    size_t got = xStreamBufferReceive(streamBuf, rawPtr + offset, sizeof(sbuf) - offset, 0);
    size_t totalBytes = offset + got;
    if (totalBytes >= 2) {
      playing = true;
      int n = totalBytes / 2;
      streamHasCarry = (totalBytes & 1) != 0;
      if (streamHasCarry) streamCarryByte = rawPtr[totalBytes - 1];
      for (int k = 0; k < n; k++) sbuf[k] = scale(sbuf[k]);
      writeBuf(sbuf, n);
    } else {
      if (got == 1) { streamCarryByte = rawPtr[0]; streamHasCarry = true; }
      playing = false;
    }
  }
}

bool audioOutBegin() {
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  chan_cfg.auto_clear = true;   // 没数据时自动输出静音
  if (i2s_new_channel(&chan_cfg, &tx, nullptr) != ESP_OK) return false;

  i2s_std_config_t cfg = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SPK_SAMPLE_RATE),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED,
      .bclk = (gpio_num_t)SPK_PIN_BCLK,
      .ws   = (gpio_num_t)SPK_PIN_LRC,
      .dout = (gpio_num_t)SPK_PIN_DIN,
      .din  = I2S_GPIO_UNUSED,
      .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
    },
  };
  // 左右声道都输出同一路单声道数据，兼容任意 SD_MODE 电阻接法的 MAX98357 模块
  cfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
  if (i2s_channel_init_std_mode(tx, &cfg) != ESP_OK) return false;
  if (i2s_channel_enable(tx) != ESP_OK) return false;

  jobQ = xQueueCreate(32, sizeof(Job));
  streamBuf = xStreamBufferCreate(16 * 1024, 2);
  xTaskCreatePinnedToCore(audioTask, "spk", 6144, nullptr, 5, nullptr, 1);
  return true;
}

static void push(const Job& j) { if (jobQ) xQueueSend(jobQ, &j, pdMS_TO_TICKS(50)); }

void audioSetVolume(int v) { volume = constrain(v, 0, 100); }
int  audioGetVolume() { return volume; }
void audioTone(uint16_t f, uint16_t ms) { push({JOB_TONE, f, f, ms, nullptr, 0}); }
void audioSweep(uint16_t f0, uint16_t f1, uint16_t ms) { push({JOB_SWEEP, f0, f1, ms, nullptr, 0}); }
static void gap(uint16_t ms) { push({JOB_SILENCE, 0, 0, ms, nullptr, 0}); }
void audioPlayPCM(const int16_t* d, uint32_t n) { push({JOB_PCM, 0, 0, 0, d, n}); }
bool audioBusy() { return playing || (jobQ && uxQueueMessagesWaiting(jobQ) > 0); }

void audioStop() {
  stopFlag = true;
  streamHasCarry = false;
  if (jobQ) xQueueReset(jobQ);
  if (streamBuf) xStreamBufferReset(streamBuf);
}

size_t audioStreamWrite(const uint8_t* data, size_t len, TickType_t wait) {
  if (!streamBuf) return 0;
  return xStreamBufferSend(streamBuf, data, len, wait);
}

size_t audioClipCount() { return VOICE_CLIP_COUNT; }
const char* audioClipName(size_t i) { return i < VOICE_CLIP_COUNT ? VOICE_CLIPS[i].name : ""; }
const char* audioClipTitle(size_t i) { return i < VOICE_CLIP_COUNT ? VOICE_CLIPS[i].title : ""; }

bool audioSay(const char* name) {
  for (size_t i = 0; i < VOICE_CLIP_COUNT; i++) {
    if (strcmp(VOICE_CLIPS[i].name, name) == 0) {
      audioPlayPCM(VOICE_CLIPS[i].data, VOICE_CLIPS[i].samples);
      return true;
    }
  }
  return false;
}

// 类似 R2-D2 / Cozmo 的语气音
void audioChirp(const char* mood) {
  if (!strcmp(mood, "hello")) {
    audioSweep(600, 1400, 120); gap(40); audioSweep(900, 1800, 160);
  } else if (!strcmp(mood, "happy")) {
    audioTone(1047, 90); audioTone(1319, 90); audioTone(1568, 90); audioTone(2093, 180);
  } else if (!strcmp(mood, "sad")) {
    audioSweep(900, 400, 400); gap(60); audioSweep(600, 250, 500);
  } else if (!strcmp(mood, "question")) {
    audioSweep(700, 700, 100); audioSweep(700, 1600, 250);
  } else if (!strcmp(mood, "alert")) {
    for (int i = 0; i < 3; i++) { audioTone(2000, 70); gap(50); }
  } else if (!strcmp(mood, "sleep")) {
    audioSweep(800, 300, 700);
  } else if (!strcmp(mood, "angry")) {
    for (int i = 0; i < 4; i++) { audioSweep(300, 180, 90); gap(20); }
  } else if (!strcmp(mood, "babble")) {   // 随机叽叽喳喳
    int n = random(4, 9);
    for (int i = 0; i < n; i++) {
      audioSweep(random(500, 2500), random(500, 2500), random(40, 140));
      if (random(3) == 0) gap(random(20, 80));
    }
  } else {
    audioTone(1000, 100);
  }
}
