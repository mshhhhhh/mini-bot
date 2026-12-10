#ifndef MINIBOT_CAMERA_H_
#define MINIBOT_CAMERA_H_

#include "boards/common/camera.h"
#include "config.h"
#include "esp_camera.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <mutex>
#include <string>
#include <vector>

// 适配 MiniBot 18 针自带晶振无 XCLK 的 OV2640 摄像头模块：
// - 使用独立 I2C_NUM_1 (GPIO4/GPIO5)，绝不与 OLED / ES7210 (I2C_NUM_0) 冲突
// - 硬件 JPEG 直出，既支持小智 VLM 视觉识图 (self.camera.take_photo)，
//   又通过互斥锁线程安全地同时支持 MiniBot 网页 /capture 拍照与 :81/stream MJPEG 视频流
// - 初始化失败时自动运行 20kHz SCCB 低速扫描与空闲电平诊断，并安全降级不阻塞系统
class MinibotCamera : public Camera {
public:
    MinibotCamera();
    ~MinibotCamera() override;

    bool IsReady() const { return ready_; }

    // 小智 Camera 标准接口
    void SetExplainUrl(const std::string& url, const std::string& token) override;
    bool Capture() override;
    bool SetHMirror(bool enabled) override;
    bool SetVFlip(bool enabled) override;
    std::expected<std::string, std::string> Explain(const std::string& question) override;
    std::expected<std::string, std::string> Explain(const std::string& question,
                                                    const std::string& url,
                                                    const std::string& token) override;

    // MiniBot 网页图传共享接口（线程安全）
    bool CaptureJpeg(std::vector<uint8_t>& out_jpeg);
    bool SetFrameSizeName(const char* name);

private:
    static void RunSccbDiagnostics();

    mutable std::mutex mutex_;
    bool ready_ = false;
    std::string explain_url_;
    std::string explain_token_;
    uint8_t* captured_jpeg_ = nullptr;
    size_t captured_len_ = 0;
    size_t captured_cap_ = 0;
    int captured_w_ = 0;
    int captured_h_ = 0;
};

#endif  // MINIBOT_CAMERA_H_
