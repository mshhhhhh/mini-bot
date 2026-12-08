#include "motors.h"
#include "config.h"

// 摄像头 XCLK 占用了 LEDC 通道0/定时器0，电机固定用通道 4~7（定时器 2、3），避免冲突
static const uint8_t CH_L1 = 4, CH_L2 = 5, CH_R1 = 6, CH_R2 = 7;
static const uint32_t DUTY_MAX = (1u << MOTOR_PWM_BITS) - 1;

static volatile uint32_t stopAt = 0;
static volatile bool timed = false;
static int targetL = 0, targetR = 0;
static int curL = 0, curR = 0;
static uint32_t lastRampMs = 0;
static portMUX_TYPE motorMux = portMUX_INITIALIZER_UNLOCKED;

static uint32_t pctToDuty(int pct) {
  if (pct <= 0) return 0;
  if (pct > 100) pct = 100;
  // 把 1~100 映射到 MOTOR_MIN_DUTY~100，保证小速度也能转
  int eff = MOTOR_MIN_DUTY + (100 - MOTOR_MIN_DUTY) * pct / 100;
  return (uint32_t)eff * DUTY_MAX / 100;
}

// DRV8833：IN1=PWM IN2=0 正转；IN1=0 IN2=PWM 反转；都为 0 滑行
static void driveOne(uint8_t pin1, uint8_t pin2, int speed, bool invert) {
  if (invert) speed = -speed;
  if (speed > 0) {
    ledcWrite(pin1, pctToDuty(speed));
    ledcWrite(pin2, 0);
  } else if (speed < 0) {
    ledcWrite(pin1, 0);
    ledcWrite(pin2, pctToDuty(-speed));
  } else {
    ledcWrite(pin1, 0);
    ledcWrite(pin2, 0);
  }
}

static int stepToward(int cur, int target, int step) {
  if (cur < target) return min(cur + step, target);
  if (cur > target) return max(cur - step, target);
  return cur;
}

void motorsBegin() {
  ledcAttachChannel(MOTOR_L_IN1, MOTOR_PWM_FREQ, MOTOR_PWM_BITS, CH_L1);
  ledcAttachChannel(MOTOR_L_IN2, MOTOR_PWM_FREQ, MOTOR_PWM_BITS, CH_L2);
  ledcAttachChannel(MOTOR_R_IN1, MOTOR_PWM_FREQ, MOTOR_PWM_BITS, CH_R1);
  ledcAttachChannel(MOTOR_R_IN2, MOTOR_PWM_FREQ, MOTOR_PWM_BITS, CH_R2);
  motorsStop();
}

void motorsSet(int left, int right) {
  portENTER_CRITICAL(&motorMux);
  timed = false;
  targetL = constrain(left, -100, 100);
  targetR = constrain(right, -100, 100);
  portEXIT_CRITICAL(&motorMux);
}

void motorsStop() {
  portENTER_CRITICAL(&motorMux);
  timed = false;
  targetL = 0; targetR = 0;
  curL = 0; curR = 0;
  portEXIT_CRITICAL(&motorMux);
  driveOne(MOTOR_L_IN1, MOTOR_L_IN2, 0, MOTOR_L_INVERT);
  driveOne(MOTOR_R_IN1, MOTOR_R_IN2, 0, MOTOR_R_INVERT);
}

void motorsRunFor(int left, int right, uint32_t ms) {
  portENTER_CRITICAL(&motorMux);
  targetL = constrain(left, -100, 100);
  targetR = constrain(right, -100, 100);
  stopAt = millis() + ms;
  timed = true;
  portEXIT_CRITICAL(&motorMux);
}

void motorsTurnDegrees(float deg) {
  if (fabsf(deg) < 8) return;
  uint32_t ms = (uint32_t)(fabsf(deg) / 360.0f * TURN_MS_PER_360);
  if (deg > 0) motorsRunFor(-TURN_SPEED, TURN_SPEED, ms);   // 左转：左轮后退 右轮前进
  else         motorsRunFor(TURN_SPEED, -TURN_SPEED, ms);
}

bool motorsBusy() { return timed; }

void motorsUpdate() {
  uint32_t now = millis();
  if (timed && (int32_t)(now - stopAt) >= 0) {
    motorsStop();
    return;
  }
  if (now - lastRampMs < 10) return;
  lastRampMs = now;

  int nl, nr;
  bool changed = false;
  portENTER_CRITICAL(&motorMux);
  nl = stepToward(curL, targetL, MOTOR_RAMP_STEP);
  nr = stepToward(curR, targetR, MOTOR_RAMP_STEP);
  if (nl != curL || nr != curR) {
    curL = nl; curR = nr;
    changed = true;
  }
  portEXIT_CRITICAL(&motorMux);

  if (changed) {
    driveOne(MOTOR_L_IN1, MOTOR_L_IN2, nl, MOTOR_L_INVERT);
    driveOne(MOTOR_R_IN1, MOTOR_R_IN2, nr, MOTOR_R_INVERT);
  }
}
