#pragma once

#include "core/LawDatabase.h"

#include <chrono>
#include <string>
#include <vector>

namespace mcodex {

struct ActiveTimer {
    int instanceId = 0;
    std::string presetId;
    std::string label;
    int totalSec = 0;
    int remainingSec = 0;
    bool paused = false;
    bool expired = false;
};

struct TimerTickResult {
    bool anyChanged = false;
    bool anyJustExpired = false;
};

class TimerManager {
public:
    int StartPreset(const TimerPreset& preset);
    int StartCustom(const std::string& label, int durationSec);

    bool TogglePause(int instanceId);
    bool Reset(int instanceId);
    bool Remove(int instanceId);
    void Clear();

    // Wall-clock tick (monotonic steady_clock, zero drift)
    TimerTickResult TickNow();

    // Deterministic tick for unit tests
    TimerTickResult TickDeltaSeconds(int elapsedSec);

    bool HasAnyTimers() const { return !timers_.empty(); }
    bool HasRunningTimers() const;
    const std::vector<ActiveTimer>& Timers() const { return timers_; }

    // Plays a gentle built-in two-tone synthesized chime asynchronously via WinMM PlaySoundW
    static void PlaySoftChime();
    static std::string FormatMmSs(int totalSeconds);

private:
    std::vector<ActiveTimer> timers_;
    int nextId_ = 1;
    std::chrono::steady_clock::time_point lastTickTime_{};
    bool hasLastTick_ = false;
};

}  // namespace mcodex
