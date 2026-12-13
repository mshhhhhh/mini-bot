#include "minibot_camera.h"

#include "board.h"
#include "system_info.h"

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstring>

#define TAG "MinibotCam"

MinibotCamera::MinibotCamera() {
#if CAM_ENABLE
    camera_config_t c = {};
    c.ledc_channel = LEDC_CHANNEL_0;  // 电机固定使用通道 4~7 / 定时器 2，互不干扰
    c.ledc_timer = LEDC_TIMER_0;
    c.pin_d0 = CAMERA_PIN_D0;
    c.pin_d1 = CAMERA_PIN_D1;
    c.pin_d2 = CAMERA_PIN_D2;
    c.pin_d3 = CAMERA_PIN_D3;
    c.pin_d4 = CAMERA_PIN_D4;
    c.pin_d5 = CAMERA_PIN_D5;
    c.pin_d6 = CAMERA_PIN_D6;
    c.pin_d7 = CAMERA_PIN_D7;
    c.pin_xclk = CAMERA_PIN_XCLK;
    c.pin_pclk = CAMERA_PIN_PCLK;
    c.pin_vsync = CAMERA_PIN_VSYNC;
    c.pin_href = CAMERA_PIN_HREF;
    c.pin_sccb_sda = CAMERA_PIN_SIOD;
    c.pin_sccb_scl = CAMERA_PIN_SIOC;
    c.sccb_i2c_port = 1;              // I2C0 已被 OLED + ES7210 占用，摄像头独占 I2C1
    c.pin_pwdn = CAMERA_PIN_PWDN;
    c.pin_reset = CAMERA_PIN_RESET;
    c.xclk_freq_hz = CAMERA_XCLK_FREQ_HZ;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = FRAMESIZE_VGA;     // 640x480
    c.jpeg_quality = 16;              // 控制单帧 JPEG 体积，降低 DMA 溢出并加快上传
    c.fb_count = 2;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = CAMERA_GRAB_LATEST;

    esp_err_t err = ESP_FAIL;
    for (int attempt = 1; attempt <= 3; attempt++) {
        err = esp_camera_init(&c);
        if (err == ESP_OK) {
            break;
        }
        ESP_LOGW(TAG, "esp_camera_init attempt %d/3 failed (0x%x)", attempt, err);
        esp_camera_deinit();
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_camera_init failed (0x%x), running SCCB diagnostics...", err);
        RunSccbDiagnostics();
        ready_ = false;
        return;
    }

    sensor_t* s = esp_camera_sensor_get();
    if (s != nullptr) {
#if CONFIG_XIAOZHI_CAMERA_MIRROR_CONFIGURED
        s->set_hmirror(s, CONFIG_XIAOZHI_CAMERA_HMIRROR ? 1 : 0);
        s->set_vflip(s, CONFIG_XIAOZHI_CAMERA_VFLIP ? 1 : 0);
#else
        s->set_vflip(s, 1);
        s->set_hmirror(s, 0);
#endif
    }
    ready_ = true;
    ESP_LOGI(TAG, "OV2640 camera initialized (VGA JPEG, I2C1 GPIO %d/%d)",
             CAMERA_PIN_SIOD, CAMERA_PIN_SIOC);
#endif
}

MinibotCamera::~MinibotCamera() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (captured_jpeg_ != nullptr) {
        heap_caps_free(captured_jpeg_);
        captured_jpeg_ = nullptr;
    }
    if (ready_) {
        esp_camera_deinit();
        ready_ = false;
    }
}

