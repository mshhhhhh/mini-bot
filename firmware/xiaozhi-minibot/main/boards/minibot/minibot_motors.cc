#include "minibot_motors.h"

#include <driver/ledc.h>
#include <esp_log.h>
#include <esp_timer.h>

#include <algorithm>
#include <cmath>

#define TAG "MinibotMotors"

namespace {

constexpr ledc_mode_t kSpeedMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kMotorTimer = LEDC_TIMER_2;
constexpr ledc_timer_bit_t kPwmBits = LEDC_TIMER_10_BIT;
constexpr uint32_t kDutyMax = (1u << 10) - 1;

constexpr ledc_channel_t kChL1 = LEDC_CHANNEL_4;
constexpr ledc_channel_t kChL2 = LEDC_CHANNEL_5;
constexpr ledc_channel_t kChR1 = LEDC_CHANNEL_6;
constexpr ledc_channel_t kChR2 = LEDC_CHANNEL_7;

int64_t NowMs() {
    return esp_timer_get_time() / 1000;
}

void ConfigChannel(gpio_num_t pin, ledc_channel_t ch) {
    ledc_channel_config_t cfg = {
        .gpio_num = pin,
        .speed_mode = kSpeedMode,
        .channel = ch,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = kMotorTimer,
        .duty = 0,
        .hpoint = 0,
        .sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_NO_PD,
        .flags = {.output_invert = 0},
    };
    ESP_ERROR_CHECK(ledc_channel_config(&cfg));
}

void SetDuty(int ch, uint32_t duty) {
    ledc_set_duty(kSpeedMode, static_cast<ledc_channel_t>(ch), duty);
    ledc_update_duty(kSpeedMode, static_cast<ledc_channel_t>(ch));
}

}  // namespace

uint32_t MinibotMotors::PctToDuty(int pct) {
    if (pct <= 0) {
        return 0;
    }
    if (pct > 100) {
        pct = 100;
    }
    int eff = MOTOR_MIN_DUTY_PCT + (100 - MOTOR_MIN_DUTY_PCT) * pct / 100;
    return static_cast<uint32_t>(eff) * kDutyMax / 100;
}

void MinibotMotors::DrivePair(int ch1, int ch2, int speed, bool invert) {
    if (invert) {
        speed = -speed;
    }
    if (speed > 0) {
        SetDuty(ch1, PctToDuty(speed));
        SetDuty(ch2, 0);
    } else if (speed < 0) {
        SetDuty(ch1, 0);
        SetDuty(ch2, PctToDuty(-speed));
    } else {
        SetDuty(ch1, 0);
        SetDuty(ch2, 0);
    }
}

int MinibotMotors::StepToward(int cur, int target, int step) {
    if (cur < target) {
        return std::min(cur + step, target);
    }
    if (cur > target) {
        return std::max(cur - step, target);
    }
    return cur;
}

void MinibotMotors::Begin() {
    ledc_timer_config_t timer_cfg = {
        .speed_mode = kSpeedMode,
        .duty_resolution = kPwmBits,
        .timer_num = kMotorTimer,
        .freq_hz = MOTOR_PWM_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
        .deconfigure = false,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer_cfg));

    ConfigChannel(MOTOR_L_IN1, kChL1);
    ConfigChannel(MOTOR_L_IN2, kChL2);
    ConfigChannel(MOTOR_R_IN1, kChR1);
    ConfigChannel(MOTOR_R_IN2, kChR2);
    initialized_ = true;
    Stop();
    ESP_LOGI(TAG, "DRV8833 motors initialized (L=%d/%d, R=%d/%d)",
             static_cast<int>(MOTOR_L_IN1), static_cast<int>(MOTOR_L_IN2),
             static_cast<int>(MOTOR_R_IN1), static_cast<int>(MOTOR_R_IN2));
}

void MinibotMotors::Set(int left_pct, int right_pct) {
    if (!initialized_) {
        return;
    }
    portENTER_CRITICAL(&mux_);
    timed_ = false;
    target_l_ = std::clamp(left_pct, -100, 100);
    target_r_ = std::clamp(right_pct, -100, 100);
    portEXIT_CRITICAL(&mux_);
}

void MinibotMotors::Stop() {
    if (!initialized_) {
        return;
    }
    portENTER_CRITICAL(&mux_);
    timed_ = false;
    target_l_ = 0;
    target_r_ = 0;
    cur_l_ = 0;
    cur_r_ = 0;
    portEXIT_CRITICAL(&mux_);
    DrivePair(kChL1, kChL2, 0, MOTOR_L_INVERT != 0);
    DrivePair(kChR1, kChR2, 0, MOTOR_R_INVERT != 0);
}

void MinibotMotors::RunFor(int left_pct, int right_pct, uint32_t duration_ms) {
    if (!initialized_) {
        return;
    }
    int64_t until = NowMs() + duration_ms;
    portENTER_CRITICAL(&mux_);
    target_l_ = std::clamp(left_pct, -100, 100);
    target_r_ = std::clamp(right_pct, -100, 100);
    stop_at_ms_ = until;
    timed_ = true;
    portEXIT_CRITICAL(&mux_);
}

void MinibotMotors::TurnDegrees(float deg) {
    if (fabsf(deg) < 8.0f) {
        return;
    }
    uint32_t ms = static_cast<uint32_t>(fabsf(deg) / 360.0f * TURN_MS_PER_360);
    if (deg > 0) {
        RunFor(-TURN_SPEED_PCT, TURN_SPEED_PCT, ms);  // 左转：左轮后退，右轮前进
    } else {
        RunFor(TURN_SPEED_PCT, -TURN_SPEED_PCT, ms);  // 右转：左轮前进，右轮后退
    }
}

void MinibotMotors::Update() {
    if (!initialized_) {
        return;
    }
    int64_t now = NowMs();
    bool expired = false;
    portENTER_CRITICAL(&mux_);
    if (timed_ && now >= stop_at_ms_) {
        timed_ = false;
        target_l_ = 0;
        target_r_ = 0;
        cur_l_ = 0;
        cur_r_ = 0;
        expired = true;
    }
    portEXIT_CRITICAL(&mux_);
    if (expired) {
        DrivePair(kChL1, kChL2, 0, MOTOR_L_INVERT != 0);
        DrivePair(kChR1, kChR2, 0, MOTOR_R_INVERT != 0);
        return;
    }
    if (now - last_ramp_ms_ < 10) {
        return;
    }
    last_ramp_ms_ = now;

    int nl = 0, nr = 0;
    bool changed = false;
    portENTER_CRITICAL(&mux_);
    nl = StepToward(cur_l_, target_l_, MOTOR_RAMP_STEP);
    nr = StepToward(cur_r_, target_r_, MOTOR_RAMP_STEP);
    if (nl != cur_l_ || nr != cur_r_) {
        cur_l_ = nl;
        cur_r_ = nr;
        changed = true;
    }
    portEXIT_CRITICAL(&mux_);

    if (changed) {
        DrivePair(kChL1, kChL2, nl, MOTOR_L_INVERT != 0);
        DrivePair(kChR1, kChR2, nr, MOTOR_R_INVERT != 0);
    }
}
