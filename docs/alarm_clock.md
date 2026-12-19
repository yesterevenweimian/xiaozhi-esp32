# 闹钟与待机时钟

本功能由两部分组成：

1. **语音闹钟**：小智通过 MCP 工具创建/查询/取消闹钟，到点后设备响铃并显示提醒文字。
2. **待机时钟**：小智空闲时（启动完成后、对话结束回到待机时）自动显示全屏时钟；
   一旦唤醒或开始对话，时钟立即退出，恢复聊天界面。

## 工作流程

```
空闲 (kDeviceStateIdle) ──显示时钟──> 时钟屏
        │                                   ▲
        │ 唤醒/按键/闹钟                     │ 回到待机
        ▼                                   │
连接/聆听/说话/闹钟 (非 idle) ─────────────┘
```

* 待机时钟移植自 `SmallDesktopDisplay`，适配 360×360 圆屏：
  * `HH`（白）/ `MM`（橙）36×60 数字放大 1.5 倍，`SS` 18×30，仅秒变化时重绘；
  * `M月D日 周X`；
  * 顶部城市+区、AQI 圆角徽章、60×60 天气图标；
* 6 条天气文案双行滚动轮换：一个 205×44 裁剪容器内叠放两行主题字体
  （font_puhui_common_20_4，line_height 25、base_line 6）文本，每行高 22px
  以完整容纳 CJK 字形盒（最低到 y=22）；每 3 秒向上滑动一行（22px，
  500 ms ease-in-out），旧行从顶部移出、下一行从底部移入；容器位于城市行与
  时钟数字之间 `(70, 73)`，左下方向各扩展 15px / 5px；
  * 宇航员 70×70 动画（37 ms/帧，10 帧循环），位于底部中间；
* 温度/湿度弧形指示条分别紧贴圆屏左右两侧，图标在弧线下方、
  数值在图标下方（图标 `(73, 246)` / `(263, 246)`，数值 `(74, 274)` /
  `(232, 274)`，54×19 居中；图标比数值再向左右两侧各外移约 16px）；
  * 圆屏最上方贴边横向电池图标（逆时针旋转 90°、厚度减半，正极在左，
    6 格电量条自右向左点亮，按电量显示红/橙/黄/浅绿/绿/深绿；
    USB 供电或检测到充电时电池右侧显示竖置闪电，形状取自参考剪影
    （8×14 位图：右上细斜带 → 中部横向楔形 → 向下收窄的竖尾）；
    电量与下方城市/空气质量行间距紧凑）；
  * 温度 `temp+10` 与湿度 `SD/2` 的颜色/宽度映射与原工程一致。
* 时钟显示时隐藏顶部状态栏，退出时钟后恢复。
* 闹钟响铃时显示 `闹钟` 状态和提醒文字，并按秒重复播放 `alarm_ring.ogg`；
  音量从当前音量开始每 3 秒增加 15%，直到 100% 并保持；闹钟停止后恢复原音量。
  按 BOOT 键或说出唤醒词即可停止闹钟并回到待机/开始对话。

## 电池电量与充电检测

本板没有充电检测引脚（`GPIO_NUM_NC`），`adc_battery_estimation` 只能靠电压趋势
判断充电状态，而它在软件估算模式下每
`CONFIG_SOFTWARE_ESTIMATION_SAMPLE_COUNT(10) ×
CONFIG_SOFTWARE_ESTIMATION_SAMPLE_INTERVAL(20 s) = 200 s` 才重新分析一次趋势，
因此充电闪电曾滞后数秒到数分钟。

* **ADC 句柄共享**：板级先创建 `ADC_UNIT_1` + curve-fitting（失败时退回
  line-fitting）校准句柄，再把句柄传给 `AdcBatteryMonitor` 的
  external-handle 构造函数。同一 unit 重复 `adc_oneshot_new_unit()` 会返回
  `ESP_ERR_INVALID_STATE`（日志 `adc1 is already in use`）。
