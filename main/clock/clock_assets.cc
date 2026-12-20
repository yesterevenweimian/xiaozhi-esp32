#include "clock_assets.h"

#include <cstring>

extern const uint8_t clock_assets_bin_start[] asm("_binary_clock_assets_bin_start");

namespace {

struct ImageMeta {
    const char* name;
    uint16_t width;
    uint16_t height;
    uint32_t offset;
    uint32_t size;
};

constexpr ImageMeta kImages[] = {
    {"W36_0", 36, 60, 0, 4320},
    {"W36_1", 36, 60, 4320, 4320},
    {"W36_2", 36, 60, 8640, 4320},
    {"W36_3", 36, 60, 12960, 4320},
    {"W36_4", 36, 60, 17280, 4320},
    {"W36_5", 36, 60, 21600, 4320},
    {"W36_6", 36, 60, 25920, 4320},
    {"W36_7", 36, 60, 30240, 4320},
    {"W36_8", 36, 60, 34560, 4320},
    {"W36_9", 36, 60, 38880, 4320},
    {"O36_0", 36, 60, 43200, 4320},
    {"O36_1", 36, 60, 47520, 4320},
    {"O36_2", 36, 60, 51840, 4320},
    {"O36_3", 36, 60, 56160, 4320},
    {"O36_4", 36, 60, 60480, 4320},
    {"O36_5", 36, 60, 64800, 4320},
    {"O36_6", 36, 60, 69120, 4320},
    {"O36_7", 36, 60, 73440, 4320},
    {"O36_8", 36, 60, 77760, 4320},
    {"O36_9", 36, 60, 82080, 4320},
    {"W18_0", 18, 30, 86400, 1080},
    {"W18_1", 18, 30, 87480, 1080},
    {"W18_2", 18, 30, 88560, 1080},
    {"W18_3", 18, 30, 89640, 1080},
    {"W18_4", 18, 30, 90720, 1080},
    {"W18_5", 18, 30, 91800, 1080},
    {"W18_6", 18, 30, 92880, 1080},
    {"W18_7", 18, 30, 93960, 1080},
    {"W18_8", 18, 30, 95040, 1080},
    {"W18_9", 18, 30, 96120, 1080},
    {"WX_T0", 60, 60, 97200, 7200},
    {"WX_T1", 60, 60, 104400, 7200},
    {"WX_T2", 60, 60, 111600, 7200},
    {"WX_T3", 60, 60, 118800, 7200},
    {"WX_T4", 60, 60, 126000, 7200},
    {"WX_T5", 60, 60, 133200, 7200},
    {"WX_T6", 60, 60, 140400, 7200},
    {"WX_T7", 60, 60, 147600, 7200},
    {"WX_T9", 60, 60, 154800, 7200},
    {"WX_T11", 60, 60, 162000, 7200},
    {"WX_T13", 60, 60, 169200, 7200},
    {"WX_T14", 60, 60, 176400, 7200},
    {"WX_T15", 60, 60, 183600, 7200},
    {"WX_T16", 60, 60, 190800, 7200},
    {"WX_T18", 60, 60, 198000, 7200},
    {"WX_T19", 60, 60, 205200, 7200},
    {"WX_T20", 60, 60, 212400, 7200},
    {"WX_T29", 60, 60, 219600, 7200},
    {"WX_T30", 60, 60, 226800, 7200},
    {"WX_T31", 60, 60, 234000, 7200},
    {"WX_T53", 60, 60, 241200, 7200},
    {"WX_T99", 60, 60, 248400, 7200},
    {"ASTRO_0", 90, 90, 255600, 16200},
    {"ASTRO_1", 90, 90, 271800, 16200},
    {"ASTRO_2", 90, 90, 288000, 16200},
    {"ASTRO_3", 90, 90, 304200, 16200},
    {"ASTRO_4", 90, 90, 320400, 16200},
    {"ASTRO_5", 90, 90, 336600, 16200},
    {"ASTRO_6", 90, 90, 352800, 16200},
    {"ASTRO_7", 90, 90, 369000, 16200},
    {"ASTRO_8", 90, 90, 385200, 16200},
    {"ASTRO_9", 90, 90, 401400, 16200},
    {"TEMP_ICON", 24, 24, 417600, 1152},
    {"HUM_ICON", 24, 24, 418752, 1152},
};

lv_image_dsc_t g_images[static_cast<int>(ClockImage::COUNT)];
bool g_initialized = false;

void InitImages() {
    if (g_initialized) return;
    g_initialized = true;
    for (size_t i = 0; i < sizeof(kImages) / sizeof(kImages[0]); ++i) {
        lv_image_dsc_t& dsc = g_images[i];
        std::memset(&dsc, 0, sizeof(dsc));
        dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc.header.cf = LV_COLOR_FORMAT_RGB565;
        dsc.header.w = kImages[i].width;
        dsc.header.h = kImages[i].height;
        dsc.header.stride = kImages[i].width * 2;
        dsc.data_size = kImages[i].size;
        dsc.data = clock_assets_bin_start + kImages[i].offset;
    }
}

}  // namespace

const lv_image_dsc_t* ClockImageGet(ClockImage image) {
    int index = static_cast<int>(image);
    if (index < 0 || index >= static_cast<int>(ClockImage::COUNT)) return nullptr;
    InitImages();
    return &g_images[index];
}

const char* ClockImageName(ClockImage image) {
    int index = static_cast<int>(image);
    if (index < 0 || index >= static_cast<int>(ClockImage::COUNT)) return "";
    return kImages[index].name;
}
