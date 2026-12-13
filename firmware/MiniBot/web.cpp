#include "web.h"
#include "config.h"
#include "web_page.h"
#include "camera.h"
#include "motors.h"
#include "face.h"
#include "audio_out.h"
#include "mic_array.h"
#include "esp_http_server.h"

static httpd_handle_t httpMain = nullptr, httpStream = nullptr;
static volatile bool gStreamEnabled = false;

static bool qparam(httpd_req_t* req, const char* key, char* out, size_t n) {
  char q[160];
  if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) return false;
  return httpd_query_key_value(q, key, out, n) == ESP_OK;
}
static int qint(httpd_req_t* req, const char* key, int def) {
  char v[16];
  return qparam(req, key, v, sizeof(v)) ? atoi(v) : def;
}

static esp_err_t indexHandler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t cmdHandler(httpd_req_t* req) {
  char act[16] = {0}, s[24] = {0};
  qparam(req, "act", act, sizeof(act));
  gLastManualMs = millis();
  if (!strcmp(act, "drive")) {
    motorsSet(qint(req, "l", 0), qint(req, "r", 0));
    gLastDriveMs = millis();
  } else if (!strcmp(act, "stop")) {
    motorsStop();
  } else if (!strcmp(act, "turn")) {
    int d = qint(req, "deg", 90);
    faceLook(d > 0 ? 1 : -1, 0);
    motorsTurnDegrees(d);
  } else if (!strcmp(act, "emo") && qparam(req, "name", s, sizeof(s))) {
    int e = emotionFromName(s);
    if (e >= 0) faceSetEmotion((Emotion)e, 8000);
  } else if (!strcmp(act, "chirp") && qparam(req, "mood", s, sizeof(s))) {
    audioChirp(s);
  } else if (!strcmp(act, "say") && qparam(req, "clip", s, sizeof(s))) {
    audioSay(s);
  } else if (!strcmp(act, "vol")) {
    audioSetVolume(qint(req, "v", SPK_VOLUME));
  } else if (!strcmp(act, "follow")) {
    gFollowSound = qint(req, "on", 1) != 0;
  } else if (!strcmp(act, "cam")) {
    gStreamEnabled = qint(req, "on", 0) != 0;
  } else if (!strcmp(act, "res") && camReady() && qparam(req, "s", s, sizeof(s))) {
    sensor_t* cs = esp_camera_sensor_get();
    framesize_t fs = !strcmp(s, "qvga") ? FRAMESIZE_QVGA : !strcmp(s, "svga") ? FRAMESIZE_SVGA : FRAMESIZE_VGA;
    if (cs) cs->set_framesize(cs, fs);
  } else {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown act");
    return ESP_FAIL;
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_sendstr(req, "OK");
}

static esp_err_t statusHandler(httpd_req_t* req) {
  String j;
  j.reserve(600);
  j += "{\"batEn\":"; j += (BAT_PIN >= 0) ? "true" : "false";
  j += ",\"bat\":"; j += String(batteryVoltage(), 2);
  j += ",\"batPct\":"; j += batteryPercent();
  j += ",\"lvl\":"; j += String(micLevelDb(), 1);
  j += ",\"noise\":"; j += String(micNoiseDb(), 1);
  j += ",\"ang\":"; j += String(micLastAngle(), 0);
  j += ",\"emo\":\""; j += EMOTION_NAMES[faceGetEmotion()];
  j += "\",\"es7210\":"; j += es7210Detected() ? "true" : "false";
  j += ",\"cam\":"; j += camReady() ? "true" : "false";
  j += ",\"follow\":"; j += gFollowSound ? "true" : "false";
  j += ",\"vol\":"; j += audioGetVolume();
  j += ",\"clips\":[";
  for (size_t i = 0; i < audioClipCount(); i++) {
    if (i) j += ",";
    j += "{\"n\":\""; j += audioClipName(i); j += "\",\"t\":\""; j += audioClipTitle(i); j += "\"}";
  }
  j += "]}";
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, j.c_str(), j.length());
}

static esp_err_t captureHandler(httpd_req_t* req) {
  if (!camReady()) { httpd_resp_send_500(req); return ESP_FAIL; }
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) { httpd_resp_send_500(req); return ESP_FAIL; }
  httpd_resp_set_type(req, "image/jpeg");
  esp_err_t r = httpd_resp_send(req, (const char*)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return r;
}