* **快速电压直读**：`GetBatteryLevel()` 每秒直接读一次 ADC（×2 分压）并用
  分段曲线换算电量，不再走库的 10 次采样 + 200 s 趋势路径；电量用电压 EMA
  平滑，避免电量条在阈值附近闪烁。
* **快速充电判定**：板级维护 8 个一秒采样的电压历史，比较当前 EMA 与 4 秒前
  的差值：上升 > 12 mV 判为充电、下降 > 12 mV 判为放电；斜率不明显时用
  绝对电压回退（≥4.17 V 视为充电、<4.12 V 视为放电），其余保持上一次状态。
  时钟屏每秒刷新一次电池图标，USB 串口连接时也会直接显示闪电。

## 宇航员动画格式

* 当前是 **10 帧逐帧动画**：每帧 90×90，RGB565（16 位、小端、无 alpha、
  黑底不透明），位于底部中间 `(135, 268)`（屏幕 360×360，水平居中，
  下移到贴近圆屏底部）。帧间隔在 `clock_screen.cc` 中设置，当前华字动画为
  100 ms/帧。
* 帧数据固化在 `main/clock/clock_assets.bin` 中，枚举、宽高、偏移在
  `main/clock/clock_assets.h` / `clock_assets.cc`。
* `clock_assets.bin` 是 **64 张图的纯拼接**：按 `ClockImage` 枚举顺序
  （`W36_0..9` → `O36_0..9` → `W18_0..9` → `WX_T*` → `ASTRO_0..9`（90×90） →
  `TEMP_ICON` → `HUM_ICON`）依次写入 RGB565 小端像素，无文件头、无对齐
  填充，总长 355904 字节。`clock_assets.cc` 里的 `kImages` 表就是每张图的
  `offset/size`，`main/CMakeLists.txt` 用 `EMBED_FILES clock/clock_assets.bin`
  把它编进固件（符号 `_binary_clock_assets_bin_start`）。
* **`idf.py build` 会自动生成 `clock_assets.bin`**：`main/CMakeLists.txt` 在
  `idf_component_register` 之前用 `execute_process` 调用
  `scripts/build_clock_assets.py`（输入 `main/clock/clock_png/*.png`，布局取
  `main/clock/clock_assets.cc` 的 `kImages` 表），保证 `EMBED_FILES` 在配置阶段
  能看到该文件；同时注册了 `add_custom_command` + `clock_assets_bin` 目标，
  只要任一 PNG 比 blob 新，构建时就会重新生成。因此改完
  `main/clock/clock_png/` 里的图片后直接 `idf.py build` 即可，不需要手动跑脚本。
* 也可以手动完整重建（脚本独立使用时）：

  ```powershell
  # 1. 把当前 blob 导出成可编辑的 PNG
  python scripts\build_clock_assets.py --extract out\clock_png
  # 2. 改图（文件名必须与枚举同名，尺寸不对会自动缩放）
  # 3. 重新打包 blob 并重写偏移表
  python scripts\build_clock_assets.py --images out\clock_png `
      --out-bin main\clock\clock_assets.bin --out-cc main\clock\clock_assets.cc
  ```

  `--list` 打印顺序/偏移/大小，`--check 旧bin` 校验重建结果是否逐字节一致
  （当前仓库已验证：导出再打包与现有 `clock_assets.bin`、`clock_assets.cc`
  完全相同）。
* 也可以把 `clock_assets.cc` 里的 `kImages` 表当作布局清单来打包
  （改过偏移/尺寸/顺序后尤其有用）：

  ```powershell
  python scripts\build_clock_assets.py --images out\clock_png `
      --cc main\clock\clock_assets.cc --out-bin main\clock\clock_assets.bin
  ```

  该模式严格按表里的 `offset/size` 落位，会校验 `size == w*h*2`、拒绝重叠、
  对空洞补 0；像素仍来自 `out\clock_png` 里的同名图片（`.cc` 本身不含像素）。
* 只换宇航员 10 帧时不必重建整包：用 `stl_to_astro_frames.py --assets-bin`
  原位覆盖 `ASTRO_0..9`，偏移表不变。
