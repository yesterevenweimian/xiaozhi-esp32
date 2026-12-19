#include "wifi_board.h"
#include "codecs/es8311_audio_codec.h"
#include "display/lcd_display.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "led/single_led.h"
#include "press_to_talk_mcp_tool.h"

#include <esp_log.h>
#include <esp_efuse_table.h>
#include <driver/i2c_master.h>
#include "power_save_timer.h"
#include <driver/rtc_io.h>
#include <esp_sleep.h>

#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>

#include <esp_lcd_st77916.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"

#include "adc_battery_monitor.h"
#include "sleep_timer.h"
#include <esp_timer.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>

#define TAG "MovecallMoji2ESP32C5"

static const st77916_lcd_init_cmd_t lcd_init_cmds[] = {
    {0xF0, (uint8_t []){0x28}, 1, 0},
    {0xF2, (uint8_t []){0x28}, 1, 0},
    {0x73, (uint8_t []){0xF0}, 1, 0},
    {0x7C, (uint8_t []){0xD1}, 1, 0},
    {0x83, (uint8_t []){0xE0}, 1, 0},
    {0x84, (uint8_t []){0x61}, 1, 0},
    {0xF2, (uint8_t []){0x82}, 1, 0},
    {0xF0, (uint8_t []){0x00}, 1, 0},
    {0xF0, (uint8_t []){0x01}, 1, 0},
    {0xF1, (uint8_t []){0x01}, 1, 0},
    {0xB0, (uint8_t []){0x56}, 1, 0},
    {0xB1, (uint8_t []){0x4D}, 1, 0},
    {0xB2, (uint8_t []){0x24}, 1, 0},
    {0xB4, (uint8_t []){0x87}, 1, 0},
    {0xB5, (uint8_t []){0x44}, 1, 0},
    {0xB6, (uint8_t []){0x8B}, 1, 0},
    {0xB7, (uint8_t []){0x40}, 1, 0},
    {0xB8, (uint8_t []){0x86}, 1, 0},
    {0xBA, (uint8_t []){0x00}, 1, 0},
    {0xBB, (uint8_t []){0x08}, 1, 0},
    {0xBC, (uint8_t []){0x08}, 1, 0},
    {0xBD, (uint8_t []){0x00}, 1, 0},
    {0xC0, (uint8_t []){0x80}, 1, 0},
    {0xC1, (uint8_t []){0x10}, 1, 0},
    {0xC2, (uint8_t []){0x37}, 1, 0},
    {0xC3, (uint8_t []){0x80}, 1, 0},
    {0xC4, (uint8_t []){0x10}, 1, 0},
    {0xC5, (uint8_t []){0x37}, 1, 0},
    {0xC6, (uint8_t []){0xA9}, 1, 0},
    {0xC7, (uint8_t []){0x41}, 1, 0},
    {0xC8, (uint8_t []){0x01}, 1, 0},
    {0xC9, (uint8_t []){0xA9}, 1, 0},
    {0xCA, (uint8_t []){0x41}, 1, 0},
    {0xCB, (uint8_t []){0x01}, 1, 0},
    {0xD0, (uint8_t []){0x91}, 1, 0},
    {0xD1, (uint8_t []){0x68}, 1, 0},
    {0xD2, (uint8_t []){0x68}, 1, 0},
    {0xF5, (uint8_t []){0x00, 0xA5}, 2, 0},
    {0xDD, (uint8_t []){0x4F}, 1, 0},
    {0xDE, (uint8_t []){0x4F}, 1, 0},
    {0xF1, (uint8_t []){0x10}, 1, 0},
    {0xF0, (uint8_t []){0x00}, 1, 0},
    {0xF0, (uint8_t []){0x02}, 1, 0},
    {0xE0, (uint8_t []){0xF0, 0x0A, 0x10, 0x09, 0x09, 0x36, 0x35, 0x33, 0x4A, 0x29, 0x15, 0x15, 0x2E, 0x34}, 14, 0},
    {0xE1, (uint8_t []){0xF0, 0x0A, 0x0F, 0x08, 0x08, 0x05, 0x34, 0x33, 0x4A, 0x39, 0x15, 0x15, 0x2D, 0x33}, 14, 0},
    {0xF0, (uint8_t []){0x10}, 1, 0},
    {0xF3, (uint8_t []){0x10}, 1, 0},
    {0xE0, (uint8_t []){0x07}, 1, 0},
    {0xE1, (uint8_t []){0x00}, 1, 0},
    {0xE2, (uint8_t []){0x00}, 1, 0},
    {0xE3, (uint8_t []){0x00}, 1, 0},
    {0xE4, (uint8_t []){0xE0}, 1, 0},
    {0xE5, (uint8_t []){0x06}, 1, 0},
    {0xE6, (uint8_t []){0x21}, 1, 0},
    {0xE7, (uint8_t []){0x01}, 1, 0},
    {0xE8, (uint8_t []){0x05}, 1, 0},
    {0xE9, (uint8_t []){0x02}, 1, 0},
    {0xEA, (uint8_t []){0xDA}, 1, 0},
    {0xEB, (uint8_t []){0x00}, 1, 0},
    {0xEC, (uint8_t []){0x00}, 1, 0},
    {0xED, (uint8_t []){0x0F}, 1, 0},
    {0xEE, (uint8_t []){0x00}, 1, 0},
    {0xEF, (uint8_t []){0x00}, 1, 0},
    {0xF8, (uint8_t []){0x00}, 1, 0},
    {0xF9, (uint8_t []){0x00}, 1, 0},
    {0xFA, (uint8_t []){0x00}, 1, 0},
    {0xFB, (uint8_t []){0x00}, 1, 0},
    {0xFC, (uint8_t []){0x00}, 1, 0},
    {0xFD, (uint8_t []){0x00}, 1, 0},
    {0xFE, (uint8_t []){0x00}, 1, 0},
    {0xFF, (uint8_t []){0x00}, 1, 0},
    {0x60, (uint8_t []){0x40}, 1, 0},
    {0x61, (uint8_t []){0x04}, 1, 0},
    {0x62, (uint8_t []){0x00}, 1, 0},
    {0x63, (uint8_t []){0x42}, 1, 0},
    {0x64, (uint8_t []){0xD9}, 1, 0},
    {0x65, (uint8_t []){0x00}, 1, 0},
    {0x66, (uint8_t []){0x00}, 1, 0},
    {0x67, (uint8_t []){0x00}, 1, 0},
    {0x68, (uint8_t []){0x00}, 1, 0},
    {0x69, (uint8_t []){0x00}, 1, 0},
    {0x6A, (uint8_t []){0x00}, 1, 0},
    {0x6B, (uint8_t []){0x00}, 1, 0},
    {0x70, (uint8_t []){0x40}, 1, 0},
    {0x71, (uint8_t []){0x03}, 1, 0},
    {0x72, (uint8_t []){0x00}, 1, 0},
    {0x73, (uint8_t []){0x42}, 1, 0},
    {0x74, (uint8_t []){0xD8}, 1, 0},
    {0x75, (uint8_t []){0x00}, 1, 0},
    {0x76, (uint8_t []){0x00}, 1, 0},
    {0x77, (uint8_t []){0x00}, 1, 0},
    {0x78, (uint8_t []){0x00}, 1, 0},
    {0x79, (uint8_t []){0x00}, 1, 0},
    {0x7A, (uint8_t []){0x00}, 1, 0},
    {0x7B, (uint8_t []){0x00}, 1, 0},
    {0x80, (uint8_t []){0x48}, 1, 0},
    {0x81, (uint8_t []){0x00}, 1, 0},
    {0x82, (uint8_t []){0x06}, 1, 0},
    {0x83, (uint8_t []){0x02}, 1, 0},
    {0x84, (uint8_t []){0xD6}, 1, 0},
    {0x85, (uint8_t []){0x04}, 1, 0},
    {0x86, (uint8_t []){0x00}, 1, 0},
    {0x87, (uint8_t []){0x00}, 1, 0},
    {0x88, (uint8_t []){0x48}, 1, 0},
    {0x89, (uint8_t []){0x00}, 1, 0},
    {0x8A, (uint8_t []){0x08}, 1, 0},
    {0x8B, (uint8_t []){0x02}, 1, 0},
    {0x8C, (uint8_t []){0xD8}, 1, 0},
    {0x8D, (uint8_t []){0x04}, 1, 0},
    {0x8E, (uint8_t []){0x00}, 1, 0},
    {0x8F, (uint8_t []){0x00}, 1, 0},
    {0x90, (uint8_t []){0x48}, 1, 0},
    {0x91, (uint8_t []){0x00}, 1, 0},
    {0x92, (uint8_t []){0x0A}, 1, 0},
    {0x93, (uint8_t []){0x02}, 1, 0},
    {0x94, (uint8_t []){0xDA}, 1, 0},
    {0x95, (uint8_t []){0x04}, 1, 0},
    {0x96, (uint8_t []){0x00}, 1, 0},
    {0x97, (uint8_t []){0x00}, 1, 0},
    {0x98, (uint8_t []){0x48}, 1, 0},
    {0x99, (uint8_t []){0x00}, 1, 0},
    {0x9A, (uint8_t []){0x0C}, 1, 0},
    {0x9B, (uint8_t []){0x02}, 1, 0},
    {0x9C, (uint8_t []){0xDC}, 1, 0},
    {0x9D, (uint8_t []){0x04}, 1, 0},
    {0x9E, (uint8_t []){0x00}, 1, 0},
    {0x9F, (uint8_t []){0x00}, 1, 0},
    {0xA0, (uint8_t []){0x48}, 1, 0},
    {0xA1, (uint8_t []){0x00}, 1, 0},
    {0xA2, (uint8_t []){0x05}, 1, 0},
    {0xA3, (uint8_t []){0x02}, 1, 0},
    {0xA4, (uint8_t []){0xD5}, 1, 0},
    {0xA5, (uint8_t []){0x04}, 1, 0},
    {0xA6, (uint8_t []){0x00}, 1, 0},
    {0xA7, (uint8_t []){0x00}, 1, 0},
    {0xA8, (uint8_t []){0x48}, 1, 0},
    {0xA9, (uint8_t []){0x00}, 1, 0},
    {0xAA, (uint8_t []){0x07}, 1, 0},
    {0xAB, (uint8_t []){0x02}, 1, 0},
    {0xAC, (uint8_t []){0xD7}, 1, 0},
    {0xAD, (uint8_t []){0x04}, 1, 0},
    {0xAE, (uint8_t []){0x00}, 1, 0},
    {0xAF, (uint8_t []){0x00}, 1, 0},
    {0xB0, (uint8_t []){0x48}, 1, 0},
    {0xB1, (uint8_t []){0x00}, 1, 0},
    {0xB2, (uint8_t []){0x09}, 1, 0},
    {0xB3, (uint8_t []){0x02}, 1, 0},
    {0xB4, (uint8_t []){0xD9}, 1, 0},
    {0xB5, (uint8_t []){0x04}, 1, 0},
    {0xB6, (uint8_t []){0x00}, 1, 0},
    {0xB7, (uint8_t []){0x00}, 1, 0},
    {0xB8, (uint8_t []){0x48}, 1, 0},
    {0xB9, (uint8_t []){0x00}, 1, 0},
    {0xBA, (uint8_t []){0x0B}, 1, 0},
    {0xBB, (uint8_t []){0x02}, 1, 0},
    {0xBC, (uint8_t []){0xDB}, 1, 0},
    {0xBD, (uint8_t []){0x04}, 1, 0},
    {0xBE, (uint8_t []){0x00}, 1, 0},
    {0xBF, (uint8_t []){0x00}, 1, 0},
    {0xC0, (uint8_t []){0x10}, 1, 0},
    {0xC1, (uint8_t []){0x47}, 1, 0},
    {0xC2, (uint8_t []){0x56}, 1, 0},
    {0xC3, (uint8_t []){0x65}, 1, 0},
    {0xC4, (uint8_t []){0x74}, 1, 0},
    {0xC5, (uint8_t []){0x88}, 1, 0},
    {0xC6, (uint8_t []){0x99}, 1, 0},
    {0xC7, (uint8_t []){0x01}, 1, 0},
    {0xC8, (uint8_t []){0xBB}, 1, 0},
    {0xC9, (uint8_t []){0xAA}, 1, 0},
    {0xD0, (uint8_t []){0x10}, 1, 0},
    {0xD1, (uint8_t []){0x47}, 1, 0},
    {0xD2, (uint8_t []){0x56}, 1, 0},
    {0xD3, (uint8_t []){0x65}, 1, 0},
    {0xD4, (uint8_t []){0x74}, 1, 0},
    {0xD5, (uint8_t []){0x88}, 1, 0},
    {0xD6, (uint8_t []){0x99}, 1, 0},
    {0xD7, (uint8_t []){0x01}, 1, 0},
    {0xD8, (uint8_t []){0xBB}, 1, 0},
    {0xD9, (uint8_t []){0xAA}, 1, 0},
    {0xF3, (uint8_t []){0x01}, 1, 0},
    {0xF0, (uint8_t []){0x00}, 1, 0},
    {0x21, (uint8_t []){}, 0, 0},
    {0x11, (uint8_t []){}, 0, 0},
    {0x00, (uint8_t []){}, 0, 120},
};

