#include "clock_screen.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include <driver/usb_serial_jtag.h>
#include <esp_log.h>

#include "board.h"

#define TAG "ClockScreen"

LV_FONT_DECLARE(font_puhui_basic_16_4);

namespace {

constexpr int kDesignSize = 360;
constexpr uint32_t kTimeScale = 384;  // 1.5x
constexpr const lv_font_t* kSmallFont = &font_puhui_basic_16_4;

// Digit images are generated in this order: W36_0..9, O36_0..9, W18_0..9.
ClockImage White36(int digit) {
    return static_cast<ClockImage>(static_cast<int>(ClockImage::W36_0) + digit);
}
ClockImage Orange36(int digit) {
    return static_cast<ClockImage>(static_cast<int>(ClockImage::O36_0) + digit);
}
ClockImage White18(int digit) {
    return static_cast<ClockImage>(static_cast<int>(ClockImage::W18_0) + digit);
}
ClockImage AstronautFrame(int frame) {
    return static_cast<ClockImage>(static_cast<int>(ClockImage::ASTRO_0) + frame);
}

// Same mapping as SmallDesktopDisplay/weathernum.cpp, keyed by the number
// parsed from the second/third digit of weather.com.cn "weathercode".
ClockImage WeatherIcon(int code) {
    switch (code) {
        case 0: return ClockImage::WX_T0;
        case 1: return ClockImage::WX_T1;
        case 2: return ClockImage::WX_T2;
        case 3: return ClockImage::WX_T3;
        case 4: return ClockImage::WX_T4;
        case 5: return ClockImage::WX_T5;
        case 6: return ClockImage::WX_T6;
        case 7:
        case 8:
        case 21:
        case 22: return ClockImage::WX_T7;
        case 9:
        case 10:
        case 23:
        case 24: return ClockImage::WX_T9;
        case 11:
        case 12:
        case 25: return ClockImage::WX_T11;
        case 13: return ClockImage::WX_T13;
        case 14:
        case 26: return ClockImage::WX_T14;
        case 15:
        case 27: return ClockImage::WX_T15;
        case 16:
        case 17:
        case 28: return ClockImage::WX_T16;
        case 18: return ClockImage::WX_T18;
        case 19: return ClockImage::WX_T19;
        case 20: return ClockImage::WX_T20;
        case 29: return ClockImage::WX_T29;
        case 30: return ClockImage::WX_T30;
        case 31: return ClockImage::WX_T31;
        case 32:
        case 49:
        case 53:
        case 54:
        case 55:
        case 56:
        case 57:
        case 58: return ClockImage::WX_T53;
        default: return ClockImage::WX_T99;
    }
}

lv_color_t Color565(uint16_t color) {
    uint8_t r = static_cast<uint8_t>(((color >> 11) & 0x1F) * 255 / 31);
    uint8_t g = static_cast<uint8_t>(((color >> 5) & 0x3F) * 255 / 63);
    uint8_t b = static_cast<uint8_t>((color & 0x1F) * 255 / 31);
    return lv_color_make(r, g, b);
}

void StyleLabel(lv_obj_t* label, const lv_font_t* font, lv_color_t color) {
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
}

lv_obj_t* CreateImage(lv_obj_t* parent, ClockImage image, int x, int y) {
    lv_obj_t* obj = lv_image_create(parent);
    lv_image_set_src(obj, ClockImageGet(image));
    lv_obj_set_pos(obj, x, y);
    return obj;
}

lv_obj_t* CreateArc(lv_obj_t* parent, int start_angle, int end_angle, int max_value,
                    lv_arc_mode_t mode) {
    lv_obj_t* arc = lv_arc_create(parent);
    lv_obj_set_size(arc, 328, 328);
    lv_obj_align(arc, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(arc, 0, 0);
    lv_obj_set_style_pad_all(arc, 0, 0);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_set_style_arc_width(arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc, LV_OPA_40, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);

    lv_obj_set_style_arc_width(arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_white(), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);

    // Hide the draggable knob, this is a display-only gauge.
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(arc, 0, LV_PART_KNOB);

    lv_arc_set_bg_angles(arc, start_angle, end_angle);
    lv_arc_set_range(arc, 0, max_value);
    lv_arc_set_mode(arc, mode);
    lv_arc_set_value(arc, 0);
    return arc;
}

void AstronautTimer(lv_timer_t* timer) {
    auto* clock = static_cast<ClockScreen*>(lv_timer_get_user_data(timer));
    if (clock != nullptr) {
        clock->AdvanceAstronaut();
    }
}

}  // namespace

ClockScreen::~ClockScreen() {
    if (astronaut_timer_ != nullptr) {
        lv_timer_delete(astronaut_timer_);
        astronaut_timer_ = nullptr;
    }
    if (root_ != nullptr) {
        lv_obj_del(root_);
        root_ = nullptr;
    }
}

void ClockScreen::Create(lv_obj_t* parent, int width, int height, const lv_font_t* font) {
    if (root_ != nullptr) {
        return;
    }
    font_ = font;
    BuildUi(parent, width, height);
    // 10 frames at 100 ms: slower oscillation for the STL emblem.
    astronaut_timer_ = lv_timer_create(AstronautTimer, 100, this);
    SetVisible(false);
}

void ClockScreen::BuildUi(lv_obj_t* parent, int width, int height) {
    root_ = lv_obj_create(parent);
    lv_obj_set_size(root_, kDesignSize, kDesignSize);
    lv_obj_align(root_, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(root_, 0, 0);
    lv_obj_set_style_border_width(root_, 0, 0);
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(root_, lv_color_black(), 0);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);

    // City + district (right aligned) and AQI badge.
    city_label_ = lv_label_create(root_);
    lv_obj_set_pos(city_label_, 60, 32);
    lv_obj_set_size(city_label_, 120, 30);
    lv_obj_set_style_text_align(city_label_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(city_label_, LV_LABEL_LONG_CLIP);
    StyleLabel(city_label_, font_, lv_color_white());
    lv_label_set_text(city_label_, "--");

    aqi_badge_ = lv_obj_create(root_);
    lv_obj_set_pos(aqi_badge_, 186, 32);
    lv_obj_set_size(aqi_badge_, 56, 30);
    lv_obj_set_style_radius(aqi_badge_, 8, 0);
    lv_obj_set_style_border_width(aqi_badge_, 0, 0);
    lv_obj_set_style_pad_all(aqi_badge_, 0, 0);
    lv_obj_set_style_bg_opa(aqi_badge_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(aqi_badge_, lv_color_make(156, 202, 127), 0);
    lv_obj_remove_flag(aqi_badge_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(aqi_badge_, LV_OBJ_FLAG_HIDDEN);
    aqi_label_ = lv_label_create(aqi_badge_);
    StyleLabel(aqi_label_, font_, lv_color_black());
    lv_label_set_text(aqi_label_, "--");
    lv_obj_center(aqi_label_);

    // Weather icon 60x60.
    weather_icon_ = CreateImage(root_, ClockImage::WX_T99, 246, 66);
    weather_image_ = ClockImage::WX_T99;

    // Rotating banner.
    banner_label_ = lv_label_create(root_);
    lv_obj_set_pos(banner_label_, 45, 98);
    lv_obj_set_size(banner_label_, 190, 26);
    lv_obj_set_style_text_align(banner_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(banner_label_, LV_LABEL_LONG_CLIP);
    StyleLabel(banner_label_, font_, lv_color_white());
    lv_label_set_text(banner_label_, "");

    // Temperature / humidity arcs hugging the round screen (behind the
    // numeric content). Left: temperature, right: humidity.
    temp_arc_ = CreateArc(root_, 135, 225, 52, LV_ARC_MODE_NORMAL);
    humidity_arc_ = CreateArc(root_, -45, 45, 104, LV_ARC_MODE_REVERSE);

    // HH:MM:SS digit images, scaled 1.5x to use the round screen diameter.
    hour_tens_ = CreateImage(root_, White36(0), 30, 135);
    hour_ones_ = CreateImage(root_, White36(0), 90, 135);
    minute_tens_ = CreateImage(root_, Orange36(0), 152, 135);
    minute_ones_ = CreateImage(root_, Orange36(0), 212, 135);
    second_tens_ = CreateImage(root_, White18(0), 273, 180);
    second_ones_ = CreateImage(root_, White18(0), 303, 180);
    for (auto* digit : {hour_tens_, hour_ones_, minute_tens_, minute_ones_,
                        second_tens_, second_ones_}) {
        lv_image_set_pivot(digit, 0, 0);
        lv_image_set_scale(digit, kTimeScale);
    }

    // Date + weekday.
    date_label_ = lv_label_create(root_);
    lv_obj_set_width(date_label_, 240);
    lv_obj_align(date_label_, LV_ALIGN_TOP_MID, 0, 230);
    lv_obj_set_style_text_align(date_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(date_label_, LV_LABEL_LONG_CLIP);
    StyleLabel(date_label_, font_, lv_color_white());
    lv_label_set_text(date_label_, "--");

    // Temperature / humidity icons and values below each arc.
    temp_icon_ = CreateImage(root_, ClockImage::TEMP_ICON, 74, 300);
    humidity_icon_ = CreateImage(root_, ClockImage::HUM_ICON, 260, 300);

    temp_value_ = lv_label_create(root_);
    lv_obj_set_pos(temp_value_, 100, 298);
    lv_obj_set_size(temp_value_, 44, 24);
    StyleLabel(temp_value_, kSmallFont, lv_color_white());
    lv_label_set_text(temp_value_, "--");

    humidity_value_ = lv_label_create(root_);
    lv_obj_set_pos(humidity_value_, 216, 298);
    lv_obj_set_size(humidity_value_, 42, 24);
    lv_obj_set_style_text_align(humidity_value_, LV_TEXT_ALIGN_RIGHT, 0);
    StyleLabel(humidity_value_, kSmallFont, lv_color_white());
    lv_label_set_text(humidity_value_, "--");

    // Astronaut animation, 90x90 bottom center (x = 180 - 45, y = 268).
    astronaut_ = CreateImage(root_, AstronautFrame(0), 135, 268);
    astronaut_frame_ = 0;

    // Battery icon rotated 90° counter-clockwise and hugging the top edge:
    // positive terminal on the left, 6 vertical bars, half the original thickness.
    battery_terminal_ = lv_obj_create(root_);
    lv_obj_set_pos(battery_terminal_, 152, 9);
    lv_obj_set_size(battery_terminal_, 5, 8);
    lv_obj_set_style_radius(battery_terminal_, 2, 0);
    lv_obj_set_style_border_width(battery_terminal_, 0, 0);
    lv_obj_set_style_pad_all(battery_terminal_, 0, 0);
    lv_obj_set_style_bg_opa(battery_terminal_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(battery_terminal_, lv_color_white(), 0);
    lv_obj_remove_flag(battery_terminal_, LV_OBJ_FLAG_SCROLLABLE);

    battery_outline_ = lv_obj_create(root_);
    lv_obj_set_pos(battery_outline_, 157, 5);
    lv_obj_set_size(battery_outline_, 46, 16);
    lv_obj_set_style_radius(battery_outline_, 4, 0);
    lv_obj_set_style_border_width(battery_outline_, 2, 0);
    lv_obj_set_style_border_color(battery_outline_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(battery_outline_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(battery_outline_, 0, 0);
    lv_obj_remove_flag(battery_outline_, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 6; i++) {
        battery_bars_[i] = lv_obj_create(root_);
        lv_obj_set_pos(battery_bars_[i], 163 + i * 6, 9);
        lv_obj_set_size(battery_bars_[i], 4, 8);
        lv_obj_set_style_radius(battery_bars_[i], 2, 0);
        lv_obj_set_style_border_width(battery_bars_[i], 0, 0);
        lv_obj_set_style_pad_all(battery_bars_[i], 0, 0);
        lv_obj_set_style_bg_opa(battery_bars_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(battery_bars_[i], lv_color_white(), 0);
        lv_obj_add_flag(battery_bars_[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(battery_bars_[i], LV_OBJ_FLAG_SCROLLABLE);
    }

    // Lightning symbol inside the battery, shown on USB power / charging.
    {
        std::memset(charge_bolt_buf_, 0, sizeof(charge_bolt_buf_));
        charge_bolt_ = lv_canvas_create(root_);
        lv_canvas_set_buffer(charge_bolt_, charge_bolt_buf_, 6, 13, LV_COLOR_FORMAT_ARGB8888);
        // Vertical bolt to the right of the battery icon, redrawn from the
        // supplied reference silhouette.
        lv_obj_set_pos(charge_bolt_, 205, 7);
        lv_obj_set_style_bg_opa(charge_bolt_, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(charge_bolt_, 0, 0);
        lv_obj_set_style_pad_all(charge_bolt_, 0, 0);
        lv_obj_remove_flag(charge_bolt_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(charge_bolt_, LV_OBJ_FLAG_HIDDEN);
        static const char* const kBoltMask[13] = {
            "...##.",
            "..##..",
            ".##...",
            "##....",
            "##....",
            "######",
            "...###",
            "....##",
            "....##",
            "...##.",
            "..##..",
            ".##...",
            "##....",
        };
        for (int row = 0; row < 13; row++) {
            for (int col = 0; col < 6; col++) {
                if (kBoltMask[row][col] == '#') {
                    lv_canvas_set_px(charge_bolt_, col, row,
                                     lv_color_white(), LV_OPA_COVER);
                }
            }
        }
    }

    (void)width;
    (void)height;
}

void ClockScreen::SetVisible(bool visible) {
    if (root_ == nullptr) {
        return;
    }
    visible_ = visible;
    if (visible) {
        lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
        banner_tick_ = 0;
        battery_tick_ = 5;
    } else {
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    }
}

void ClockScreen::ApplyTheme(const lv_font_t* font) {
    if (font == nullptr || font == font_) {
        return;
    }
    font_ = font;
    StyleLabel(city_label_, font_, lv_color_white());
    StyleLabel(aqi_label_, font_, lv_color_black());
    StyleLabel(banner_label_, font_, lv_color_white());
    StyleLabel(date_label_, font_, lv_color_white());
}

void ClockScreen::Update() {
    if (!visible_ || root_ == nullptr) {
        return;
    }

    time_t now = time(nullptr);
    struct tm tm_buf = {};
    localtime_r(&now, &tm_buf);
    bool valid = tm_buf.tm_year + 1900 >= 2025;

    int hour = valid ? tm_buf.tm_hour : 0;
    int minute = valid ? tm_buf.tm_min : 0;
    int second = valid ? tm_buf.tm_sec : 0;
    UpdateTime(hour, minute, second, valid);
    UpdateDate(tm_buf.tm_mon + 1, tm_buf.tm_mday, tm_buf.tm_wday, valid);

    auto weather = WeatherService::GetInstance().GetSnapshot();
    if (weather.version != weather_version_) {
        weather_version_ = weather.version;
        ApplyWeather(weather);
    }

    // Six banner lines, one every 2 seconds.
    if (++banner_tick_ >= 2) {
        banner_tick_ = 0;
        banner_index_ = (banner_index_ + 1) % 6;
        ApplyBannerText();
    }

    // Battery is slow changing, refresh every 5 seconds.
    if (++battery_tick_ >= 5) {
        battery_tick_ = 0;
        UpdateBattery();
    }
}

void ClockScreen::UpdateTime(int hour, int minute, int second, bool valid) {
    if (!valid) {
        hour = minute = second = 0;
    }
    if (hour != last_hour_) {
        lv_image_set_src(hour_tens_, ClockImageGet(White36(hour / 10)));
        lv_image_set_src(hour_ones_, ClockImageGet(White36(hour % 10)));
        last_hour_ = hour;
    }
    if (minute != last_minute_) {
        lv_image_set_src(minute_tens_, ClockImageGet(Orange36(minute / 10)));
        lv_image_set_src(minute_ones_, ClockImageGet(Orange36(minute % 10)));
        last_minute_ = minute;
    }
    if (second != last_second_ || valid != time_valid_) {
        lv_image_set_src(second_tens_, ClockImageGet(White18(second / 10)));
        lv_image_set_src(second_ones_, ClockImageGet(White18(second % 10)));
        last_second_ = second;
    }
    time_valid_ = valid;
}

void ClockScreen::UpdateDate(int month, int day, int weekday, bool valid) {
    int day_of_year = month * 100 + day;
    if (!valid) {
        if (last_day_ != -1) {
            lv_label_set_text(date_label_, "--");
            last_day_ = -1;
        }
        return;
    }
    if (day_of_year == last_day_) {
        return;
    }
    static const char* const kWeekdays[] = {"日", "一", "二", "三", "四", "五", "六"};
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%d月%d日 周%s", month, day,
             kWeekdays[(weekday >= 0 && weekday < 7) ? weekday : 0]);
    lv_label_set_text(date_label_, buffer);
    last_day_ = day_of_year;
}

void ClockScreen::ApplyWeather(const WeatherSnapshot& weather) {
    if (!weather.valid) {
        lv_label_set_text(city_label_, "--");
        lv_obj_add_flag(aqi_badge_, LV_OBJ_FLAG_HIDDEN);
        lv_image_set_src(weather_icon_, ClockImageGet(ClockImage::WX_T99));
        weather_image_ = ClockImage::WX_T99;
        lv_label_set_text(temp_value_, "--");
        lv_label_set_text(humidity_value_, "--");
        lv_arc_set_value(temp_arc_, 0);
        lv_arc_set_value(humidity_arc_, 0);
        for (auto& text : banner_texts_) {
            text.clear();
        }
        banner_texts_[0] = "实时天气 --";
        banner_texts_[1] = "空气质量 --";
        banner_texts_[2] = "风向 --";
        banner_texts_[3] = "今日--";
        banner_texts_[4] = "最低温度--°C";
        banner_texts_[5] = "最高温度--°C";
        banner_index_ = 0;
        ApplyBannerText();
        return;
    }

    lv_label_set_text(city_label_, weather.city.c_str());

    // AQI badge, colors match SmallDesktopDisplay.
    int aqi = weather.aqi;
    lv_color_t aqi_color;
    const char* aqi_text;
    if (aqi > 200) {
        aqi_color = lv_color_make(136, 11, 32);
        aqi_text = "重度";
    } else if (aqi > 150) {
        aqi_color = lv_color_make(186, 55, 121);
        aqi_text = "中度";
    } else if (aqi > 100) {
        aqi_color = lv_color_make(242, 159, 57);
        aqi_text = "轻度";
    } else if (aqi > 50) {
        aqi_color = lv_color_make(247, 219, 100);
        aqi_text = "良";
    } else {
        aqi_color = lv_color_make(156, 202, 127);
        aqi_text = "优";
    }
    lv_obj_set_style_bg_color(aqi_badge_, aqi_color, 0);
    lv_label_set_text(aqi_label_, aqi_text);
    lv_obj_remove_flag(aqi_badge_, LV_OBJ_FLAG_HIDDEN);

    ClockImage icon = WeatherIcon(weather.weather_code);
    if (icon != weather_image_) {
        weather_image_ = icon;
        lv_image_set_src(weather_icon_, ClockImageGet(icon));
    }

    int temp_rounded = static_cast<int>(weather.temp_c >= 0.0f ? weather.temp_c + 0.5f
                                                               : weather.temp_c - 0.5f);
    char temp_buffer[16];
    snprintf(temp_buffer, sizeof(temp_buffer), "%d°C", temp_rounded);
    lv_label_set_text(temp_value_, temp_buffer);
    lv_label_set_text(humidity_value_, weather.humidity_text.c_str());

    // Temperature bar: temp+10 mapped to 0x00FF/0x0AFF/0x0F0F/0xFF0F/0xF00F.
    int temp_level = static_cast<int>(weather.temp_c) + 10;
    uint16_t temp_color;
    if (temp_level < 10) {
        temp_color = 0x00FF;
    } else if (temp_level < 28) {
        temp_color = 0x0AFF;
    } else if (temp_level < 34) {
        temp_color = 0x0F0F;
    } else if (temp_level < 41) {
        temp_color = 0xFF0F;
    } else if (temp_level < 49) {
        temp_color = 0xF00F;
    } else {
        temp_color = 0xF00F;
        temp_level = 50;
    }
    if (temp_level < 0) {
        temp_level = 0;
    }
    lv_arc_set_value(temp_arc_, temp_level);
    lv_obj_set_style_arc_color(temp_arc_, Color565(temp_color), LV_PART_INDICATOR);

    // Humidity bar: fill width is SD/2 inside the original 52 px bar.
    int humidity_level = weather.humidity;
    if (humidity_level < 0) {
        humidity_level = 0;
    }
    if (humidity_level > 104) {
        humidity_level = 104;
    }
    uint16_t humidity_color;
    if (weather.humidity > 90) {
        humidity_color = 0x00FF;
    } else if (weather.humidity > 70) {
        humidity_color = 0x0AFF;
    } else if (weather.humidity > 40) {
        humidity_color = 0x0F0F;
    } else if (weather.humidity > 20) {
        humidity_color = 0xFF0F;
    } else {
        humidity_color = 0xF00F;
    }
    lv_arc_set_value(humidity_arc_, humidity_level);
    lv_obj_set_style_arc_color(humidity_arc_, Color565(humidity_color), LV_PART_INDICATOR);

    banner_texts_[0] = "实时天气 " + weather.weather;
    banner_texts_[1] = "空气质量 " + std::string(aqi_text);
    banner_texts_[2] = "风向 " + weather.wind_dir + weather.wind_scale;
    banner_texts_[3] = "今日" + weather.today_weather;
    banner_texts_[4] = "最低温度" + weather.temp_min + "°C";
    banner_texts_[5] = "最高温度" + weather.temp_max + "°C";
    ApplyBannerText();
}

void ClockScreen::ApplyBannerText() {
    if (banner_label_ == nullptr) {
        return;
    }
    const std::string& text = banner_texts_[banner_index_];
    lv_label_set_text(banner_label_, text.empty() ? "" : text.c_str());
}

void ClockScreen::UpdateBattery() {
    int level = 0;
    bool charging = false;
    bool discharging = false;
    bool usb_powered = usb_serial_jtag_is_connected();
    if (!Board::GetInstance().GetBatteryLevel(level, charging, discharging)) {
        for (auto* bar : battery_bars_) {
            lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
        }
        if (battery_outline_ != nullptr) {
            lv_obj_add_flag(battery_outline_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(battery_terminal_, LV_OBJ_FLAG_HIDDEN);
        }
        if (charge_bolt_ != nullptr) {
            lv_obj_add_flag(charge_bolt_, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    if (level < 0) {
        level = 0;
    }
    if (level > 100) {
        level = 100;
    }

    // 6 bars, colors follow the reference battery image.
    int bars = 0;
    if (level > 0) {
        if (level <= 16) {
            bars = 1;
        } else if (level <= 33) {
            bars = 2;
        } else if (level <= 50) {
            bars = 3;
        } else if (level <= 66) {
            bars = 4;
        } else if (level <= 83) {
            bars = 5;
        } else {
            bars = 6;
        }
    }
    lv_color_t fill_color;
    switch (bars) {
        case 1: fill_color = lv_color_make(230, 60, 55); break;    // red
        case 2: fill_color = lv_color_make(240, 130, 40); break;   // orange
        case 3: fill_color = lv_color_make(245, 195, 30); break;   // yellow
        case 4: fill_color = lv_color_make(150, 200, 80); break;   // light green
        case 5: fill_color = lv_color_make(90, 170, 80); break;    // green
        case 6: fill_color = lv_color_make(40, 140, 70); break;    // dark green
        default: fill_color = lv_color_make(60, 60, 60); break;
    }

    if (battery_outline_ != nullptr) {
        lv_obj_remove_flag(battery_outline_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(battery_terminal_, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 6; i++) {
        // Terminal is on the left, so the cells fill from the right side.
        if (i >= 6 - bars) {
            lv_obj_remove_flag(battery_bars_[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(battery_bars_[i], fill_color, 0);
        } else {
            lv_obj_add_flag(battery_bars_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    // Lightning symbol in the middle of the battery on USB power / charging.
    if (charge_bolt_ != nullptr) {
        if (usb_powered || charging) {
            lv_obj_remove_flag(charge_bolt_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(charge_bolt_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    if (level != battery_level_ || charging != battery_charging_ ||
        usb_powered != battery_usb_powered_) {
        battery_level_ = level;
        battery_charging_ = charging;
        battery_usb_powered_ = usb_powered;
        ESP_LOGI(TAG, "Battery %d%% (%d bars), charging=%d usb=%d",
                 level, bars, charging, usb_powered);
    }
}

void ClockScreen::AdvanceAstronaut() {
    if (!visible_ || astronaut_ == nullptr) {
        return;
    }
    astronaut_frame_ = (astronaut_frame_ + 1) % 10;
    lv_image_set_src(astronaut_, ClockImageGet(AstronautFrame(astronaut_frame_)));
}
