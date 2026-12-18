#include "wifi_board.h"

#include "application.h"
#include "button.h"
#include "config.h"
#include "mcp_server.h"
#include "minibot_audio_codec.h"
#include "minibot_camera.h"
#include "minibot_eye_display.h"
#include "minibot_motors.h"
#include "minibot_web.h"

#include <cJSON.h>
#include <driver/i2c_master.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_event.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_netif_ip_addr.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <fcntl.h>
#include <led_strip.h>
#include <unistd.h>
#include <wifi_manager.h>

#ifdef SH1106
#include <esp_lcd_panel_sh1106.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#define TAG "MinibotBoard"

namespace {

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

int64_t NowMs() {
    return esp_timer_get_time() / 1000;
}

int RandRange(int lo, int hi_exclusive) {
    if (hi_exclusive <= lo) {
        return lo;
    }
    return lo + static_cast<int>(esp_random() % static_cast<uint32_t>(hi_exclusive - lo));
}

// 开机立即熄灭 YD-ESP32-S3 板载 GPIO48 WS2812 RGB 灯，避免常亮发热
void TurnOffOnboardRgbLed() {
    if (BUILTIN_RGB_LED_GPIO == GPIO_NUM_NC) {
        return;
    }
    led_strip_config_t strip_cfg = {};
    strip_cfg.strip_gpio_num = BUILTIN_RGB_LED_GPIO;
    strip_cfg.max_leds = 1;
    strip_cfg.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
    strip_cfg.led_model = LED_MODEL_WS2812;

    led_strip_rmt_config_t rmt_cfg = {};
    rmt_cfg.resolution_hz = 10 * 1000 * 1000;

    led_strip_handle_t strip = nullptr;
    if (led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &strip) == ESP_OK) {
        led_strip_clear(strip);
        vTaskDelay(pdMS_TO_TICKS(5));
        led_strip_clear(strip);
        led_strip_del(strip);
    }
}

}  // namespace

class MinibotBoard : public WifiBoard {
private:
    enum class PetState : uint8_t { kIdle, kHeard, kTurning, kSleep };

    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    Display* display_ = nullptr;
    MinibotEyeDisplay* eye_display_ = nullptr;
    std::unique_ptr<MinibotAudioCodec> audio_codec_;
    std::unique_ptr<MinibotCamera> camera_;
    MinibotMotors motors_;
    MinibotRuntimeContext runtime_ctx_;
    std::unique_ptr<MinibotWebServer> web_server_;
    Button boot_button_;

    float bat_v_ = 4.0f;
    PetState pet_state_ = PetState::kIdle;
    int64_t state_at_ms_ = 0;
    int64_t last_event_ms_ = 0;
    int64_t last_sound_turn_ms_ = 0;
    int64_t next_idle_act_ms_ = 0;
    int64_t last_low_bat_warn_ms_ = 0;
    float pending_angle_deg_ = 0.0f;
    char serial_line_[64] = {};
    size_t serial_pos_ = 0;