class MovecallMoji2ESP32C5 : public WifiBoard {
private:
    i2c_master_bus_handle_t codec_i2c_bus_;
    Button boot_button_;
    Display* display_;

    PressToTalkMcpTool* press_to_talk_tool_ = nullptr;

    PowerSaveTimer* power_save_timer_ = nullptr;
    AdcBatteryMonitor* adc_battery_monitor_ = nullptr;

    // Fast battery voltage path. The estimation library reads 10 ADC samples
    // per query and only updates its charging trend every 200 s, which is why
    // the UI used to lag seconds behind plug/unplug. One ADC read per second
    // is enough for a 6-bar gauge.
    adc_oneshot_unit_handle_t battery_adc_handle_ = nullptr;
    adc_cali_handle_t battery_adc_cali_handle_ = nullptr;

    // Fast charging detection. With no charging-detect pin the estimation
    // library only re-analyses the voltage trend every
    // CONFIG_SOFTWARE_ESTIMATION_SAMPLE_COUNT(10) *
    // CONFIG_SOFTWARE_ESTIMATION_SAMPLE_INTERVAL(20 s) = 200 s, so the bolt
    // used to lag minutes behind plug/unplug. Track a short voltage history
    // here and infer the state from the slope instead.
    static constexpr int kVoltageHistory = 8;           // samples, one per second
    static constexpr float kChargeSlopeThreshold = 0.012f;  // 12 mV over 4 s
    static constexpr float kChargeHighVoltage = 4.17f;  // CV phase / full on USB
    static constexpr float kChargeLowVoltage = 4.12f;   // settled battery voltage
    float voltage_history_[kVoltageHistory] = {};
    int voltage_history_index_ = 0;
    int voltage_history_count_ = 0;
    int64_t voltage_sample_time_us_ = 0;
    float voltage_ema_ = -1.0f;
    bool fast_charging_ = false;

