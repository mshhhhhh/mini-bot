#pragma once
#include <Arduino.h>

enum Emotion : uint8_t {
  EMO_NEUTRAL = 0,
  EMO_HAPPY,
  EMO_SAD,
  EMO_ANGRY,
  EMO_SURPRISED,
  EMO_SLEEPY,
  EMO_LOVE,
  EMO_LISTEN,   // 侧耳倾听（眼睛眯一点 + 声波符号）
  EMO_DIZZY,
  EMO_COUNT
};

extern const char* const EMOTION_NAMES[EMO_COUNT];

bool faceBegin();                         // 初始化 OLED 并启动绘制任务
void faceSetEmotion(Emotion e, uint32_t holdMs = 0);  // holdMs>0: 到时间自动回到 NEUTRAL
Emotion faceGetEmotion();
void faceLook(float x, float y);          // 眼珠看向 x,y ∈ [-1,1]（x 正 = 右）
void faceShowText(const char* txt, uint32_t ms = 2000);  // 底部临时显示一行小字（ASCII）
int  emotionFromName(const char* name);
bool faceLockI2C(TickType_t wait = pdMS_TO_TICKS(200));    // 共享 I2C 总线互斥锁
void faceUnlockI2C();
