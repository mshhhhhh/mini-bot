#include "minibot_eye_display.h"

#include "application.h"
#include "display/lvgl_display/lvgl_font.h"
#include "display/lvgl_display/lvgl_theme.h"
#include "settings.h"

#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <esp_random.h>
#include <esp_timer.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <strings.h>

#define TAG "MinibotEyes"

LV_FONT_DECLARE(BUILTIN_TEXT_FONT);
LV_FONT_DECLARE(BUILTIN_ICON_FONT);

namespace {

constexpr uint8_t kPixelOff = 0xFF;  // esp_lvgl_port 单色主题下白色(0xFF)对应 OLED 像素熄灭
constexpr uint8_t kPixelOn = 0x00;   // 黑色(0x00)对应 OLED 像素点亮

constexpr uint8_t kQuadUR = 0x01;
constexpr uint8_t kQuadUL = 0x02;
constexpr uint8_t kQuadLL = 0x04;
constexpr uint8_t kQuadLR = 0x08;
constexpr uint8_t kQuadAll = 0x0F;

const char* const kEmotionNames[kEmoCount] = {
    "neutral", "happy", "sad", "angry", "surprised", "sleepy", "love", "listen", "dizzy"
};

int64_t NowMs() {
    return esp_timer_get_time() / 1000;
}

int RandRange(int lo, int hi_inclusive) {
    if (hi_inclusive <= lo) {
        return lo;
    }
    uint32_t span = static_cast<uint32_t>(hi_inclusive - lo + 1);
    return lo + static_cast<int>(esp_random() % span);
}

// 将小智云端下发的 21 种标准情绪词 + MiniBot 原生 9 种情绪词统一映射到动画眼枚举
int MapAnyEmotionName(const char* name) {
    if (name == nullptr || name[0] == '\0') {
        return -1;
    }
    for (int i = 0; i < kEmoCount; i++) {
        if (strcasecmp(name, kEmotionNames[i]) == 0) {
            return i;
        }
    }
    if (strcasecmp(name, "laughing") == 0 || strcasecmp(name, "funny") == 0 ||
        strcasecmp(name, "delicious") == 0 || strcasecmp(name, "confident") == 0 ||
        strcasecmp(name, "silly") == 0 || strcasecmp(name, "cool") == 0 ||
        strcasecmp(name, "relaxed") == 0) {
        return kEmoHappy;
    }
    if (strcasecmp(name, "crying") == 0) {
        return kEmoSad;
    }
    if (strcasecmp(name, "shocked") == 0 || strcasecmp(name, "warning") == 0) {
        return kEmoSurprised;
    }
    if (strcasecmp(name, "loving") == 0 || strcasecmp(name, "kissy") == 0 ||
        strcasecmp(name, "winking") == 0) {
        return kEmoLove;
    }
    if (strcasecmp(name, "confused") == 0 || strcasecmp(name, "embarrassed") == 0 ||
        strcasecmp(name, "cancel") == 0) {
        return kEmoDizzy;
    }
    if (strcasecmp(name, "thinking") == 0) {
        return kEmoListen;
    }
    return kEmoNeutral;
}

}  // namespace

int MinibotEyeDisplay::EmotionFromName(const char* name) {
    if (name == nullptr) {
        return -1;
    }
    for (int i = 0; i < kEmoCount; i++) {
        if (strcasecmp(name, kEmotionNames[i]) == 0) {
            return i;
        }
    }
    return -1;
}

const char* MinibotEyeDisplay::EmotionName(MinibotEmotion emo) {
    int idx = static_cast<int>(emo);
    return (idx >= 0 && idx < kEmoCount) ? kEmotionNames[idx] : "neutral";
}

