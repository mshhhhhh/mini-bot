#ifndef MINIBOT_AUDIO_CODEC_H_
#define MINIBOT_AUDIO_CODEC_H_

#include "audio/audio_codec.h"
#include "config.h"

#include <driver/i2c_master.h>
#include <driver/i2s_std.h>
#include <driver/i2s_tdm.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/stream_buffer.h>
#include <freertos/task.h>
#include <led_strip.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

struct MinibotSoundEvent {
    float angle_deg;   // 声源方向：0 = 正前方，+90 = 左边，-90 = 右边，±180 = 后面
    float confidence;  // 0 ~ 1
    float level_db;    // 声音强度 (dB)
};

// 双总线音频与四麦声源定位一体驱动：
// - 输入 (I2S_NUM_0, 48kHz 4-slot TDM, ES7210)：
//     1) 持续执行双正交对角轴 GCC-PHAT 声源定位 + 24 颗 WS2812 声源方向灯环指示
//     2) 4 通道平均 + 3:1 抽取为 16kHz 单声道 PCM，供小智 AFE/WakeNet 语音唤醒与通话读取
//     3) 支持网页 /audio.wav 3 秒麦克风试听录音
// - 输出 (I2S_NUM_1, 16kHz STD, MAX98357)：
//     1) 播放小智云端 Opus 解码语音与本地 OGG 提示音
//     2) 支持 MiniBot R2-D2 语气音 (Chirp)、滑音 (Sweep)、内置 11 句中文语音 (voice_clips.h) 与网页 /play 推流
class MinibotAudioCodec : public AudioCodec {
public:
    explicit MinibotAudioCodec(i2c_master_bus_handle_t i2c_bus);
    ~MinibotAudioCodec() override;

    void SetOutputVolume(int volume) override;
    void EnableInput(bool enable) override;
    void EnableOutput(bool enable) override;

    // ---- 四麦声源定位与录音接口 ----
    bool Es7210Detected() const { return es7210_ok_; }
    bool PopSoundEvent(MinibotSoundEvent* ev);
    float LevelDb() const { return level_db_.load(); }
    float NoiseDb() const { return noise_db_.load(); }
    float LastAngleDeg() const { return last_angle_deg_.load(); }
    void MuteLocalization(uint32_t ms);
    bool Record16kMono(int16_t* out, uint32_t samples, uint32_t timeout_ms);
    void SetMotorBusyChecker(std::function<bool()> checker) { motor_busy_checker_ = std::move(checker); }

    // ---- 本地音效、内置语音与网页推流接口 ----
    void PlayTone(uint16_t freq, uint16_t ms);
    void PlaySweep(uint16_t f0, uint16_t f1, uint16_t ms);
    void PlayChirp(const char* mood);
    bool PlayClip(const char* clip_name);
    void PlayPcm(const int16_t* data, uint32_t samples);
    size_t StreamWritePcm(const uint8_t* data, size_t len, TickType_t wait_ticks);
    void StopLocalFx();
    bool IsAudioBusy() const;

    static size_t ClipCount();
    static const char* ClipName(size_t idx);
    static const char* ClipTitle(size_t idx);

protected:
    int Read(int16_t* dest, int samples) override;
    int Write(const int16_t* data, int samples) override;

private:
    enum FxJobType : uint8_t { kFxTone, kFxSweep, kFxPcm, kFxSilence };
    struct FxJob {
        FxJobType type;
        uint16_t f0;
        uint16_t f1;
        uint16_t ms;
        const int16_t* pcm;
        uint32_t samples;
    };

    static constexpr int kChunkFrames = 256;
    static constexpr int kFrameLen = 2048;  // 48kHz 下 42.67ms

    bool InitEs7210();
    bool EsWriteReg(uint8_t reg, uint8_t val);
    int EsReadReg(uint8_t reg);

    void InitSpeakerI2s();
    void InitMicTdmI2s();
    void InitLedRing();
    void LedRingSendOff();
    void LedRingRenderTrail();
    void LedRingPoint(float board_deg);
    void LedRingTick();

