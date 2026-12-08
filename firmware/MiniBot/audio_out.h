#pragma once
#include <Arduino.h>

bool audioOutBegin();
void audioSetVolume(int vol);        // 0~100
int  audioGetVolume();
void audioTone(uint16_t freq, uint16_t ms);           // 排队播放一个音
void audioSweep(uint16_t f0, uint16_t f1, uint16_t ms); // 滑音
void audioChirp(const char* mood);   // 机器人“语气音”: hello/happy/sad/question/alert/sleep
bool audioSay(const char* clipName); // 播放内置语音（见 voice_clips.h）
size_t audioClipCount();
const char* audioClipName(size_t i);
const char* audioClipTitle(size_t i);
void audioPlayPCM(const int16_t* data, uint32_t samples); // 播放内存中的 16kHz 单声道 PCM
size_t audioStreamWrite(const uint8_t* data, size_t len, TickType_t wait); // 网络推流 PCM
bool audioBusy();
void audioStop();
