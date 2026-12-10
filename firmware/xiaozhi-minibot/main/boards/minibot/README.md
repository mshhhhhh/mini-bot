# MiniBot × 小智 AI（ESP32-S3 N16R8 桌面机器人板级支持）

本目录将原有 `firmware/MiniBot`（Arduino 版）的**全部硬件驱动与交互功能**无缝移植到了虾哥开源的 **小智 AI（xiaozhi-esp32，ESP-IDF v6）** 架构中，**无需改动任何一根原有接线**。

---

## 一、移植后的完整功能特性

1. **小智 AI 完整语音大脑**
   - 支持 **ESP-SR 离线语音唤醒**（默认“你好小智”）、Opus 实时双向语音流、大模型多轮对话、云端/自建服务端接入。
2. **ES7210 四麦阵列：语音唤醒 + GCC-PHAT 声源定位双工并行**
   - `I2S_NUM_0` 以 `48kHz` 4 通道 32-bit TDM 持续采集：
     - 一路实时 4 麦平均并 3:1 抽取为高信噪比 `16kHz` 单声道音频流，直喂小智 AFE / WakeNet；
     - 另一路实时运行正交对角双轴 **GCC-PHAT 声源定位** + **24 颗 WS2812 声源方向灯环（GPIO 1）**；
     - 支持“听到声音/唤醒时自动看向并转身面向说话人”（喇叭发声或电机转动期间自动静音防自触发）。
3. **128×64 OLED：30 FPS 丝滑动画眼 + 中文字幕/激活码叠加**
   - 完整保留原 `face.cpp` 的双圆角动画眼（自动眨眼、随机张望、声源视线跟踪、`neutral/happy/sad/angry/surprised/sleepy/love/listen/dizzy` 9 种情绪动画）；
   - 自动映射小智云端下发的情绪标签，聆听时自动呈现“眯眼 + 声波”动画；
   - 底部通过 LVGL + 动态字库叠加显示**配网提示、6 位激活验证码、WiFi IP 地址以及实时对话中文字幕**。
4. **DRV8833 双 N20 电机驱动 + 小智 MCP 语音控车**
   - 保留死区补偿、10ms 步进软启动（防无大电容掉电重启）、非阻塞定时行走与原地定角度转向；
   - 已注册小智 **MCP 工具**，可直接对小智说：
     - *“往前走两步” / “后退一点”*（`self.minibot.move`）
     - *“向左转 90 度” / “掉头” / “转个圈”*（`self.minibot.turn`）
     - *“停下”*（`self.minibot.stop`）
     - *“做个开心的表情” / “给我比个爱心眼” / “往左边看”*（`self.minibot.set_emotion`）
     - *“发个开心的声音” / “叽叽喳喳叫两声”*（`self.minibot.play_effect`）
     - *“关闭/开启自动转向声源”*（`self.minibot.set_follow_sound`）
     - *“刚才声音从哪个方向来的？控制网页地址是多少？”*（`self.minibot.get_robot_status`）
5. **OV2640 摄像头：小智视觉识图 + 网页实时图传共享**
   - 适配 18 针自带晶振无 XCLK 模块，独占 `I2C_NUM_1`（GPIO 4/5），不与 OLED/ES7210（`I2C_NUM_0`，GPIO 41/42）冲突；
   - 若未插摄像头或模块故障，开机自动输出 **20kHz 低速 SCCB 扫描与引脚电平诊断日志**，并安全降级不卡机；
   - 摄像头就绪时，既支持对小智说 *“你看看我手里拿的是什么？”*（`self.camera.take_photo` VLM 识图），也支持网页同时查看 MJPEG 视频流。
6. **完整保留局域网网页控制面板 + 串口调试命令**
   - 连上 WiFi 后自动在 `http://<机器人IP>` 启动摇杆遥控、视频图传（`:81/stream`）、表情切换、R2-D2 语气音 + 11 句内置中文短语、声源雷达、3 秒录音试听及“一键唤醒/打断小智”按钮（进入热点配网模式时自动释放 80 端口，绝不与配网页面冲突）；
   - 串口监视器继续支持 `? / f / b / l / r / t <角度> / x / e <表情> / s <音效> / v <音量> / m / i / a` 调试指令。

---

