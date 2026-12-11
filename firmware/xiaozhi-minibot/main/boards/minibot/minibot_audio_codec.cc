#include "minibot_audio_codec.h"
#include "voice_clips.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#define TAG "MinibotAudio"

namespace {

constexpr uint8_t ES7210_RESET_REG00 = 0x00;
constexpr uint8_t ES7210_MAINCLK_REG02 = 0x02;
constexpr uint8_t ES7210_LRCK_DIVH_REG04 = 0x04;
constexpr uint8_t ES7210_LRCK_DIVL_REG05 = 0x05;
constexpr uint8_t ES7210_POWER_DOWN_REG06 = 0x06;
constexpr uint8_t ES7210_OSR_REG07 = 0x07;
constexpr uint8_t ES7210_TIME_CONTROL0_REG09 = 0x09;
constexpr uint8_t ES7210_TIME_CONTROL1_REG0A = 0x0A;
constexpr uint8_t ES7210_SDP_INTERFACE1_REG11 = 0x11;
constexpr uint8_t ES7210_SDP_INTERFACE2_REG12 = 0x12;
constexpr uint8_t ES7210_ADC34_HPF2_REG20 = 0x20;
constexpr uint8_t ES7210_ADC34_HPF1_REG21 = 0x21;
constexpr uint8_t ES7210_ADC12_HPF2_REG22 = 0x22;
constexpr uint8_t ES7210_ADC12_HPF1_REG23 = 0x23;
constexpr uint8_t ES7210_ANALOG_REG40 = 0x40;
constexpr uint8_t ES7210_MIC12_BIAS_REG41 = 0x41;
constexpr uint8_t ES7210_MIC34_BIAS_REG42 = 0x42;
constexpr uint8_t ES7210_MIC1_GAIN_REG43 = 0x43;
constexpr uint8_t ES7210_MIC1_POWER_REG47 = 0x47;
constexpr uint8_t ES7210_MIC12_POWER_REG4B = 0x4B;
constexpr uint8_t ES7210_MIC34_POWER_REG4C = 0x4C;

constexpr float kPi = 3.14159265358979323846f;
constexpr float kSoundSpeed = 343.0f;
constexpr float kMicDiagM = (MIC_RADIUS_MM * 2.0f) / 1000.0f;

int64_t NowMs() {
    return esp_timer_get_time() / 1000;
}

int RandRange(int lo, int hi_exclusive) {
    if (hi_exclusive <= lo) {
        return lo;
    }
    return lo + static_cast<int>(esp_random() % static_cast<uint32_t>(hi_exclusive - lo));
}

}  // namespace

MinibotAudioCodec::MinibotAudioCodec(i2c_master_bus_handle_t i2c_bus) : i2c_bus_(i2c_bus) {
    duplex_ = false;
    input_reference_ = false;
    input_channels_ = 1;
    output_channels_ = 1;
    input_sample_rate_ = AUDIO_INPUT_SAMPLE_RATE;
    output_sample_rate_ = AUDIO_OUTPUT_SAMPLE_RATE;
    output_volume_ = SPK_DEFAULT_VOLUME;

    xiaozhi_rx_stream_ = xStreamBufferCreate(16 * 1024, sizeof(int16_t));
    sound_ev_q_ = xQueueCreate(4, sizeof(MinibotSoundEvent));
    rec_done_ = xSemaphoreCreateBinary();
    rec_mutex_ = xSemaphoreCreateMutex();
    fx_q_ = xQueueCreate(32, sizeof(FxJob));
    fx_stream_ = xStreamBufferCreate(16 * 1024, sizeof(int16_t));

    InitSpeakerI2s();
    InitMicTdmI2s();
    InitLedRing();

    xTaskCreatePinnedToCore(FxTaskEntry, "mb_spk_fx", 4096, this, 4, &fx_task_, 1);
    if (rx_handle_ != nullptr && frame_buf_ != nullptr) {
        // 优先级设为 2，避免 FFT 计算饿死 WiFi/系统任务看门狗
        xTaskCreatePinnedToCore(MicTaskEntry, "mb_mic_doa", 6144, this, 2, &mic_task_, 0);
    }
}

MinibotAudioCodec::~MinibotAudioCodec() {
    stopping_.store(true);
    vTaskDelay(pdMS_TO_TICKS(60));
    if (led_ring_ != nullptr) {
        led_strip_clear(led_ring_);
        led_strip_del(led_ring_);
    }
    if (es7210_dev_ != nullptr && i2c_bus_ != nullptr) {
        i2c_master_bus_rm_device(es7210_dev_);
    }
    if (rx_handle_ != nullptr) {
        i2s_channel_disable(rx_handle_);
        i2s_del_channel(rx_handle_);
    }
    if (tx_handle_ != nullptr) {
        i2s_channel_disable(tx_handle_);
        i2s_del_channel(tx_handle_);
    }
    free(raw_chunk_);
    free(frame_buf_);
    free(sig_buf_);
    free(win_buf_);
    free(a_re_);
    free(a_im_);
    free(b_re_);
    free(b_im_);
}

