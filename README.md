# MiniBot —— ESP32-S3 N16R8 桌面小机器人

集成功能：
- **表情显示**：OLED 128×64 丝滑动画眼（自动眨眼、随机张望、9 种情绪、底部文字提示）
- **行走与转向**：DRV8833 + 双 N20 减速电机，支持网页摇杆差速遥控、定角度原地转向、失联自动刹车
- **听觉与声源定位**：ES7210 四通道麦克风 I2S TDM 采集 + 互相关 TDOA 定位，听到声音自动看向并转向声源
- **说话与音效**：MAX98357 功放，内置 11 句中文语音 + 8 种机器人语气音（R2-D2 风格）+ 支持 `/play` 接口流式播放 16kHz PCM（便于后续接入大模型语音对话）
- **视觉图传**：OV2640 实时 MJPEG 视频流 + 拍照
- **电池监控**：支持低电量语音提醒与网页电量显示

---

## 一、项目目录结构

```text
MiniBot/
├── README.md                     # 本文件（IDE 配置、烧录与调试指南）
├── docs/
│   └── WIRING.md                 # 完整接线图、供电方案与 PCB 建议
├── firmware/
│   └── MiniBot/
│       ├── MiniBot.ino           # 主程序、状态机、WiFi、串口调试
│       ├── config.h              # ★ 所有引脚、WiFi、电机、麦克风参数都在这里改
│       ├── motors.h / .cpp       # DRV8833 PWM 驱动与定角度转向
│       ├── face.h / .cpp         # OLED 表情动画（独立 FreeRTOS 任务）
│       ├── audio_out.h / .cpp    # MAX98357 I2S 输出、音效、语音播放
│       ├── voice_clips.h         # 11 句内置中文语音（16kHz PCM 数组）
│       ├── mic_array.h / .cpp    # ES7210 驱动 + I2S TDM + 4 麦声源定位
│       ├── camera.h / .cpp       # OV2640 摄像头初始化
│       └── web.h / .cpp / web_page.h  # 手机/电脑网页控制面板与图传服务
└── tools/
    ├── gen_voice.ps1             # 用 Windows 中文 TTS 重新生成内置语音
    └── wav2header.py             # 将 WAV 转为 voice_clips.h
```

---

## 二、Arduino IDE 配置与烧录步骤

在你的开发电脑上打开 **Arduino IDE 2.x**，按以下步骤配置：

### 1. 安装 ESP32 开发板支持包
1. 打开 **文件 → 首选项**，在「其他开发板管理器地址」中添加：
   ```text
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```
2. 打开左侧 **开发板管理器**，搜索 `esp32`（作者 Espressif Systems），推荐安装 **3.1.x ~ 3.3.x** 稳定版（已验证完全兼容本固件中的 `driver/i2s_std.h`、`driver/i2s_tdm.h`、`ledcAttachChannel` 和 `esp_camera`）。

### 2. 安装依赖库
打开左侧 **库管理器**，搜索并安装：
- **`U8g2`**（作者 oliver）—— 用于驱动 OLED 显示屏

> 其余库（`WiFi`、`ESPmDNS`、`Wire`、`esp_camera`、`esp_http_server`、`driver/i2s_*`）均由 ESP32 核心包自带，无需额外安装。

### 3. 开发板工具栏配置（针对 ESP32-S3 N16R8）
打开 `firmware/MiniBot/MiniBot.ino`，在顶部 **工具（Tools）** 菜单中严格按下面设置：

| 选项 | 推荐值 | 说明 |
| :--- | :--- | :--- |
| **开发板 (Board)** | `ESP32S3 Dev Module` | |
| **USB CDC On Boot** | `Enabled` | 若插原生 USB 口看串口日志必须开启；插 UART 口可设 Disabled |
| **Flash Size** | `16MB (128Mb)` | 对应 N16 |
| **Flash Mode** | `QIO 80MHz` | |
| **Partition Scheme** | `16M Flash (3MB APP/9.9MB FATFS)` 或 `Huge APP (3MB No OTA/1MB SPIFFS)` | 固件含语音数组，务必选 ≥3MB APP 分区 |
| **PSRAM** | **`OPI PSRAM`** | 对应 R8（8MB 八线 PSRAM），选错会导致摄像头和录音失败 |
| **Upload Speed** | `921600` | 如烧录不稳定可降为 `460800` |
| **Port** | 选择对应的 COM 口 | 首次烧录不识别时，按住 BOOT 键再按一下 RST 进入下载模式 |

### 4. 修改配置并上传
1. 打开 `config.h`，把 `WIFI_SSID` 和 `WIFI_PASSWORD` 改成你的 2.4G WiFi（不改也能用，连不上会自动开热点 `MiniBot` / 密码 `12345678`）。
2. 如果暂未接摄像头，把 `CAM_ENABLE` 改为 `0`。
3. 点击 **上传（Upload）**。

---

## 三、首次上电调试与校准

烧录完成后，打开串口监视器（波特率 **115200**），观察启动日志：
1. **检查 I2C 扫描输出**：应能看到 `0x3C`（OLED）和 `0x40`（ES7210）。如果 ES7210 是 `0x41`~`0x43`，修改 `config.h` 的 `ES7210_I2C_ADDR`。
2. **手机/电脑打开控制网页**：
   - 路由器模式：打开串口打印的 IP（或 `http://minibot.local`）
   - 热点模式：连上 WiFi `MiniBot`（密码 `12345678`），浏览器打开 `http://192.168.4.1`
