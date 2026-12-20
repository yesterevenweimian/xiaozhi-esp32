#include "a3d_startup.h"

#include "a3d/a3d_board.h"
#include "a3d/a3d_display.h"
#include "a3d/a3d_jobs.h"
#include "viewer/a3d_viewer.h"
#include "backends/freertos/a3d_freertos_executor.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <src/misc/cache/lv_cache.h>

#include <cstring>

// The fox model with skeletal animation, a .a3d container embedded by
// EMBED_FILES. ESP-IDF turns "assets/fox.a3d" into the symbols below.
extern const uint8_t fox_a3d_start[] asm("_binary_fox_a3d_start");
extern const uint8_t fox_a3d_end[] asm("_binary_fox_a3d_end");

namespace {

constexpr const char* TAG = "A3dStartup";
// Tile buffers are touched per pixel, so they live in internal SRAM; the bulk
// arrays (binners, decoded mesh) go to PSRAM. 10 rows keeps the two tile
// buffers at 14 KB, which matters because TLS/MQTT still needs internal RAM
// while the animation is on screen.
constexpr int kTileHeight = 10;
constexpr int kTaskStack = 8192;
constexpr UBaseType_t kTaskPriority = 2;
// Turntable speed around Y. Time-based, so the frame rate does not change it.
// Slower than the C5 demo's per-frame step: the S3 renders many more frames
// per second, and a full turn in ~30 s keeps the fox calm on the boot screen.
constexpr float kYawRadPerSecond = 0.2f;

struct TileSink {
    uint16_t* fb = nullptr;
    int width = 0;
    int height = 0;
};

void SendTile(void* user, const uint16_t* src, int x, int y, int w, int h) {
    auto* sink = static_cast<TileSink*>(user);
    if (sink == nullptr || sink->fb == nullptr) {
        return;
    }
    uint16_t* dst = sink->fb + static_cast<size_t>(y) * sink->width + x;
    for (int row = 0; row < h; ++row) {
        std::memcpy(dst, src + static_cast<size_t>(row) * w,
                    static_cast<size_t>(w) * sizeof(uint16_t));
        dst += sink->width;
    }
}

void FillScreen(void* user, uint16_t colour) {
    auto* sink = static_cast<TileSink*>(user);
    if (sink == nullptr || sink->fb == nullptr) {
        return;
    }
    const size_t pixels = static_cast<size_t>(sink->width) * sink->height;
    for (size_t i = 0; i < pixels; ++i) {
        sink->fb[i] = colour;
    }
}

void* PsramAlloc(size_t bytes) {
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void PsramFree(void* ptr) {
    heap_caps_free(ptr);
}

void* InternalAlloc(size_t bytes) {
    return heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void InternalFree(void* ptr) {
    heap_caps_free(ptr);
}

uint64_t NowUs(void*) {
    return static_cast<uint64_t>(esp_timer_get_time());
}

}  // namespace

A3dStartup& A3dStartup::GetInstance() {
    static A3dStartup instance;
    return instance;
}

bool A3dStartup::Init(lv_obj_t* parent, uint16_t background) {
    view_ = LV_HOR_RES < LV_VER_RES ? LV_HOR_RES : LV_VER_RES;
    if (view_ <= 0) {
        ESP_LOGE(TAG, "invalid screen size");
        return false;
    }

    const size_t bytes = static_cast<size_t>(view_) * view_ * sizeof(uint16_t);
    framebuffer_ = static_cast<uint16_t*>(
        heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (framebuffer_ == nullptr) {
        ESP_LOGE(TAG, "no PSRAM for a %dx%d framebuffer (%u bytes)",
                 view_, view_, static_cast<unsigned>(bytes));
        return false;
    }
    background_ = background;
    for (size_t i = 0; i < static_cast<size_t>(view_) * view_; ++i) {
        framebuffer_[i] = background;
    }

    // a3d writes tiles into renderbuffer_; framebuffer_ is what LVGL reads. The
    // copy happens under the LVGL lock, so the LVGL task never sees a frame
    // that is still being drawn (which would tear).
    renderbuffer_ = static_cast<uint16_t*>(
        heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (renderbuffer_ == nullptr) {
        ESP_LOGE(TAG, "no PSRAM for the render buffer");
        heap_caps_free(framebuffer_);
        framebuffer_ = nullptr;
        return false;
    }
    for (size_t i = 0; i < static_cast<size_t>(view_) * view_; ++i) {
        renderbuffer_[i] = background;
    }

    auto* sink = new TileSink();
    sink->fb = renderbuffer_;
    sink->width = view_;
    sink->height = view_;
    ctx_ = sink;

    image_ = lv_image_create(parent);
    lv_obj_set_size(image_, view_, view_);
    lv_obj_center(image_);

    static lv_image_dsc_t dsc;
    std::memset(&dsc, 0, sizeof(dsc));
    dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    dsc.header.w = static_cast<uint32_t>(view_);
    dsc.header.h = static_cast<uint32_t>(view_);
    dsc.header.stride = static_cast<uint32_t>(view_ * 2);
    dsc.data_size = static_cast<uint32_t>(bytes);
    dsc.data = reinterpret_cast<const uint8_t*>(framebuffer_);
    lv_image_set_src(image_, &dsc);
    // A previous run may have left a cached decode keyed by this descriptor.
    lv_image_cache_drop(&dsc);
    dsc_ = &dsc;

    auto* executor = new a3d::FreeRtosExecutor(1);
    auto* viewer = new a3d::Viewer();
    viewer->setExecutor(*executor);
    viewer->setClock(&NowUs, nullptr);
    viewer->setAllocator(&InternalAlloc, &InternalFree);
    viewer->setLargeAllocator(&PsramAlloc, &PsramFree);

    a3d::Display display;
    display.width = view_;
    display.height = view_;
    display.name = "lvgl_rgb565";
    display.user = sink;
    display.sendTile = &SendTile;
    display.fill = &FillScreen;
    display.swapBytes = false;  // LVGL swaps bytes on flush for this panel
    display.round = true;

    a3d::ViewerConfig cfg;
    cfg.width = view_;
    cfg.height = view_;
    cfg.tileHeight = kTileHeight;
    cfg.zbuffer = true;
    cfg.background = background;

    if (!viewer->begin(display, cfg)) {
        ESP_LOGE(TAG, "viewer begin failed: %s", viewer->error());
        delete viewer;
        delete executor;
        return false;
    }

    // The fox .a3d container carries its own materials, skeleton and clips,
    // so no material override is needed: open it, select the first clip and
    // let the skeletal animation play.
    const size_t asset_bytes =
        static_cast<size_t>(fox_a3d_end - fox_a3d_start);
    if (!viewer->openAsset(fox_a3d_start, asset_bytes)) {
        ESP_LOGE(TAG, "openAsset failed: %s", viewer->error());
        viewer->end();
        delete viewer;
        delete executor;
        return false;
    }

    viewer->selectClip(0);
    viewer->setPlaying(true);
    viewer->frameModel();
    viewer->setOrbit(0.6f, 0.20f, viewer->fitDistance() * 1.5f);

    viewer_ = viewer;
    executor_ = executor;
    ESP_LOGI(TAG, "viewer ready %dx%d, %u verts %u tris (fox asset %u bytes)",
             view_, view_, static_cast<unsigned>(viewer->vertexCount()),
             static_cast<unsigned>(viewer->triangleCount()),
             static_cast<unsigned>(asset_bytes));
    return true;
}

void A3dStartup::TaskEntry(void* arg) {
    auto* self = static_cast<A3dStartup*>(arg);
    self->RenderLoop();
    self->running_ = false;
    self->task_ = nullptr;
    vTaskDelete(nullptr);
}

void A3dStartup::RenderLoop() {
    auto* viewer = static_cast<a3d::Viewer*>(viewer_);
    uint64_t last = static_cast<uint64_t>(esp_timer_get_time());
    uint32_t frames = 0;

    while (!stop_) {
        const uint64_t now = static_cast<uint64_t>(esp_timer_get_time());
        float dt = static_cast<float>(now - last) / 1000.0f;
        last = now;
        if (dt > 250.0f) {
            dt = 250.0f;
        }

        // Turn around Y, time-based so a slower frame rate does not slow the
        // turntable down.
        viewer->orbit(kYawRadPerSecond * dt / 1000.0f, 0.0f);
        viewer->frame(dt);

        if ((frames % 10) == 0) {
            // A frame that "rendered" but produced only background is a real
            // fault, so count the pixels that differ from it.
            size_t lit = 0;
            const size_t pixels = static_cast<size_t>(view_) * view_;
            for (size_t i = 0; i < pixels; ++i) {
                if (renderbuffer_[i] != background_) {
                    ++lit;
                }
            }
            ESP_LOGI(TAG, "frame=%u %u ms (skin %u bin %u draw %u) lit=%u/%u",
                     static_cast<unsigned>(frames),
                     static_cast<unsigned>(viewer->stats().frameUs / 1000),
                     static_cast<unsigned>(viewer->stats().skinUs / 1000),
                     static_cast<unsigned>(viewer->stats().binUs / 1000),
                     static_cast<unsigned>(viewer->stats().drawUs / 1000),
                     static_cast<unsigned>(lit),
                     static_cast<unsigned>(pixels));
        }
        frames++;

        // Never block on the LVGL lock: Stop() may be waiting for this task
        // while holding it.
        if (lvgl_port_lock(50)) {
            if (image_ != nullptr) {
                // Publish the finished frame, then drop any cached decode of
                // this descriptor so LVGL re-reads the pixels.
                std::memcpy(framebuffer_, renderbuffer_,
                            static_cast<size_t>(view_) * view_ *
                                sizeof(uint16_t));
                if (dsc_ != nullptr) {
                    lv_image_cache_drop(dsc_);
                }
                lv_obj_invalidate(image_);
            }
            lvgl_port_unlock();
        }

        // Give the idle task (and the watchdog) room between frames.
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

bool A3dStartup::Start(lv_obj_t* parent, uint16_t background) {
    if (running_) {
        return true;
    }
    if (image_ == nullptr && !Init(parent, background)) {
        return false;
    }

    stop_ = false;
    running_ = true;
    if (xTaskCreate(TaskEntry, "a3d_startup", kTaskStack, this, kTaskPriority,
                    &task_) != pdPASS) {
        ESP_LOGE(TAG, "failed to create render task");
        running_ = false;
        task_ = nullptr;
        return false;
    }

    if (lvgl_port_lock(50)) {
        lv_obj_remove_flag(image_, LV_OBJ_FLAG_HIDDEN);
        lvgl_port_unlock();
    }
    ESP_LOGI(TAG, "startup 3D animation started");
    return true;
}

void A3dStartup::Stop() {
    if (image_ == nullptr) {
        return;
    }
    if (running_) {
        stop_ = true;
        // One frame is ~190 ms on this part; give the task time to notice.
        for (int i = 0; i < 400 && task_ != nullptr; ++i) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        running_ = false;
    }

    // Release everything: the renderer holds ~50 KB of internal SRAM for tile
    // buffers, and TLS/MQTT needs that RAM back as soon as the startup screen
    // is gone.
    if (viewer_ != nullptr) {
        static_cast<a3d::Viewer*>(viewer_)->end();
        delete static_cast<a3d::Viewer*>(viewer_);
        viewer_ = nullptr;
    }
    if (executor_ != nullptr) {
        delete static_cast<a3d::FreeRtosExecutor*>(executor_);
        executor_ = nullptr;
    }
    delete static_cast<TileSink*>(ctx_);
    ctx_ = nullptr;

    // Tear the LVGL object down before freeing the pixels it points at, and do
    // both under the LVGL lock so the LVGL task cannot be mid-draw.
    if (lvgl_port_lock(50)) {
        if (dsc_ != nullptr) {
            lv_image_cache_drop(dsc_);
            dsc_->data = nullptr;
        }
        if (image_ != nullptr) {
            lv_obj_del(image_);
            image_ = nullptr;
        }
        lvgl_port_unlock();
    }
    dsc_ = nullptr;
    if (framebuffer_ != nullptr) {
        heap_caps_free(framebuffer_);
        framebuffer_ = nullptr;
    }
    if (renderbuffer_ != nullptr) {
        heap_caps_free(renderbuffer_);
        renderbuffer_ = nullptr;
    }
    ESP_LOGI(TAG, "startup 3D animation stopped, resources released");
}