// 录几秒声音，返回 WAV（测试麦克风用）
static esp_err_t wavHandler(httpd_req_t* req) {
  int sec = constrain(qint(req, "sec", 3), 1, 10);
  uint32_t n = 16000 * sec;
  int16_t* buf = (int16_t*)ps_malloc(n * 2);
  if (!buf) { httpd_resp_send_500(req); return ESP_FAIL; }
  faceSetEmotion(EMO_LISTEN, sec * 1000 + 500);
  if (!micRecord(buf, n, sec * 1000 + 2000)) { free(buf); httpd_resp_send_500(req); return ESP_FAIL; }
  uint8_t h[44];
  uint32_t dataLen = n * 2, rate = 16000, br = 32000;
  memcpy(h, "RIFF", 4); uint32_t v = 36 + dataLen; memcpy(h + 4, &v, 4);
  memcpy(h + 8, "WAVEfmt ", 8); v = 16; memcpy(h + 16, &v, 4);
  uint16_t w = 1; memcpy(h + 20, &w, 2); memcpy(h + 22, &w, 2);
  memcpy(h + 24, &rate, 4); memcpy(h + 28, &br, 4);
  w = 2; memcpy(h + 32, &w, 2); w = 16; memcpy(h + 34, &w, 2);
  memcpy(h + 36, "data", 4); memcpy(h + 40, &dataLen, 4);
  httpd_resp_set_type(req, "audio/wav");
  httpd_resp_send_chunk(req, (const char*)h, 44);
  for (uint32_t off = 0; off < dataLen; off += 4096)
    httpd_resp_send_chunk(req, (const char*)buf + off, min<uint32_t>(4096, dataLen - off));
  httpd_resp_send_chunk(req, nullptr, 0);
  free(buf);
  return ESP_OK;
}

// POST /play ：上传 16kHz/16bit/单声道 原始 PCM，机器人直接播放（给以后接 AI 对话用）
static esp_err_t playHandler(httpd_req_t* req) {
  uint8_t buf[1024];
  int remaining = req->content_len;
  while (remaining > 0) {
    int r = httpd_req_recv(req, (char*)buf, min(remaining, (int)sizeof(buf)));
    if (r <= 0) { if (r == HTTPD_SOCK_ERR_TIMEOUT) continue; return ESP_FAIL; }
    size_t off = 0;
    while (off < (size_t)r) {
      size_t w = audioStreamWrite(buf + off, r - off, pdMS_TO_TICKS(1000));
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

#define PART_BOUNDARY "123456789000000000000987654321"
static esp_err_t streamHandler(httpd_req_t* req) {
  if (!camReady()) { httpd_resp_send_500(req); return ESP_FAIL; }
  gStreamEnabled = true;
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=" PART_BOUNDARY);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
  char part[128];
  esp_err_t r = ESP_OK;
  while (gStreamEnabled) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) { delay(10); continue; }
    if (!gStreamEnabled) { esp_camera_fb_return(fb); break; }
    int hl = snprintf(part, sizeof(part), "\r\n--" PART_BOUNDARY "\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)fb->len);
    if (hl <= 0 || hl >= (int)sizeof(part)) { esp_camera_fb_return(fb); break; }
    r = httpd_resp_send_chunk(req, part, hl);
    if (r == ESP_OK) r = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    if (r != ESP_OK) break;
  }
  if (r == ESP_OK) httpd_resp_send_chunk(req, nullptr, 0);
  gStreamEnabled = false;
  return ESP_OK;
}

bool webBegin() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = 80;
  cfg.ctrl_port = 32768;
  cfg.max_uri_handlers = 12;
  cfg.stack_size = 8192;
  cfg.lru_purge_enable = true;
  if (httpd_start(&httpMain, &cfg) != ESP_OK) return false;
  httpd_uri_t uris[] = {
    {.uri = "/",          .method = HTTP_GET,  .handler = indexHandler,   .user_ctx = nullptr},
    {.uri = "/cmd",       .method = HTTP_GET,  .handler = cmdHandler,     .user_ctx = nullptr},
    {.uri = "/status",    .method = HTTP_GET,  .handler = statusHandler,  .user_ctx = nullptr},
    {.uri = "/capture",   .method = HTTP_GET,  .handler = captureHandler, .user_ctx = nullptr},
    {.uri = "/audio.wav", .method = HTTP_GET,  .handler = wavHandler,     .user_ctx = nullptr},
    {.uri = "/play",      .method = HTTP_POST, .handler = playHandler,    .user_ctx = nullptr},
  };
  for (auto& u : uris) httpd_register_uri_handler(httpMain, &u);

  httpd_config_t scfg = HTTPD_DEFAULT_CONFIG();
  scfg.server_port = 81;
  scfg.ctrl_port = 32769;
  scfg.stack_size = 6144;
  scfg.lru_purge_enable = true;
  if (httpd_start(&httpStream, &scfg) == ESP_OK) {
    httpd_uri_t s = {.uri = "/stream", .method = HTTP_GET, .handler = streamHandler, .user_ctx = nullptr};
    httpd_register_uri_handler(httpStream, &s);
  }
  return true;
}