void MinibotAudioCodec::InitSpeakerI2s() {
    i2s_chan_config_t chan_cfg = {
        .id = XIAOZHI_I2S_PORT(1),
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = AUDIO_CODEC_DMA_DESC_NUM,
        .dma_frame_num = AUDIO_CODEC_DMA_FRAME_NUM,
        .auto_clear_after_cb = true,
        .auto_clear_before_cb = false,
        .intr_priority = 0,
    };
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_handle_, nullptr));

    i2s_std_config_t std_cfg = {
        .clk_cfg = {
            .sample_rate_hz = static_cast<uint32_t>(output_sample_rate_),
            .clk_src = I2S_CLK_SRC_DEFAULT,
#if SOC_I2S_HW_VERSION_2
            .ext_clk_freq_hz = 0,
#endif
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
        },
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_MONO,
            // 左右声道同时输出同一单声道数据，兼容任意 SD_MODE 电阻接法的 MAX98357 模块
            .slot_mask = I2S_STD_SLOT_BOTH,
            .ws_width = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol = false,
            .bit_shift = true,
#if SOC_I2S_HW_VERSION_2
            .left_align = true,
            .big_endian = false,
            .bit_order_lsb = false,
#endif
        },
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = SPK_PIN_BCLK,
            .ws = SPK_PIN_LRC,
            .dout = SPK_PIN_DIN,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_handle_, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(tx_handle_));
    ESP_LOGI(TAG, "MAX98357 speaker I2S1 initialized at %d Hz", output_sample_rate_);
}

bool MinibotAudioCodec::EsWriteReg(uint8_t reg, uint8_t val) {
    if (es7210_dev_ == nullptr) {
        return false;
    }
    uint8_t buf[2] = {reg, val};
    esp_err_t err = i2c_master_transmit(es7210_dev_, buf, sizeof(buf), 100);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ES7210 write 0x%02X=0x%02X failed: %s", reg, val, esp_err_to_name(err));
        return false;
    }
    return true;
}

int MinibotAudioCodec::EsReadReg(uint8_t reg) {
    if (es7210_dev_ == nullptr) {
        return -1;
    }
    uint8_t val = 0;
    if (i2c_master_transmit_receive(es7210_dev_, &reg, 1, &val, 1, 100) != ESP_OK) {
        return -1;
    }
    return val;
}

bool MinibotAudioCodec::InitEs7210() {
    if (i2c_bus_ == nullptr) {
        return false;
    }
    if (es7210_dev_ == nullptr) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = ES7210_I2C_ADDR,
            .scl_speed_hz = 100000,  // 100kHz 配置寄存器，抗飞线干扰
        };
        if (i2c_master_bus_add_device(i2c_bus_, &dev_cfg, &es7210_dev_) != ESP_OK) {
            ESP_LOGE(TAG, "Failed to add ES7210 I2C device 0x%02X", ES7210_I2C_ADDR);
            return false;
        }
    }

    if (EsReadReg(ES7210_RESET_REG00) < 0) {
        ESP_LOGW(TAG, "ES7210 not responding at 0x%02X", ES7210_I2C_ADDR);
        return false;
    }

    int step = std::clamp(MIC_GAIN_DB / 3, 0, 14);
    uint8_t gain_reg = static_cast<uint8_t>(0x10 | step);

    // 软复位（复位瞬间可能无 ACK，忽略返回值）
    uint8_t rst_cmd[2] = {ES7210_RESET_REG00, 0xFF};
    i2c_master_transmit(es7210_dev_, rst_cmd, sizeof(rst_cmd), 100);
    vTaskDelay(pdMS_TO_TICKS(20));

    // 完全参照商家 idf_SoundCompass: 1xFS TDM, 4slot x 32bit, MCLK = 384 * Fs
    const struct {
        uint8_t reg;
        uint8_t val;
    } seq[] = {
        {ES7210_RESET_REG00, 0x32},
        {ES7210_TIME_CONTROL0_REG09, 0x30},
        {ES7210_TIME_CONTROL1_REG0A, 0x30},
        {ES7210_ADC12_HPF1_REG23, 0x2A},
        {ES7210_ADC12_HPF2_REG22, 0x0A},
        {ES7210_ADC34_HPF1_REG21, 0x2A},
        {ES7210_ADC34_HPF2_REG20, 0x0A},
        {ES7210_SDP_INTERFACE1_REG11, 0x60},  // I2S 格式，16bit 数据左对齐在 32bit 槽高 16 位
        {ES7210_SDP_INTERFACE2_REG12, 0x01},  // 1xFS TDM (MIC1, MIC2, MIC3, MIC4)
        {ES7210_ANALOG_REG40, 0xC3},
        {ES7210_MIC12_BIAS_REG41, 0x70},      // 2.87V 偏置
        {ES7210_MIC34_BIAS_REG42, 0x70},
        {static_cast<uint8_t>(ES7210_MIC1_GAIN_REG43 + 0), gain_reg},
        {static_cast<uint8_t>(ES7210_MIC1_GAIN_REG43 + 1), gain_reg},
        {static_cast<uint8_t>(ES7210_MIC1_GAIN_REG43 + 2), gain_reg},
        {static_cast<uint8_t>(ES7210_MIC1_GAIN_REG43 + 3), gain_reg},
        {static_cast<uint8_t>(ES7210_MIC1_POWER_REG47 + 0), 0x08},
        {static_cast<uint8_t>(ES7210_MIC1_POWER_REG47 + 1), 0x08},
        {static_cast<uint8_t>(ES7210_MIC1_POWER_REG47 + 2), 0x08},
        {static_cast<uint8_t>(ES7210_MIC1_POWER_REG47 + 3), 0x08},
        {ES7210_OSR_REG07, 0x20},
        {ES7210_MAINCLK_REG02, 0xC1},         // adc_div=1, doubler=1, dll=1
        {ES7210_LRCK_DIVH_REG04, 0x01},       // LRCK = MCLK / 384 = Fs
        {ES7210_LRCK_DIVL_REG05, 0x80},
        {ES7210_POWER_DOWN_REG06, 0x04},
        {ES7210_MIC12_POWER_REG4B, 0x0F},
        {ES7210_MIC34_POWER_REG4C, 0x0F},
        {ES7210_RESET_REG00, 0x71},
        {ES7210_RESET_REG00, 0x41},
    };

    bool ok = true;
    for (const auto& item : seq) {
        ok = EsWriteReg(item.reg, item.val) && ok;
    }
    ESP_LOGI(TAG, "ES7210 init %s (gain=%ddB)", ok ? "OK" : "partial/failed", MIC_GAIN_DB);
    return ok;
}