    void InitializeBatteryAdc() {
        adc_oneshot_unit_init_cfg_t unit_cfg = {};
        unit_cfg.unit_id = ADC_UNIT_1;
        unit_cfg.ulp_mode = ADC_ULP_MODE_DISABLE;
        if (adc_oneshot_new_unit(&unit_cfg, &battery_adc_handle_) != ESP_OK) {
            ESP_LOGW(TAG, "Battery ADC unit init failed");
            battery_adc_handle_ = nullptr;
            return;
        }

        adc_oneshot_chan_cfg_t chan_cfg = {};
        chan_cfg.atten = ADC_ATTEN_DB_12;
        chan_cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
        if (adc_oneshot_config_channel(battery_adc_handle_, ADC_CHANNEL_3, &chan_cfg) != ESP_OK) {
            ESP_LOGW(TAG, "Battery ADC channel init failed");
            adc_oneshot_del_unit(battery_adc_handle_);
            battery_adc_handle_ = nullptr;
            return;
        }

        adc_cali_curve_fitting_config_t cali_cfg = {};
        cali_cfg.unit_id = ADC_UNIT_1;
        cali_cfg.chan = ADC_CHANNEL_3;
        cali_cfg.atten = ADC_ATTEN_DB_12;
        cali_cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
        if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &battery_adc_cali_handle_) != ESP_OK) {
            battery_adc_cali_handle_ = nullptr;
#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
            adc_cali_line_fitting_config_t line_cfg = {};
            line_cfg.unit_id = ADC_UNIT_1;
            line_cfg.atten = ADC_ATTEN_DB_12;
            line_cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
            if (adc_cali_create_scheme_line_fitting(&line_cfg, &battery_adc_cali_handle_) != ESP_OK) {
                battery_adc_cali_handle_ = nullptr;
            }
#endif
        }
        ESP_LOGI(TAG, "Battery ADC ready (unit=%p cali=%p)",
                 battery_adc_handle_, battery_adc_cali_handle_);
    }

    // Battery voltage in volts, or -1 when the ADC is unavailable.
    float ReadBatteryVoltage() {
        if (battery_adc_handle_ == nullptr) {
            return -1.0f;
        }
        int raw = 0;
        if (adc_oneshot_read(battery_adc_handle_, ADC_CHANNEL_3, &raw) != ESP_OK) {
            return -1.0f;
        }
        int voltage_mv = raw;
        if (battery_adc_cali_handle_ != nullptr) {
            if (adc_cali_raw_to_voltage(battery_adc_cali_handle_, raw, &voltage_mv) != ESP_OK) {
                return -1.0f;
            }
        }
        // The divider is 5.1M / 5.1M, so the ADC sees half the battery voltage.
        return static_cast<float>(voltage_mv) / 1000.0f * 2.0f;
    }

    // Update the charging estimate from the smoothed voltage and its slope.
    // Sampling is capped at one history entry per second; GetBatteryLevel() is
    // called by both the status bar and the clock screen, so without the cap
    // the history window would shrink to half a second.
    void UpdateChargingFromVoltage(float voltage) {
        if (voltage_ema_ < 0.0f) {
            voltage_ema_ = voltage;
        } else {
            voltage_ema_ = voltage_ema_ * 0.6f + voltage * 0.4f;
        }

        int64_t now = esp_timer_get_time();
        if (voltage_sample_time_us_ != 0 && now - voltage_sample_time_us_ < 1000000) {
            return;
        }
        voltage_sample_time_us_ = now;
        voltage_history_[voltage_history_index_] = voltage_ema_;
        voltage_history_index_ = (voltage_history_index_ + 1) % kVoltageHistory;
        if (voltage_history_count_ < kVoltageHistory) {
            voltage_history_count_++;
        }

        bool previous = fast_charging_;
        if (voltage_history_count_ >= 5) {
            // Compare against the sample from four seconds ago.
            int previous_index =
                (voltage_history_index_ - 5 + kVoltageHistory) % kVoltageHistory;
            float delta = voltage_ema_ - voltage_history_[previous_index];
            if (delta > kChargeSlopeThreshold) {
                fast_charging_ = true;
            } else if (delta < -kChargeSlopeThreshold) {
                fast_charging_ = false;
            } else if (voltage_ema_ >= kChargeHighVoltage) {
                fast_charging_ = true;
            } else if (voltage_ema_ < kChargeLowVoltage) {
                fast_charging_ = false;
            }
        }
        if (fast_charging_ != previous) {
            ESP_LOGI(TAG, "Charging %s (%.3f V, ema %.3f V)",
                     fast_charging_ ? "detected" : "cleared", voltage, voltage_ema_);
            // Keep the power-save timer off while charging, on otherwise. The
            // estimation library's own callback flaps every ~200 s because its
            // trend window is so long, so drive it from the fast detector.
            if (power_save_timer_ != nullptr) {
                power_save_timer_->SetEnabled(!fast_charging_);
            }
        }
    }

    // Piecewise curve matching the estimation library's default points.
    static int BatteryVoltageToLevel(float voltage) {
        static const float kVoltage[] = {3.3f, 3.5f, 3.6f, 3.7f, 3.8f, 3.9f, 4.0f, 4.1f, 4.2f};
        static const int kLevel[] = {0, 10, 25, 40, 55, 70, 80, 90, 100};
        const int count = 9;
        if (voltage <= kVoltage[0]) {
            return 0;
        }
        if (voltage >= kVoltage[count - 1]) {
            return 100;
        }
        for (int i = 1; i < count; i++) {
            if (voltage < kVoltage[i]) {
                float ratio = (voltage - kVoltage[i - 1]) / (kVoltage[i] - kVoltage[i - 1]);
                return static_cast<int>(kLevel[i - 1] + ratio * (kLevel[i] - kLevel[i - 1]));
            }
        }
        return 100;
    }

    void InitializeBatteryMonitor() {
        if (battery_adc_handle_ != nullptr && battery_adc_cali_handle_ != nullptr) {
            // Share the board-owned ADC unit: creating a second unit for the
            // same ADC_UNIT_1 fails with ESP_ERR_INVALID_STATE.
            adc_battery_monitor_ = new AdcBatteryMonitor(
                battery_adc_handle_, battery_adc_cali_handle_, ADC_CHANNEL_3,
                5100000, 5100000, GPIO_NUM_NC);
        } else {
            adc_battery_monitor_ = new AdcBatteryMonitor(
                ADC_UNIT_1, ADC_CHANNEL_3, 5100000, 5100000, GPIO_NUM_NC);
        }
    }

    void InitializePowerSaveTimer() {
        power_save_timer_ = new PowerSaveTimer(240, -1, -1);
        power_save_timer_->OnEnterSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(true);
        });
        power_save_timer_->OnExitSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(false);
        });
        power_save_timer_->SetEnabled(true);
    }

    void InitializeCodecI2c() {
        // Initialize I2C peripheral
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &codec_i2c_bus_));
    }

    // SPI初始化
    void InitializeSpi() {
        ESP_LOGI(TAG, "Initialize SPI bus");
        const spi_bus_config_t bus_config = MOJI2_ST77916_PANEL_BUS_QSPI_CONFIG(DISPLAY_QSPI_SCLK_PIN,
                                                                                  DISPLAY_QSPI_D0_PIN,
                                                                                  DISPLAY_QSPI_D1_PIN,
                                                                                  DISPLAY_QSPI_D2_PIN,
                                                                                  DISPLAY_QSPI_D3_PIN,
                                                                                  DISPLAY_QSPI_H_RES * 80 * sizeof(uint16_t));
        ESP_ERROR_CHECK(spi_bus_initialize(DISPLAY_QSPI_HOST, &bus_config, SPI_DMA_CH_AUTO));
    }

    // St77916 初始化
    void InitializeSt77916Display() {
        ESP_LOGI(TAG, "Init St77916 display");
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;
        ESP_LOGI(TAG, "Install panel IO");
        
        esp_lcd_panel_io_spi_config_t io_config = ST77916_PANEL_IO_QSPI_CONFIG(DISPLAY_QSPI_CS_PIN, NULL, NULL);
        // io_config.pclk_hz = DISPLAY_SPI_SCLK_HZ;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)DISPLAY_QSPI_HOST, &io_config, &panel_io));

    
        ESP_LOGI(TAG, "Install St77916 panel driver");
        st77916_vendor_config_t vendor_config = {
            .init_cmds = lcd_init_cmds,
            .init_cmds_size = sizeof(lcd_init_cmds) / sizeof(st77916_lcd_init_cmd_t),
            .flags = {
                .use_qspi_interface = 1,
            },
        };
        const esp_lcd_panel_dev_config_t panel_config = {
            .reset_gpio_num = DISPLAY_QSPI_RESET_PIN,
            .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
            .bits_per_pixel = DISPLAY_QSPI_BIT_PER_PIXEL,
            .vendor_config = &vendor_config,
        };
        ESP_ERROR_CHECK(esp_lcd_new_panel_st77916(panel_io, &panel_config, &panel));

        esp_lcd_panel_reset(panel);
        esp_lcd_panel_init(panel);
        esp_lcd_panel_disp_on_off(panel, true);
        esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY);
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);

        display_ = new SpiLcdDisplay(panel_io, panel,
                                    DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            // During startup (before connected), pressing BOOT enters config mode without reboot
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            if (!press_to_talk_tool_ || !press_to_talk_tool_->IsPressToTalkEnabled()) {
                app.ToggleChatState();
            }
        });
        boot_button_.OnPressDown([this]() {
            if (power_save_timer_) {
                power_save_timer_->WakeUp();
            }
            if (press_to_talk_tool_ && press_to_talk_tool_->IsPressToTalkEnabled()) {
                Application::GetInstance().StartListening();
            }
        });
        boot_button_.OnPressUp([this]() {
            if (press_to_talk_tool_ && press_to_talk_tool_->IsPressToTalkEnabled()) {
                Application::GetInstance().StopListening();
            }
        });
    }

    void InitializeTools() {
        press_to_talk_tool_ = new PressToTalkMcpTool();
        press_to_talk_tool_->Initialize();
    }

