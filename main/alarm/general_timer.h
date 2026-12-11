#ifndef GENERAL_TIMER_H
#define GENERAL_TIMER_H

#include <ctime>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <esp_timer.h>

/**
 * One-shot alarm / timer manager.
 *
 * Ported from XuSenfeng/xiaozhi-alarm-2_0_5 (main/alarm/general_timer), adapted to
 * the current xiaozhi-esp32 architecture:
 *   - alarms are stored in NVS instead of a CSV file on an SD card
 *   - the manager only raises an event, the Application main loop owns the UI,
 *     audio playback and device state changes
 */
class GeneralTimer {
public:
    GeneralTimer();
    ~GeneralTimer();

    /** Add a one-shot alarm at an absolute local time. */
    void AddAlarm(time_t trigger_time, const std::string& message);

    /** Add a one-shot reminder that fires after `seconds`. */
    void AddTimer(int seconds, const std::string& message);

    /** Get the earliest pending alarm. Returns false when no alarm is pending. */
    bool GetNextAlarm(time_t* trigger_time, std::string* message = nullptr) const;

    /** Number of pending alarms. */
    int GetAlarmCount() const;

    /** Copy of all pending alarms, sorted by trigger time. */
    std::vector<std::pair<time_t, std::string>> GetAlarms() const;

    /** Remove every pending alarm. */
    void ClearAllAlarms();

    /** True while an alarm is ringing and has not been acknowledged. */
    bool isRinging() const;

    /** Stop ringing and clear the alarm event bit. */
    void ClearRinging();

    /** Message of the alarm that is currently ringing. */
    std::string GetAlarmMessage() const;

private:
    struct AlarmEvent {
        time_t trigger_time = 0;
        std::string message;
    };

    void OnTick();
    void SortLocked();
    void SaveLocked();
    void Load();

    mutable std::mutex mutex_;
    std::vector<AlarmEvent> events_;
    esp_timer_handle_t timer_ = nullptr;
    bool ringing_ = false;
    std::string ringing_message_;
};

#endif  // GENERAL_TIMER_H
