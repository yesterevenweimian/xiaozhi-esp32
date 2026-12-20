# Build and Configuration Guide

This document provides instructions on how to configure and build the firmware for **Movecall Moji2.0 (Xiaozhi AI Edition)**.

## 🛠 Prerequisites
*   **ESP-IDF Version**: v5.5
*   **Target Chip**: ESP32-S3

## 🔗 Hardware Information
This project is based on the following open-source hardware:
*   **OSHWHub Link**: [https://oshwhub.com/movecall/moji2](https://oshwhub.com/movecall/moji2)

---

## 🚀 Build Steps

### 1. Set the Build Target
Initialize the project to target the ESP32-S3 chip:
```bash
idf.py set-target esp32s3
```

### 2. Configure the Board Type
Open the graphical configuration menu:
```bash
idf.py menuconfig
```

**Navigate to the following path to select your board:**
> **Xiaozhi Assistant** -> **Board Type** -> **Movecall Moji2.0 小智AI衍生版 (ESP32-S3)**

*Note: After selecting, press **S** to save (then Enter to confirm) and press **Q** to exit.*

### 3. Build the Project
Run the following command to start the compilation:
```bash
idf.py build
```

---

## 🔧 Useful Commands

**Clean Build Files (Recommended if you encounter errors):**
```bash
idf.py fullclean
```

**Flash Firmware to Device:**
```bash
idf.py flash
```

**Monitor Serial Output:**
```bash
idf.py monitor
```

---

## 🔌 Pin Map (ESP32-S3-WROOM-1-N16R8)

| Function | GPIO |
|---|---|
| CODEC I2C SDA / SCL | 6 / 5 |
| CODEC PA enable | 10 |
| I2S MCLK / BCLK / WS | 8 / 14 / 12 |
| I2S DIN / DOUT | 13 / 11 |
| LCD QSPI SCLK / CS / RST | 3 / 9 / 7 |
| LCD QSPI D0 / D1 / D2 / D3 | 18 / 17 / 16 / 15 |
| Backlight | 4 |
| WS2812 LED | 45 |
| BOOT button | 0 |
| Battery ADC | 1 (ADC1_CH0) |
| USB D- / D+ | 19 / 20 |