MinibotEyeDisplay::MinibotEyeDisplay(esp_lcd_panel_io_handle_t panel_io,
                                     esp_lcd_panel_handle_t panel,
                                     int width, int height,
                                     bool mirror_x, bool mirror_y)
    : panel_io_(panel_io), panel_(panel) {
    width_ = width;
    height_ = height;

    auto text_font = std::make_shared<LvglBuiltInFont>(&BUILTIN_TEXT_FONT);
    auto icon_font = std::make_shared<LvglBuiltInFont>(&BUILTIN_ICON_FONT);

    auto dark_theme = new LvglTheme("dark");
    dark_theme->set_text_font(text_font);
    dark_theme->set_icon_font(icon_font);

    auto& theme_manager = LvglThemeManager::GetInstance();
    theme_manager.RegisterTheme("dark", dark_theme);
    current_theme_ = dark_theme;

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 1;
    port_cfg.task_stack = 6144;
#if CONFIG_SOC_CPU_CORES_NUM > 1
    port_cfg.task_affinity = 1;
#endif
    lvgl_port_init(&port_cfg);

    const lvgl_port_display_cfg_t display_cfg = {
        .io_handle = panel_io_,
        .panel_handle = panel_,
        .control_handle = nullptr,
        .buffer_size = static_cast<uint32_t>(width_ * height_),
        .double_buffer = false,
        .trans_size = 0,
        .hres = static_cast<uint32_t>(width_),
        .vres = static_cast<uint32_t>(height_),
        .monochrome = true,
        .rotation = {
            .swap_xy = false,
            .mirror_x = mirror_x,
            .mirror_y = mirror_y,
        },
        .flags = {
            .buff_dma = 1,
            .buff_spiram = 0,
            .sw_rotate = 0,
            .full_refresh = 0,
            .direct_mode = 0,
        },
    };

    display_ = lvgl_port_add_disp(&display_cfg);
    if (display_ == nullptr) {
        ESP_LOGE(TAG, "Failed to add OLED display to lvgl_port");
        return;
    }

    size_t buf_sz = static_cast<size_t>(width_ * height_);
    eye_buf_ = static_cast<uint8_t*>(heap_caps_malloc(buf_sz, MALLOC_CAP_8BIT));
    if (eye_buf_ != nullptr) {
        memset(eye_buf_, kPixelOff, buf_sz);
        eye_img_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
        eye_img_dsc_.header.cf = LV_COLOR_FORMAT_L8;
        eye_img_dsc_.header.flags = 0;
        eye_img_dsc_.header.w = width_;
        eye_img_dsc_.header.h = height_;
        eye_img_dsc_.header.stride = width_;
        eye_img_dsc_.data_size = buf_sz;
        eye_img_dsc_.data = eye_buf_;
    }

    next_blink_ms_ = NowMs() + 2000;
    next_saccade_ms_ = NowMs() + 1500;
}

MinibotEyeDisplay::~MinibotEyeDisplay() {
    if (anim_timer_ != nullptr) {
        lv_timer_delete(anim_timer_);
        anim_timer_ = nullptr;
    }
    if (overlay_bar_ != nullptr) {
        lv_obj_del(overlay_bar_);
        overlay_bar_ = nullptr;
    }
    if (eye_img_obj_ != nullptr) {
        lv_obj_del(eye_img_obj_);
        eye_img_obj_ = nullptr;
    }
    if (panel_ != nullptr) {
        esp_lcd_panel_del(panel_);
    }
    if (panel_io_ != nullptr) {
        esp_lcd_panel_io_del(panel_io_);
    }
    lvgl_port_deinit();
    if (eye_buf_ != nullptr) {
        heap_caps_free(eye_buf_);
        eye_buf_ = nullptr;
    }
}

bool MinibotEyeDisplay::Lock(int timeout_ms) {
    return lvgl_port_lock(timeout_ms);
}

void MinibotEyeDisplay::Unlock() {
    lvgl_port_unlock();
}

