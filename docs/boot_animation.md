# 启动画面：a3d 软件渲染 3D 动画

启动画面原本显示静态的 `FONT_AWESOME_MICROCHIP_AI` 图标。现在替换为 **a3d**
软件光栅化器实时渲染的“华”字 3D 模型（`hua3d.stl`）：模型涂成红色，绕**中心
竖直笔画**为轴持续自转；启动完毕（进入待机 `kDeviceStateIdle`，时钟屏接管）
或出现其他表情后自动退出，渲染任务与缓冲区全部释放。

渲染库 a3d 来自 `esp32-c5-a3d` 工程（Apache-2.0 的 header-only 软件 3D
渲染器）；“华”字模型即 sphere_screen 分支启动画面所用的同一份 STL。

## 组成

| 文件 | 作用 |
| --- | --- |
| `components/a3d/` | a3d 渲染库（header-only），从 `esp32-c5-a3d` 工程移植 |
| `main/assets/hua3d.stl` | “华”字低模（1552 三角面，76 KB），`EMBED_FILES` 嵌入固件 |
| `main/display/a3d_startup.{h,cc}` | 启动动画模块：Viewer 初始化、渲染任务、LVGL 图像发布 |
| `main/display/lcd_display.cc` | `SetupUI()` 启动动画；`SetEmotion()` / `SetClockMode()` 停止 |
| `CMakeLists.txt`（根） | `EXTRA_COMPONENT_DIRS` 指向 `components/`，使 a3d 成为组件 |

> `components/` 在 `.gitignore` 里，a3d 组件是用 `git add -f` 强制纳入版本
> 管理的；新增其他本地组件时注意同样处理。

## 旋转轴：中心竖直笔画

a3d 相机的环绕目标是模型**包围盒中心**（`_adoptBounds` 计算，相机绕它做
yaw/pitch）。这份“华”字模型在制作时就让中心竖直笔画正好落在包围盒中心的
竖直线上——实测高柱（竖直笔画，Y 向跨度 242）的 XZ 质心为 (169.9, 130.2)，
与包围盒中心 (169.9, 130.3) 重合到 0.1 单位以内。因此代码里普通的
`viewer->orbit(yaw, 0)` 自转，视觉上就是“华”字绕着自己的中心竖直笔画旋转，
无需任何模型平移或自定义相机。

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

* “华”字是 STL 静态网格：没有蒙皮、没有动画片段，`openStlMemory()` 加载，
  `skin` 耗时为 0，也不调用 `selectClip()` / `setPlaying()`。
* 红色由 `viewer->setMaterial()` 指定（STL 自带材质为空），
  `ambient 0.45 / diffuse 0.55 / specular 0.15`，背光面仍保持红色而不是变黑。
* 相机：`setOrbit(0.0f, 0.20f, fitDistance() * 1.5f)`（初始 yaw 正对镜头、
  俯角 0.20 rad、距离 1.5 倍适配——模型缩小并在圆屏内留出边距），之后按时间驱动绕 Y 轴自转：
  `orbit(kYawRadPerSecond * dt / 1000, 0)`，帧率变化不会改变转速
  （当前 0.35 rad/s ≈ 20°/s，约 18 秒一圈）。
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
| 模型 STL | 76 KB，`EMBED_FILES` 直接 XIP 读 flash，不占 RAM |

`Stop()` 会完整释放 Viewer、executor、两块帧缓冲，把内部 SRAM 还给
TLS/MQTT——启动动画退出后设备恢复原有内存水位。

## 调整参数

在 `main/display/a3d_startup.cc` 顶部：

* `kTileHeight`：内存旋钮，越小越省内部 SRAM，但 tile 数变多、调度开销上升。
* `kTaskPriority`：渲染任务优先级，需低于 WiFi 任务、高于 LVGL 任务。
* `kYawRadPerSecond`：自转速度（弧度/秒，时间驱动）。
* 相机：`viewer->setOrbit(0.0f, 0.20f, viewer->fitDistance() * 1.5f)`，
  第三个参数是距离（当前 1.5 倍适配），倍数越大模型越小；第一个参数是初始 yaw。
* 材质/颜色：`viewer->setMaterial()` 的 `color`（当前红色）。
* 背景色：`Start(parent, background)` 的第二个参数。
* 换模型：STL 走 `openStlMemory()`（改 `EMBED_FILES` 与 `hua3d_stl_start/end`
  符号）；带骨骼动画的模型则用 `.a3d` 容器走 `openAsset()` + `selectClip()` +
  `setPlaying()`。

## 烧录验证

```powershell
python "$env:IDF_PATH\tools\idf.py" build
python "$env:IDF_PATH\tools\idf.py" -p COM17 flash
python "$env:IDF_PATH\tools\idf.py" -p COM17 monitor
```

预期日志（`A3dStartup` 标签，以下为 ESP32-S3 实测）：

```
I (629) A3dStartup: viewer ready 360x360, 734 verts 1552 tris (stl 1552 facets)
I (689) A3dStartup: frame=0 45 ms (skin 0 bin 2 draw 42) lit=19849/129600
I (689) A3dStartup: startup 3D animation started
I (1419) A3dStartup: frame=10 54 ms (skin 0 bin 3 draw 51) lit=21261/129600
...
I (7729) A3dStartup: startup 3D animation stopped, resources released (FreeRTOS tasks 17 -> 16, render task exited)
I (7749) LcdDisplay: Clock mode on
```

`lit=` 是非背景像素数，用来区分“渲染了但没画出来”和“根本没渲染”。
旋转时它会随 silhouette 变化（实测 32k–36k），侧面证明确实在转。

## 已知限制

* “华”字是 1552 面的立体雕刻低模（笔画为圆棒截面，734 顶点）；ESP32-S3
  （FPU、双核）在 1.5x 相机距离下实测单帧 45–59 ms（skin 0 / bin 2–3 /
  draw 42–56），约 **17–22 fps**，覆盖约 2.0–2.2 万像素（15–17% 屏幕）。
* 启动动画只在启动阶段显示；进入 idle 立即切换为时钟屏，任何非
  `microchip_ai` 表情也会停止动画并恢复静态图标。
* `components/a3d` 的 `a3d_board.h` 按目标芯片区分 `MAX_WORKERS` / `HAS_FPU`
  （S3：双核、有 FPU），换目标芯片时需检查。
