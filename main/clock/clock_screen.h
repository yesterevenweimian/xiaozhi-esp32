#ifndef CLOCK_SCREEN_H
#define CLOCK_SCREEN_H

#include <lvgl.h>

#include <cstdint>
#include <string>

#include "clock_assets.h"
#include "weather_service.h"

/**
 * Full screen idle clock, a 360x360 round-screen adaptation of the
 * SmallDesktopDisplay UI:
 *   - HH:MM:SS (36x60 white/orange digits, 18x30 seconds)
 *   - date + weekday
 *   - city, AQI badge and weather icon
 *   - rotating weather banner (6 lines, 2 s)
 *   - astronaut animation (70x70, 37 ms/frame, 10 frames)
 *   - temperature / humidity values with colored bars
 */
class ClockScreen {
public:
    ClockScreen() = default;
    ~ClockScreen();

    ClockScreen(const ClockScreen&) = delete;
    ClockScreen& operator=(const ClockScreen&) = delete;

    /** Build the UI. Must be called with the LVGL lock held. */
    void Create(lv_obj_t* parent, int width, int height, const lv_font_t* font);

    void SetVisible(bool visible);
    bool visible() const { return visible_; }

    /** Refresh time/date/weather/banner. Called once per second. */
    void Update();

    /** Update the text font (theme change). */
    void ApplyTheme(const lv_font_t* font);

    /** Advance the astronaut animation (also used by the LVGL timer). */
    void AdvanceAstronaut();

private:
    void BuildUi(lv_obj_t* parent, int width, int height);
    void UpdateTime(int hour, int minute, int second, bool valid);
    void UpdateDate(int month, int day, int weekday, bool valid);
    void ApplyWeather(const WeatherSnapshot& weather);
    void UpdateBattery();
    void ResetBanner();
    void StartBannerScroll();

public:
    // Called by the banner scroll animation.
    void ScrollBanner(int32_t offset);
    void FinishBannerScroll();

private:
    lv_obj_t* root_ = nullptr;

    lv_obj_t* city_label_ = nullptr;
    lv_obj_t* aqi_badge_ = nullptr;
    lv_obj_t* aqi_label_ = nullptr;
    lv_obj_t* weather_icon_ = nullptr;
    lv_obj_t* banner_box_ = nullptr;
    lv_obj_t* banner_label_ = nullptr;
    lv_obj_t* banner_next_label_ = nullptr;

    lv_obj_t* hour_tens_ = nullptr;
    lv_obj_t* hour_ones_ = nullptr;
    lv_obj_t* minute_tens_ = nullptr;
    lv_obj_t* minute_ones_ = nullptr;
    lv_obj_t* second_tens_ = nullptr;
    lv_obj_t* second_ones_ = nullptr;
    lv_obj_t* date_label_ = nullptr;

    lv_obj_t* temp_icon_ = nullptr;
    lv_obj_t* temp_value_ = nullptr;
    lv_obj_t* temp_arc_ = nullptr;
    lv_obj_t* humidity_icon_ = nullptr;
    lv_obj_t* humidity_value_ = nullptr;
    lv_obj_t* humidity_arc_ = nullptr;

    lv_obj_t* astronaut_ = nullptr;
    lv_timer_t* astronaut_timer_ = nullptr;
    int astronaut_frame_ = 0;

    // Battery icon at the top of the round screen (outline + 6 fill bars).
    lv_obj_t* battery_outline_ = nullptr;
    lv_obj_t* battery_terminal_ = nullptr;
    lv_obj_t* battery_bars_[6] = {};
    lv_obj_t* charge_bolt_ = nullptr;
    alignas(4) uint8_t charge_bolt_buf_[8 * 14 * 4] = {};
    int battery_level_ = -1;
    int battery_bar_count_ = -1;
    bool battery_charging_ = false;
    bool battery_usb_powered_ = false;

    const lv_font_t* font_ = nullptr;
    bool visible_ = false;
    bool time_valid_ = false;
    int last_hour_ = -1;
    int last_minute_ = -1;
    int last_second_ = -1;
    int last_day_ = -1;

    uint32_t weather_version_ = UINT32_MAX;
    ClockImage weather_image_ = ClockImage::WX_T99;
    int banner_index_ = 0;
    int banner_tick_ = 0;
    std::string banner_texts_[6];
    lv_anim_t banner_anim_ = {};
    bool banner_scrolling_ = false;
};

#endif  // CLOCK_SCREEN_H