public:
    MovecallMoji2ESP32C5() : boot_button_(BOOT_BUTTON_GPIO) {  
        InitializeCodecI2c();
        InitializePowerSaveTimer();
        InitializeBatteryAdc();
        InitializeBatteryMonitor();
        InitializeSpi();
        InitializeSt77916Display();
        InitializeButtons();
        InitializeTools();
        GetBacklight()->RestoreBrightness();
    }

    virtual Led* GetLed() override {
        static SingleLed led_strip(BUILTIN_LED_GPIO);
        return &led_strip;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }
    
    virtual Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }

    virtual AudioCodec* GetAudioCodec() override {
        static Es8311AudioCodec audio_codec(codec_i2c_bus_, I2C_NUM_0, AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS, AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, AUDIO_CODEC_ES8311_ADDR);
        return &audio_codec;
    }

    // Read the battery voltage directly instead of going through
    // adc_battery_estimation_get_capacity(), which is far too slow for a
    // per-second UI refresh:
    //   - CONFIG_ADC_FILTER_WINDOW_SIZE=10 means 10 blocking adc_oneshot_read()
    //     calls plus calibration per query;
    //   - with CONFIG_BATTERY_STATE_SOFTWARE_ESTIMATION=y and no charging-pin
    //     callback (GPIO_NUM_NC on this board) the capacity is held monotonic
    //     between trend samples, and the trend is only re-analysed once
    //     CONFIG_SOFTWARE_ESTIMATION_SAMPLE_COUNT(10) *
    //     CONFIG_SOFTWARE_ESTIMATION_SAMPLE_INTERVAL(20 s) = 200 s of samples
    //     have been collected.
    // That combination is what made the charging bolt appear/disappear
    // several seconds (and on a cold boot up to minutes) late.
    virtual bool GetBatteryLevel(int& level, bool& charging, bool& discharging) override {
        float voltage = ReadBatteryVoltage();
        if (voltage > 0.0f) {
            UpdateChargingFromVoltage(voltage);
            // Use the smoothed voltage so the bar count does not flicker on
            // ADC noise (±1 % around a bar boundary).
            float smoothed = voltage_ema_ > 0.0f ? voltage_ema_ : voltage;
            level = BatteryVoltageToLevel(smoothed);
            // Before the slope window is filled the library's cached state is
            // the best guess; afterwards the fast detector owns the decision.
            charging = voltage_history_count_ >= 5 ? fast_charging_
                                                   : adc_battery_monitor_->IsCharging();
        } else {
            level = adc_battery_monitor_->GetBatteryLevel();
            charging = adc_battery_monitor_->IsCharging();
        }
        discharging = !charging;
        return true;
    }

};

DECLARE_BOARD(MovecallMoji2ESP32C5);
