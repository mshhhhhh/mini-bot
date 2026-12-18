#include "minibot_web.h"

#include "application.h"
#include "config.h"
#include "minibot_audio_codec.h"
#include "minibot_camera.h"
#include "minibot_eye_display.h"
#include "minibot_motors.h"
#include "web_page.h"

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define TAG "MinibotWeb"
#define PART_BOUNDARY "123456789000000000000987654321"

namespace {

int64_t NowMs() {
    return esp_timer_get_time() / 1000;
}

bool QueryParam(httpd_req_t* req, const char* key, char* out, size_t n) {
    char q[160];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) {
        return false;
    }
    return httpd_query_key_value(q, key, out, n) == ESP_OK;
}

int QueryInt(httpd_req_t* req, const char* key, int def) {
    char v[16];
    return QueryParam(req, key, v, sizeof(v)) ? atoi(v) : def;
}

const char* XiaozhiStateLabel(DeviceState state) {
    switch (state) {
        case kDeviceStateStarting:
            return "启动中";
        case kDeviceStateWifiConfiguring:
            return "配网中";
        case kDeviceStateIdle:
            return "待命（可语音唤醒）";
        case kDeviceStateConnecting:
            return "连接服务器...";
        case kDeviceStateListening:
            return "聆听中...";
        case kDeviceStateSpeaking:
            return "小智回答中...";
        case kDeviceStateNotifying:
            return "播报通知中...";
        case kDeviceStateUpgrading:
            return "固件升级中";
        case kDeviceStateActivating:
            return "设备激活中";
        case kDeviceStateAudioTesting:
            return "音频测试中";
        default:
            return "运行中";
    }
}

}  // namespace

MinibotWebServer::MinibotWebServer(MinibotRuntimeContext* ctx) : ctx_(ctx) {}

MinibotWebServer::~MinibotWebServer() {
    Stop();
}

bool MinibotWebServer::Start() {
    if (http_main_ != nullptr) {
        return true;
    }

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = MINIBOT_WEB_PORT;
    cfg.ctrl_port = 32774;
    cfg.core_id = 1;
    cfg.task_priority = 4;
    cfg.max_uri_handlers = 10;
    cfg.max_open_sockets = 4;
    cfg.stack_size = 6144;
    cfg.lru_purge_enable = true;
    cfg.send_wait_timeout = 5;
    cfg.recv_wait_timeout = 5;

    if (httpd_start(&http_main_, &cfg) != ESP_OK) {
        ESP_LOGW(TAG, "Failed to start HTTP control server on port %d", MINIBOT_WEB_PORT);
        http_main_ = nullptr;
        return false;
    }

    const httpd_uri_t uris[] = {
        {.uri = "/",          .method = HTTP_GET,  .handler = IndexHandler,   .user_ctx = this},
        {.uri = "/cmd",       .method = HTTP_GET,  .handler = CmdHandler,     .user_ctx = this},
        {.uri = "/cmd",       .method = HTTP_POST, .handler = CmdHandler,     .user_ctx = this},
        {.uri = "/status",    .method = HTTP_GET,  .handler = StatusHandler,  .user_ctx = this},
        {.uri = "/capture",   .method = HTTP_GET,  .handler = CaptureHandler, .user_ctx = this},
        {.uri = "/audio.wav", .method = HTTP_GET,  .handler = WavHandler,     .user_ctx = this},
        {.uri = "/play",      .method = HTTP_POST, .handler = PlayHandler,    .user_ctx = this},
    };
    for (const auto& u : uris) {
        httpd_register_uri_handler(http_main_, &u);
    }

    httpd_config_t scfg = HTTPD_DEFAULT_CONFIG();
    scfg.server_port = MINIBOT_STREAM_PORT;
    scfg.ctrl_port = 32775;
    scfg.core_id = 1;
    scfg.task_priority = 3;
    scfg.max_open_sockets = 2;
    scfg.stack_size = 4096;
    scfg.lru_purge_enable = true;
    scfg.send_wait_timeout = 5;
    scfg.recv_wait_timeout = 5;
    if (httpd_start(&http_stream_, &scfg) == ESP_OK) {
        httpd_uri_t s = {
            .uri = "/stream",
            .method = HTTP_GET,
            .handler = StreamHandler,
            .user_ctx = this,
        };
        httpd_register_uri_handler(http_stream_, &s);
    }

    ESP_LOGI(TAG, "Web control panel started on port %d (stream port %d)",
             MINIBOT_WEB_PORT, MINIBOT_STREAM_PORT);
    return true;
}

