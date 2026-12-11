#ifndef CLOCK_ASSETS_H
#define CLOCK_ASSETS_H

#include <lvgl.h>
#include <cstdint>

// Generated from SmallDesktopDisplay image assets (RGB565, little endian).
enum class ClockImage : uint16_t {
    W36_0 = 0,
    W36_1 = 1,
    W36_2 = 2,
    W36_3 = 3,
    W36_4 = 4,
    W36_5 = 5,
    W36_6 = 6,
    W36_7 = 7,
    W36_8 = 8,
    W36_9 = 9,
    O36_0 = 10,
    O36_1 = 11,
    O36_2 = 12,
    O36_3 = 13,
    O36_4 = 14,
    O36_5 = 15,
    O36_6 = 16,
    O36_7 = 17,
    O36_8 = 18,
    O36_9 = 19,
    W18_0 = 20,
    W18_1 = 21,
    W18_2 = 22,
    W18_3 = 23,
    W18_4 = 24,
    W18_5 = 25,
    W18_6 = 26,
    W18_7 = 27,
    W18_8 = 28,
    W18_9 = 29,
    WX_T0 = 30,
    WX_T1 = 31,
    WX_T2 = 32,
    WX_T3 = 33,
    WX_T4 = 34,
    WX_T5 = 35,
    WX_T6 = 36,
    WX_T7 = 37,
    WX_T9 = 38,
    WX_T11 = 39,
    WX_T13 = 40,
    WX_T14 = 41,
    WX_T15 = 42,
    WX_T16 = 43,
    WX_T18 = 44,
    WX_T19 = 45,
    WX_T20 = 46,
    WX_T29 = 47,
    WX_T30 = 48,
    WX_T31 = 49,
    WX_T53 = 50,
    WX_T99 = 51,
    ASTRO_0 = 52,
    ASTRO_1 = 53,
    ASTRO_2 = 54,
    ASTRO_3 = 55,
    ASTRO_4 = 56,
    ASTRO_5 = 57,
    ASTRO_6 = 58,
    ASTRO_7 = 59,
    ASTRO_8 = 60,
    ASTRO_9 = 61,
    TEMP_ICON = 62,
    HUM_ICON = 63,
    COUNT = 64
};

const lv_image_dsc_t* ClockImageGet(ClockImage image);
const char* ClockImageName(ClockImage image);

#endif  // CLOCK_ASSETS_H
