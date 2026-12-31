#include "oled_display.h"
#include "assets/lang_config.h"

#include <esp_log.h>
#include <esp_err.h>
#include <esp_lvgl_port.h>
#include <algorithm>
#include <cstring>

#define TAG "OledDisplay"

LV_FONT_DECLARE(font_awesome_30_1);

OledDisplay::OledDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
    int width, int height, bool mirror_x, bool mirror_y, DisplayFonts fonts)
    : panel_io_(panel_io), panel_(panel), fonts_(fonts) {
    width_ = width;
    height_ = height;

    ESP_LOGI(TAG, "Initialize LVGL");
    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 1;
    port_cfg.timer_period_ms = 50;
    lvgl_port_init(&port_cfg);

    ESP_LOGI(TAG, "Adding LCD screen");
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
        ESP_LOGE(TAG, "Failed to add display");
        return;
    }

    if (height_ == 64) {
        SetupUI_128x64();
    } else {
        SetupUI_128x32();
    }

    // ඇස් පිල්ලම් ගැසීමේ (Blinking) ටයිමරය
    esp_timer_create_args_t blink_timer_args = {
        .callback = [](void* arg) {
            auto* self = static_cast<OledDisplay*>(arg);
            self->UpdateEyesAnimation();
        },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "eye_blink_timer",
        .skip_unhandled_events = true
    };
    esp_timer_create(&blink_timer_args, &blink_timer_);
    esp_timer_start_periodic(blink_timer_, 3500000);
}

OledDisplay::~OledDisplay() {
    if (blink_timer_ != nullptr) {
        esp_timer_stop(blink_timer_);
        esp_timer_delete(blink_timer_);
    }
    if (content_ != nullptr) lv_obj_del(content_);
    if (status_bar_ != nullptr) lv_obj_del(status_bar_);
    if (side_bar_ != nullptr) lv_obj_del(side_bar_);
    if (container_ != nullptr) lv_obj_del(container_);
    if (display_ != nullptr) lvgl_port_remove_disp(display_);
}

bool OledDisplay::Lock(int timeout_ms) {
    return lvgl_port_lock(timeout_ms);
}

void OledDisplay::Unlock() {
    lvgl_port_unlock();
}