void MinibotWebServer::Stop() {
    stream_enabled_.store(false);
    if (http_stream_ != nullptr) {
        httpd_stop(http_stream_);
        http_stream_ = nullptr;
    }
    if (http_main_ != nullptr) {
        httpd_stop(http_main_);
        http_main_ = nullptr;
        ESP_LOGI(TAG, "Web control panel stopped");
    }
}

esp_err_t MinibotWebServer::IndexHandler(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, MINIBOT_INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

esp_err_t MinibotWebServer::CmdHandler(httpd_req_t* req) {
    auto* self = static_cast<MinibotWebServer*>(req->user_ctx);
    if (self == nullptr || self->ctx_ == nullptr) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    auto* ctx = self->ctx_;

    char act[16] = {0};
    char s[24] = {0};
    QueryParam(req, "act", act, sizeof(act));
    ctx->last_manual_ms.store(NowMs());

    if (strcmp(act, "drive") == 0) {
        if (ctx->motors) {
            ctx->motors->Set(QueryInt(req, "l", 0), QueryInt(req, "r", 0));
        }
        ctx->last_drive_ms.store(NowMs());
    } else if (strcmp(act, "stop") == 0) {
        if (ctx->motors) {
            ctx->motors->Stop();
        }
    } else if (strcmp(act, "turn") == 0) {
        int d = QueryInt(req, "deg", 90);
        if (ctx->eyes) {
            ctx->eyes->Look(d > 0 ? 1.0f : -1.0f, 0.0f);
        }
        if (ctx->motors) {
            ctx->motors->TurnDegrees(static_cast<float>(d));
        }
    } else if (strcmp(act, "emo") == 0 && QueryParam(req, "name", s, sizeof(s))) {
        int e = MinibotEyeDisplay::EmotionFromName(s);
        if (e >= 0 && ctx->eyes) {
            ctx->eyes->SetMinibotEmotion(static_cast<MinibotEmotion>(e), 8000);
        }
    } else if (strcmp(act, "chirp") == 0 && QueryParam(req, "mood", s, sizeof(s))) {
        if (ctx->audio) {
            ctx->audio->PlayChirp(s);
        }
    } else if (strcmp(act, "say") == 0 && QueryParam(req, "clip", s, sizeof(s))) {
        if (ctx->audio) {
            ctx->audio->PlayClip(s);
        }
    } else if (strcmp(act, "vol") == 0) {
        if (ctx->audio) {
            ctx->audio->SetOutputVolume(QueryInt(req, "v", SPK_DEFAULT_VOLUME));
        }
    } else if (strcmp(act, "follow") == 0) {
        ctx->follow_sound.store(QueryInt(req, "on", 1) != 0);
    } else if (strcmp(act, "cam") == 0) {
        self->stream_enabled_.store(QueryInt(req, "on", 0) != 0);
    } else if (strcmp(act, "res") == 0 && QueryParam(req, "s", s, sizeof(s))) {
        if (ctx->camera) {
            ctx->camera->SetFrameSizeName(s);
        }
    } else if (strcmp(act, "chat") == 0) {
        Application::GetInstance().ToggleChatState();
    } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown act");
        return ESP_FAIL;
    }

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, "OK");
}