3. **电机方向与转速校准**：
   - 在串口输入 `f` 回车（前进 0.8 秒），如果某一边轮子反转，把 `config.h` 中对应的 `MOTOR_L_INVERT` 或 `MOTOR_R_INVERT` 改为 `1`。
   - 输入 `l` 回车（预期左转 90°），根据实际转过的角度，按比例调整 `config.h` 中的 `TURN_MS_PER_360`（转少了就调大，转多了就调小）。
4. **声源方向测试**：
   - 在机器人左侧/右侧拍手，观察网页上的声源雷达指针和串口日志 `[MIC] 声源 xx°`（左正右负）。
   - 如果方向旋转了固定角度或镜像，对照 `docs/WIRING.md` 第四节调整 `config.h` 中的 `MIC_POS_MM`。
5. **自定义说话内容**：
   - 编辑 `tools/gen_voice.ps1` 中的 `$clips` 列表，运行该脚本即可自动更新 `voice_clips.h`，重新烧录生效。

### 串口快捷命令
在串口监视器发送单个字符 + 回车即可测试：
- `f` 前进 / `b` 后退 / `l` 左转90° / `r` 右转90° / `t 45` 转指定角度 / `x` 急停
- `e happy` 切换表情（`neutral` / `happy` / `sad` / `angry` / `surprised` / `sleepy` / `love` / `listen` / `dizzy`）
- `s hello` 说话（`hello` / `hi` / `happy` / `what` / `here` / `ok` / `go` / `love` / `sleepy` / `lowbat` / `startup`）
- `v 80` 调音量（0~100） / `m` 查看麦克风音量和方向 / `i` 扫描 I2C / `a` 开关自动转向声源

---

## 四、3D 打印外壳与履带更新日志（2026-12-19）

针对**链齿指尖陀螺履带轮**（15 齿大轮 + 9 齿小轮，中心距 `31.0 mm`，大轮 5 腰形镂空孔内径半径 `7.0 mm` / 宽 `~3.8 mm`，中心孔 `Ø6.0 mm`，链条厚 `8.5 mm`）与**嘉立创 3D 打印免费券审核规范**，完成了以下全部结构与模型优化（详见 [case/README_CASE.md](case/README_CASE.md)）：

1. **确定免焊接机械传扭方案（方案 A）**：
   - 放弃锌合金/电镀件直接锡焊，设计 3D 打印 **N20 `Ø3mm` D 型轴 → 大链轮 5 销转接卡盘**（[case/wheel_1_hub_dshaft.stl](case/wheel_1_hub_dshaft.stl)），靠中心 `Ø5.6 mm` 轴套定心 + 端面 5 颗 `Ø3.2 mm` 圆销（均布 `R=8.9 mm`）直接插入大链轮 5 个腰形孔传扭，免焊可拆不打滑。
2. **下底盘履带定位与一体化改造**（[case/minibot_chassis.stl](case/minibot_chassis.stl)）：
   - 双 N20 电机座前移至 `Y=-9.0 mm, Z=11.0 mm`，在侧壁后下方 `Y=+21.4 mm, Z=5.0 mm` 增加小链轮/连杆固定位（严格满足中心距 `31.0 mm`、高差 `6.0 mm`，履带贴地水平、底盘离地约 `6.5 mm`）。
   - 将左右 **大轮内侧 `2.2 mm` 防磨凸台** 与 **小轮 `Ø5.6 mm` 滑动轴柱（带贯通 `Ø3.4 mm` M3 螺丝孔）** 一体化集成至底盘侧壁（总宽 `99.2 mm < 100 mm`），穿入 M3×14 金属螺丝加强，省去 4 个独立小件。
3. **网格引擎升级为 `manifold3d` 精确流形布尔并集**（[case/generate_case.py](case/generate_case.py)）：
   - 彻底解决嘉立创 3D 打印检测报出的**多壳体、坏边、孔洞、反向三角面** 4 项问题，所有导出的 STL 均校验通过 `shells=1`、`non_manifold=0`、`folded=0`。
   - 修复上盖底部 4 条合盖止口唇边悬空缺陷（改为带阶梯与上盖侧壁实心融合）。
   - 将上盖（[case/minibot_top_shell.stl](case/minibot_top_shell.stl)）正面 15° 仰角墙由 21 块斜棱柱拼接改为“单一完整梯形实心体 − 单一内腔 − 3 个开孔”纯布尔减法，三角面精简至 `754`，彻底消除共面折叠/反向三角面。
4. **适配嘉立创免费券（分 2 次、共 4 件 0 元打完）**：
   - 拆出独立单件 STL（[wheel_1_hub_dshaft.stl](case/wheel_1_hub_dshaft.stl)、[wheel_2_big_spacer.stl](case/wheel_2_big_spacer.stl)、[wheel_3_small_bushing.stl](case/wheel_3_small_bushing.stl)），避免连体拼版被判定为“阵列件”。
   - 借助底盘一体化凸台/轴柱，嘉立创免费券只需分 2 次下单（每次 2 个模型、各 1 件）：
     - **第 1 次**：`minibot_chassis.stl`（×1）+ `wheel_1_hub_dshaft.stl`（×1）
     - **第 2 次**：`minibot_top_shell.stl`（×1）+ `wheel_1_hub_dshaft.stl`（×1）