void MinibotAudioCodec::InitMicTdmI2s() {
    raw_chunk_ = static_cast<int32_t*>(calloc(kChunkFrames * 4, sizeof(int32_t)));
    frame_buf_ = static_cast<int16_t*>(calloc(kFrameLen * 4, sizeof(int16_t)));
    sig_buf_ = static_cast<int16_t*>(calloc(kFrameLen * 4, sizeof(int16_t)));
    win_buf_ = static_cast<float*>(calloc(kFrameLen, sizeof(float)));
    a_re_ = static_cast<float*>(calloc(kFrameLen, sizeof(float)));
    a_im_ = static_cast<float*>(calloc(kFrameLen, sizeof(float)));
    b_re_ = static_cast<float*>(calloc(kFrameLen, sizeof(float)));
    b_im_ = static_cast<float*>(calloc(kFrameLen, sizeof(float)));
    if (!raw_chunk_ || !frame_buf_ || !sig_buf_ || !win_buf_ || !a_re_ || !a_im_ || !b_re_ || !b_im_) {
        ESP_LOGE(TAG, "Failed to allocate TDM / FFT buffers");
        return;
    }

    for (int i = 0; i < kFrameLen; i++) {
        win_buf_[i] = 0.5f - 0.5f * cosf(2.0f * kPi * static_cast<float>(i) / static_cast<float>(kFrameLen - 1));
    }
    max_lag_ = std::clamp(static_cast<int>(ceilf(kMicDiagM * static_cast<float>(MIC_TDM_SAMPLE_RATE) / kSoundSpeed)) + 1, 2, 16);

    i2s_chan_config_t chan_cfg = {
        .id = XIAOZHI_I2S_PORT(0),
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = 8,
        .dma_frame_num = 256,
        .auto_clear_after_cb = false,
        .auto_clear_before_cb = false,
        .intr_priority = 0,
    };
    if (i2s_new_channel(&chan_cfg, nullptr, &rx_handle_) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create I2S0 TDM RX channel");
        return;
    }

    i2s_tdm_config_t tdm_cfg = {
        .clk_cfg = {
            .sample_rate_hz = MIC_TDM_SAMPLE_RATE,
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .ext_clk_freq_hz = 0,
            .mclk_multiple = I2S_MCLK_MULTIPLE_384,
            .bclk_div = 3,  // 384 / (4 slots * 32 bits) = 3
        },
        .slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO,
            static_cast<i2s_tdm_slot_mask_t>(I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3)),
        .gpio_cfg = {
            .mclk = MIC_PIN_MCLK,
            .bclk = MIC_PIN_SCLK,
            .ws = MIC_PIN_LRCK,
            .dout = I2S_GPIO_UNUSED,
            .din = MIC_PIN_SDOUT,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    if (i2s_channel_init_tdm_mode(rx_handle_, &tdm_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to init I2S0 TDM mode");
        return;
    }

    // 先在 MCLK 未输出前配置 I2C 寄存器，防止杜邦线高频串扰
    es7210_ok_ = InitEs7210();
    ESP_ERROR_CHECK(i2s_channel_enable(rx_handle_));
    vTaskDelay(pdMS_TO_TICKS(10));
    if (!es7210_ok_) {
        es7210_ok_ = InitEs7210();
    }
}

void MinibotAudioCodec::InitLedRing() {
    if (MIC_LED_PIN == GPIO_NUM_NC) {
        return;
    }
    gpio_set_drive_capability(MIC_LED_PIN, GPIO_DRIVE_CAP_3);

    led_strip_config_t strip_cfg = {};
    strip_cfg.strip_gpio_num = MIC_LED_PIN;
    strip_cfg.max_leds = MIC_LED_COUNT;
    strip_cfg.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
    strip_cfg.led_model = LED_MODEL_WS2812;  // espressif/led_strip 默认 T0H=0.3us, T0L=0.9us，适配 WS2812C-2020

    led_strip_rmt_config_t rmt_cfg = {};
    rmt_cfg.resolution_hz = 10 * 1000 * 1000;
    rmt_cfg.flags.with_dma = true;           // 开启 DMA 防止 WiFi/I2S 中断打断波形造成闪烁

    if (led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &led_ring_) == ESP_OK) {
        LedRingSendOff();
        vTaskDelay(pdMS_TO_TICKS(10));
        LedRingSendOff();  // 连发两次全灭帧，防止上电亮乱色发烫
        led_is_on_ = false;
        trail_cnt_ = 0;
        trail_prev_ = -1;
        ESP_LOGI(TAG, "24-LED WS2812 sound ring initialized on GPIO %d (trail mode, DMA)",
                 static_cast<int>(MIC_LED_PIN));
    } else {
        ESP_LOGW(TAG, "Failed to init 24-LED sound ring on GPIO %d", static_cast<int>(MIC_LED_PIN));
    }
}

void MinibotAudioCodec::LedRingSendOff() {
    if (led_ring_ == nullptr) {
        return;
    }
    led_strip_clear(led_ring_);
    led_last_refresh_ms_ = NowMs();
}

void MinibotAudioCodec::LedRingRenderTrail() {
    if (led_ring_ == nullptr) {
        return;
    }
    for (int i = 0; i < MIC_LED_COUNT; i++) {
        led_strip_set_pixel(led_ring_, i, 0, 0, 0);
    }
    // 冰蓝拖尾亮度递减：100%, 60%, 30%, 12%
    static constexpr float kFade[kTrailLen] = {1.0f, 0.60f, 0.30f, 0.12f};
    // 从尾到头绘制，确保头部亮度覆盖重叠位置
    for (int k = trail_cnt_ - 1; k >= 0; k--) {
        int idx = trail_hist_[k];
        if (idx < 0 || idx >= MIC_LED_COUNT) {
            continue;
        }
        float f = kFade[k];
        // led_strip_set_pixel 参数顺序为 (R, G, B)，冰蓝色低功耗显示
        led_strip_set_pixel(led_ring_, idx, 0, static_cast<uint32_t>(42.0f * f), static_cast<uint32_t>(72.0f * f));
    }
    led_strip_refresh(led_ring_);
    led_last_refresh_ms_ = NowMs();
}

void MinibotAudioCodec::LedRingPoint(float board_deg) {
    int idx = static_cast<int>(lroundf(board_deg / (360.0f / static_cast<float>(MIC_LED_COUNT)))) % MIC_LED_COUNT;
    int64_t now = NowMs();
    if (!led_is_on_) {
        trail_hist_[0] = idx;
        trail_cnt_ = 1;
        trail_prev_ = idx;
        trail_last_move_ms_ = now;
    } else if (idx != trail_prev_) {
        for (int k = kTrailLen - 1; k > 0; k--) {
            trail_hist_[k] = trail_hist_[k - 1];
        }
        trail_hist_[0] = idx;
        if (trail_cnt_ < kTrailLen) {
            trail_cnt_++;
        }
        trail_prev_ = idx;
        trail_last_move_ms_ = now;
    }
    LedRingRenderTrail();
    led_is_on_ = true;
    led_off_at_ms_ = now + 600;
}

void MinibotAudioCodec::LedRingTick() {
    int64_t now = NowMs();
    if (led_is_on_) {
        if (now >= led_off_at_ms_) {
            LedRingSendOff();
            led_is_on_ = false;
            trail_cnt_ = 0;
            trail_prev_ = -1;
        } else if (trail_cnt_ > 1 && (now - trail_last_move_ms_) >= 350) {
            // 声音停留在同一方向超过 350ms 时，逐步收回尾巴
            trail_cnt_--;
            trail_last_move_ms_ = now;
            LedRingRenderTrail();
        }
    } else if ((now - led_last_refresh_ms_) >= 400) {
        // 静音时定期补发全灭帧，防止高频 MCLK/电源毛刺导致灯珠锁存乱亮
        LedRingSendOff();
    }
}

void MinibotAudioCodec::SetOutputVolume(int volume) {
    AudioCodec::SetOutputVolume(std::clamp(volume, 0, 100));
}

void MinibotAudioCodec::EnableInput(bool enable) {
    if (enable == input_enabled_) {
        return;
    }
    if (enable && xiaozhi_rx_stream_ != nullptr) {
        xStreamBufferReset(xiaozhi_rx_stream_);
    }
    AudioCodec::EnableInput(enable);
}

void MinibotAudioCodec::EnableOutput(bool enable) {
    // 保持底层 I2S1 常开（auto_clear 自动静音），保证本地语气音和网页推流随时可响
    AudioCodec::EnableOutput(enable);
}

int16_t MinibotAudioCodec::ScaleSample(int32_t s) const {
    int32_t vol = output_volume_;
    int32_t v = vol * vol;  // 0..10000 平方音量曲线
    s = s * v / 10000;
    if (s > 32767) return 32767;
    if (s < -32768) return -32768;
    return static_cast<int16_t>(s);
}

void MinibotAudioCodec::WriteScaledSamples(const int16_t* src, int count) {
    if (tx_handle_ == nullptr || count <= 0) {
        return;
    }
    std::lock_guard<std::mutex> lock(tx_mutex_);
    int offset = 0;
    while (offset < count) {
        int n = std::min(128, count - offset);
        for (int i = 0; i < n; i++) {
            tx_scale_buf_[i] = ScaleSample(src[offset + i]);
        }
        size_t written = 0;
        i2s_channel_write(tx_handle_, tx_scale_buf_, n * sizeof(int16_t), &written, portMAX_DELAY);
        offset += n;
    }
}

int MinibotAudioCodec::Write(const int16_t* data, int samples) {
    if (!output_enabled_ || samples <= 0) {
        return samples;
    }
    last_xiaozhi_tx_ms_.store(NowMs());
    WriteScaledSamples(data, samples);
    return samples;
}

int MinibotAudioCodec::Read(int16_t* dest, int samples) {
    if (!input_enabled_ || xiaozhi_rx_stream_ == nullptr || samples <= 0) {
        return 0;
    }
    size_t want_bytes = static_cast<size_t>(samples) * sizeof(int16_t);
    size_t got_total = 0;
    uint8_t* out_ptr = reinterpret_cast<uint8_t*>(dest);
    while (got_total < want_bytes && input_enabled_ && !stopping_.load()) {
        size_t got = xStreamBufferReceive(
            xiaozhi_rx_stream_, out_ptr + got_total, want_bytes - got_total, pdMS_TO_TICKS(200));
        if (got == 0) {
            return 0;
        }
        got_total += got;
    }
    if (got_total < want_bytes) {
        return 0;
    }
    if (input_gain_ > 0.0f) {
        int gain_factor = static_cast<int>(input_gain_);
        if (gain_factor > 1) {
            for (int i = 0; i < samples; i++) {
                int32_t amp = static_cast<int32_t>(dest[i]) * gain_factor;
                dest[i] = static_cast<int16_t>(std::clamp<int32_t>(amp, -32768, 32767));
            }
        }
    }
    return samples;
}

bool MinibotAudioCodec::ReadTdmFrames(int16_t* dst, int total_frames) {
    constexpr int kDecim = MIC_TDM_SAMPLE_RATE / AUDIO_INPUT_SAMPLE_RATE;  // 48000 / 16000 = 3
    int done = 0;
    int16_t xz_chunk[96];  // 256 / 3 <= 86 samples -> 192 bytes on stack

    while (done < total_frames && !stopping_.load()) {
        int chunk = std::min(kChunkFrames, total_frames - done);
        size_t want = static_cast<size_t>(chunk) * 4 * sizeof(int32_t);
        size_t got = 0;
        if (i2s_channel_read(rx_handle_, raw_chunk_, want, &got, pdMS_TO_TICKS(200)) != ESP_OK || got == 0) {
            return false;
        }
        int n = static_cast<int>(got / (4 * sizeof(int32_t)));
        int xz_count = 0;
        for (int i = 0; i < n; i++) {
            int16_t c0 = static_cast<int16_t>(raw_chunk_[i * 4 + 0] >> 16);
            int16_t c1 = static_cast<int16_t>(raw_chunk_[i * 4 + 1] >> 16);
            int16_t c2 = static_cast<int16_t>(raw_chunk_[i * 4 + 2] >> 16);
            int16_t c3 = static_cast<int16_t>(raw_chunk_[i * 4 + 3] >> 16);
            dst[(done + i) * 4 + 0] = c0;
            dst[(done + i) * 4 + 1] = c1;
            dst[(done + i) * 4 + 2] = c2;
            dst[(done + i) * 4 + 3] = c3;

            // 实时抽取 16kHz 单声道喂给小智语音唤醒与识别（5.3ms 低延迟块）
            xz_decim_acc_ += (static_cast<int32_t>(c0) + c1 + c2 + c3) / 4;
            if (++xz_decim_cnt_ >= kDecim) {
                int32_t s = std::clamp<int32_t>(xz_decim_acc_ / kDecim, -32768, 32767);
                xz_chunk[xz_count++] = static_cast<int16_t>(s);
                xz_decim_acc_ = 0;
                xz_decim_cnt_ = 0;
            }
        }
        if (input_enabled_ && xz_count > 0 && xiaozhi_rx_stream_ != nullptr) {
            xStreamBufferSend(xiaozhi_rx_stream_, xz_chunk, xz_count * sizeof(int16_t), 0);
        }
        done += n;
    }
    return done == total_frames;
}

void MinibotAudioCodec::FftExec(float* re, float* im, int n, bool inverse) {
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        float ang = 2.0f * kPi / static_cast<float>(len) * (inverse ? 1.0f : -1.0f);
        float wl_re = cosf(ang), wl_im = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float wr = 1.0f, wi = 0.0f;
            for (int j = 0; j < len / 2; j++) {
                int u = i + j, v = u + len / 2;
                float xr = re[v] * wr - im[v] * wi;
                float xi = re[v] * wi + im[v] * wr;
                re[v] = re[u] - xr;
                im[v] = im[u] - xi;
                re[u] += xr;
                im[u] += xi;
                float nwr = wr * wl_re - wi * wl_im;
                wi = wr * wl_im + wi * wl_re;
                wr = nwr;
            }
        }
    }
    if (inverse) {
        float inv_n = 1.0f / static_cast<float>(n);
        for (int i = 0; i < n; i++) {
            re[i] *= inv_n;
            im[i] *= inv_n;
        }
    }
}

