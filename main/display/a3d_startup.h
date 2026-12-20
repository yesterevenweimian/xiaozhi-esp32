#ifndef A3D_STARTUP_H_
#define A3D_STARTUP_H_

#include <lvgl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Startup screen: replaces the static AI logo with the a3d software-rendered
// 华 character (hua3d.stl), spinning around its central vertical stroke.
// Frames are rendered into a PSRAM RGB565 buffer that an LVGL image object
// points at, so the animation lives inside the normal LVGL UI.
//
// Lifecycle: Start() from SetupUI(), Stop() when the clock screen takes over
// (idle) or when another emotion is shown.
class A3dStartup {
public:
    static A3dStartup& GetInstance();

    // Create the image inside `parent` (the centered emoji box) and start the
    // render task. `background` is RGB565 in LVGL's native order, so the
    // animation blends with the theme instead of showing a coloured square.
    // Safe to call while the LVGL lock is already held.
    bool Start(lv_obj_t* parent, uint16_t background = 0x1082);

    // Stop rendering and hide the image. Waits for the render task to exit.
    void Stop();

    bool running() const { return running_; }

private:
    A3dStartup() = default;

    bool Init(lv_obj_t* parent, uint16_t background);
    void RenderLoop();
    static void TaskEntry(void* arg);

    lv_obj_t* image_ = nullptr;
    lv_image_dsc_t* dsc_ = nullptr;
    uint16_t* framebuffer_ = nullptr;
    uint16_t* renderbuffer_ = nullptr;
    uint16_t background_ = 0x0000;
    int view_ = 0;
    void* viewer_ = nullptr;   // a3d::Viewer, kept opaque to avoid heavy headers
    void* executor_ = nullptr; // a3d::FreeRtosExecutor
    void* ctx_ = nullptr;      // tile sink context
    TaskHandle_t task_ = nullptr;
    volatile bool stop_ = false;
    volatile bool running_ = false;
};

#endif  // A3D_STARTUP_H_