esp_err_t MinibotWebServer::StatusHandler(httpd_req_t* req) {
    auto* self = static_cast<MinibotWebServer*>(req->user_ctx);
    if (self == nullptr || self->ctx_ == nullptr) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    auto* ctx = self->ctx_;

    cJSON* root = cJSON_CreateObject();
    if (root == nullptr) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    float bat_v = ctx->battery_voltage_fn ? ctx->battery_voltage_fn() : 4.0f;
    int bat_pct = ctx->battery_percent_fn ? ctx->battery_percent_fn() : 100;

    cJSON_AddBoolToObject(root, "batEn", BAT_ADC_PIN >= 0);
    cJSON_AddNumberToObject(root, "bat", bat_v);
    cJSON_AddNumberToObject(root, "batPct", bat_pct);
    cJSON_AddNumberToObject(root, "lvl", ctx->audio ? ctx->audio->LevelDb() : 0.0f);
    cJSON_AddNumberToObject(root, "noise", ctx->audio ? ctx->audio->NoiseDb() : 40.0f);
    cJSON_AddNumberToObject(root, "ang", ctx->audio ? ctx->audio->LastAngleDeg() : 0.0f);
    cJSON_AddStringToObject(
        root, "emo",
        ctx->eyes ? MinibotEyeDisplay::EmotionName(ctx->eyes->GetMinibotEmotion()) : "neutral");
    cJSON_AddStringToObject(root, "xz", XiaozhiStateLabel(Application::GetInstance().GetDeviceState()));
    cJSON_AddBoolToObject(root, "es7210", ctx->audio && ctx->audio->Es7210Detected());
    cJSON_AddBoolToObject(root, "cam", ctx->camera && ctx->camera->IsReady());
    cJSON_AddBoolToObject(root, "follow", ctx->follow_sound.load());
    cJSON_AddNumberToObject(root, "vol", ctx->audio ? ctx->audio->output_volume() : SPK_DEFAULT_VOLUME);

    cJSON* clips = cJSON_AddArrayToObject(root, "clips");
    if (clips != nullptr) {
        for (size_t i = 0; i < MinibotAudioCodec::ClipCount(); i++) {
            cJSON* item = cJSON_CreateObject();
            if (item != nullptr) {
                cJSON_AddStringToObject(item, "n", MinibotAudioCodec::ClipName(i));
                cJSON_AddStringToObject(item, "t", MinibotAudioCodec::ClipTitle(i));
                cJSON_AddItemToArray(clips, item);
            }
        }
    }

    char* json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json_str == nullptr) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    esp_err_t ret = httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);
    cJSON_free(json_str);
    return ret;
}

esp_err_t MinibotWebServer::CaptureHandler(httpd_req_t* req) {
    auto* self = static_cast<MinibotWebServer*>(req->user_ctx);
    if (self == nullptr || self->ctx_ == nullptr || self->ctx_->camera == nullptr ||
        !self->ctx_->camera->IsReady()) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    std::vector<uint8_t> jpg;
    if (!self->ctx_->camera->CaptureJpeg(jpg)) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, reinterpret_cast<const char*>(jpg.data()), jpg.size());
}

