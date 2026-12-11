#include "general_timer.h"

#include <algorithm>
#include <cstring>

#include <cJSON.h>
#include <esp_log.h>

#include "application.h"
#include "settings.h"

#define TAG "GeneralTimer"

// Alarms that are more than one hour late (for example because the clock was
// corrected by the server after boot) are discarded instead of ringing.
static constexpr time_t kMaxAlarmDelay = 60 * 60;
static constexpr const char* kNvsNamespace = "alarm";
static constexpr const char* kNvsKey = "events";

GeneralTimer::GeneralTimer() {
    esp_timer_create_args_t args = {
        .callback = [](void* arg) {
            static_cast<GeneralTimer*>(arg)->OnTick();
        },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "general_timer",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer_, 1000 * 1000));

    Load();
    ESP_LOGI(TAG, "General timer started, %d pending alarm(s)", GetAlarmCount());
}

GeneralTimer::~GeneralTimer() {
    if (timer_ != nullptr) {
        esp_timer_stop(timer_);
        esp_timer_delete(timer_);
        timer_ = nullptr;
    }
}

void GeneralTimer::AddAlarm(time_t trigger_time, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    events_.push_back({trigger_time, message});
    SortLocked();
    SaveLocked();

    struct tm tm_buf = {};
    localtime_r(&trigger_time, &tm_buf);
    ESP_LOGI(TAG, "Alarm added at %04d-%02d-%02d %02d:%02d:%02d: %s",
             tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
             tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec, message.c_str());
}

void GeneralTimer::AddTimer(int seconds, const std::string& message) {
    if (seconds < 0) {
        seconds = 0;
    }
    AddAlarm(time(nullptr) + seconds, message);
}

bool GeneralTimer::GetNextAlarm(time_t* trigger_time, std::string* message) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (events_.empty()) {
        return false;
    }
    if (trigger_time != nullptr) {
        *trigger_time = events_.front().trigger_time;
    }
    if (message != nullptr) {
        *message = events_.front().message;
    }
    return true;
}

int GeneralTimer::GetAlarmCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int>(events_.size());
}

std::vector<std::pair<time_t, std::string>> GeneralTimer::GetAlarms() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::pair<time_t, std::string>> alarms;
    alarms.reserve(events_.size());
    for (const auto& event : events_) {
        alarms.emplace_back(event.trigger_time, event.message);
    }
    return alarms;
}

void GeneralTimer::ClearAllAlarms() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        events_.clear();
        SaveLocked();
    }
    ESP_LOGI(TAG, "All alarms cleared");
}

bool GeneralTimer::isRinging() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return ringing_;
}

void GeneralTimer::ClearRinging() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!ringing_) {
            return;
        }
        ringing_ = false;
        ringing_message_.clear();
    }
    ESP_LOGI(TAG, "Alarm stopped");
    Application::GetInstance().ClearAlarmEvent();
}

std::string GeneralTimer::GetAlarmMessage() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return ringing_message_;
}

void GeneralTimer::OnTick() {
    bool started_ringing = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        time_t now = time(nullptr);
        bool changed = false;

        for (auto it = events_.begin(); it != events_.end();) {
            if (it->trigger_time > now) {
                break;
            }
            if (it->trigger_time + kMaxAlarmDelay < now) {
                ESP_LOGW(TAG, "Dropping stale alarm: %s", it->message.c_str());
                it = events_.erase(it);
                changed = true;
                continue;
            }
            if (!ringing_) {
                ringing_ = true;
                ringing_message_ = it->message;
                started_ringing = true;
                ESP_LOGI(TAG, "Alarm ringing: %s", ringing_message_.c_str());
            }
            it = events_.erase(it);
            changed = true;
        }
        if (changed) {
            SaveLocked();
        }
    }

    if (started_ringing) {
        Application::GetInstance().SetAlarmEvent();
    }
}

void GeneralTimer::SortLocked() {
    std::sort(events_.begin(), events_.end(),
              [](const AlarmEvent& a, const AlarmEvent& b) {
                  return a.trigger_time < b.trigger_time;
              });
}

void GeneralTimer::SaveLocked() {
    cJSON* root = cJSON_CreateArray();
    if (root == nullptr) {
        return;
    }
    for (const auto& event : events_) {
        cJSON* item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "time", static_cast<double>(event.trigger_time));
        cJSON_AddStringToObject(item, "message", event.message.c_str());
        cJSON_AddItemToArray(root, item);
    }

    char* json = cJSON_PrintUnformatted(root);
    if (json != nullptr) {
        Settings settings(kNvsNamespace, true);
        settings.SetString(kNvsKey, json);
        cJSON_free(json);
    }
    cJSON_Delete(root);
}

void GeneralTimer::Load() {
    Settings settings(kNvsNamespace);
    std::string json = settings.GetString(kNvsKey);
    if (json.empty()) {
        return;
    }

    cJSON* root = cJSON_Parse(json.c_str());
    if (root == nullptr || !cJSON_IsArray(root)) {
        ESP_LOGW(TAG, "Invalid alarm data in NVS, ignoring");
        cJSON_Delete(root);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    cJSON* item = nullptr;
    cJSON_ArrayForEach(item, root) {
        cJSON* trigger = cJSON_GetObjectItem(item, "time");
        cJSON* message = cJSON_GetObjectItem(item, "message");
        if (cJSON_IsNumber(trigger) && cJSON_IsString(message)) {
            events_.push_back({static_cast<time_t>(trigger->valuedouble),
                               message->valuestring});
        }
    }
    cJSON_Delete(root);
    SortLocked();
    ESP_LOGI(TAG, "Loaded %d alarm(s) from NVS", static_cast<int>(events_.size()));
}