void MinibotAudioCodec::FftChannel(int ch, float* re, float* im) {
    const int16_t* p = sig_buf_ + ch * kFrameLen;
    for (int i = 0; i < kFrameLen; i++) {
        re[i] = static_cast<float>(p[i]) * win_buf_[i];
        im[i] = 0.0f;
    }
    FftExec(re, im, kFrameLen, false);
}

float MinibotAudioCodec::PairDelayPhat(int a_ch, int b_ch, float* conf) {
    FftChannel(a_ch, a_re_, a_im_);
    FftChannel(b_ch, b_re_, b_im_);

    for (int k = 0; k < kFrameLen; k++) {
        float ar = a_re_[k], ai = a_im_[k], br = b_re_[k], bi = b_im_[k];
        float xr = ar * br + ai * bi;
        float xi = ar * bi - ai * br;
        float mag = sqrtf(xr * xr + xi * xi) + 1e-9f;
        a_re_[k] = xr / mag;
        a_im_[k] = xi / mag;
    }
    FftExec(a_re_, a_im_, kFrameLen, true);

    int best = -max_lag_;
    float best_v = -1e9f;
    int span = 2 * max_lag_ + 1;
    for (int i = 0; i < span; i++) {
        int lag = -max_lag_ + i;
        int idx = (lag + kFrameLen) % kFrameLen;
        peak_buf_[i] = a_re_[idx];
        if (peak_buf_[i] > best_v) {
            best_v = peak_buf_[i];
            best = lag;
        }
    }

    float delta = 0.0f;
    int bi = best + max_lag_;
    if (bi > 0 && bi < span - 1) {
        float y0 = peak_buf_[bi - 1], y1 = peak_buf_[bi], y2 = peak_buf_[bi + 1];
        float denom = y0 - 2.0f * y1 + y2;
        if (fabsf(denom) > 1e-9f) {
            delta = std::clamp(0.5f * (y0 - y2) / denom, -1.0f, 1.0f);
        }
    }

    const int16_t* pa = sig_buf_ + a_ch * kFrameLen;
    const int16_t* pb = sig_buf_ + b_ch * kFrameLen;
    float num = 0.0f, ea = 0.0f, eb = 0.0f;
    for (int i = max_lag_; i < kFrameLen - max_lag_; i++) {
        float va = static_cast<float>(pa[i]);
        float vb = static_cast<float>(pb[i + best]);
        num += va * vb;
        ea += va * va;
        eb += vb * vb;
    }
    *conf = std::clamp(num / (sqrtf(ea * eb) + 1e-6f), -1.0f, 1.0f);
    return static_cast<float>(best) + delta;
}

