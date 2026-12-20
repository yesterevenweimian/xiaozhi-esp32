# 启动画面：a3d 软件渲染 3D 动画

启动画面原本显示静态的 `FONT_AWESOME_MICROCHIP_AI` 图标。现在替换为 **a3d**
软件光栅化器实时渲染的低多边形狐狸（带骨骼动画）：相机缓慢环绕，动画循环
播放；启动完毕（进入待机 `kDeviceStateIdle`，时钟屏接管）或出现其他表情后
自动退出，渲染任务与缓冲区全部释放。

模型与渲染库来自 `esp32-c5-a3d` 工程（a3d 为 Apache-2.0 的 header-only
软件 3D 渲染器）。

## 组成

| 文件 | 作用 |
| --- | --- |
| `components/a3d/` | a3d 渲染库（header-only），从 `esp32-c5-a3d` 工程移植 |
| `main/assets/fox.a3d` | 狐狸模型容器（材质 + 骨骼 + 动画片段），`EMBED_FILES` 嵌入固件 |
| `main/display/a3d_startup.{h,cc}` | 启动动画模块：Viewer 初始化、渲染任务、LVGL 图像发布 |
| `main/display/lcd_display.cc` | `SetupUI()` 启动动画；`SetEmotion()` / `SetClockMode()` 停止 |
| `CMakeLists.txt`（根） | `EXTRA_COMPONENT_DIRS` 指向 `components/`，使 a3d 成为组件 |

> `components/` 在 `.gitignore` 里，a3d 组件是用 `git add -f` 强制纳入版本
> 管理的；新增其他本地组件时注意同样处理。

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

* 狐狸是 `.a3d` 容器：自带材质、骨骼与动画片段，`openAsset()` 加载后
  `selectClip(0)` + `setPlaying(true)` 播放骨骼动画，不需要 `setMaterial()`。
* 相机：`setOrbit(0.6f, 0.20f, fitDistance() * 1.5f)`（与 esp32-c5-a3d demo
  一致），之后按时间驱动绕 Y 轴自转：`orbit(kYawRadPerSecond * dt / 1000, 0)`，
  帧率变化不会改变转速（当前 0.2 rad/s ≈ 11°/s，约 31 秒一圈）。
* 渲染任务优先级 2；每帧之间 `vTaskDelay(10)`，让 idle 任务喂狗
  （否则会触发 `task_wdt`）。
* 双缓冲：a3d 写入 `renderbuffer_`（PSRAM），完成后在 LVGL 锁内 `memcpy` 到
  `framebuffer_`，避免 LVGL 读到半帧造成撕裂。
* `framebuffer_` 通过一个 `lv_image_dsc_t`（RGB565、360×360）交给 `lv_image`，
  每帧 `lv_image_cache_drop()` 后再 `lv_obj_invalidate()`。
* 背景色取当前主题背景（`lv_color_to_u16(theme->background_color())`），
  动画与 UI 无缝衔接，不出现彩色方块。
* `display.round = true`：圆屏遮罩由 a3d 处理，四角不出圆。

## 内存

| 项 | 数值 |
| --- | --- |
| tile 缓冲 | `tileHeight = 10`，内部 SRAM 约 14 KB（逐像素访问，放内部 SRAM） |
| binner / 解码网格 | PSRAM（`setLargeAllocator`） |
| 帧缓冲 | 2 × 360×360×2 = 518 KB（PSRAM） |
| 模型容器 | 187 KB，`EMBED_FILES` 直接 XIP 读 flash，不占 RAM |

`Stop()` 会完整释放 Viewer、executor、两块帧缓冲，把内部 SRAM 还给
TLS/MQTT——启动动画退出后设备恢复原有内存水位。

## 调整参数

在 `main/display/a3d_startup.cc` 顶部：

* `kTileHeight`：内存旋钮，越小越省内部 SRAM，但 tile 数变多、调度开销上升。
* `kTaskPriority`：渲染任务优先级，需低于 WiFi 任务、高于 LVGL 任务。
* `kYawRadPerSecond`：自转速度（弧度/秒，时间驱动）。
* 相机：`viewer->setOrbit(0.6f, 0.20f, viewer->fitDistance() * 1.5f)`，
  第三个参数是距离，越小模型越大；第一个参数是初始 yaw。
* 背景色：`Start(parent, background)` 的第二个参数。
* 换模型：把新的 `.a3d` 容器放进 `main/assets/`，改 `EMBED_FILES` 与
  `fox_a3d_start/end` 符号即可（`openAsset` 对任何 a3d 容器通用）。

## 烧录验证

```powershell
python "$env:IDF_PATH\tools\idf.py" build
python "$env:IDF_PATH\tools\idf.py" -p COM17 flash
python "$env:IDF_PATH\tools\idf.py" -p COM17 monitor
```

预期日志（`A3dStartup` 标签，以下为 ESP32-S3 实测）：

```
I (619) A3dStartup: viewer ready 360x360, 1728 verts 576 tris (fox asset 187492 bytes)
I (669) A3dStartup: frame=0 37 ms (skin 3 bin 2 draw 31) lit=11105/129600
I (669) A3dStartup: startup 3D animation started
I (1319) A3dStartup: frame=10 48 ms (skin 3 bin 2 draw 41) lit=12789/129600
...
I (6849) A3dStartup: startup 3D animation stopped, resources released
I (6869) LcdDisplay: Clock mode on
```

`lit=` 是非背景像素数，用来区分“渲染了但没画出来”和“根本没渲染”。

## 已知限制

* ESP32-S3 有 FPU、双核：实测单帧 37–59 ms（skin 3–4 / bin 2–3 / draw 31–50），
  约 **17–27 fps**，明显高于 esp32-c5-a3d 在 C5（无 FPU）上的 5.3 fps；
  狐狸覆盖约 1.1–1.5 万像素（9–11% 屏幕）。
* 启动动画只在启动阶段显示；进入 idle 立即切换为时钟屏，任何非
  `microchip_ai` 表情也会停止动画并恢复静态图标。
* `components/a3d` 的 `a3d_board.h` 按目标芯片区分 `MAX_WORKERS` / `HAS_FPU`
  （S3：双核、有 FPU），换目标芯片时需检查。
