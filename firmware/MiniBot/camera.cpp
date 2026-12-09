#include "camera.h"
#include "config.h"
#include <Wire.h>

static bool ready = false;
bool camReady() { return ready; }

static void camSccbDiag() {
  pinMode(CAM_PIN_SIOD, INPUT_PULLUP);
  pinMode(CAM_PIN_SIOC, INPUT_PULLUP);
  delay(2);
  Serial.printf("[CAM] SCCB 空闲电平: SDA(GPIO%d)=%d SCL(GPIO%d)=%d\n",
                CAM_PIN_SIOD, digitalRead(CAM_PIN_SIOD),
                CAM_PIN_SIOC, digitalRead(CAM_PIN_SIOC));

  Wire1.begin(CAM_PIN_SIOD, CAM_PIN_SIOC, 20000);  // 20kHz 低速扫描，排除长杜邦线/弱上拉影响
  Serial.print("[CAM] SCCB 扫描(20kHz):");
  for (uint8_t a = 1; a < 127; a++) {
    Wire1.beginTransmission(a);
    if (Wire1.endTransmission(true) == 0) {
      Serial.printf(" 0x%02X", a);
      Wire1.beginTransmission(a); Wire1.write(0x0A); Wire1.endTransmission(true);
      uint8_t pid = (Wire1.requestFrom(a, (uint8_t)1) == 1) ? Wire1.read() : 0xFF;
      Wire1.beginTransmission(a); Wire1.write(0x0B); Wire1.endTransmission(true);
      uint8_t ver = (Wire1.requestFrom(a, (uint8_t)1) == 1) ? Wire1.read() : 0xFF;
      Serial.printf("(PID=0x%02X,VER=0x%02X)", pid, ver);
    }
  }
  Serial.println();
  Wire1.end();
}

bool camBegin() {
#if CAM_ENABLE
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;   // 电机用了 4~7 通道，这里用 0
  c.ledc_timer   = LEDC_TIMER_0;
  c.pin_d0 = CAM_PIN_D0; c.pin_d1 = CAM_PIN_D1; c.pin_d2 = CAM_PIN_D2; c.pin_d3 = CAM_PIN_D3;
  c.pin_d4 = CAM_PIN_D4; c.pin_d5 = CAM_PIN_D5; c.pin_d6 = CAM_PIN_D6; c.pin_d7 = CAM_PIN_D7;
  c.pin_xclk = CAM_PIN_XCLK;
  c.pin_pclk = CAM_PIN_PCLK;
  c.pin_vsync = CAM_PIN_VSYNC;
  c.pin_href = CAM_PIN_HREF;
  c.pin_sccb_sda = CAM_PIN_SIOD;
  c.pin_sccb_scl = CAM_PIN_SIOC;
  c.sccb_i2c_port = 1;               // I2C0 已被 Wire(OLED/ES7210) 占用，摄像头必须用 I2C1
  c.pin_pwdn = CAM_PIN_PWDN;
  c.pin_reset = CAM_PIN_RESET;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_VGA;      // 640x480，可在网页里调
  c.jpeg_quality = 12;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (!psramFound()) {
    c.frame_size = FRAMESIZE_QVGA;
    c.fb_count = 1;
    c.fb_location = CAMERA_FB_IN_DRAM;
  }
  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("[CAM] init failed 0x%x\n", err);
    camSccbDiag();
    return false;
  }
  sensor_t* s = esp_camera_sensor_get();
  if (s) {
    s->set_vflip(s, 1);      // 画面倒了就把这两行的 1/0 改一下
    s->set_hmirror(s, 0);
  }
  ready = true;
  return true;
#else
  return false;
#endif
}
