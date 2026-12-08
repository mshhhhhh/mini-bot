#pragma once
#include <Arduino.h>

struct SoundEvent {
  float angleDeg;     // 声源方向：0 = 正前方，+90 = 左边，-90 = 右边，±180 = 后面
  float confidence;   // 0~1
  float levelDb;      // 声音强度
};

bool  micBegin();                 // 初始化 ES7210 + I2S TDM，并启动采集/定位任务
bool  micGetEvent(SoundEvent* ev);// 有新的声源事件时返回 true（非阻塞）
float micLevelDb();               // 当前音量 dB（相对）
float micNoiseDb();               // 背景噪声 dB
float micLastAngle();
void  micMute(uint32_t ms);       // 暂停声源检测一段时间（自己说话/走路时）
// 录音：16kHz 单声道（4 路平均），阻塞直到录完。out 建议放 PSRAM
bool  micRecord(int16_t* out, uint32_t samples, uint32_t timeoutMs);
bool  es7210Detected();
