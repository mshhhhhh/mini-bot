#pragma once
#include <Arduino.h>

// 由 MiniBot.ino 定义的全局状态
extern volatile bool     gFollowSound;   // 是否自动转向声源
extern volatile uint32_t gLastManualMs;  // 最近一次网页手动操作时间
extern volatile uint32_t gLastDriveMs;   // 最近一次摇杆指令时间（用于失联自动停车）
float batteryVoltage();
int   batteryPercent();

bool webBegin();