    void InitializeI2c() {
        i2c_master_bus_config_t bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = DISPLAY_SDA_PIN,
            .scl_io_num = DISPLAY_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus_));
        ScanI2cBus();
    }

    void ScanI2cBus() {
        if (i2c_bus_ == nullptr) {
            return;
        }
        std::string found;
        for (uint8_t addr = 1; addr < 127; addr++) {
            if (i2c_master_probe(i2c_bus_, addr, 20) == ESP_OK) {
                char item[8];
                snprintf(item, sizeof(item), " 0x%02X", addr);
                found += item;
            }
        }
        ESP_LOGI(TAG, "I2C0 scan (GPIO%d/%d):%s (OLED=0x3C, ES7210=0x40~0x43)",
                 static_cast<int>(DISPLAY_SDA_PIN), static_cast<int>(DISPLAY_SCL_PIN),
                 found.empty() ? " none" : found.c_str());
    }

    void InitializeOledDisplay() {
        if (i2c_bus_ == nullptr || i2c_master_probe(i2c_bus_, 0x3C, 30) != ESP_OK) {
            ESP_LOGW(TAG, "OLED 0x3C not detected on I2C0, falling back to NoDisplay");
            display_ = new NoDisplay();
            return;
        }
        esp_lcd_panel_io_i2c_config_t io_cfg = {};
        io_cfg.dev_addr = 0x3C;
        io_cfg.scl_speed_hz = MINIBOT_I2C_FREQ_HZ;
        io_cfg.control_phase_bytes = 1;
        io_cfg.dc_bit_offset = 6;
        io_cfg.lcd_cmd_bits = 8;
        io_cfg.lcd_param_bits = 8;
        io_cfg.on_color_trans_done = nullptr;
        io_cfg.user_ctx = nullptr;
        io_cfg.flags.dc_low_on_data = 0;
        io_cfg.flags.disable_control_phase = 0;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &io_cfg, &panel_io_));

        esp_lcd_panel_dev_config_t panel_cfg = {};
        panel_cfg.reset_gpio_num = GPIO_NUM_NC;
        panel_cfg.bits_per_pixel = 1;

        esp_lcd_panel_ssd1306_config_t ssd1306_cfg = {
            .height = static_cast<uint8_t>(DISPLAY_HEIGHT),
        };
        panel_cfg.vendor_config = &ssd1306_cfg;

#ifdef SH1106
        ESP_ERROR_CHECK(esp_lcd_new_panel_sh1106(panel_io_, &panel_cfg, &panel_));
#else
        ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(panel_io_, &panel_cfg, &panel_));
