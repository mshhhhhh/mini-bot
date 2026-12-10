#ifndef MINIBOT_WEB_H_
#define MINIBOT_WEB_H_

#include <esp_http_server.h>
#include <atomic>
#include <cstdint>
#include <functional>

class MinibotAudioCodec;
class MinibotCamera;
class MinibotEyeDisplay;
class MinibotMotors;

struct MinibotRuntimeContext {
    MinibotMotors* motors = nullptr;
    MinibotEyeDisplay* eyes = nullptr;
    MinibotAudioCodec* audio = nullptr;
    MinibotCamera* camera = nullptr;

    std::atomic<bool> follow_sound{true};
    std::atomic<int64_t> last_manual_ms{0};
    std::atomic<int64_t> last_drive_ms{0};
    std::function<float()> battery_voltage_fn;
    std::function<int()> battery_percent_fn;
};

// MiniBot 局域网网页控制与 MJPEG 图传服务：
// - WiFi 连上路由器后自动在 80 / 81 端口启动
// - 进入小智热点配网模式时自动停止，避免与配网 Captive Portal 抢占 80 端口
class MinibotWebServer {
public:
    explicit MinibotWebServer(MinibotRuntimeContext* ctx);
    ~MinibotWebServer();

    bool Start();
    void Stop();
    bool IsRunning() const { return http_main_ != nullptr; }

private:
    static esp_err_t IndexHandler(httpd_req_t* req);
    static esp_err_t CmdHandler(httpd_req_t* req);
    static esp_err_t StatusHandler(httpd_req_t* req);
    static esp_err_t CaptureHandler(httpd_req_t* req);
    static esp_err_t WavHandler(httpd_req_t* req);
    static esp_err_t PlayHandler(httpd_req_t* req);
    static esp_err_t StreamHandler(httpd_req_t* req);

    MinibotRuntimeContext* ctx_ = nullptr;
    httpd_handle_t http_main_ = nullptr;
    httpd_handle_t http_stream_ = nullptr;
    std::atomic<bool> stream_enabled_{false};
};

#endif  // MINIBOT_WEB_H_
