#ifndef WEATHER_SERVICE_H
#define WEATHER_SERVICE_H

#include <cstdint>
#include <ctime>
#include <mutex>
#include <string>

/**
 * Snapshot of the weather for the current city, as shown on the idle clock.
 * Fields mirror the weather.com.cn payload used by SmallDesktopDisplay.
 */
struct WeatherSnapshot {
    bool valid = false;
    uint32_t version = 0;
    std::string city;
    std::string temp_text;      // e.g. "10.6"
    float temp_c = 0.0f;
    std::string humidity_text;  // e.g. "64%"
    int humidity = 0;
    int aqi = 0;
    std::string weather;        // e.g. "晴"
    std::string wind_dir;       // e.g. "北风"
    std::string wind_scale;     // e.g. "1级"
    std::string today_weather;  // e.g. "多云转阴"
    std::string temp_min;       // e.g. "5"
    std::string temp_max;       // e.g. "11"
    int weather_code = 0;       // second/third digit of weathercode ("d00" -> 0)
    time_t updated_at = 0;
};

/**
 * Fetches the current city (IP based) and its weather from weather.com.cn.
 * The original SmallDesktopDisplay project uses the same endpoints, so the
 * decoded fields, AQI thresholds and weather icon codes stay compatible.
 */
class WeatherService {
public:
    static WeatherService& GetInstance();

    /** Start the background refresh task (idempotent). */
    void Start();

    /** Thread-safe copy of the latest data. */
    WeatherSnapshot GetSnapshot();

private:
    WeatherService() = default;
    ~WeatherService() = default;
    WeatherService(const WeatherService&) = delete;
    WeatherService& operator=(const WeatherService&) = delete;

    void Task();
    bool Refresh();
    bool FetchCityCode(std::string& city_code, std::string& city_label);
    bool FetchWeather(const std::string& city_code, WeatherSnapshot& snapshot);
    void Publish(const WeatherSnapshot& snapshot);

    std::mutex mutex_;
    WeatherSnapshot snapshot_;
    bool started_ = false;
};

#endif  // WEATHER_SERVICE_H
