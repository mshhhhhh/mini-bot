#ifndef MINIBOT_MOTORS_H_
#define MINIBOT_MOTORS_H_

#include "config.h"

#include <freertos/FreeRTOS.h>
#include <cstdint>

// DRV8833 双路电机 PWM 驱动（LEDC 通道 4~7 / 定时器 2，避开摄像头通道 0）
// 支持死区补偿、10ms 步进软启动防掉电、非阻塞定时行走与原地定角度转向
class MinibotMotors {
public:
    MinibotMotors() = default;

    void Begin();
    void Set(int left_pct, int right_pct);  // -100 ~ +100，正数前进
    void Stop();
    void RunFor(int left_pct, int right_pct, uint32_t duration_ms);
    void TurnDegrees(float deg);            // 正数 = 向左/逆时针，负数 = 向右/顺时针
    bool IsBusy() const { return timed_; }
    void Update();                          // 每 10ms 在后台行为任务中调用

private:
    static uint32_t PctToDuty(int pct);
    static void DrivePair(int ch1, int ch2, int speed, bool invert);
    static int StepToward(int cur, int target, int step);

    mutable portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    volatile int64_t stop_at_ms_ = 0;
    volatile bool timed_ = false;
    int target_l_ = 0;
    int target_r_ = 0;
    int cur_l_ = 0;
    int cur_r_ = 0;
    int64_t last_ramp_ms_ = 0;
    bool initialized_ = false;
};

#endif  // MINIBOT_MOTORS_H_