    static void MicTaskEntry(void* arg);
    void MicTaskLoop();
    bool ReadTdmFrames(int16_t* dst, int total_frames);
    float PairDelayPhat(int a_ch, int b_ch, float* conf);
    void FftChannel(int ch, float* re, float* im);
    static void FftExec(float* re, float* im, int n, bool inverse);

    static void FxTaskEntry(void* arg);
    void FxTaskLoop();
    void RunSweepJob(uint16_t f0, uint16_t f1, uint16_t ms);
    void RunPcmJob(const int16_t* pcm, uint32_t total);
    void WriteScaledSamples(const int16_t* src, int count);
    int16_t ScaleSample(int32_t s) const;

    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    i2c_master_dev_handle_t es7210_dev_ = nullptr;
    bool es7210_ok_ = false;

    std::mutex tx_mutex_;
    int16_t tx_scale_buf_[128] = {};

    // 48kHz -> 16kHz 抽取流（供小智 AudioService::Read 读取）
    StreamBufferHandle_t xiaozhi_rx_stream_ = nullptr;
    int32_t xz_decim_acc_ = 0;
    int xz_decim_cnt_ = 0;

    // 网页 /audio.wav 录音缓冲状态
    SemaphoreHandle_t rec_mutex_ = nullptr;
    SemaphoreHandle_t rec_done_ = nullptr;
    int16_t* volatile rec_buf_ = nullptr;
    volatile uint32_t rec_len_ = 0;
    volatile uint32_t rec_pos_ = 0;
    int32_t rec_decim_acc_ = 0;
    int rec_decim_cnt_ = 0;

    // TDM 与 GCC-PHAT 堆缓冲区（避免占用任务栈）
    int32_t* raw_chunk_ = nullptr;  // [kChunkFrames * 4]
    int16_t* frame_buf_ = nullptr;  // [kFrameLen * 4]
    int16_t* sig_buf_ = nullptr;    // [4 * kFrameLen]
    float* win_buf_ = nullptr;      // [kFrameLen]
    float* a_re_ = nullptr;         // [kFrameLen]
    float* a_im_ = nullptr;         // [kFrameLen]
    float* b_re_ = nullptr;         // [kFrameLen]
    float* b_im_ = nullptr;         // [kFrameLen]
    float peak_buf_[33] = {};
    int max_lag_ = 7;
    float sm_x_ = 1.0f;
    float sm_y_ = 0.0f;

    std::atomic<float> level_db_{0.0f};
    std::atomic<float> noise_db_{40.0f};
    std::atomic<float> last_angle_deg_{0.0f};
    std::atomic<int64_t> mute_until_ms_{0};
    std::atomic<int64_t> last_xiaozhi_tx_ms_{0};
    QueueHandle_t sound_ev_q_ = nullptr;
    std::function<bool()> motor_busy_checker_;

    // 24 颗 WS2812 灯环（冰蓝拖尾模式）
    static constexpr int kTrailLen = 4;
    led_strip_handle_t led_ring_ = nullptr;
    bool led_is_on_ = false;
    int64_t led_off_at_ms_ = 0;
    int64_t led_last_refresh_ms_ = 0;
    int trail_hist_[kTrailLen] = {-1, -1, -1, -1};
    int trail_cnt_ = 0;
    int trail_prev_ = -1;
    int64_t trail_last_move_ms_ = 0;

    // 本地音效与网页推流任务
    QueueHandle_t fx_q_ = nullptr;
    StreamBufferHandle_t fx_stream_ = nullptr;
    std::atomic<bool> fx_playing_{false};
    std::atomic<bool> fx_stop_flag_{false};
    bool fx_stream_has_carry_ = false;
    uint8_t fx_stream_carry_ = 0;

    TaskHandle_t mic_task_ = nullptr;
    TaskHandle_t fx_task_ = nullptr;
    std::atomic<bool> stopping_{false};
};

#endif  // MINIBOT_AUDIO_CODEC_H_