void MinibotCamera::RunSccbDiagnostics() {
    gpio_config_t io_cfg = {
        .pin_bit_mask = (1ULL << CAMERA_PIN_SIOD) | (1ULL << CAMERA_PIN_SIOC),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);
    vTaskDelay(pdMS_TO_TICKS(2));
    ESP_LOGW(TAG, "SCCB idle level: SDA(GPIO%d)=%d, SCL(GPIO%d)=%d",
             CAMERA_PIN_SIOD, gpio_get_level(static_cast<gpio_num_t>(CAMERA_PIN_SIOD)),
             CAMERA_PIN_SIOC, gpio_get_level(static_cast<gpio_num_t>(CAMERA_PIN_SIOC)));

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_1,
        .sda_io_num = static_cast<gpio_num_t>(CAMERA_PIN_SIOD),
        .scl_io_num = static_cast<gpio_num_t>(CAMERA_PIN_SIOC),
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = {.enable_internal_pullup = 1},
    };
    i2c_master_bus_handle_t diag_bus = nullptr;
    if (i2c_new_master_bus(&bus_cfg, &diag_bus) != ESP_OK) {
        ESP_LOGW(TAG, "SCCB diag: could not open temporary I2C_NUM_1 bus");
        return;
    }

    int found = 0;
    for (uint8_t addr = 1; addr < 127; addr++) {
        if (i2c_master_probe(diag_bus, addr, 30) == ESP_OK) {
            found++;
            uint8_t pid = 0xFF, ver = 0xFF;
            i2c_device_config_t dev_cfg = {
                .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                .device_address = addr,
                .scl_speed_hz = 20000,  // 20kHz 低速扫描，兼容无板载上拉电阻的长杜邦线
            };
            i2c_master_dev_handle_t dev = nullptr;
            if (i2c_master_bus_add_device(diag_bus, &dev_cfg, &dev) == ESP_OK) {
                uint8_t reg_a = 0x0A, reg_b = 0x0B;
                i2c_master_transmit_receive(dev, &reg_a, 1, &pid, 1, 50);
                i2c_master_transmit_receive(dev, &reg_b, 1, &ver, 1, 50);
                i2c_master_bus_rm_device(dev);
            }
            ESP_LOGW(TAG, "SCCB scan(20kHz) hit: 0x%02X (PID=0x%02X, VER=0x%02X)", addr, pid, ver);
        }
    }
    if (found == 0) {
        ESP_LOGW(TAG, "SCCB scan(20kHz): no ACK on GPIO%d/%d (check OV2640 3.3V/GND/PWDN=GND/module)",
                 CAMERA_PIN_SIOD, CAMERA_PIN_SIOC);
    }
    i2c_del_master_bus(diag_bus);
}

void MinibotCamera::SetExplainUrl(const std::string& url, const std::string& token) {
    std::lock_guard<std::mutex> lock(mutex_);
    explain_url_ = url;
    explain_token_ = token;
}