esp_err_t MinibotWebServer::WavHandler(httpd_req_t* req) {
    auto* self = static_cast<MinibotWebServer*>(req->user_ctx);
    if (self == nullptr || self->ctx_ == nullptr || self->ctx_->audio == nullptr) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    int sec = std::clamp(QueryInt(req, "sec", 3), 1, 10);
    uint32_t samples = 16000u * static_cast<uint32_t>(sec);
    auto* buf = static_cast<int16_t*>(
        heap_caps_malloc(samples * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    if (self->ctx_->eyes) {
        self->ctx_->eyes->SetMinibotEmotion(kEmoListen, sec * 1000 + 500);
    }
    if (!self->ctx_->audio->Record16kMono(buf, samples, sec * 1000 + 2000)) {
        heap_caps_free(buf);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    uint8_t hdr[44];
    uint32_t data_len = samples * 2;
    uint32_t rate = 16000;
    uint32_t byte_rate = 32000;
    memcpy(hdr, "RIFF", 4);
    uint32_t v = 36 + data_len;
    memcpy(hdr + 4, &v, 4);
    memcpy(hdr + 8, "WAVEfmt ", 8);
    v = 16;
    memcpy(hdr + 16, &v, 4);
    uint16_t w = 1;
    memcpy(hdr + 20, &w, 2);
    memcpy(hdr + 22, &w, 2);
    memcpy(hdr + 24, &rate, 4);
    memcpy(hdr + 28, &byte_rate, 4);
    w = 2;
    memcpy(hdr + 32, &w, 2);
    w = 16;
    memcpy(hdr + 34, &w, 2);
    memcpy(hdr + 36, "data", 4);
    memcpy(hdr + 40, &data_len, 4);

    httpd_resp_set_type(req, "audio/wav");
    httpd_resp_send_chunk(req, reinterpret_cast<const char*>(hdr), sizeof(hdr));
    const char* raw = reinterpret_cast<const char*>(buf);
    for (uint32_t off = 0; off < data_len; off += 4096) {
        uint32_t chunk = std::min<uint32_t>(4096, data_len - off);
        if (httpd_resp_send_chunk(req, raw + off, chunk) != ESP_OK) {
            break;
        }
    }
    httpd_resp_send_chunk(req, nullptr, 0);
    heap_caps_free(buf);
    return ESP_OK;
}

esp_err_t MinibotWebServer::PlayHandler(httpd_req_t* req) {
    auto* self = static_cast<MinibotWebServer*>(req->user_ctx);
    if (self == nullptr || self->ctx_ == nullptr || self->ctx_->audio == nullptr) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    std::vector<uint8_t> buf(1024);  // 放堆上，满足 -Werror=frame-larger-than=1536
    int remaining = req->content_len;
    while (remaining > 0) {
        int r = httpd_req_recv(
            req, reinterpret_cast<char*>(buf.data()), std::min<int>(remaining, buf.size()));
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return ESP_FAIL;
        }
        size_t off = 0;
        while (off < static_cast<size_t>(r)) {
            size_t w = self->ctx_->audio->StreamWritePcm(
                buf.data() + off, static_cast<size_t>(r) - off, pdMS_TO_TICKS(1000));
            if (w == 0) {
                httpd_resp_send_500(req);
                return ESP_FAIL;
            }
            off += w;
        }
        remaining -= r;
    }
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_sendstr(req, "OK");
}

esp_err_t MinibotWebServer::StreamHandler(httpd_req_t* req) {
    auto* self = static_cast<MinibotWebServer*>(req->user_ctx);
    if (self == nullptr || self->ctx_ == nullptr || self->ctx_->camera == nullptr ||
        !self->ctx_->camera->IsReady()) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    self->stream_enabled_.store(true);
    httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=" PART_BOUNDARY);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");

    char part[128];
    std::vector<uint8_t> jpg;
    jpg.reserve(24 * 1024);
    esp_err_t r = ESP_OK;
    uint32_t frame_cnt = 0;
    ESP_LOGI(TAG, "Stream start (free_int=%u)",
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    while (self->stream_enabled_.load()) {
        if (!self->ctx_->camera->CaptureJpeg(jpg) || jpg.size() < 128 ||
            jpg[0] != 0xFF || jpg[1] != 0xD8) {
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        if (!self->stream_enabled_.load()) {
            break;
        }
        int hl = snprintf(part, sizeof(part),
                          "\r\n--" PART_BOUNDARY
                          "\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                          static_cast<unsigned>(jpg.size()));
        if (hl <= 0 || hl >= static_cast<int>(sizeof(part))) {
            break;
        }
        r = httpd_resp_send_chunk(req, part, hl);
        if (r == ESP_OK) {
            const char* p = reinterpret_cast<const char*>(jpg.data());
            size_t rem = jpg.size();
            while (rem > 0 && self->stream_enabled_.load()) {
                size_t n = rem > 2048 ? 2048 : rem;
                r = httpd_resp_send_chunk(req, p, n);
                if (r != ESP_OK) {
                    break;
                }
                p += n;
                rem -= n;
                vTaskDelay(1);
            }
        }
        if (r != ESP_OK) {
            ESP_LOGW(TAG, "Stream send failed at frame #%u (err=0x%x)",
                     static_cast<unsigned>(frame_cnt), r);
            break;
        }
        frame_cnt++;
        if (frame_cnt % 10 == 0) {
            ESP_LOGI(TAG, "Stream frame #%u (%u B, free_int=%u)",
                     static_cast<unsigned>(frame_cnt), static_cast<unsigned>(jpg.size()),
                     static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (r == ESP_OK) {
        httpd_resp_send_chunk(req, nullptr, 0);
    }
    self->stream_enabled_.store(false);
    ESP_LOGI(TAG, "Stream stop after %u frames", static_cast<unsigned>(frame_cnt));
    return ESP_OK;
}
