# 编译配置指南

本文档介绍了如何为 **Movecall Moji2.0 (小智AI衍生版)** 配置和编译固件。

## 🛠 环境要求
*   **ESP-IDF 版本**: v5.5
*   **芯片型号**: ESP32-S3

## 🔗 硬件开源信息
本项目基于以下开源硬件设计：
*   **立创开源硬件平台**: [https://oshwhub.com/movecall/moji2](https://oshwhub.com/movecall/moji2)

---

## 🚀 编译步骤

### 1. 设置编译目标
首先，将项目目标芯片设置为 ESP32-S3：
```bash
idf.py set-target esp32s3
```

### 2. 配置开发板型号
运行以下命令打开配置菜单进行板型选择：
```bash
idf.py menuconfig
```

**请在菜单中按照以下路径进行操作：**
> **Xiaozhi Assistant** -> **Board Type** -> **Movecall Moji2.0 小智AI衍生版 (ESP32-S3)**

*操作提示：配置完成后，按 **S** 保存并按回车确认，按 **Q** 退出。*

### 3. 执行编译
运行以下命令开始构建项目：
```bash
idf.py build
```

---

## 🔧 常用维护命令

**清理编译缓存 (遇到报错建议执行)：**
```bash
idf.py fullclean
```

**烧录固件：**
```bash
idf.py flash
```

**查看串口日志：**
```bash
idf.py monitor
```

---

## 🔌 引脚映射（ESP32-S3-WROOM-1-N16R8）

| 功能 | GPIO |
|---|---|
| CODEC I2C SDA / SCL | 6 / 5 |
| CODEC PA 使能 | 10 |
| I2S MCLK / BCLK / WS | 8 / 14 / 12 |
| I2S DIN / DOUT | 13 / 11 |
| LCD QSPI SCLK / CS / RST | 3 / 9 / 7 |
| LCD QSPI D0 / D1 / D2 / D3 | 18 / 17 / 16 / 15 |
| 背光 | 4 |
| WS2812 LED | 45 |
| BOOT 按键 | 0 |
| 电池 ADC | 1（ADC1_CH0） |
| USB D− / D+ | 19 / 20 |