#endif

        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        if (esp_lcd_panel_init(panel_) != ESP_OK) {
            ESP_LOGE(TAG, "Failed to init OLED panel, falling back to NoDisplay");
            display_ = new NoDisplay();
            return;
        }
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_, false));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));

        eye_display_ = new MinibotEyeDisplay(
            panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
        display_ = eye_display_;
        ESP_LOGI(TAG, "OLED 128x%d animated eye display initialized", DISPLAY_HEIGHT);
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                if (web_server_) {
                    web_server_->Stop();
                }
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
        boot_button_.OnLongPress([this]() {
            // 长按 BOOT 键重新进入热点配网模式（先释放 80 端口控制网页）
            if (web_server_) {
                web_server_->Stop();
            }
            EnterWifiConfigMode();
        });
    }

    void InitializeTools() {
        auto& mcp = McpServer::GetInstance();

        mcp.AddTool(
            "self.minibot.move",
            "控制 MiniBot 两轮差速机器人移动（前进、后退、弧线转弯或扭动）。"
            "left_speed 和 right_speed 范围 -100 到 100（正数前进，负数后退），"
            "duration_ms 为持续时间（毫秒，100~8000），到时间后自动停车。",
            PropertyList({
                Property("left_speed", kPropertyTypeInteger, 70, -100, 100),
                Property("right_speed", kPropertyTypeInteger, 70, -100, 100),
                Property("duration_ms", kPropertyTypeInteger, 800, 100, 8000),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                int l = props["left_speed"].value<int>();
                int r = props["right_speed"].value<int>();
                int ms = props["duration_ms"].value<int>();
                runtime_ctx_.last_manual_ms.store(NowMs());
                motors_.RunFor(l, r, static_cast<uint32_t>(ms));
                return std::string("Moving left=") + std::to_string(l) +
                       ", right=" + std::to_string(r) +
                       " for " + std::to_string(ms) + "ms";
            });

        mcp.AddTool(
            "self.minibot.turn",
            "控制 MiniBot 机器人原地旋转指定角度。"
            "angle_deg 范围 -360 到 360 度：正数表示向左转（逆时针），负数表示向右转（顺时针），180 表示掉头。",
            PropertyList({
                Property("angle_deg", kPropertyTypeInteger, 90, -360, 360),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                int deg = props["angle_deg"].value<int>();
                runtime_ctx_.last_manual_ms.store(NowMs());
                if (eye_display_ != nullptr && deg != 0) {
                    eye_display_->Look(deg > 0 ? 1.0f : -1.0f, 0.0f);
                }
                motors_.TurnDegrees(static_cast<float>(deg));
                return std::string("Turning ") + std::to_string(deg) + " degrees";
            });

        mcp.AddTool(
            "self.minibot.stop",
            "立即停止 MiniBot 机器人的电机运动。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                runtime_ctx_.last_manual_ms.store(NowMs());
                motors_.Stop();
                return true;
            });

        mcp.AddTool(
            "self.minibot.set_emotion",
            "设置 MiniBot OLED 屏幕动画眼的表情与视线方向。"
            "emotion 可选值: neutral(平静), happy(开心), sad(难过), angry(生气), "
            "surprised(惊讶), sleepy(犯困飘Z), love(爱心眼), listen(倾听声波), dizzy(眩晕)。"
            "look_x 范围 -100 到 100（负数看左，正数看右，0 看正中）。",
            PropertyList({
                Property("emotion", kPropertyTypeString, std::string("happy")).SetMaxLength(24),
                Property("hold_ms", kPropertyTypeInteger, 6000, 500, 30000),
                Property("look_x", kPropertyTypeInteger, 0, -100, 100),
                Property("look_y", kPropertyTypeInteger, 0, -100, 100),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                if (eye_display_ == nullptr) {
                    return false;
                }
                const auto& name = props["emotion"].value<std::string>();
                int hold_ms = props["hold_ms"].value<int>();
                int lx = props["look_x"].value<int>();
                int ly = props["look_y"].value<int>();
                int e = MinibotEyeDisplay::EmotionFromName(name.c_str());
                if (e >= 0) {
                    eye_display_->SetMinibotEmotion(
                        static_cast<MinibotEmotion>(e), static_cast<uint32_t>(hold_ms));
                } else {
                    eye_display_->SetEmotion(name.c_str());
                }
                if (lx != 0 || ly != 0) {
                    eye_display_->Look(lx / 100.0f, ly / 100.0f, static_cast<uint32_t>(hold_ms));
                }
                return true;
            });

        mcp.AddTool(
            "self.minibot.play_effect",
            "播放 MiniBot 机器人 R2-D2 风格电子语气音或本地内置短语。"
            "effect 可选语气音: hello, happy, sad, question, alert, sleep, angry, babble；"
            "或内置短语: hi, what, here, ok, go, love, sleepy, lowbat, startup。",
            PropertyList({
                Property("effect", kPropertyTypeString, std::string("happy")).SetMaxLength(24),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                if (!audio_codec_) {
                    return false;
                }
                const auto& ef = props["effect"].value<std::string>();
                if (!audio_codec_->PlayClip(ef.c_str())) {
                    audio_codec_->PlayChirp(ef.c_str());
                }
                return true;
            });

        mcp.AddTool(
            "self.minibot.set_follow_sound",
            "开启或关闭 MiniBot 四麦克风阵列‘听到声音自动看向并转向声源’功能。",
            PropertyList({
                Property("enabled", kPropertyTypeBoolean, true),
            }),
            [this](const PropertyList& props) -> ReturnValue {
                bool on = props["enabled"].value<bool>();
                runtime_ctx_.follow_sound.store(on);
                return on;
            });

        mcp.AddTool(
            "self.minibot.get_robot_status",
            "获取 MiniBot 机器人的专属传感器状态，包括四麦声源定位最近声源方向角度（0°正前、+90°左、-90°右）、"
            "环境音量 dB、背景底噪 dB、自动转向开关、摄像头状态以及局域网遥控网页 URL。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                cJSON* root = cJSON_CreateObject();
                if (audio_codec_) {
                    cJSON_AddBoolToObject(root, "es7210_detected", audio_codec_->Es7210Detected());
                    cJSON_AddNumberToObject(root, "last_sound_angle_deg", audio_codec_->LastAngleDeg());
                    cJSON_AddNumberToObject(root, "sound_level_db", audio_codec_->LevelDb());
                    cJSON_AddNumberToObject(root, "noise_floor_db", audio_codec_->NoiseDb());
                }
                cJSON_AddBoolToObject(root, "follow_sound_enabled", runtime_ctx_.follow_sound.load());
                cJSON_AddBoolToObject(root, "motors_busy", motors_.IsBusy());
                cJSON_AddBoolToObject(root, "camera_ready", camera_ && camera_->IsReady());
                cJSON_AddBoolToObject(root, "web_panel_running", web_server_ && web_server_->IsRunning());
                auto& wifi = WifiManager::GetInstance();
                if (wifi.IsConnected()) {
                    std::string url = "http://" + wifi.GetIpAddress();
                    if (MINIBOT_WEB_PORT != 80) {
                        url += ":" + std::to_string(MINIBOT_WEB_PORT);
                    }
                    cJSON_AddStringToObject(root, "web_panel_url", url.c_str());
                }
                return root;
            });
    }

    static void OnGotIp6(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
        (void)arg;
        (void)event_base;
        (void)event_id;
        auto* event = static_cast<ip_event_got_ip6_t*>(event_data);
        esp_ip6_addr_type_t type = esp_netif_ip6_get_addr_type(&event->ip6_info.ip);
        if (type == ESP_IP6_ADDR_IS_GLOBAL) {
            ESP_LOGI(TAG, "Got GLOBAL IPv6: " IPV6STR " -> http://[" IPV6STR "]:%d",
                     IPV62STR(event->ip6_info.ip), IPV62STR(event->ip6_info.ip), MINIBOT_WEB_PORT);
        } else {
            ESP_LOGI(TAG, "Got IPv6 (type=%d): " IPV6STR,
                     static_cast<int>(type), IPV62STR(event->ip6_info.ip));
        }
    }

    void OnMinibotNetworkEvent(NetworkEvent event, const std::string& data) {
        (void)data;
        switch (event) {
            case NetworkEvent::Connected: {
                static bool ip6_handler_registered = false;
                if (!ip6_handler_registered) {
                    esp_event_handler_register(IP_EVENT, IP_EVENT_GOT_IP6, &MinibotBoard::OnGotIp6, this);
                    ip6_handler_registered = true;
                }
                if (esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) {
                    esp_err_t err = esp_netif_create_ip6_linklocal(netif);
                    ESP_LOGI(TAG, "IPv6 link-local init: %s", esp_err_to_name(err));
                }
                std::string ip = WifiManager::GetInstance().GetIpAddress();
                if (!ip.empty()) {
                    ESP_LOGI(TAG, "MiniBot Web Panel ready: http://%s:%d", ip.c_str(), MINIBOT_WEB_PORT);
                    if (eye_display_ != nullptr) {
                        eye_display_->ShowText(ip.c_str(), 8000);
                    }
                }
                if (web_server_) {
                    web_server_->Start();
                }
                break;
            }
            case NetworkEvent::Disconnected:
            case NetworkEvent::WifiConfigModeEnter:
                if (web_server_) {
                    web_server_->Stop();
                }
                break;
            default:
                break;
        }
    }

    void SetPetState(PetState s) {
        pet_state_ = s;
        state_at_ms_ = NowMs();
    }

    void HandleSerialConsole() {
        char ch = 0;
        while (read(STDIN_FILENO, &ch, 1) == 1) {
            if (ch == '\r' || ch == '\n') {
                if (serial_pos_ == 0) {
                    continue;
                }
                serial_line_[serial_pos_] = '\0';
                serial_pos_ = 0;
                ExecuteSerialCommand(serial_line_);
            } else if (serial_pos_ + 1 < sizeof(serial_line_)) {
                serial_line_[serial_pos_++] = ch;
            }
        }
    }

    void ExecuteSerialCommand(const char* line) {
        while (*line == ' ' || *line == '\t') {
            line++;
        }
        if (*line == '\0') {
            return;
        }
        char cmd = line[0];
        const char* arg = (line[1] != '\0' && line[2] != '\0') ? (line + 2) : "";
        while (*arg == ' ') {
            arg++;
        }
        runtime_ctx_.last_manual_ms.store(NowMs());

        switch (cmd) {
            case 'f':
                motors_.RunFor(70, 70, 800);
                printf("[MiniBot] 前进\n");
                break;
            case 'b':
                motors_.RunFor(-70, -70, 800);
                printf("[MiniBot] 后退\n");
                break;
            case 'l':
                motors_.TurnDegrees(90.0f);
                printf("[MiniBot] 左转90°\n");
                break;
            case 'r':
                motors_.TurnDegrees(-90.0f);
                printf("[MiniBot] 右转90°\n");
                break;
            case 't':
                motors_.TurnDegrees(strtof(arg, nullptr));
                break;
            case 'x':
                motors_.Stop();
                printf("[MiniBot] 停车\n");
                break;
            case 'e':
                if (eye_display_ != nullptr) {
                    int e = MinibotEyeDisplay::EmotionFromName(arg);
                    if (e >= 0) {
                        eye_display_->SetMinibotEmotion(static_cast<MinibotEmotion>(e), 5000);
                    }
                }
                break;
            case 's':
                if (audio_codec_ && !audio_codec_->PlayClip(arg)) {
                    audio_codec_->PlayChirp(arg[0] != '\0' ? arg : "hello");
                }
                break;
            case 'v':
                if (audio_codec_) {
                    audio_codec_->SetOutputVolume(atoi(arg));
                }
                break;
            case 'm':
                if (audio_codec_) {
                    printf("[MIC] 音量 %.1f dB  底噪 %.1f dB  最近方向 %.0f°  ES7210:%s\n",
                           audio_codec_->LevelDb(), audio_codec_->NoiseDb(),
                           audio_codec_->LastAngleDeg(),
                           audio_codec_->Es7210Detected() ? "OK" : "未检测到");
                }
                break;
            case 'i':
                ScanI2cBus();
                break;
            case 'a': {
                bool next = !runtime_ctx_.follow_sound.load();
                runtime_ctx_.follow_sound.store(next);
                printf("[MiniBot] 自动转向声源: %s\n", next ? "开" : "关");
                break;
            }
            case 'c': {
                if (!camera_ || !camera_->IsReady()) {
                    printf("[CAM] 摄像头未就绪\n");
                } else if (camera_->Capture()) {
                    printf("[CAM] 拍照测试成功\n");
                } else {
                    printf("[CAM] 拍照测试失败\n");
                }
                break;
            }
            default:
                printf("命令: f前进 b后退 l左转 r右转 t <角度> x停止 | e <表情> | s <语音名/语气音> | v <音量>\n");
                printf("      m麦克风状态 i扫描I2C a切换自动转向\n");
                printf("表情: neutral happy sad angry surprised sleepy love listen dizzy\n");
                break;
        }
    }

    void RunBehaviorTick() {
        int64_t now = NowMs();

        // 1. 网页摇杆失联保护：0.6 秒未收到新摇杆心跳立即停车
        int64_t last_drive = runtime_ctx_.last_drive_ms.load();
        if (last_drive > 0 && (now - last_drive) > 600 && !motors_.IsBusy()) {
            motors_.Stop();
            runtime_ctx_.last_drive_ms.store(0);
        }

        // 2. 低电量语音警告
        if (BAT_ADC_PIN >= 0 && bat_v_ < BAT_EMPTY_V + 0.1f && bat_v_ > 2.5f &&
            (last_low_bat_warn_ms_ == 0 || now - last_low_bat_warn_ms_ > 300000)) {
            last_low_bat_warn_ms_ = now;
            if (eye_display_) {
                eye_display_->SetMinibotEmotion(kEmoSad, 4000);
            }
            if (audio_codec_ && Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
                audio_codec_->PlayClip("lowbat");
            }
        }

        // 3. 消费四麦声源定位事件
        MinibotSoundEvent ev{};
        bool got_sound = audio_codec_ && audio_codec_->PopSoundEvent(&ev);
        if (got_sound) {
            ESP_LOGI(TAG, "[DOA] sound %.0f deg (conf=%.2f, %.1f dB)",
                     ev.angle_deg, ev.confidence, ev.level_db);
            last_event_ms_ = now;
        }

        DeviceState xz_state = Application::GetInstance().GetDeviceState();
        bool xz_idle = (xz_state == kDeviceStateIdle);
        bool manual = (now - runtime_ctx_.last_manual_ms.load()) < 5000;

        // 当小智正在对话/配网/升级时，如果原本处于打瞌睡状态，立即唤醒眼睛
        if (!xz_idle && pet_state_ == PetState::kSleep) {
            if (eye_display_) {
                eye_display_->SetMinibotEmotion(kEmoNeutral);
            }
            last_event_ms_ = now;
            SetPetState(PetState::kIdle);
        }

        switch (pet_state_) {
            case PetState::kIdle:
                if (got_sound && ev.confidence > 0.15f && runtime_ctx_.follow_sound.load() &&
                    !manual && (xz_idle || xz_state == kDeviceStateConnecting || xz_state == kDeviceStateListening) &&
                    (now - last_sound_turn_ms_) > SOUND_COOLDOWN_MS) {
                    pending_angle_deg_ = ev.angle_deg;
                    if (eye_display_) {
                        eye_display_->Look(sinf(pending_angle_deg_ * kDegToRad), 0.0f);
                        if (xz_idle) {
                            eye_display_->SetMinibotEmotion(kEmoSurprised, 900);
                        }
                    }
                    SetPetState(PetState::kHeard);
                } else if (xz_idle && !manual && (now - last_event_ms_) > 90000 &&
                           (now - state_at_ms_) > 90000) {
                    if (eye_display_) {
                        eye_display_->SetMinibotEmotion(kEmoSleepy);
                    }
                    if (audio_codec_) {
                        audio_codec_->PlayChirp("sleep");
                    }
                    SetPetState(PetState::kSleep);
                } else if (xz_idle && !manual && now >= next_idle_act_ms_) {
                    // 待命空闲时的桌面宠物小动作
                    next_idle_act_ms_ = now + RandRange(18000, 42000);
                    int r = RandRange(0, 10);
                    if (r < 3 && eye_display_) {
                        eye_display_->SetMinibotEmotion(kEmoHappy, 2500);
                    } else if (r < 4 && eye_display_) {
                        eye_display_->SetMinibotEmotion(kEmoLove, 2000);
                    } else if (r < 5 && eye_display_) {
                        eye_display_->SetMinibotEmotion(kEmoListen, 2000);
                    } else if (r < 6) {
                        if (audio_codec_) audio_codec_->PlayChirp("babble");
                        if (eye_display_) eye_display_->SetMinibotEmotion(kEmoHappy, 2000);
                    } else if (r < 7) {
                        motors_.RunFor(-50, 50, 150);  // 轻轻扭一下机身
                    }
                }
                break;

            case PetState::kHeard:
                if (now - state_at_ms_ > 400) {
                    last_sound_turn_ms_ = now;
                    if (fabsf(pending_angle_deg_) > 20.0f) {
                        motors_.TurnDegrees(pending_angle_deg_);
                        SetPetState(PetState::kTurning);
                    } else {
                        if (eye_display_) {
                            eye_display_->Look(0.0f, 0.0f);
                            if (xz_idle) {
                                eye_display_->SetMinibotEmotion(kEmoHappy, 2000);
                            }
                        }
                        // 待机时仅做眼神/表情互动，不再主动播报“叫我吗/我在这”等语音
                        SetPetState(PetState::kIdle);
                    }
                }
                break;

            case PetState::kTurning:
                if (!motors_.IsBusy()) {
                    if (eye_display_) {
                        eye_display_->Look(0.0f, 0.0f);
                        if (xz_idle) {
                            eye_display_->SetMinibotEmotion(kEmoHappy, 2000);
                        }
                    }
                    SetPetState(PetState::kIdle);
                }
                break;

            case PetState::kSleep:
                if (got_sound || manual || !xz_idle) {
                    if (eye_display_) {
                        eye_display_->SetMinibotEmotion(kEmoSurprised, 1000);
                    }
                    last_event_ms_ = now;
                    SetPetState(PetState::kIdle);
                }
                break;
        }
    }

    static void BehaviorTaskEntry(void* arg) {
        auto* self = static_cast<MinibotBoard*>(arg);
        int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
        if (flags >= 0) {
            fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
        }
        while (true) {
            self->motors_.Update();
            self->HandleSerialConsole();
            self->RunBehaviorTick();
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }

public:
    MinibotBoard() : boot_button_(BOOT_BUTTON_GPIO) {
        TurnOffOnboardRgbLed();
        motors_.Begin();

        InitializeI2c();
        InitializeOledDisplay();

        audio_codec_ = std::make_unique<MinibotAudioCodec>(i2c_bus_);
        audio_codec_->SetMotorBusyChecker([this]() { return motors_.IsBusy(); });

        camera_ = std::make_unique<MinibotCamera>();

        runtime_ctx_.motors = &motors_;
        runtime_ctx_.eyes = eye_display_;
        runtime_ctx_.audio = audio_codec_.get();
        runtime_ctx_.camera = camera_.get();
        runtime_ctx_.battery_voltage_fn = [this]() { return bat_v_; };
        runtime_ctx_.battery_percent_fn = [this]() {
            float p = (bat_v_ - BAT_EMPTY_V) / (BAT_FULL_V - BAT_EMPTY_V) * 100.0f;
            return std::clamp(static_cast<int>(p), 0, 100);
        };
        web_server_ = std::make_unique<MinibotWebServer>(&runtime_ctx_);

        InitializeButtons();
        InitializeTools();

        int64_t now = NowMs();
        state_at_ms_ = now;
        last_event_ms_ = now;
        next_idle_act_ms_ = now + 25000;
        if (eye_display_) {
            eye_display_->SetMinibotEmotion(kEmoHappy, 3000);
        }

        xTaskCreatePinnedToCore(BehaviorTaskEntry, "mb_behavior", 4096, this, 3, nullptr, 1);
        ESP_LOGI(TAG, "MiniBot x XiaoZhi board initialized! Send '?' in serial console for debug commands.");
    }

    AudioCodec* GetAudioCodec() override {
        return audio_codec_.get();
    }

    Display* GetDisplay() override {
        return display_;
    }

    Camera* GetCamera() override {
        return (camera_ && camera_->IsReady()) ? camera_.get() : nullptr;
    }

    void SetPowerSaveLevel(PowerSaveLevel level) override {
        (void)level;
        // 保持 Wi-Fi 高性能模式（关闭 Modem 省电），确保局域网/IPv6 网页低延迟响应
        WifiBoard::SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
    }

    void SetNetworkEventCallback(NetworkEventCallback callback) override {
        WifiBoard::SetNetworkEventCallback(
            [this, cb = std::move(callback)](NetworkEvent event, const std::string& data) {
                if (cb) {
                    cb(event, data);
                }
                OnMinibotNetworkEvent(event, data);
            });
    }
};

DECLARE_BOARD(MinibotBoard);