void MinibotEyeDisplay::SetupUI() {
    if (setup_ui_called_) {
        return;
    }
    Display::SetupUI();

    DisplayLockGuard lock(this);
    auto lvgl_theme = static_cast<LvglTheme*>(current_theme_);
    auto text_font = lvgl_theme->text_font()->font();

    auto screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(screen, text_font, 0);
    lv_obj_set_style_text_color(screen, lv_color_black(), 0);
    lv_obj_set_scrollbar_mode(screen, LV_SCROLLBAR_MODE_OFF);

    if (eye_buf_ != nullptr) {
        eye_img_obj_ = lv_image_create(screen);
        lv_image_set_src(eye_img_obj_, &eye_img_dsc_);
        lv_obj_set_pos(eye_img_obj_, 0, 0);
        lv_obj_set_size(eye_img_obj_, width_, height_);
    }

    // 底部中文字幕 / 配网 / 6位激活码 / IP 提示叠加栏
    overlay_bar_ = lv_obj_create(screen);
    lv_obj_set_size(overlay_bar_, width_, 16);
    lv_obj_align(overlay_bar_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_radius(overlay_bar_, 0, 0);
    lv_obj_set_style_border_width(overlay_bar_, 0, 0);
    lv_obj_set_style_pad_all(overlay_bar_, 0, 0);
    lv_obj_set_style_bg_color(overlay_bar_, lv_color_white(), 0);  // 黑底遮罩防止眼睛笔画穿透文字
    lv_obj_set_style_bg_opa(overlay_bar_, LV_OPA_COVER, 0);
    lv_obj_set_scrollbar_mode(overlay_bar_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(overlay_bar_, LV_OBJ_FLAG_HIDDEN);

    overlay_label_ = lv_label_create(overlay_bar_);
    lv_obj_set_width(overlay_label_, width_ - 4);
    lv_label_set_long_mode(overlay_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(overlay_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(overlay_label_, lv_color_black(), 0);  // OLED 点亮像素
    lv_label_set_text(overlay_label_, "");
    lv_obj_center(overlay_label_);

    anim_timer_ = lv_timer_create(AnimTimerCb, 33, this);  // 30 FPS 丝滑刷新
    OnAnimTick();
}

void MinibotEyeDisplay::AnimTimerCb(lv_timer_t* timer) {
    auto* self = static_cast<MinibotEyeDisplay*>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        self->OnAnimTick();
    }
}

void MinibotEyeDisplay::SetMinibotEmotion(MinibotEmotion emo, uint32_t hold_ms) {
    emo_.store(static_cast<uint8_t>(emo));
    emo_until_ms_.store(hold_ms > 0 ? (NowMs() + hold_ms) : 0);
}

void MinibotEyeDisplay::Look(float x, float y, uint32_t hold_ms) {
    look_tx_.store(std::clamp(x, -1.0f, 1.0f));
    look_ty_.store(std::clamp(y, -1.0f, 1.0f));
    look_ext_until_ms_.store(NowMs() + hold_ms);
}

void MinibotEyeDisplay::ShowText(const char* txt, uint32_t hold_ms) {
    ShowNotification(txt != nullptr ? txt : "", static_cast<int>(hold_ms));
}

void MinibotEyeDisplay::SetStatus(const char* status) {
    DisplayLockGuard lock(this);
    status_text_ = (status != nullptr) ? status : "";
    RefreshOverlayLocked();
}

void MinibotEyeDisplay::ShowNotification(const std::string& notification, int duration_ms) {
    ShowNotification(notification.c_str(), duration_ms);
}

void MinibotEyeDisplay::ShowNotification(const char* notification, int duration_ms) {
    DisplayLockGuard lock(this);
    notif_text_ = (notification != nullptr) ? notification : "";
    notif_until_ms_ = notif_text_.empty() ? 0 : (NowMs() + duration_ms);
    RefreshOverlayLocked();
}

bool MinibotEyeDisplay::SetEmotion(const char* emotion) {
    int mapped = MapAnyEmotionName(emotion);
    if (mapped < 0) {
        return false;
    }
    SetMinibotEmotion(static_cast<MinibotEmotion>(mapped), 0);
    return true;
}

void MinibotEyeDisplay::SetChatMessage(const char* role, const char* content) {
    (void)role;
    DisplayLockGuard lock(this);
    chat_text_ = (content != nullptr) ? content : "";
    std::replace(chat_text_.begin(), chat_text_.end(), '\n', ' ');
    RefreshOverlayLocked();
}

void MinibotEyeDisplay::RemoveChatMessage(const char* role, const char* content) {
    (void)role;
    if (content == nullptr) {
        return;
    }
    DisplayLockGuard lock(this);
    std::string target = content;
    std::replace(target.begin(), target.end(), '\n', ' ');
    if (chat_text_ == target) {
        chat_text_.clear();
        RefreshOverlayLocked();
    }
}

void MinibotEyeDisplay::ClearChatMessages() {
    DisplayLockGuard lock(this);
    chat_text_.clear();
    RefreshOverlayLocked();
}

void MinibotEyeDisplay::SetTheme(Theme* theme) {
    DisplayLockGuard lock(this);
    current_theme_ = theme;
    auto lvgl_theme = static_cast<LvglTheme*>(theme);
    if (lvgl_theme != nullptr && lvgl_theme->text_font() != nullptr) {
        auto screen = lv_screen_active();
        if (screen != nullptr) {
            lv_obj_set_style_text_font(screen, lvgl_theme->text_font()->font(), 0);
        }
        if (overlay_label_ != nullptr) {
            lv_obj_set_style_text_font(overlay_label_, lvgl_theme->text_font()->font(), 0);
        }
    }
}

void MinibotEyeDisplay::UpdateStatusBar(bool update_all) {
    (void)update_all;
    // 动画眼模式下不显示顶部杂乱图标栏，把整块 128x64 留给大眼睛与底部滚动提示
}

void MinibotEyeDisplay::SetPowerSaveMode(bool on) {
    if (panel_ != nullptr) {
        static constexpr char kPowerSaveDisplayOffKey[] = "ps_display_off";
        Settings settings("wifi", false);
        if (settings.GetBool(kPowerSaveDisplayOffKey, false)) {
            esp_lcd_panel_disp_on_off(panel_, !on);
        }
    }
    LvglDisplay::SetPowerSaveMode(on);
}

void MinibotEyeDisplay::RefreshOverlayLocked() {
    if (overlay_bar_ == nullptr || overlay_label_ == nullptr) {
        return;
    }
    int64_t now = NowMs();
    if (notif_until_ms_ > 0 && now >= notif_until_ms_) {
        notif_until_ms_ = 0;
        notif_text_.clear();
    }

    auto state = Application::GetInstance().GetDeviceState();
    bool important_mode = (state == kDeviceStateWifiConfiguring ||
                           state == kDeviceStateActivating ||
                           state == kDeviceStateUpgrading);

    const std::string* chosen = nullptr;
    if (!notif_text_.empty()) {
        chosen = &notif_text_;
    } else if (!chat_text_.empty()) {
        chosen = &chat_text_;
    } else if (important_mode && !status_text_.empty()) {
        chosen = &status_text_;
    }

    if (chosen == nullptr || chosen->empty()) {
        if (!shown_overlay_.empty()) {
            shown_overlay_.clear();
            lv_label_set_text(overlay_label_, "");
            lv_obj_add_flag(overlay_bar_, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    // 配网/激活码界面适当加高底部字幕区，确保 6 位验证码与配网提示清晰易读
    int bar_h = important_mode ? 20 : 15;
    if (overlay_expanded_ != important_mode) {
        overlay_expanded_ = important_mode;
        lv_obj_set_size(overlay_bar_, width_, bar_h);
        lv_obj_align(overlay_bar_, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_center(overlay_label_);
    }

    if (shown_overlay_ != *chosen) {
        shown_overlay_ = *chosen;
        lv_label_set_text(overlay_label_, shown_overlay_.c_str());
    }
    lv_obj_remove_flag(overlay_bar_, LV_OBJ_FLAG_HIDDEN);
}

// ====================== 光栅化绘图原语 ======================

void MinibotEyeDisplay::ClearCanvas() {
    if (eye_buf_ != nullptr) {
        memset(eye_buf_, kPixelOff, static_cast<size_t>(width_ * height_));
    }
}

void MinibotEyeDisplay::SetPixel(int x, int y, bool lit) {
    if (eye_buf_ == nullptr || x < 0 || x >= width_ || y < 0 || y >= height_) {
        return;
    }
    eye_buf_[y * width_ + x] = lit ? kPixelOn : kPixelOff;
}

void MinibotEyeDisplay::FillBox(int x0, int y0, int w, int h, bool lit) {
    if (eye_buf_ == nullptr || w <= 0 || h <= 0) {
        return;
    }
    int x1 = std::min(width_, x0 + w);
    int y1 = std::min(height_, y0 + h);
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    uint8_t val = lit ? kPixelOn : kPixelOff;
    for (int y = y0; y < y1; y++) {
        memset(eye_buf_ + y * width_ + x0, val, static_cast<size_t>(x1 - x0));
    }
}

void MinibotEyeDisplay::FillDisc(int cx, int cy, int r, bool lit) {
    if (r <= 0) {
        SetPixel(cx, cy, lit);
        return;
    }
    int r2 = r * r;
    for (int dy = -r; dy <= r; dy++) {
        int dx = static_cast<int>(sqrtf(static_cast<float>(r2 - dy * dy)));
        FillBox(cx - dx, cy + dy, 2 * dx + 1, 1, lit);
    }
}

void MinibotEyeDisplay::FillRBox(int x0, int y0, int w, int h, int r, bool lit) {
    if (w <= 0 || h <= 0) {
        return;
    }
    r = std::clamp(r, 0, std::min(w, h) / 2);
    if (r == 0) {
        FillBox(x0, y0, w, h, lit);
        return;
    }
    FillBox(x0 + r, y0, w - 2 * r, h, lit);
    FillBox(x0, y0 + r, r, h - 2 * r, lit);
    FillBox(x0 + w - r, y0 + r, r, h - 2 * r, lit);

    int r2 = r * r;
    int tlx = x0 + r, tly = y0 + r;
    int trx = x0 + w - 1 - r, try_ = y0 + r;
    int blx = x0 + r, bly = y0 + h - 1 - r;
    int brx = x0 + w - 1 - r, bry = y0 + h - 1 - r;
    for (int dy = 0; dy <= r; dy++) {
        int dx = static_cast<int>(sqrtf(static_cast<float>(r2 - dy * dy)));
        FillBox(tlx - dx, tly - dy, dx + 1, 1, lit);
        FillBox(trx, try_ - dy, dx + 1, 1, lit);
        FillBox(blx - dx, bly + dy, dx + 1, 1, lit);
        FillBox(brx, bry + dy, dx + 1, 1, lit);
    }
}

void MinibotEyeDisplay::DrawCircleQuadrants(int cx, int cy, int r, uint8_t quad_mask, bool lit) {
    int x = r, y = 0;
    int err = 1 - x;
    while (x >= y) {
        if (quad_mask & kQuadUR) {
            SetPixel(cx + x, cy - y, lit);
            SetPixel(cx + y, cy - x, lit);
        }
        if (quad_mask & kQuadUL) {
            SetPixel(cx - x, cy - y, lit);
            SetPixel(cx - y, cy - x, lit);
        }
        if (quad_mask & kQuadLL) {
            SetPixel(cx - x, cy + y, lit);
            SetPixel(cx - y, cy + x, lit);
        }
        if (quad_mask & kQuadLR) {
            SetPixel(cx + x, cy + y, lit);
            SetPixel(cx + y, cy + x, lit);
        }
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x + 1);
        }
    }
}

void MinibotEyeDisplay::FillEllipse(int cx, int cy, int rx, int ry, bool lit) {
    if (rx <= 0 || ry <= 0) {
        return;
    }
    float inv_ry2 = 1.0f / static_cast<float>(ry * ry);
    for (int dy = -ry; dy <= ry; dy++) {
        float t = 1.0f - static_cast<float>(dy * dy) * inv_ry2;
        if (t < 0.0f) continue;
        int dx = static_cast<int>(static_cast<float>(rx) * sqrtf(t));
        FillBox(cx - dx, cy + dy, 2 * dx + 1, 1, lit);
    }
}

void MinibotEyeDisplay::FillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool lit) {
    if (y0 > y1) { std::swap(x0, x1); std::swap(y0, y1); }
    if (y0 > y2) { std::swap(x0, x2); std::swap(y0, y2); }
    if (y1 > y2) { std::swap(x1, x2); std::swap(y1, y2); }
    if (y0 == y2) {
        int min_x = std::min({x0, x1, x2});
        int max_x = std::max({x0, x1, x2});
        FillBox(min_x, y0, max_x - min_x + 1, 1, lit);
        return;
    }
    int total_h = y2 - y0;
    for (int i = 0; i <= total_h; i++) {
        bool second_half = (i > y1 - y0) || (y1 == y0);
        int seg_h = second_half ? (y2 - y1) : (y1 - y0);
        if (seg_h == 0) continue;
        float alpha = static_cast<float>(i) / static_cast<float>(total_h);
        float beta = static_cast<float>(i - (second_half ? (y1 - y0) : 0)) / static_cast<float>(seg_h);
        int ax = x0 + static_cast<int>((x2 - x0) * alpha);
        int bx = second_half ? (x1 + static_cast<int>((x2 - x1) * beta))
                             : (x0 + static_cast<int>((x1 - x0) * beta));
        if (ax > bx) std::swap(ax, bx);
        FillBox(ax, y0 + i, bx - ax + 1, 1, lit);
    }
}

void MinibotEyeDisplay::DrawLine(int x0, int y0, int x1, int y1, bool lit) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        SetPixel(x0, y0, lit);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void MinibotEyeDisplay::DrawHeart(int cx, int cy, int s) {
    FillDisc(cx - s / 2, cy - s / 4, s / 2 + 1, true);
    FillDisc(cx + s / 2, cy - s / 4, s / 2 + 1, true);
    FillTriangle(cx - s - 1, cy - s / 8, cx + s + 1, cy - s / 8, cx, cy + s, true);
}

void MinibotEyeDisplay::DrawTinyZ(int x, int y, bool big) {
    int w = big ? 6 : 4;
    int h = big ? 7 : 5;
    DrawLine(x, y, x + w, y, true);
    DrawLine(x + w, y, x, y + h, true);
    DrawLine(x, y + h, x + w, y + h, true);
}

void MinibotEyeDisplay::DrawEye(int cx, int cy, float blink, bool left_eye, MinibotEmotion e, int64_t t_ms) {
    int w = 34, h = 36, r = 9;
    if (e == kEmoSurprised) { w = 40; h = 40; r = 19; }
    if (e == kEmoListen)    { h = 26; }
    if (e == kEmoSleepy)    { h = 8; r = 3; }

    if (e == kEmoLove) {
        float beat = 1.0f + 0.12f * sinf(static_cast<float>(t_ms) * 0.012f);
        DrawHeart(cx, cy, static_cast<int>(15.0f * beat));
        return;
    }
    if (e == kEmoDizzy) {
        for (int rr = 4; rr <= 16; rr += 6) {
            DrawCircleQuadrants(cx, cy, rr, kQuadAll, true);
        }
        int a = static_cast<int>((t_ms / 60) % 4);
        DrawLine(cx, cy,
                 cx + (a == 0 ? 16 : a == 2 ? -16 : 0),
                 cy + (a == 1 ? 16 : a == 3 ? -16 : 0), true);
        return;
    }

    int hh = std::max(2, static_cast<int>(h * blink));
    int x0 = cx - w / 2, y0 = cy - hh / 2;
    int rr = std::min(r, (hh / 2 - 1 > 0) ? (hh / 2 - 1) : 0);
    FillRBox(x0, y0, w, hh, rr, true);
    if (blink < 0.3f) {
        return;
    }

    // 用“熄灭色”切出弯弯笑眼、悲伤/生气眼皮和惊讶瞳孔
    switch (e) {
        case kEmoHappy:
            FillEllipse(cx, y0 + hh + 4, w / 2 + 4, hh / 2 + 2, false);
            break;
        case kEmoSad:
            if (left_eye) {
                FillTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 - 1, y0 + hh / 2, false);
            } else {
                FillTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 + w + 1, y0 + hh / 2, false);
            }
            break;
        case kEmoAngry:
            if (left_eye) {
                FillTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 + w + 1, y0 + hh / 2 + 2, false);
            } else {
                FillTriangle(x0 - 1, y0 - 1, x0 + w + 1, y0 - 1, x0 - 1, y0 + hh / 2 + 2, false);
            }
            break;
        case kEmoSurprised:
            FillDisc(cx + static_cast<int>(look_x_ * 6.0f),
                     cy + static_cast<int>(look_y_ * 6.0f), 6, false);
            break;
        default:
            break;
    }
}

void MinibotEyeDisplay::OnAnimTick() {
    if (eye_buf_ == nullptr || eye_img_obj_ == nullptr) {
        return;
    }
    int64_t t = NowMs();
    int64_t emo_until = emo_until_ms_.load();
    if (emo_until > 0 && t >= emo_until) {
        emo_until_ms_.store(0);
        emo_.store(kEmoNeutral);
    }

    MinibotEmotion e = static_cast<MinibotEmotion>(emo_.load());
    // 小智处于聆听状态且当前为默认平静表情时，自动呈现“侧耳倾听”声波动画眼
    if (e == kEmoNeutral && Application::GetInstance().GetDeviceState() == kDeviceStateListening) {
        e = kEmoListen;
    }

    // 1. 自动眨眼曲线
    if (blink_phase_ == 0 && t >= next_blink_ms_ && e != kEmoSleepy) {
        blink_phase_ = 1;
    }
    if (blink_phase_ == 1) {
        blink_ -= 0.35f;
        if (blink_ <= 0.05f) {
            blink_ = 0.05f;
            blink_phase_ = 2;
        }
    } else if (blink_phase_ == 2) {
        blink_ += 0.25f;
        if (blink_ >= 1.0f) {
            blink_ = 1.0f;
            blink_phase_ = 0;
            next_blink_ms_ = t + RandRange(1800, 6000);
        }
    }

    // 2. 自动随机张望 + 声源视线平滑跟踪
    if (t >= look_ext_until_ms_.load() && t >= next_saccade_ms_) {
        float tx = static_cast<float>(RandRange(-100, 100)) / 100.0f * 0.8f;
        float ty = static_cast<float>(RandRange(-100, 100)) / 100.0f * 0.5f;
        if (RandRange(0, 2) == 0) {
            tx = 0.0f;
            ty = 0.0f;
        }
        look_tx_.store(tx);
        look_ty_.store(ty);
        next_saccade_ms_ = t + RandRange(1200, 4000);
    }
    look_x_ += (look_tx_.load() - look_x_) * 0.35f;
    look_y_ += (look_ty_.load() - look_y_) * 0.35f;

    // 3. 绘制双动画眼
    ClearCanvas();
    RefreshOverlayLocked();

    bool has_overlay = (overlay_bar_ != nullptr && !lv_obj_has_flag(overlay_bar_, LV_OBJ_FLAG_HIDDEN));
    int base_cy = (height_ == 32) ? 16 : (has_overlay ? 25 : 30);
    int ox = static_cast<int>(look_x_ * 12.0f);
    int oy = static_cast<int>(look_y_ * (has_overlay ? 5.0f : 8.0f));
    int bob = (e == kEmoHappy) ? static_cast<int>(2.0f * sinf(static_cast<float>(t) * 0.01f)) : 0;

    DrawEye(36 + ox, base_cy + oy + bob, blink_, true, e, t);
    DrawEye(92 + ox, base_cy + oy + bob, blink_, false, e, t);

    if (e == kEmoSleepy) {
        int k = static_cast<int>((t / 400) % 3);
        DrawTinyZ(110, 14 - k * 3, false);
        if (k > 0) {
            DrawTinyZ(117, 6 - k * 2, true);
        }
    }
    if (e == kEmoListen) {
        int k = static_cast<int>((t / 200) % 3);
        for (int i = 0; i <= k; i++) {
            DrawCircleQuadrants(64, base_cy, 6 + i * 5, kQuadUR | kQuadLR, true);
        }
    }

    lv_obj_invalidate(eye_img_obj_);
}