bool MinibotCamera::Capture() {
    if (!ready_) {
        ESP_LOGE(TAG, "Capture failed: camera not ready");
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);

    // 先丢弃 1 帧旧缓存（若为空不直接失败），避免拍到过期画面
    if (camera_fb_t* stale = esp_camera_fb_get(); stale != nullptr) {
        esp_camera_fb_return(stale);
    }

    camera_fb_t* fb = nullptr;
    for (int attempt = 1; attempt <= 3; attempt++) {
        fb = esp_camera_fb_get();
        if (fb != nullptr && fb->buf != nullptr && fb->len >= 128 &&
            fb->buf[0] == 0xFF && fb->buf[1] == 0xD8) {
            break;
        }
        if (fb != nullptr) {
            ESP_LOGW(TAG, "Capture attempt %d/3 got invalid JPEG (len=%u)",
                     attempt, static_cast<unsigned>(fb->len));
            esp_camera_fb_return(fb);
            fb = nullptr;
        } else {
            ESP_LOGW(TAG, "Capture attempt %d/3: esp_camera_fb_get returned null", attempt);
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (fb == nullptr) {
        ESP_LOGE(TAG, "esp_camera_fb_get failed after 3 attempts");
        return false;
    }

    if (captured_cap_ < fb->len) {
        if (captured_jpeg_ != nullptr) {
            heap_caps_free(captured_jpeg_);
        }
        captured_jpeg_ = static_cast<uint8_t*>(
            heap_caps_malloc(fb->len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (captured_jpeg_ == nullptr) {
            captured_cap_ = 0;
            captured_len_ = 0;
            esp_camera_fb_return(fb);
            return false;
        }
        captured_cap_ = fb->len;
    }
    memcpy(captured_jpeg_, fb->buf, fb->len);
    captured_len_ = fb->len;
    captured_w_ = fb->width;
    captured_h_ = fb->height;
    esp_camera_fb_return(fb);
    ESP_LOGI(TAG, "Captured VLM frame %dx%d (%u bytes)", captured_w_, captured_h_,
             static_cast<unsigned>(captured_len_));
    return true;
}

bool MinibotCamera::CaptureJpeg(std::vector<uint8_t>& out_jpeg) {
    if (!ready_) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    camera_fb_t* fb = esp_camera_fb_get();
    if (fb == nullptr) {
        return false;
    }
    out_jpeg.assign(fb->buf, fb->buf + fb->len);
    esp_camera_fb_return(fb);
    return !out_jpeg.empty();
}

bool MinibotCamera::SetFrameSizeName(const char* name) {
    if (!ready_ || name == nullptr) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    sensor_t* s = esp_camera_sensor_get();
    if (s == nullptr) {
        return false;
    }
    framesize_t fs = FRAMESIZE_VGA;
    if (strcmp(name, "qvga") == 0) {
        fs = FRAMESIZE_QVGA;
    } else if (strcmp(name, "svga") == 0) {
        fs = FRAMESIZE_SVGA;
    }
    return s->set_framesize(s, fs) == 0;
}

bool MinibotCamera::SetHMirror(bool enabled) {
    if (!ready_) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    sensor_t* s = esp_camera_sensor_get();
    return s != nullptr && s->set_hmirror(s, enabled ? 1 : 0) == 0;
}

bool MinibotCamera::SetVFlip(bool enabled) {
    if (!ready_) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    sensor_t* s = esp_camera_sensor_get();
    return s != nullptr && s->set_vflip(s, enabled ? 1 : 0) == 0;
}

std::expected<std::string, std::string> MinibotCamera::Explain(const std::string& question) {
    std::string url, token;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        url = explain_url_;
        token = explain_token_;
    }
    return Explain(question, url, token);
}

std::expected<std::string, std::string> MinibotCamera::Explain(const std::string& question,
                                                               const std::string& url,
                                                               const std::string& token) {
    if (url.empty()) {
        return std::unexpected("Image explain URL is not configured");
    }

    std::unique_ptr<uint8_t, decltype(&heap_caps_free)> jpeg_copy(nullptr, &heap_caps_free);
    size_t jpeg_size = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (captured_jpeg_ == nullptr || captured_len_ == 0) {
            return std::unexpected("No camera frame captured");
        }
        uint8_t* buf = static_cast<uint8_t*>(
            heap_caps_malloc(captured_len_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (buf == nullptr) {
            return std::unexpected("Out of PSRAM for photo upload");
        }
        memcpy(buf, captured_jpeg_, captured_len_);
        jpeg_copy.reset(buf);
        jpeg_size = captured_len_;
    }

    const std::string boundary = "----ESP32_CAMERA_BOUNDARY";
    std::string head;
    head += "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"question\"\r\n\r\n";
    head += question + "\r\n";
    head += "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"file\"; filename=\"camera.jpg\"\r\n";
    head += "Content-Type: image/jpeg\r\n\r\n";
    const std::string tail = "\r\n--" + boundary + "--\r\n";

    auto network = Board::GetInstance().GetNetwork();
    auto http = network->CreateHttp(3);
    http->SetHeader("Device-Id", SystemInfo::GetMacAddress().c_str());
    http->SetHeader("Client-Id", Board::GetInstance().GetUuid().c_str());
    if (!token.empty()) {
        http->SetHeader("Authorization", "Bearer " + token);
    }
    http->SetHeader("Content-Type", "multipart/form-data; boundary=" + boundary);
    http->SetHeader("Content-Length",
                    std::to_string(head.size() + jpeg_size + tail.size()));
    if (auto opened = http->Open("POST", url); !opened) {
        ESP_LOGE(TAG, "Failed to open photo upload URL (%s): %s",
                 url.c_str(), opened.error().ToString().c_str());
        http->Close();
        return std::unexpected("Failed to upload photo");
    }

    auto write_all = [&http](const void* data, size_t size) -> bool {
        const char* ptr = static_cast<const char*>(data);
        while (size > 0) {
            auto written = http->Write(ptr, size);
            if (!written || *written <= 0 || static_cast<size_t>(*written) > size) {
                return false;
            }
            ptr += *written;
            size -= static_cast<size_t>(*written);
        }
        return true;
    };

    bool uploaded = write_all(head.data(), head.size()) &&
                    write_all(jpeg_copy.get(), jpeg_size) &&
                    write_all(tail.data(), tail.size());
    if (!uploaded) {
        ESP_LOGE(TAG, "Failed to upload photo body (jpeg=%u bytes)",
                 static_cast<unsigned>(jpeg_size));
        http->Close();
        return std::unexpected("Failed to upload photo body");
    }

    auto status_code = http->GetStatusCode();
    if (!status_code) {
        ESP_LOGE(TAG, "Failed to read photo explain HTTP status: %s",
                 status_code.error().ToString().c_str());
        http->Close();
        return std::unexpected("Photo explain server returned error");
    }
    if (*status_code != 200) {
        std::string err_body = http->ReadAll();
        ESP_LOGE(TAG, "Photo explain HTTP %d: %s", *status_code, err_body.c_str());
        http->Close();
        return std::unexpected("Photo explain server returned error");
    }

    std::string result = http->ReadAll();
    http->Close();
    ESP_LOGI(TAG, "Photo explain OK (jpeg=%u bytes)", static_cast<unsigned>(jpeg_size));
    return result;
}
