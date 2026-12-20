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

// The 华 character, a binary STL embedded by EMBED_FILES. ESP-IDF turns
// "hua3d.stl" into the symbols below.
extern const uint8_t hua3d_stl_start[] asm("_binary_hua3d_stl_start");
extern const uint8_t hua3d_stl_end[] asm("_binary_hua3d_stl_end");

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
constexpr float kYawRadPerSecond = 0.35f;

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

    // The 华 STL has no materials, skinning or clips: it is one static mesh,
    // so the material below is what paints it red.
    const size_t asset_bytes =
        static_cast<size_t>(hua3d_stl_end - hua3d_stl_start);
    if (!viewer->openStlMemory(hua3d_stl_start, asset_bytes)) {
        ESP_LOGE(TAG, "openStlMemory failed: %s", viewer->error());
        viewer->end();
        delete viewer;
        delete executor;
        return false;
    }

    // Solid red, with enough ambient that the unlit faces stay red instead of
    // going black.
    a3d::Material material;
    material.color[0] = 1.0f;
    material.color[1] = 0.0f;
    material.color[2] = 0.0f;
    material.ambient = 0.45f;
    material.diffuse = 0.55f;
    material.specular = 0.15f;
    material.specularExponent = 8;
    viewer->setMaterial(material);

    viewer->frameModel();
    // The camera orbits the bounding-box centre, and the 华 model is built so
    // its central vertical stroke sits exactly on that axis (measured: stroke
    // centroid X/Z == bbox centre to <0.1 unit), so the yaw spin below reads as
    // the character turning around its own middle stroke. Pitch 0.20 rad gives
    // a slight top-down view; distance 1.5x fit shrinks the character and keeps
    // a margin inside the round screen (raise the factor to shrink further).
    viewer->setOrbit(0.0f, 0.20f, viewer->fitDistance() * 1.5f);

    viewer_ = viewer;
    executor_ = executor;
    ESP_LOGI(TAG, "viewer ready %dx%d, %u verts %u tris (stl %u facets)",
             view_, view_, static_cast<unsigned>(viewer->vertexCount()),
             static_cast<unsigned>(viewer->triangleCount()),
             static_cast<unsigned>(viewer->stlInfo().fileTriangles));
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
    const UBaseType_t tasksBefore = uxTaskGetNumberOfTasks();
    if (running_) {
        stop_ = true;
        // One frame is ~190 ms on this part; give the task time to notice.
        int waitedMs = 0;
        for (; waitedMs < 4000 && task_ != nullptr; waitedMs += 10) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (task_ != nullptr) {
            ESP_LOGE(TAG, "render task STILL ALIVE after %d ms - it did not exit!",
                     waitedMs);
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
    ESP_LOGI(TAG, "startup 3D animation stopped, resources released "
                  "(FreeRTOS tasks %u -> %u, render task %s)",
             static_cast<unsigned>(tasksBefore),
             static_cast<unsigned>(uxTaskGetNumberOfTasks()),
             task_ == nullptr ? "exited" : "STILL-ALIVE");
}
