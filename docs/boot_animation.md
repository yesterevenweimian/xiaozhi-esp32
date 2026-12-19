# 启动画面：静态“华”字 Logo

启动画面（`kDeviceStateStarting` / `kDeviceStateActivating`）原本显示静态的
`FONT_AWESOME_MICROCHIP_AI` 图标。现在替换为附件 STL 离线渲染出的“华”字图片：
红色、正对镜头、带透明背景，作为一张普通 `lv_image` 显示。

之前尝试过用 a3d 软件渲染器实时渲染 3D 华字，但 ESP32-C5 无 FPU，每帧约 225 ms，
渲染任务持续抢占 CPU，WiFi 扫描/连接明显变慢（启动到待机约 25 s）。改成静态图片后
启动到待机降到约 17 s，且不再有渲染任务。

## 组成

| 文件 | 作用 |
| --- | --- |
| `main/assets/boot_logo.stl` | 源模型（二进制 STL，2066 面），仅作存档 |
| `main/assets/boot_logo.bin` | 离线渲染结果：300×300 RGB565A8，270 KB，`EMBED_FILES` 嵌入 |
| `scripts/stl_to_boot_logo.py` | STL → RGB565A8 渲染脚本（Pillow，离线跑一次） |
| `main/display/lcd_display.cc` | `CreateBootLogo()` + `SetupUI()` / `SetEmotion()` 接入 |

## 工作流程

```
SetupUI() ──CreateBootLogo()──> 在 emoji_box_（或 screen）里建 lv_image
                                 隐藏 emoji_label_（AI 图标）
SetEmotion("microchip_ai") ──> 显示 boot_logo_（启动阶段）
SetEmotion(其它表情) ──> 隐藏 boot_logo_，显示对应表情
进入待机 idle ──SetClockMode(true)──> 时钟屏覆盖全屏
```

* 启动阶段（`starting`/`activating`）显示红色华字；进入待机后时钟屏接管。
* 唤醒后 `SetEmotion("neutral")` 隐藏 Logo，恢复聊天界面，不会重新出现。
* 图片是 `LV_COLOR_FORMAT_RGB565A8`：RGB565 像素 + A8 透明通道，
  LVGL 内置解码器直接引用嵌入数据，运行时零拷贝、零渲染开销。

## 生成图片

```powershell
python scripts/stl_to_boot_logo.py main/assets/boot_logo.stl `
    --out-bin main/assets/boot_logo.bin `
    --out-png boot_logo.png `
    --size 300 --yaw 0 --tilt 12 --color ff0000 --margin 0.85
```

脚本做的事：

1. 读二进制/ASCII STL，取包围盒并居中、按最长边归一化；
2. 按 `--yaw`（绕 Y）和 `--tilt`（绕 X）旋转所有顶点与法线；
3. 按旋转后的 z 做画家算法排序（z 大者近，后画）；
4. 逐三角形用 `ambient + diffuse * max(0, n·light)` 着色，颜色乘到红色上；
5. 3× 超采样后缩放到目标尺寸，输出 RGB565（小端）+ A8 平面。

参数含义：

| 参数 | 说明 |
| --- | --- |
| `--size` | 输出边长，当前 300（屏幕 360） |
| `--yaw` | 初始绕 Y 角度，0 为正对镜头 |
| `--tilt` | 绕 X 俯仰角，默认 12° |
| `--color` | 基础颜色 RRGGBB，当前 `ff0000` |
| `--ambient/--diffuse` | 环境光/漫反射系数，决定背光面亮度 |
| `--light` | 光照方向向量，默认 `-0.4,0.7,0.6` |
| `--margin` | 模型占画布的比例，当前 0.85 |

`main/CMakeLists.txt` 在配置阶段会自动调用这个脚本：`boot_logo.bin` 缺失、或比
`boot_logo.stl` / 脚本旧时重新生成，所以改了 STL 直接 `idf.py build` 即可。
改了脚本参数（尺寸、颜色等）时，手动跑一次上面的命令覆盖 `boot_logo.bin`。

## 验证

```powershell
python "$env:IDF_PATH\tools\idf.py" build
python "$env:IDF_PATH\tools\idf.py" -p COM14 flash
python "$env:IDF_PATH\tools\idf.py" -p COM14 monitor
```

预期日志（无 `A3dStartup`，启动明显更快）：

```
I (2304) StateMachine: State: unknown -> starting
I (2574) WifiBoard: Starting WiFi connection attempt
I (16034) WifiBoard: Connected to WiFi: hwmguest
I (16034) StateMachine: State: starting -> activating
I (17294) StateMachine: State: activating -> idle
I (17324) LcdDisplay: Clock mode on
```

## 已知限制

* 图片是静态的，不旋转；如需动画可生成多帧 PNG/GIF，但会增加 flash 与解码开销。
* 300×300 的 RGB565A8 占 270 KB flash；若空间紧张可降到 240×240（172 KB）。
* `a3d` 组件与 `fox.a3d` 已从工程移除，`CMakeLists.txt` 不再设置
  `EXTRA_COMPONENT_DIRS`。