## 二、引脚对照速查（与原 Arduino 版 100% 一致）

| 模块 | 引脚连接 |
| :--- | :--- |
| **I2C0（OLED + ES7210 共用）** | `SDA = GPIO 41`, `SCL = GPIO 42` |
| **ES7210 四麦阵列 (I2S0 TDM)** | `MCLK = 38`, `SCLK = 39`, `LRCK = 40`, `DOUT = 2`, `LED(24灯环) = 1` |
| **MAX98357 功放 (I2S1 STD)** | `BCLK = 3`, `LRCLK = 45`, `DIN = 46` |
| **DRV8833 双路电机** | `AIN1 = 47`, `AIN2 = 15`, `BIN1 = 21`, `BIN2 = 14`, `STBY = 3.3V` |
| **OV2640 摄像头 (I2C1 DVP)** | `SDA = 4`, `SCL = 5`, `VSYNC = 6`, `HREF = 7`, `PCLK = 13`, `D0~D7 = 11,9,8,10,12,18,17,16` |
| **按键 & 板载 RGB 灯** | `BOOT = GPIO 0`（单击唤醒/打断对话，长按重新配网），`RGB = GPIO 48`（开机自动熄灭） |

---

## 三、编译与烧录步骤（ESP-IDF v6.1）

> **环境要求**：小智最新主线要求 **ESP-IDF v6.0.1 及以上**（官方推荐 `release/v6.1`，不支持 IDF 5.x）。

### 方法 1：使用官方一键构建脚本（推荐，自动配置中文与“你好小智”唤醒词）

在 **ESP-IDF 6.1 PowerShell / CMD 终端** 中进入 `firmware/xiaozhi-minibot` 目录：

```powershell
# 0.96 寸 SSD1306 128x64 OLED 版本（默认）
python scripts/build.py minibot --name minibot --language zh-CN --wake-word nihaoxiaozhi

# 如果是 1.3 寸 SH1106 128x64 OLED 版本，改用：
python scripts/build.py minibot --name minibot-sh1106 --language zh-CN --wake-word nihaoxiaozhi
```

> **Windows 路径过长提示**：如果 Windows 下 Ninja 报 `CreateProcess` 命令行超长错误，执行一次：
> ```powershell
> idf.py -D CMAKE_NINJA_FORCE_RESPONSE_FILE=ON reconfigure
> idf.py build
> ```

编译完成后连接 ESP32-S3 烧录并查看串口日志：

```powershell
idf.py -p COMx flash monitor
```

### 方法 2：使用 `idf.py menuconfig` 手动配置

```powershell
idf.py set-target esp32s3
idf.py menuconfig
```
在菜单中依次确认：
1. `Xiaozhi Assistant -> Target Board` 选择 **`MiniBot ESP32-S3 Desktop Robot`**
2. `Xiaozhi Assistant -> Default Language` 选择 **`Chinese`**
3. `Xiaozhi Assistant -> OLED Type` 选择 **`SSD1306 128*64`**（或 `SH1106 128*64`）
4. `Xiaozhi Assistant -> Wake Word Implementation Type` 选择 **`Wakenet model with AFE`**，并在 `ESP Speech Recognition` 中勾选 `你好小智 (wn9_nihaoxiaozhi_tts)`

然后执行：
```powershell
idf.py -D CMAKE_NINJA_FORCE_RESPONSE_FILE=ON build
idf.py -p COMx flash monitor
```

---

## 四、首次上电配网与激活

1. **WiFi 配网**：首次启动未保存 WiFi 时，机器人会自动开启 `Xiaozhi-XXXX` 热点；手机连上该热点后打开 `http://192.168.4.1` 选择家里 2.4G WiFi（长按板载 `BOOT` 键可随时重新进入配网）。
2. **后台绑定**：连上 WiFi 后，OLED 动画眼下方会滚动显示 **机器人局域网 IP**（8 秒），随后首次接入小智官方后台时会播报并显示 **6 位激活码**，登录 https://xiaozhi.me 输入验证码添加设备即可开始语音对话与控车！
3. **打开网页遥控面板**：手机或电脑浏览器访问 OLED 或串口打印的 `http://<机器人IP>`，即可同时使用摇杆遥控、视频监控和声源雷达。
