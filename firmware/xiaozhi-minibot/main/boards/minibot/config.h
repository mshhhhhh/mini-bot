#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

// =====================================================================
//  MiniBot (小智 AI 移植版) - ESP32-S3 N16R8 全局硬件引脚与参数配置
//  引脚与原 Arduino 版 firmware/MiniBot/config.h 完全一致，无需改动任何接线
// =====================================================================

// ---------------- 音频采样率 ----------------
// 内部 ES7210 四麦 TDM 以 48kHz 运行声源定位，同时抽取为 16kHz 单声道喂给小智 AFE/WakeNet
#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 16000

// ---------------- 按键与板载 RGB 灯 ----------------
#define BOOT_BUTTON_GPIO         GPIO_NUM_0
#define BUILTIN_RGB_LED_GPIO     GPIO_NUM_48   // 板载 WS2812 RGB 灯（开机强制熄灭防发热）

// ---------------- I2C0 总线（OLED + ES7210 共用）----------------
#define DISPLAY_SDA_PIN          GPIO_NUM_41
#define DISPLAY_SCL_PIN          GPIO_NUM_42
#define MINIBOT_I2C_FREQ_HZ      400000

// ---------------- OLED 显示屏 (128x64) ----------------
#define DISPLAY_WIDTH            128
#if CONFIG_OLED_SSD1306_128X32
#define DISPLAY_HEIGHT           32
#elif CONFIG_OLED_SSD1306_128X64
#define DISPLAY_HEIGHT           64
#elif CONFIG_OLED_SH1106_128X64
#define DISPLAY_HEIGHT           64
#define SH1106
#else
#define DISPLAY_HEIGHT           64
#endif

// OLED 装反了可把下面两个都改为 false（默认 true/true 与常规小智 OLED 方向一致；若需翻转 180° 改 MINIBOT_OLED_FLIP 为 1）
#define MINIBOT_OLED_FLIP        0
#if MINIBOT_OLED_FLIP
#define DISPLAY_MIRROR_X         false
#define DISPLAY_MIRROR_Y         false
#else
#define DISPLAY_MIRROR_X         true
#define DISPLAY_MIRROR_Y         true
#endif

// ---------------- ES7210 四麦克风阵列 (I2S0, 48kHz TDM) ----------------
#define ES7210_I2C_ADDR          0x40          // AD0/AD1 接法决定：0x40~0x43
#define MIC_PIN_MCLK             GPIO_NUM_38
#define MIC_PIN_SCLK             GPIO_NUM_39
#define MIC_PIN_LRCK             GPIO_NUM_40
#define MIC_PIN_SDOUT            GPIO_NUM_2    // TDM 模式 4 路音频由此脚输出
#define MIC_LED_PIN              GPIO_NUM_1    // 24 颗 WS2812 声源指示灯环（不接设 GPIO_NUM_NC）
#define MIC_LED_COUNT            24
#define MIC_TDM_SAMPLE_RATE      48000         // GCC-PHAT 声源定位采样率
#define MIC_GAIN_DB              30            // 0~37.5 dB，3dB 一档
#define MIC_RADIUS_MM            20.75f        // 四麦对角间距 41.5mm，半径 20.75mm
#define MIC_FRONT_DEG            135.0f        // 板上 135° 朝向小车正前方（0°=正前，左正右负）
#define SOUND_TRIGGER_DB         10.0f         // 比背景底噪高多少 dB 才触发声源定位（适配正常说话）
#define SOUND_COOLDOWN_MS        2500          // 两次自动转向的最短间隔 (ms)

// ---------------- MAX98357 功放 (I2S1, STD) ----------------
#define SPK_PIN_BCLK             GPIO_NUM_3
#define SPK_PIN_LRC              GPIO_NUM_45   // Strapping 脚，接 MAX98357 输入端安全（勿外接上拉）
#define SPK_PIN_DIN              GPIO_NUM_46
#define SPK_DEFAULT_VOLUME       70            // 0~100

// ---------------- DRV8833 + 双 N20 减速电机 ----------------
// 注意：红板 DRV8833 的 STBY 引脚必须接 3.3V（或 5V）拉高！
#define MOTOR_L_IN1              GPIO_NUM_47   // DRV8833 AIN1
#define MOTOR_L_IN2              GPIO_NUM_15   // DRV8833 AIN2（避开 GPIO48 板载 RGB 灯）
#define MOTOR_R_IN1              GPIO_NUM_21   // DRV8833 BIN1
#define MOTOR_R_IN2              GPIO_NUM_14   // DRV8833 BIN2
#define MOTOR_L_INVERT           0             // 左轮反了改成 1
#define MOTOR_R_INVERT           0             // 右轮反了改成 1
#define MOTOR_PWM_FREQ_HZ        20000
#define MOTOR_MIN_DUTY_PCT       35            // 0~100，低于此占空比 N20 转不动
#define MOTOR_RAMP_STEP          12            // 软启动步进（每 10ms 变化量），防电源冲击掉电
#define TURN_MS_PER_360          1600          // 原地转 360° 所需毫秒数（满速 60%），实测校准
#define TURN_SPEED_PCT           60

// ---------------- OV2640 摄像头（18 针自带晶振无 XCLK，独占 I2C1）----------------
#define CAM_ENABLE               1             // 暂不接摄像头可改 0（即使为 1 初始化失败也会安全降级）
#define CAMERA_PIN_PWDN          -1            // 模块 PWDN 直接接 GND
#define CAMERA_PIN_RESET         -1            // 模块 RST 接 3.3V
#define CAMERA_PIN_XCLK          -1            // 模块自带晶振，无需 ESP32 输出 XCLK
#define CAMERA_PIN_SIOD          4             // 摄像头专用 SDA (I2C_NUM_1)
#define CAMERA_PIN_SIOC          5             // 摄像头专用 SCL (I2C_NUM_1)
#define CAMERA_PIN_D7            16
#define CAMERA_PIN_D6            17
#define CAMERA_PIN_D5            18
#define CAMERA_PIN_D4            12
#define CAMERA_PIN_D3            10
#define CAMERA_PIN_D2            8
#define CAMERA_PIN_D1            9
#define CAMERA_PIN_D0            11
#define CAMERA_PIN_VSYNC         6
#define CAMERA_PIN_HREF          7
#define CAMERA_PIN_PCLK          13
#define CAMERA_XCLK_FREQ_HZ      20000000

// ---------------- 电池电压检测（默认关闭，GPIO1 已用作灯环）----------------
#define BAT_ADC_PIN              -1            // 未接分压电阻保持 -1
#define BAT_DIVIDER              2.0f
#define BAT_FULL_V               4.15f
#define BAT_EMPTY_V              3.40f

// ---------------- 网页控制面板 ----------------
#define MINIBOT_HOSTNAME         "minibot"
#define MINIBOT_WEB_PORT         18080
#define MINIBOT_STREAM_PORT      18081

#endif  // _BOARD_CONFIG_H_
