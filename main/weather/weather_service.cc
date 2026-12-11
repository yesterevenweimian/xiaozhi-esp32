#include "weather_service.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <cJSON.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "settings.h"

#define TAG "WeatherService"

namespace {

constexpr const char* kUserAgent =
    "Mozilla/5.0 (iPhone; CPU iPhone OS 11_0 like Mac OS X) "
    "AppleWebKit/604.1.38 (KHTML, like Gecko) Version/11.0 Mobile/15A372 Safari/604.1";
constexpr const char* kReferer = "http://www.weather.com.cn/";
constexpr size_t kMaxResponseSize = 16 * 1024;
constexpr int kRefreshIntervalMs = 10 * 60 * 1000;  // original: 10 minutes
constexpr int kRetryIntervalMs = 30 * 1000;

bool HttpGet(const std::string& url, std::string& body) {
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 8000;
    config.buffer_size = 1024;
    config.buffer_size_tx = 512;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        ESP_LOGE(TAG, "Failed to init HTTP client");
        return false;
    }
    esp_http_client_set_header(client, "User-Agent", kUserAgent);
    esp_http_client_set_header(client, "Referer", kReferer);
    esp_http_client_set_header(client, "Accept", "*/*");
    esp_http_client_set_method(client, HTTP_METHOD_GET);

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "HTTP open failed: %s (%s)", esp_err_to_name(err), url.c_str());
        esp_http_client_cleanup(client);
        return false;
    }

    int64_t content_length = esp_http_client_fetch_headers(client);
    (void)content_length;
    if (content_length < 0 && !esp_http_client_is_chunked_response(client)) {
        ESP_LOGW(TAG, "HTTP fetch headers failed");
    }

    body.clear();
    char buffer[1024];
    while (body.size() < kMaxResponseSize) {
        int read = esp_http_client_read(client, buffer, sizeof(buffer));
        if (read <= 0) {
            break;
        }
        body.append(buffer, read);
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (body.empty()) {
        ESP_LOGW(TAG, "Empty response: %s", url.c_str());
        return false;
    }
    return true;
}

std::string Slice(const std::string& text, const char* begin, const char* end) {
    size_t start = text.find(begin);
    if (start == std::string::npos) {
        return {};
    }
    start += std::strlen(begin);
    size_t stop = text.find(end, start);
    if (stop == std::string::npos) {
        return {};
    }
    return text.substr(start, stop - start);
}

std::string JsonString(const cJSON* object, const char* key) {
    if (object == nullptr) {
        return {};
    }
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (item == nullptr) {
        return {};
    }
    if (cJSON_IsString(item) && item->valuestring != nullptr) {
        return item->valuestring;
    }
    if (cJSON_IsNumber(item)) {
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%g", item->valuedouble);
        return buffer;
    }
    return {};
}

int JsonInt(const cJSON* object, const char* key, int default_value = 0) {
    std::string value = JsonString(object, key);
    if (value.empty()) {
        return default_value;
    }
    return atoi(value.c_str());
}

}  // namespace

WeatherService& WeatherService::GetInstance() {
    static WeatherService instance;
    return instance;
}

void WeatherService::Start() {
    if (started_) {
        return;
    }
    started_ = true;
    xTaskCreate([](void* arg) {
        static_cast<WeatherService*>(arg)->Task();
    }, "weather", 6144, this, 3, nullptr);
}