void MinibotAudioCodec::MicTaskEntry(void* arg) {
    static_cast<MinibotAudioCodec*>(arg)->MicTaskLoop();
    vTaskDelete(nullptr);
}

void MinibotAudioCodec::MicTaskLoop() {
    constexpr int kDecim = MIC_TDM_SAMPLE_RATE / 16000;
    int64_t last_emit_ms = 0;

    while (!stopping_.load()) {
        LedRingTick();
        if (!ReadTdmFrames(frame_buf_, kFrameLen)) {
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }

        // 1. 网页 /audio.wav 试听录音（48kHz -> 16kHz 单声道）
        if (rec_buf_ != nullptr && xSemaphoreTake(rec_mutex_, 0) == pdTRUE) {
            if (rec_buf_ != nullptr) {
                for (int n = 0; n < kFrameLen && rec_pos_ < rec_len_; n++) {
                    rec_decim_acc_ += (static_cast<int32_t>(frame_buf_[n * 4 + 0]) +
                                       frame_buf_[n * 4 + 1] +
                                       frame_buf_[n * 4 + 2] +
                                       frame_buf_[n * 4 + 3]) / 4;
                    if (++rec_decim_cnt_ >= kDecim) {
                        int pos = rec_pos_;
                        rec_buf_[pos] = static_cast<int16_t>(
                            std::clamp<int32_t>(rec_decim_acc_ / kDecim, -32768, 32767));
                        rec_pos_ = pos + 1;
                        rec_decim_acc_ = 0;
                        rec_decim_cnt_ = 0;
                    }
                }
                if (rec_pos_ >= rec_len_) {
                    xSemaphoreGive(rec_done_);
                }
            }
            xSemaphoreGive(rec_mutex_);
        }

        // 2. 一阶差分高通预加重 + 统计音量
        double total_e = 0.0;
        for (int c = 0; c < 4; c++) {
            int16_t* dst = sig_buf_ + c * kFrameLen;
            int16_t prev = frame_buf_[c];
            for (int i = 0; i < kFrameLen; i++) {
                int16_t cur = frame_buf_[i * 4 + c];
                int16_t hp = static_cast<int16_t>(cur - prev);
                prev = cur;
                dst[i] = hp;
                total_e += static_cast<double>(hp) * hp;
            }
        }
        float rms = static_cast<float>(sqrt(total_e / (kFrameLen * 4)));
        float lv = 20.0f * log10f(rms + 1.0f);
        level_db_.store(lv);

        float ndb = noise_db_.load();
        if (lv < ndb) {
            ndb += (lv - ndb) * 0.2f;
        } else {
            ndb += (lv - ndb) * 0.005f;
        }
        noise_db_.store(ndb);

        // 自身喇叭发声（小智说话或本地音效）或电机转动时暂停声源定位，避免自触发
        bool motor_busy = motor_busy_checker_ ? motor_busy_checker_() : false;
        if (IsAudioBusy() || motor_busy) {
            MuteLocalization(350);
        }
        if (NowMs() < mute_until_ms_.load()) {
            vTaskDelay(1);
            continue;
        }
        if (lv < ndb + SOUND_TRIGGER_DB) {
            vTaskDelay(1);
            continue;
        }

        // 3. 正交对角双轴 GCC-PHAT（1xFS TDM: 0=MIC1(0°), 1=MIC2(270°), 2=MIC3(90°), 3=MIC4(180°)）
        float conf14 = 0.0f, conf23 = 0.0f;
        float lag14 = PairDelayPhat(0, 3, &conf14);
        vTaskDelay(1);  // 主动让出 CPU，防止触发看门狗
        float lag23 = PairDelayPhat(2, 1, &conf23);
        vTaskDelay(1);
        float conf = (fabsf(conf14) + fabsf(conf23)) * 0.5f;
        if (conf < 0.15f) {
            continue;
        }

        float scale = kSoundSpeed / (kMicDiagM * static_cast<float>(MIC_TDM_SAMPLE_RATE));
        float cos_t = std::clamp(lag14 * scale, -1.0f, 1.0f);
        float sin_t = std::clamp(lag23 * scale, -1.0f, 1.0f);

        constexpr float kAlpha = 0.45f;
        sm_x_ = (1.0f - kAlpha) * sm_x_ + kAlpha * cos_t;
        sm_y_ = (1.0f - kAlpha) * sm_y_ + kAlpha * sin_t;

        float board_deg = -atan2f(sm_y_, sm_x_) * 180.0f / kPi;
        while (board_deg < 0.0f) board_deg += 360.0f;
        while (board_deg >= 360.0f) board_deg -= 360.0f;

        LedRingPoint(board_deg);

        float car_deg = MIC_FRONT_DEG - board_deg;
        while (car_deg > 180.0f) car_deg -= 360.0f;
        while (car_deg <= -180.0f) car_deg += 360.0f;

        last_angle_deg_.store(car_deg);

        int64_t now = NowMs();
        if (now - last_emit_ms >= 200) {
            last_emit_ms = now;
            MinibotSoundEvent ev{car_deg, conf, lv};
            if (sound_ev_q_ != nullptr) {
                xQueueSend(sound_ev_q_, &ev, 0);
            }
        }
    }
}

