#include "core/TimerManager.h"

#include <Windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace mcodex {

namespace {

// Synthesizes a gentle ~360 ms 16-bit mono 22050 Hz PCM WAV two-note chime in memory.
const std::vector<uint8_t>& GetSoftChimeWav() {
    static const std::vector<uint8_t> kWav = []() {
        constexpr uint32_t kSampleRate = 22050;
        constexpr uint32_t kNumSamples = static_cast<uint32_t>(kSampleRate * 0.36);
        constexpr uint32_t kDataBytes = kNumSamples * sizeof(int16_t);
        constexpr uint32_t kFileSize = 44 + kDataBytes;
        constexpr double kPi = 3.14159265358979323846;

        std::vector<uint8_t> buf(kFileSize, 0);
        auto writeU32 = [&](size_t off, uint32_t v) {
            buf[off + 0] = static_cast<uint8_t>(v & 0xFF);
            buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
            buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
            buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
        };
        auto writeU16 = [&](size_t off, uint16_t v) {
            buf[off + 0] = static_cast<uint8_t>(v & 0xFF);
            buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        };

        // RIFF / WAVE header
        buf[0] = 'R'; buf[1] = 'I'; buf[2] = 'F'; buf[3] = 'F';
        writeU32(4, kFileSize - 8);
        buf[8] = 'W'; buf[9] = 'A'; buf[10] = 'V'; buf[11] = 'E';
        buf[12] = 'f'; buf[13] = 'm'; buf[14] = 't'; buf[15] = ' ';
        writeU32(16, 16);                 // PCM chunk size
        writeU16(20, 1);                  // AudioFormat = PCM
        writeU16(22, 1);                  // Mono
        writeU32(24, kSampleRate);
        writeU32(28, kSampleRate * 2);    // ByteRate
        writeU16(32, 2);                  // BlockAlign
        writeU16(34, 16);                 // BitsPerSample
        buf[36] = 'd'; buf[37] = 'a'; buf[38] = 't'; buf[39] = 'a';
        writeU32(40, kDataBytes);

        constexpr double kNoteSplit = 0.14;
        for (uint32_t i = 0; i < kNumSamples; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
            double sample = 0.0;

            // Note 1: E5 (659.25 Hz)
            {
                const double env1 = std::min(1.0, t / 0.012) * std::exp(-t * 9.5);
                sample += 0.30 * env1 * std::sin(2.0 * kPi * 659.25 * t);
            }
            // Note 2: A5 (880.0 Hz) softly overlapping from 140ms
            if (t >= kNoteSplit) {
                const double t2 = t - kNoteSplit;
                const double env2 = std::min(1.0, t2 / 0.012) * std::exp(-t2 * 10.5);
                sample += 0.32 * env2 * std::sin(2.0 * kPi * 880.0 * t2);
            }

            const double clamped = std::clamp(sample, -0.95, 0.95);
            const int16_t pcm = static_cast<int16_t>(clamped * 32767.0);
            writeU16(44 + static_cast<size_t>(i) * 2, static_cast<uint16_t>(pcm));
        }

        return buf;
    }();
    return kWav;
}

}  // namespace

int TimerManager::StartPreset(const TimerPreset& preset) {
    ActiveTimer t;
    t.instanceId = nextId_++;
    t.presetId = preset.id;
    t.label = preset.label;
    t.totalSec = std::max(1, preset.durationSec);
    t.remainingSec = t.totalSec;
    timers_.push_back(std::move(t));

    if (!hasLastTick_) {
        lastTickTime_ = std::chrono::steady_clock::now();
        hasLastTick_ = true;
    }
    return timers_.back().instanceId;
}

int TimerManager::StartCustom(const std::string& label, int durationSec) {
    TimerPreset p;
    p.id = "custom";
    p.label = label;
    p.durationSec = std::max(1, durationSec);
    return StartPreset(p);
}

bool TimerManager::TogglePause(int instanceId) {
    for (auto& t : timers_) {
        if (t.instanceId == instanceId && !t.expired) {
            t.paused = !t.paused;
            if (HasRunningTimers() && !hasLastTick_) {
                lastTickTime_ = std::chrono::steady_clock::now();
                hasLastTick_ = true;
            }
            return true;
        }
    }
    return false;
}

bool TimerManager::Reset(int instanceId) {
    for (auto& t : timers_) {
        if (t.instanceId == instanceId) {
            t.remainingSec = t.totalSec;
            t.paused = false;
            t.expired = false;
            lastTickTime_ = std::chrono::steady_clock::now();
            hasLastTick_ = true;
            return true;
        }
    }
    return false;
}

bool TimerManager::Remove(int instanceId) {
    const auto oldSize = timers_.size();
    timers_.erase(
        std::remove_if(timers_.begin(), timers_.end(), [&](const ActiveTimer& t) {
            return t.instanceId == instanceId;
        }),
        timers_.end());
    if (!HasRunningTimers()) {
        hasLastTick_ = false;
    }
    return timers_.size() != oldSize;
}

void TimerManager::Clear() {
    timers_.clear();
    hasLastTick_ = false;
}

bool TimerManager::HasRunningTimers() const {
    return std::any_of(timers_.begin(), timers_.end(), [](const ActiveTimer& t) {
        return !t.paused && !t.expired;
    });
}

TimerTickResult TimerManager::TickNow() {
    if (!HasRunningTimers()) {
        hasLastTick_ = false;
        return {};
    }

    const auto now = std::chrono::steady_clock::now();
    if (!hasLastTick_) {
        lastTickTime_ = now;
        hasLastTick_ = true;
        return {};
    }

    const auto elapsedSec = std::chrono::duration_cast<std::chrono::seconds>(now - lastTickTime_).count();
    if (elapsedSec <= 0) {
        return {};
    }
    lastTickTime_ += std::chrono::seconds(elapsedSec);
    return TickDeltaSeconds(static_cast<int>(elapsedSec));
}

TimerTickResult TimerManager::TickDeltaSeconds(int elapsedSec) {
    TimerTickResult res;
    if (elapsedSec <= 0) return res;

    for (auto& t : timers_) {
        if (t.paused || t.expired) continue;
        if (t.remainingSec > 0) {
            t.remainingSec = std::max(0, t.remainingSec - elapsedSec);
            res.anyChanged = true;
            if (t.remainingSec == 0) {
                t.expired = true;
                res.anyJustExpired = true;
            }
        }
    }

    if (!HasRunningTimers()) {
        hasLastTick_ = false;
    }
    return res;
}

void TimerManager::PlaySoftChime() {
    const auto& wav = GetSoftChimeWav();
    PlaySoundW(
        reinterpret_cast<LPCWSTR>(wav.data()),
        nullptr,
        SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

std::string TimerManager::FormatMmSs(int totalSeconds) {
    if (totalSeconds < 0) totalSeconds = 0;
    char buf[32] = {};
    snprintf(buf, sizeof(buf), "%02d:%02d", totalSeconds / 60, totalSeconds % 60);
    return buf;
}

}  // namespace mcodex
