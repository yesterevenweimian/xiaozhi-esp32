# 启动画面：a3d 软件渲染 3D 动画

启动画面（`kDeviceStateStarting` / `kDeviceStateActivating`）原本显示静态的
`FONT_AWESOME_MICROCHIP_AI` 图标。现在替换为 **a3d** 软件光栅化器实时渲染的
“华”字 3D 模型：模型涂成红色，绕 Y 轴持续自转；启动完毕（进入待机
`kDeviceStateIdle`）后自动退出并切换到时钟屏。

## 组成

| 文件 | 作用 |
| --- | --- |
| `components/a3d/` | a3d 渲染库（header-only），从 `esp32-c5-a3d` 工程移植 |
| `main/assets/hua3d.stl` | “华”字低模（1032 面，51 KB），`EMBED_FILES` 嵌入固件 |
| `main/display/a3d_startup.{h,cc}` | 启动动画模块：Viewer 初始化、渲染任务、LVGL 图像发布 |
| `main/display/lcd_display.cc` | `SetupUI()` 启动动画；`SetEmotion()` / `SetClockMode()` 停止 |

## 工作流程

```
SetupUI() ──Start()──> 创建 lv_image + 渲染任务
                          │  每帧：viewer->orbit() + viewer->frame(dt)
                          │        renderbuffer_ -> framebuffer_（持 LVGL 锁 memcpy）
                          │        lv_image_cache_drop + lv_obj_invalidate
                          ▼
待机 idle ──SetClockMode(true)──> Stop()：停任务、释放 Viewer/缓冲区、删图像
任意非 microchip_ai 表情 ──SetEmotion()──> Stop()：恢复静态图标
```

* 模型是 STL 静态网格：没有蒙皮、没有动画片段，所以 `skin` 耗时为 0，
  也不调用 `selectClip()` / `setPlaying()`。
* 红色由 `viewer->setMaterial()` 指定（STL 自带材质为空），
  `ambient 0.45 / diffuse 0.55 / specular 0.15`，背光面仍保持红色而不是变黑。
* 自转是**时间驱动**的：`orbit(kYawRadPerSecond * dt / 1000, 0)`，
  帧率变化不会改变转速（当前 0.35 rad/s ≈ 20°/s，约 18 秒一圈）。
* 渲染任务优先级 2，LVGL 任务优先级 1；每帧之间 `vTaskDelay(10)`，让 idle 任务
  喂狗（否则会触发 `task_wdt`）。
* 双缓冲：a3d 写入 `renderbuffer_`（PSRAM），完成后在 LVGL 锁内 `memcpy` 到
  `framebuffer_`，避免 LVGL 读到半帧造成撕裂。
* `framebuffer_` 通过一个 `lv_image_dsc_t`（RGB565、360×360）交给 `lv_image`，
  每帧 `lv_image_cache_drop()` 后再 `lv_obj_invalidate()`。
* 背景色取当前主题背景（`lv_color_to_u16(theme->background_color())`），
  动画与 UI 无缝衔接，不出现彩色方块。

## 内存与帧率（ESP32-C5，无 FPU，单核 240 MHz）

| 项 | 数值 |
| --- | --- |
| 模型 | 474 顶点 / 1032 三角面（STL 1032 面，焊接后 474 顶点） |
| 单帧耗时 | ~225 ms（skin 0 / bin 10 / draw 215）→ 约 4.4 fps |
| 覆盖像素 | 约 3.5 万 / 12.96 万（27% 屏幕） |
| tile 缓冲 | `tileHeight = 10`，内部 SRAM 约 14 KB |
| 帧缓冲 | 2 × 360×360×2 = 518 KB（PSRAM） |
| 动画期间内部 SRAM | 约 18–26 KB 空闲（含 WiFi/TLS 连接） |
| 停止后内部 SRAM | 恢复到约 48 KB 空闲 |

tile 缓冲放在**内部 SRAM**（逐像素访问），binner/解码网格放在 **PSRAM**；
`Stop()` 会完整释放 Viewer、executor、两块帧缓冲，把内部 SRAM 还给 TLS/MQTT。

## 调整参数

在 `main/display/a3d_startup.cc` 顶部：

* `kTileHeight`：内存旋钮，越小越省内部 SRAM，但 tile 数变多、调度开销上升。
* `kTaskPriority`：渲染任务优先级，需低于 WiFi 任务、高于 LVGL 任务。
* 相机：`viewer->setOrbit(0.0f, 0.20f, viewer->fitDistance() * 1.2f)`，
  第三个参数是距离，越小模型越大；第一个参数是初始 yaw（0 表示正对镜头）。
* 自转速度：`kYawRadPerSecond`（弧度/秒）。
* 背景色：`Start(parent, background)` 的第二个参数。

## 烧录验证

```powershell
python "$env:IDF_PATH\tools\idf.py" build
python "$env:IDF_PATH\tools\idf.py" -p COM14 flash
python "$env:IDF_PATH\tools\idf.py" -p COM14 monitor
```

预期日志：

```
I (2454) A3dStartup: viewer ready 360x360, 474 verts 1032 tris (stl 1032 facets)
I (2704) A3dStartup: frame=0 220 ms (skin 0 bin 9 draw 210) lit=31899/129600
I (2704) A3dStartup: startup 3D animation started
...
I (25444) A3dStartup: startup 3D animation stopped, resources released
I (25454) LcdDisplay: Clock mode on
```

`lit=` 是非背景像素数，用来区分“渲染了但没画出来”和“根本没渲染”。

## 已知限制

* C5 无 FPU，1032 面约 4.4 fps；动画期间 LVGL 刷新会被渲染任务抢占，
  界面更新最多延迟一帧（~225 ms）。
* 启动动画只在 `starting`/`activating` 阶段显示；进入 idle 立即切换为时钟屏。
* `components/a3d` 的 `a3d_board.h` 含 C5 板级补丁（`MAX_WORKERS 1`、
  `HAS_FPU 0`），换目标芯片时需检查。