void MinibotAudioCodec::MuteLocalization(uint32_t ms) {
    int64_t t = NowMs() + ms;
    int64_t cur = mute_until_ms_.load();
    while (t > cur && !mute_until_ms_.compare_exchange_weak(cur, t)) {
    }
}

bool MinibotAudioCodec::PopSoundEvent(MinibotSoundEvent* ev) {
    return sound_ev_q_ != nullptr && xQueueReceive(sound_ev_q_, ev, 0) == pdTRUE;
}

bool MinibotAudioCodec::Record16kMono(int16_t* out, uint32_t samples, uint32_t timeout_ms) {
    if (rx_handle_ == nullptr || rec_mutex_ == nullptr || out == nullptr || samples == 0) {
        return false;
    }
    if (xSemaphoreTake(rec_mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    if (rec_buf_ != nullptr) {
        xSemaphoreGive(rec_mutex_);
        return false;
    }
    xSemaphoreTake(rec_done_, 0);
    rec_len_ = samples;
    rec_pos_ = 0;
    rec_decim_acc_ = 0;
    rec_decim_cnt_ = 0;
    rec_buf_ = out;
    xSemaphoreGive(rec_mutex_);

    bool ok = xSemaphoreTake(rec_done_, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;

    xSemaphoreTake(rec_mutex_, portMAX_DELAY);
    rec_buf_ = nullptr;
    xSemaphoreGive(rec_mutex_);
    return ok;
}

// ====================== 本地音效 / 内置语音 / 推流任务 ======================

void MinibotAudioCodec::RunSweepJob(uint16_t f0, uint16_t f1, uint16_t ms) {
    int16_t buf[128];
    uint32_t total = static_cast<uint32_t>(output_sample_rate_) * ms / 1000;
    float phase = 0.0f;
    uint32_t i = 0;
    uint32_t edge = static_cast<uint32_t>(output_sample_rate_) / 200;  // 5ms 防爆音包络
    while (i < total && !fx_stop_flag_.load() && !stopping_.load()) {
        int n = static_cast<int>(std::min<uint32_t>(128, total - i));
        for (int k = 0; k < n; k++, i++) {
            float f = f0 + static_cast<float>(static_cast<int>(f1) - static_cast<int>(f0)) * i / total;
            phase += 2.0f * kPi * f / static_cast<float>(output_sample_rate_);
            if (phase > 2.0f * kPi) {
                phase -= 2.0f * kPi;
            }
            float env = 1.0f;
            if (edge > 0) {
                if (i < edge) {
                    env = static_cast<float>(i) / static_cast<float>(edge);
                } else if (total - i < edge) {
                    env = static_cast<float>(total - i) / static_cast<float>(edge);
                }
            }
            buf[k] = (f0 == 0) ? 0 : static_cast<int16_t>(sinf(phase) * 14000.0f * env);
        }
        WriteScaledSamples(buf, n);
    }
}

void MinibotAudioCodec::RunPcmJob(const int16_t* pcm, uint32_t total) {
    uint32_t i = 0;
    while (i < total && !fx_stop_flag_.load() && !stopping_.load()) {
        int n = static_cast<int>(std::min<uint32_t>(128, total - i));
        WriteScaledSamples(pcm + i, n);
        i += n;
    }
}

void MinibotAudioCodec::FxTaskEntry(void* arg) {
    static_cast<MinibotAudioCodec*>(arg)->FxTaskLoop();
    vTaskDelete(nullptr);
}

void MinibotAudioCodec::FxTaskLoop() {
    FxJob job;
    int16_t sbuf[128];
    while (!stopping_.load()) {
        if (xQueueReceive(fx_q_, &job, pdMS_TO_TICKS(10)) == pdTRUE) {
            fx_playing_.store(true);
            switch (job.type) {
                case kFxTone:
                    RunSweepJob(job.f0, job.f0, job.ms);
                    break;
                case kFxSweep:
                    RunSweepJob(job.f0, job.f1, job.ms);
                    break;
                case kFxPcm:
                    RunPcmJob(job.pcm, job.samples);
                    break;
                case kFxSilence:
                    RunSweepJob(0, 0, job.ms);
                    break;
            }
            if (fx_stop_flag_.load() && uxQueueMessagesWaiting(fx_q_) == 0) {
                fx_stop_flag_.store(false);
            }
            fx_playing_.store(uxQueueMessagesWaiting(fx_q_) > 0);
            continue;
        }

        uint8_t* raw_ptr = reinterpret_cast<uint8_t*>(sbuf);
        size_t offset = fx_stream_has_carry_ ? 1 : 0;
        if (offset) {
            raw_ptr[0] = fx_stream_carry_;
        }
        size_t got = xStreamBufferReceive(fx_stream_, raw_ptr + offset, sizeof(sbuf) - offset, 0);
        size_t total_bytes = offset + got;
        if (total_bytes >= 2) {
            fx_playing_.store(true);
            int n = static_cast<int>(total_bytes / 2);
            fx_stream_has_carry_ = (total_bytes & 1) != 0;
            if (fx_stream_has_carry_) {
                fx_stream_carry_ = raw_ptr[total_bytes - 1];
            }
            WriteScaledSamples(sbuf, n);
        } else {
            if (got == 1) {
                fx_stream_carry_ = raw_ptr[0];
                fx_stream_has_carry_ = true;
            }
            fx_playing_.store(false);
        }
    }
}

void MinibotAudioCodec::PlayTone(uint16_t freq, uint16_t ms) {
    if (fx_q_ != nullptr) {
        FxJob j{kFxTone, freq, freq, ms, nullptr, 0};
        xQueueSend(fx_q_, &j, pdMS_TO_TICKS(50));
    }
}

void MinibotAudioCodec::PlaySweep(uint16_t f0, uint16_t f1, uint16_t ms) {
    if (fx_q_ != nullptr) {
        FxJob j{kFxSweep, f0, f1, ms, nullptr, 0};
        xQueueSend(fx_q_, &j, pdMS_TO_TICKS(50));
    }
}

void MinibotAudioCodec::PlayPcm(const int16_t* data, uint32_t samples) {
    if (fx_q_ != nullptr && data != nullptr && samples > 0) {
        FxJob j{kFxPcm, 0, 0, 0, data, samples};
        xQueueSend(fx_q_, &j, pdMS_TO_TICKS(50));
    }
}

bool MinibotAudioCodec::PlayClip(const char* clip_name) {
    if (clip_name == nullptr) {
        return false;
    }
    for (size_t i = 0; i < VOICE_CLIP_COUNT; i++) {
        if (strcmp(VOICE_CLIPS[i].name, clip_name) == 0) {
            PlayPcm(VOICE_CLIPS[i].data, VOICE_CLIPS[i].samples);
            return true;
        }
    }
    return false;
}

void MinibotAudioCodec::PlayChirp(const char* mood) {
    auto gap = [this](uint16_t ms) {
        if (fx_q_ != nullptr) {
            FxJob j{kFxSilence, 0, 0, ms, nullptr, 0};
            xQueueSend(fx_q_, &j, pdMS_TO_TICKS(50));
        }
    };
    if (mood == nullptr) {
        PlayTone(1000, 100);
        return;
    }
    if (strcmp(mood, "hello") == 0) {
        PlaySweep(600, 1400, 120);
        gap(40);
        PlaySweep(900, 1800, 160);
    } else if (strcmp(mood, "happy") == 0) {
        PlayTone(1047, 90);
        PlayTone(1319, 90);
        PlayTone(1568, 90);
        PlayTone(2093, 180);
    } else if (strcmp(mood, "sad") == 0) {
        PlaySweep(900, 400, 400);
        gap(60);
        PlaySweep(600, 250, 500);
    } else if (strcmp(mood, "question") == 0) {
        PlaySweep(700, 700, 100);
        PlaySweep(700, 1600, 250);
    } else if (strcmp(mood, "alert") == 0) {
        for (int i = 0; i < 3; i++) {
            PlayTone(2000, 70);
            gap(50);
        }
    } else if (strcmp(mood, "sleep") == 0) {
        PlaySweep(800, 300, 700);
    } else if (strcmp(mood, "angry") == 0) {
        for (int i = 0; i < 4; i++) {
            PlaySweep(300, 180, 90);
            gap(20);
        }
    } else if (strcmp(mood, "babble") == 0) {
        int n = RandRange(4, 9);
        for (int i = 0; i < n; i++) {
            PlaySweep(static_cast<uint16_t>(RandRange(500, 2500)),
                      static_cast<uint16_t>(RandRange(500, 2500)),
                      static_cast<uint16_t>(RandRange(40, 140)));
            if (RandRange(0, 3) == 0) {
                gap(static_cast<uint16_t>(RandRange(20, 80)));
            }
        }
    } else {
        PlayTone(1000, 100);
    }
}

size_t MinibotAudioCodec::StreamWritePcm(const uint8_t* data, size_t len, TickType_t wait_ticks) {
    if (fx_stream_ == nullptr || data == nullptr || len == 0) {
        return 0;
    }
    return xStreamBufferSend(fx_stream_, data, len, wait_ticks);
}

void MinibotAudioCodec::StopLocalFx() {
    fx_stop_flag_.store(true);
    fx_stream_has_carry_ = false;
    if (fx_q_ != nullptr) {
        xQueueReset(fx_q_);
    }
    if (fx_stream_ != nullptr) {
        xStreamBufferReset(fx_stream_);
    }
}

bool MinibotAudioCodec::IsAudioBusy() const {
    bool xz_speaking = (NowMs() - last_xiaozhi_tx_ms_.load()) < 250;
    bool fx_busy = fx_playing_.load() || (fx_q_ != nullptr && uxQueueMessagesWaiting(fx_q_) > 0);
    return xz_speaking || fx_busy;
}

size_t MinibotAudioCodec::ClipCount() {
    return VOICE_CLIP_COUNT;
}

const char* MinibotAudioCodec::ClipName(size_t idx) {
    return idx < VOICE_CLIP_COUNT ? VOICE_CLIPS[idx].name : "";
}

const char* MinibotAudioCodec::ClipTitle(size_t idx) {
    return idx < VOICE_CLIP_COUNT ? VOICE_CLIPS[idx].title : "";
}
