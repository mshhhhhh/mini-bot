#pragma once
#include <Arduino.h>

// 速度 -100 ~ +100，正数前进
void motorsBegin();
void motorsSet(int left, int right);
void motorsStop();
// 非阻塞动作：在 motorsUpdate() 中到时间自动停止
void motorsRunFor(int left, int right, uint32_t ms);
// 原地转动指定角度（正数 = 向左/逆时针），按 TURN_MS_PER_360 估算时间
void motorsTurnDegrees(float deg);
bool motorsBusy();
void motorsUpdate();
