#ifndef MINIBOT_EYE_DISPLAY_H_
#define MINIBOT_EYE_DISPLAY_H_

#include "config.h"
#include "display/lvgl_display/lvgl_display.h"

#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstdint>
#include <string>

enum MinibotEmotion : uint8_t {
    kEmoNeutral = 0,
    kEmoHappy,
    kEmoSad,
    kEmoAngry,
    kEmoSurprised,
    kEmoSleepy,
    kEmoLove,
    kEmoListen,  // 侧耳倾听（眯眼 + 右侧声波动画）
    kEmoDizzy,
    kEmoCount
};

// 128x64 单色 OLED 30fps 丝滑动画眼 + 小智 UTF-8 中文字幕/激活码融合显示驱动：
// - 背景层：完整复刻原 MiniBot face.cpp 的双圆角动画眼（自动眨眼、随机张望、看向声源、9 种情绪像素动画）
// - 叠加层：基于 LVGL + DynamicGlyphCache，在对话、配网、激活码或临时提示时自动在底部滚动显示中文/IP
class MinibotEyeDisplay : public LvglDisplay {
public:
    MinibotEyeDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                      int width, int height, bool mirror_x, bool mirror_y);
    ~MinibotEyeDisplay() override;

    // 小智 Display 接口重写
    void SetupUI() override;
    void SetStatus(const char* status) override;
    void ShowNotification(const char* notification, int duration_ms = 3000) override;
    void ShowNotification(const std::string& notification, int duration_ms = 3000) override;
    bool SetEmotion(const char* emotion) override;
    void SetChatMessage(const char* role, const char* content) override;
    void RemoveChatMessage(const char* role, const char* content) override;
    void ClearChatMessages() override;
    void SetTheme(Theme* theme) override;
    void UpdateStatusBar(bool update_all = false) override;
    bool IsMonochrome() const override { return true; }
    void SetPowerSaveMode(bool on) override;

    // MiniBot 原生动画眼控制接口（任意线程安全调用）
    void SetMinibotEmotion(MinibotEmotion emo, uint32_t hold_ms = 0);
    MinibotEmotion GetMinibotEmotion() const { return static_cast<MinibotEmotion>(emo_.load()); }
    void Look(float x, float y, uint32_t hold_ms = 2500);  // x, y ∈ [-1, 1], x 正 = 屏幕右
    void ShowText(const char* txt, uint32_t hold_ms = 2000);

    static int EmotionFromName(const char* name);
    static const char* EmotionName(MinibotEmotion emo);

protected:
    bool Lock(int timeout_ms = 0) override;
    void Unlock() override;

private:
    static void AnimTimerCb(lv_timer_t* timer);
    void OnAnimTick();
    void RefreshOverlayLocked();

    // 1-bit 等效单色光栅化原语（L8 缓冲：0xFF=灭/黑底，0x00=亮/白点）
    void ClearCanvas();
    void SetPixel(int x, int y, bool lit);
    void FillBox(int x0, int y0, int w, int h, bool lit);
    void FillRBox(int x0, int y0, int w, int h, int r, bool lit);
    void FillDisc(int cx, int cy, int r, bool lit);
    void DrawCircleQuadrants(int cx, int cy, int r, uint8_t quad_mask, bool lit);
    void FillEllipse(int cx, int cy, int rx, int ry, bool lit);
    void FillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool lit);
    void DrawLine(int x0, int y0, int x1, int y1, bool lit);
    void DrawHeart(int cx, int cy, int s);
    void DrawTinyZ(int x, int y, bool big);
    void DrawEye(int cx, int cy, float blink, bool left_eye, MinibotEmotion e, int64_t t_ms);

    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;

    uint8_t* eye_buf_ = nullptr;
    lv_image_dsc_t eye_img_dsc_ = {};
    lv_obj_t* eye_img_obj_ = nullptr;
    lv_obj_t* overlay_bar_ = nullptr;
    lv_obj_t* overlay_label_ = nullptr;
    lv_timer_t* anim_timer_ = nullptr;

    std::atomic<uint8_t> emo_{kEmoNeutral};
    std::atomic<int64_t> emo_until_ms_{0};
    std::atomic<float> look_tx_{0.0f};
    std::atomic<float> look_ty_{0.0f};
    std::atomic<int64_t> look_ext_until_ms_{0};

    float look_x_ = 0.0f;
    float look_y_ = 0.0f;
    float blink_ = 1.0f;
    int blink_phase_ = 0;
    int64_t next_blink_ms_ = 0;
    int64_t next_saccade_ms_ = 0;

    std::string status_text_;
    std::string chat_text_;
    std::string notif_text_;
    int64_t notif_until_ms_ = 0;
    std::string shown_overlay_;
    bool overlay_expanded_ = false;
};

#endif  // MINIBOT_EYE_DISPLAY_H_