* 若想用 GIF，需要把 GIF 拆成 10 帧同样尺寸的图片再按上面的流程替换。
* STL 模型可直接用 `scripts/stl_to_astro_frames.py` 生成动画：
  `python scripts/stl_to_astro_frames.py model.stl --out out/model --stars --axis y-osc --oscillation-deg 40 --style hybrid --color e00000 --outline-color ffffff`
  默认白线轮廓 + 少量星点；加 `--assets-bin main/clock/clock_assets.bin`
  会直接替换 `ASTRO_0..9`（原文件自动备份为 `.bak`）。
  `--axis y-osc` 为 ±N° 来回摆动，`--axis z` 为绕屏幕法线自转，
  `--axis y` 为绕竖直轴转一圈；`--style solid` 为实心剪影，
  `--style hybrid` 为实心 + 细轮廓。

## 天气数据

* 通过 IP 定位获取当前城市代码（`wgeo.weather.com.cn`），并解析 `addr` 得到
  “城市+区”（例如 `湖北,武汉,江岸` → `武汉江岸`）。
* 天气、AQI、风向、今日天气、最低/最高温度来自 `d1.weather.com.cn`，
  每 10 分钟刷新一次；失败时保留上一次数据并每 30 秒重试。
* 城市代码/名称缓存在 NVS（命名空间 `weather`）。
* 天气图标按 `weathercode`（如 `d00`）取后两位数字，映射表与原
  `weathernum.cpp` 完全一致；AQI 分级/配色与温度/湿度阈值也照搬原工程。

## MCP 工具

| 工具 | 说明 |
| --- | --- |
| `self.get_device_time` | 获取设备当前本地时间（年月日时分秒、星期）。 |
| `self.alarm_clock` | 设置一次性闹钟，参数为本地时间：`year/month/day/hour/minute/second/message`。 |
| `self.alarm_clock.list` | 列出所有尚未触发的闹钟。 |
| `self.alarm_clock.cancel` | 取消所有尚未触发的闹钟。 |

示例对话：

> “小智，明天早上 7 点半叫我起床。”

模型会先调用 `self.get_device_time` 确认当前时间，再调用 `self.alarm_clock`
设置闹钟；已经过去的时间会被拒绝并提示重新获取时间。

## 存储与可靠性

* 闹钟保存在 NVS（命名空间 `alarm`，键 `events`），重启后仍然有效。
* 设备时间来自 OTA 服务器下发的本地时间；在时间尚未同步时，闹钟不会被误触发。
* 超过 1 小时的过期闹钟会被丢弃，避免时间校准后突然响铃。
* `CONFIG_ALARM_RING_MAX_SECONDS` 可设置无人处理时自动停止响铃的秒数（默认 0 = 不自动停止）。

## 编译配置

`main/Kconfig.projbuild` 新增：

```
CONFIG_USE_ALARM=y                 # 启用闹钟（默认开启）
CONFIG_ALARM_RING_MAX_SECONDS=0    # 0 表示一直响到用户处理
```

语言资源位于 `main/assets/locales/<lang>/language.json`，新增了 `ALARM` 与
`WEEKDAY_*` 字段；内置语言（zh-CN / zh-TW / en-US）已翻译，其余语言回退到 en-US。
提示音位于 `main/assets/common/alarm_ring.ogg`。

## 与参考实现的差异

* 参考工程 `XuSenfeng/xiaozhi-alarm-2_0_5` 使用 SD 卡 CSV 保存闹钟；本板卡
  （movecall-moji2-esp32c5）没有 SD 卡，因此改为 NVS。
* 参考工程把闹钟事件直接塞进 `Application` 的事件循环并持续置位事件位；
  本实现只触发一次事件，响铃节奏由每秒的 `CLOCK_TICK` 驱动，避免忙等。
* 时钟界面完整移植 `SmallDesktopDisplay` 的布局与像素素材（数字、天气图标、
  宇航员、温度/湿度图标），素材转换为 RGB565 后固化在 flash 中；温度/湿度
  数据取自天气 API（本板没有 DHT 传感器）。