WeatherSnapshot WeatherService::GetSnapshot() {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

void WeatherService::Task() {
    // Give the network stack and the OTA connection some time to settle.
    vTaskDelay(pdMS_TO_TICKS(5000));
    while (true) {
        bool ok = Refresh();
        vTaskDelay(pdMS_TO_TICKS(ok ? kRefreshIntervalMs : kRetryIntervalMs));
    }
}

bool WeatherService::Refresh() {
    Settings settings("weather", true);
    std::string city_code;
    std::string city_label;

    if (FetchCityCode(city_code, city_label)) {
        if (city_code != settings.GetString("city_code")) {
            settings.SetString("city_code", city_code);
        }
        if (!city_label.empty() && city_label != settings.GetString("city_label")) {
            settings.SetString("city_label", city_label);
        }
    } else {
        city_code = settings.GetString("city_code");
        city_label = settings.GetString("city_label");
        if (city_code.empty()) {
            ESP_LOGW(TAG, "Unable to locate current city and no cached city code");
            return false;
        }
        ESP_LOGW(TAG, "City lookup failed, using cached city code %s", city_code.c_str());
    }

    WeatherSnapshot snapshot;
    if (!FetchWeather(city_code, snapshot)) {
        return false;
    }

    if (snapshot.city.empty()) {
        snapshot.city = settings.GetString("city_name");
    } else if (snapshot.city != settings.GetString("city_name")) {
        settings.SetString("city_name", snapshot.city);
    }
    if (!city_label.empty()) {
        // Show "city + district" (the weather payload only has the district).
        snapshot.city = city_label;
    }

    Publish(snapshot);
    ESP_LOGI(TAG, "Weather: %s %s°C %s AQI=%d (%s %s) today=%s min=%s max=%s",
             snapshot.city.c_str(), snapshot.temp_text.c_str(), snapshot.weather.c_str(),
             snapshot.aqi, snapshot.wind_dir.c_str(), snapshot.wind_scale.c_str(),
             snapshot.today_weather.c_str(), snapshot.temp_min.c_str(),
             snapshot.temp_max.c_str());
    return true;
}

bool WeatherService::FetchCityCode(std::string& city_code, std::string& city_label) {
    char url[160];
    snprintf(url, sizeof(url), "http://wgeo.weather.com.cn/ip/?_=%lu",
             static_cast<unsigned long>(time(nullptr)));

    std::string body;
    if (!HttpGet(url, body)) {
        return false;
    }

    size_t start = body.find("id=\"");
    if (start == std::string::npos) {
        ESP_LOGW(TAG, "City lookup response has no id field");
        return false;
    }
    start += 4;
    size_t stop = body.find('"', start);
    if (stop == std::string::npos || stop - start < 5) {
        ESP_LOGW(TAG, "Invalid city id in response");
        return false;
    }
    city_code = body.substr(start, stop - start);
    ESP_LOGI(TAG, "Current city code: %s", city_code.c_str());

    size_t addr_start = body.find("addr=\"");
    if (addr_start != std::string::npos) {
        addr_start += 6;
        size_t addr_stop = body.find('"', addr_start);
        if (addr_stop != std::string::npos) {
            std::string addr = body.substr(addr_start, addr_stop - addr_start);
            // Example: "湖北,武汉,江岸" -> 武汉 + 江岸
            std::string parts[4];
            size_t count = 0;
            size_t begin = 0;
            while (count < 4) {
                size_t comma = addr.find(',', begin);
                if (comma == std::string::npos) {
                    parts[count++] = addr.substr(begin);
                    break;
                }
                parts[count++] = addr.substr(begin, comma - begin);
                begin = comma + 1;
            }
            if (count >= 2) {
                city_label = parts[count - 2] + parts[count - 1];
            } else if (count == 1) {
                city_label = parts[0];
            }
            ESP_LOGI(TAG, "Current location: %s (%s)", city_label.c_str(), addr.c_str());
        }
    }
    return true;
}

bool WeatherService::FetchWeather(const std::string& city_code, WeatherSnapshot& snapshot) {
    char url[256];
    snprintf(url, sizeof(url), "http://d1.weather.com.cn/weather_index/%s.html?_=%lu",
             city_code.c_str(), static_cast<unsigned long>(time(nullptr)));

    std::string body;
    if (!HttpGet(url, body)) {
        return false;
    }

    std::string city_dz = Slice(body, "var cityDZ =", ";var alarmDZ");
    std::string data_sk = Slice(body, "var dataSK =", ";var dataZS");
    std::string data_fc = Slice(body, "\"f\":[", ",{\"fa");
    if (data_sk.empty()) {
        ESP_LOGW(TAG, "Weather response has no dataSK section");
        return false;
    }

    cJSON* sk = cJSON_Parse(data_sk.c_str());
    cJSON* dz = city_dz.empty() ? nullptr : cJSON_Parse(city_dz.c_str());
    cJSON* fc = data_fc.empty() ? nullptr : cJSON_Parse(data_fc.c_str());
    if (sk == nullptr) {
        ESP_LOGW(TAG, "Failed to parse dataSK JSON");
        cJSON_Delete(dz);
        cJSON_Delete(fc);
        return false;
    }

    snapshot.city = JsonString(sk, "cityname");
    snapshot.temp_text = JsonString(sk, "temp");
    snapshot.temp_c = static_cast<float>(atof(snapshot.temp_text.c_str()));
    snapshot.humidity_text = JsonString(sk, "SD");
    snapshot.humidity = atoi(snapshot.humidity_text.c_str());
    snapshot.aqi = JsonInt(sk, "aqi");
    snapshot.weather = JsonString(sk, "weather");
    snapshot.wind_dir = JsonString(sk, "WD");
    snapshot.wind_scale = JsonString(sk, "WS");
    snapshot.today_weather = JsonString(dz, "weather");
    snapshot.temp_min = JsonString(fc, "fd");
    snapshot.temp_max = JsonString(fc, "fc");

    std::string weather_code = JsonString(sk, "weathercode");
    if (weather_code.size() >= 2) {
        snapshot.weather_code = atoi(weather_code.c_str() + 1);
    }
    if (snapshot.today_weather.empty()) {
        snapshot.today_weather = snapshot.weather;
    }
    snapshot.updated_at = time(nullptr);
    snapshot.valid = !snapshot.city.empty() && !snapshot.temp_text.empty();

    cJSON_Delete(sk);
    cJSON_Delete(dz);
    cJSON_Delete(fc);

    if (!snapshot.valid) {
        ESP_LOGW(TAG, "Weather data incomplete");
        return false;
    }
    return true;
}

void WeatherService::Publish(const WeatherSnapshot& snapshot) {
    std::lock_guard<std::mutex> lock(mutex_);
    WeatherSnapshot next = snapshot;
    next.version = snapshot_.version + 1;
    snapshot_ = next;
}
