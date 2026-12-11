// =====================================================================
//  MiniBot - ESP32-S3 N16R8 小机器人  全局配置
//  所有引脚 / 参数都在这里改，其他文件不需要动
// =====================================================================
#pragma once
#include <Arduino.h>

// ---------------- WiFi ----------------
// 填你家路由器的 WiFi（只支持 2.4G）。连不上会自动开热点 MiniBot / 12345678
#define WIFI_SSID        "YM"
#define WIFI_PASSWORD    "Yangmiao0618"
#define AP_SSID          "MiniBot"
#define AP_PASSWORD      "12345678"
#define HOSTNAME         "minibot"          // 局域网内可用 http://minibot.local 访问

// ---------------- 摄像头 OV2640 ----------------
// 适配 18 针双排自带晶振 OV2640 模块（无 XCLK）：
// 模块 PWDN 直接接 GND，RST 接 3.3V（或悬空），NC 悬空
#define CAM_PIN_PWDN     -1
#define CAM_PIN_RESET    -1
#define CAM_PIN_XCLK     -1   // 模块自带晶振，无需 ESP32 提供 XCLK
#define CAM_PIN_SIOD      4   // 模块 SDA
#define CAM_PIN_SIOC      5   // 模块 SCL
#define CAM_PIN_D7       16   // 模块 D7
#define CAM_PIN_D6       17   // 模块 D6
#define CAM_PIN_D5       18   // 模块 D5
#define CAM_PIN_D4       12   // 模块 D4
#define CAM_PIN_D3       10   // 模块 D3
#define CAM_PIN_D2        8   // 模块 D2
#define CAM_PIN_D1        9   // 模块 D1
#define CAM_PIN_D0       11   // 模块 D0
#define CAM_PIN_VSYNC     6   // 模块 VSYNC
#define CAM_PIN_HREF      7   // 模块 HREF
#define CAM_PIN_PCLK     13   // 模块 PCLK
#define CAM_ENABLE        1   // 没装摄像头时改成 0

// ---------------- I2C 总线（OLED + ES7210 共用）----------------
#define I2C_SDA          41
#define I2C_SCL          42
#define I2C_FREQ         400000

// ---------------- OLED ----------------
// 0.96 寸一般是 SSD1306；1.3 寸一般是 SH1106，如果显示花屏/偏移把下面改成 1
#define OLED_IS_SH1106    0
#define OLED_FLIP         0   // 屏幕装反了改成 1

// ---------------- DRV8833 + 两个 N20 电机 ----------------
// 注意：红板 DRV8833 的 STBY 引脚必须接 3.3V（或 5V），否则芯片待机电机不转！
// 注意：YD-ESP32-S3 板载 WS2812 RGB 灯接在 GPIO48，改用 GPIO15 驱动左电机反相，避免灯常亮发热
#define MOTOR_L_IN1      47   // DRV8833 AIN1
#define MOTOR_L_IN2      15   // DRV8833 AIN2（避开 GPIO48 板载 RGB 灯）
#define RGB_LED_PIN      48   // 板载 WS2812 RGB 灯引脚（开机强制熄灭）
#define MOTOR_R_IN1      21   // DRV8833 BIN1
#define MOTOR_R_IN2      14   // DRV8833 BIN2
#define MOTOR_L_INVERT    0   // 左轮方向反了改成 1
#define MOTOR_R_INVERT    0   // 右轮方向反了改成 1
#define MOTOR_PWM_FREQ   20000
#define MOTOR_PWM_BITS   10
#define MOTOR_MIN_DUTY   35   // 0~100，低于这个占空比 N20 转不动，按实际调
#define MOTOR_RAMP_STEP  12   // 软启动步进（每 10ms 变化量），无滤波电容时减缓电流冲击
// 原地转动 360° 大约需要多少毫秒（满速 60%）。没有编码器，靠时间估算，需要实测校准
#define TURN_MS_PER_360  1600
#define TURN_SPEED       60

// ---------------- ES7210 四麦克风 ADC (I2S0, TDM) ----------------
// 2x5 双排模块：INT 暂悬空；LED 接下方 MIC_LED_PIN（控制 24 颗 WS2812 声源指示灯环）
#define ES7210_I2C_ADDR  0x40  // AD0/AD1 接法决定：0x40~0x43
#define MIC_PIN_MCLK     38
#define MIC_PIN_SCLK     39
#define MIC_PIN_LRCK     40
#define MIC_PIN_SDOUT     2    // 模块 DOUT（TDM 模式下 4 路都在这一根线上）
#define MIC_LED_PIN       1    // 模块 LED 脚（24 颗 WS2812 灯环，不接则设 -1）
#define MIC_LED_COUNT    24
#define MIC_SAMPLE_RATE  48000 // 声源定位需要较高采样率
#define MIC_GAIN_DB      30    // 0~37.5，3dB 一档
// 4 个 TDM 槽位在机器人坐标系下的位置（单位 mm，正前方为 +X/0°，左边为 +Y/+90°）
// 已按你的 ES7210 实测参数换算：半径 20.75mm，板上 135° 朝向正前方
// TDM 槽位映射：Slot0=MIC1(0°->左后), Slot1=MIC3(90°->左前), Slot2=MIC2(270°->右后), Slot3=MIC4(180°->右前)
#define MIC_RADIUS_MM    20.75f
static const float MIC_POS_MM[4][2] = {
  { -14.67f, +14.67f },  // Slot 0 = MIC1 (0°   -> 车体 +135° 左后)
  { +14.67f, +14.67f },  // Slot 1 = MIC3 (90°  -> 车体  +45° 左前)
  { -14.67f, -14.67f },  // Slot 2 = MIC2 (270° -> 车体 -135° 右后)
  { +14.67f, -14.67f },  // Slot 3 = MIC4 (180° -> 车体  -45° 右前)
};
#define SOUND_TRIGGER_DB 10.0f // 声音比背景噪声高多少 dB 才触发（适配正常说话）
#define SOUND_COOLDOWN_MS 2500 // 两次转向之间的最短间隔

// ---------------- MAX98357 功放 (I2S1) ----------------
#define SPK_PIN_BCLK      3
#define SPK_PIN_LRC      45    // 注意：45/46 是 strapping 引脚，接 MAX98357 输入端是安全的
#define SPK_PIN_DIN      46
#define SPK_SAMPLE_RATE  16000
#define SPK_VOLUME       70    // 0~100

// ---------------- 电池电压检测 ----------------
// 电池+ --100k-- GPIO1 --100k-- GND  （分压 1/2）。无分压电阻时设为 -1 禁用
#define BAT_PIN          -1
#define BAT_DIVIDER      2.0f
#define BAT_FULL_V       4.15f
#define BAT_EMPTY_V      3.40f