void OledDisplay::SetChatMessage(const char* role, const char* content) {
    DisplayLockGuard lock(this);
    if (chat_message_label_ == nullptr) {
        return;
    }
    if (content == nullptr || strlen(content) == 0) {
        lv_obj_add_flag(chat_message_label_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_label_set_text(chat_message_label_, content);
    lv_obj_clear_flag(chat_message_label_, LV_OBJ_FLAG_HIDDEN);
}

void OledDisplay::SetEmotion(const char* emotion) {
    if (emotion == nullptr) return;
    current_emotion_ = emotion;

    DisplayLockGuard lock(this);
    if (left_eye_ == nullptr || right_eye_ == nullptr) return;

    if (current_emotion_ == "happy" || current_emotion_ == "laughing") {
        // සතුටු වන විට ඇස් (පළල 44, උස 18)
        lv_obj_set_size(left_eye_, 44, 18);
        lv_obj_set_size(right_eye_, 44, 18);
        lv_obj_set_style_radius(left_eye_, 10, 0);
        lv_obj_set_style_radius(right_eye_, 10, 0);
    } else if (current_emotion_ == "listening" || current_emotion_ == "surprised") {
        // අහගෙන ඉන්නා විට ලොකු ඇස් (පළල 44, උස 36)
        lv_obj_set_size(left_eye_, 44, 36);
        lv_obj_set_size(right_eye_, 44, 36);
        lv_obj_set_style_radius(left_eye_, 10, 0);
        lv_obj_set_style_radius(right_eye_, 10, 0);
    } else if (current_emotion_ == "sleepy" || current_emotion_ == "sad") {
        // නිදිමත හෝ දුක් වන විට (පළල 42, උස 10)
        lv_obj_set_size(left_eye_, 42, 10);
        lv_obj_set_size(right_eye_, 42, 10);
        lv_obj_set_style_radius(left_eye_, 5, 0);
        lv_obj_set_style_radius(right_eye_, 5, 0);
    } else {
        // පින්තූරයේ ඇති ආකාරයේ ලොකු සාමාන්‍ය (Neutral) ඇස් (පළල 42, උස 30)
        lv_obj_set_size(left_eye_, 42, 30);
        lv_obj_set_size(right_eye_, 42, 30);
        lv_obj_set_style_radius(left_eye_, 9, 0);
        lv_obj_set_style_radius(right_eye_, 9, 0);
    }
}

void OledDisplay::UpdateEyesAnimation() {
    {
        DisplayLockGuard lock(this);
        if (left_eye_ == nullptr || right_eye_ == nullptr) return;
        lv_obj_set_height(left_eye_, 4);
        lv_obj_set_height(right_eye_, 4);
    }

    vTaskDelay(pdMS_TO_TICKS(130));
    SetEmotion(current_emotion_.c_str());
}

void OledDisplay::SetTheme(const std::string& theme_name) {
}

void OledDisplay::SetupUI_128x64() {
    DisplayLockGuard lock(this);

    auto screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_text_font(screen, fonts_.text_font, 0);
    lv_obj_set_style_text_color(screen, lv_color_white(), 0);

    container_ = lv_obj_create(screen);
    lv_obj_set_size(container_, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_flex_flow(container_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(container_, 0, 0);
    lv_obj_set_style_border_width(container_, 0, 0);
    lv_obj_set_style_bg_color(container_, lv_color_black(), 0);

    // උඩ Status Bar එක
    status_bar_ = lv_obj_create(container_);
    lv_obj_set_size(status_bar_, LV_HOR_RES, 16);
    lv_obj_set_style_border_width(status_bar_, 0, 0);
    lv_obj_set_style_pad_all(status_bar_, 0, 0);
    lv_obj_set_style_bg_color(status_bar_, lv_color_black(), 0);
    lv_obj_set_flex_flow(status_bar_, LV_FLEX_FLOW_ROW);

    network_label_ = lv_label_create(status_bar_);
    lv_label_set_text(network_label_, "");
    lv_obj_set_style_text_font(network_label_, fonts_.icon_font, 0);

    notification_label_ = lv_label_create(status_bar_);
    lv_obj_set_flex_grow(notification_label_, 1);
    lv_obj_set_style_text_align(notification_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(notification_label_, "");
    lv_obj_add_flag(notification_label_, LV_OBJ_FLAG_HIDDEN);

    status_label_ = lv_label_create(status_bar_);
    lv_obj_set_flex_grow(status_label_, 1);
    lv_label_set_text(status_label_, Lang::Strings::INITIALIZING);
    lv_obj_set_style_text_align(status_label_, LV_TEXT_ALIGN_CENTER, 0);

    mute_label_ = lv_label_create(status_bar_);
    lv_label_set_text(mute_label_, "");
    lv_obj_set_style_text_font(mute_label_, fonts_.icon_font, 0);

    battery_label_ = lv_label_create(status_bar_);
    lv_label_set_text(battery_label_, "");
    lv_obj_set_style_text_font(battery_label_, fonts_.icon_font, 0);

    // මැද ලොකු Robo Eyes කොටස
    content_ = lv_obj_create(container_);
    lv_obj_set_width(content_, LV_HOR_RES);
    lv_obj_set_flex_grow(content_, 1);
    lv_obj_set_style_pad_all(content_, 0, 0);
    lv_obj_set_style_border_width(content_, 0, 0);
    lv_obj_set_style_bg_color(content_, lv_color_black(), 0);

    // වම් ඇස (පළල 42, උස 30 - පින්තූරයේ ආකාරයටම)
    left_eye_ = lv_obj_create(content_);
    lv_obj_set_size(left_eye_, 42, 30);
    lv_obj_set_style_bg_color(left_eye_, lv_color_white(), 0);
    lv_obj_set_style_border_width(left_eye_, 0, 0);
    lv_obj_set_style_radius(left_eye_, 9, 0);
    lv_obj_align(left_eye_, LV_ALIGN_CENTER, -26, 0);

    // දකුණු ඇස (පළල 42, උස 30 - පින්තූරයේ ආකාරයටම)
    right_eye_ = lv_obj_create(content_);
    lv_obj_set_size(right_eye_, 42, 30);
    lv_obj_set_style_bg_color(right_eye_, lv_color_white(), 0);
    lv_obj_set_style_border_width(right_eye_, 0, 0);
    lv_obj_set_style_radius(right_eye_, 9, 0);
    lv_obj_align(right_eye_, LV_ALIGN_CENTER, 26, 0);

    // පණිවිඩ පෙන්වීම සඳහා
    chat_message_label_ = lv_label_create(content_);
    lv_obj_set_width(chat_message_label_, LV_HOR_RES);
    lv_obj_align(chat_message_label_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(chat_message_label_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(chat_message_label_, LV_OPA_80, 0);
    lv_obj_set_style_text_align(chat_message_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(chat_message_label_, "");
    lv_obj_add_flag(chat_message_label_, LV_OBJ_FLAG_HIDDEN);
}

void OledDisplay::SetupUI_128x32() {
    SetupUI_128x64();
}
