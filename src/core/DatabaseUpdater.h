#pragma once

#include "core/LawDatabase.h"

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace mcodex {

struct ManifestServerEntry {
    std::string id;
    std::string name;
    std::string file;
    std::string sha256;
    std::string updatedAt;
    size_t articleCount = 0;
};

struct ManifestInfo {
    int schemaVersion = 0;
    std::string latestAppVersion;
    std::string releasesUrl;
    std::string generatedAt;
    std::vector<ManifestServerEntry> servers;
};

enum class UpdateState {
    Idle,
    Checking,
    UpToDate,
    Updated,
    OfflineOrFailed,
};

struct UpdateStatus {
    UpdateState state = UpdateState::Idle;
    std::string message;
    bool appUpdateAvailable = false;
    std::string latestAppVersion;
    std::string releasesUrl;
    std::vector<ManifestServerEntry> availableServers;
};

// Pure BCrypt CNG SHA-256 helpers (zero external crypto dependencies)
std::string ComputeSha256Hex(const uint8_t* data, size_t size);
std::string ComputeFileSha256Hex(const std::filesystem::path& filePath);

// SemVer comparator: returns true iff candidate > current (e.g. "1.1.0" > "1.0.0")
bool IsNewerSemVer(const std::string& current, const std::string& candidate);

// Loads cached <serverId>.json if valid, otherwise falls back to embedded RCDATA JSON (never touches network).
bool LoadBestLocalDatabase(
    const std::filesystem::path& cacheDir,
    const std::string& serverId,
    LawDatabase& outDb,
    std::string* outSourceLabel = nullptr);

class DatabaseUpdater {
public:
    static constexpr const wchar_t* kDefaultBaseUrl =
        L"https://raw.githubusercontent.com/dxrk666/Majestic-Codex/main/data/";

    DatabaseUpdater() = default;
    ~DatabaseUpdater();

    DatabaseUpdater(const DatabaseUpdater&) = delete;
    DatabaseUpdater& operator=(const DatabaseUpdater&) = delete;

    void SetBaseUrl(std::wstring baseUrl) { baseUrl_ = std::move(baseUrl); }

    // Launches a non-blocking background WinHTTP check (ETag + BCrypt SHA-256 + atomic cache swap).
    // Posts notifyMsg to notifyHwnd when finished.
    void StartAsyncCheck(
        const std::filesystem::path& cacheDir,
        const std::string& serverId,
        const std::string& currentAppVersion,
        HWND notifyHwnd,
        UINT notifyMsg);

    bool IsChecking() const { return inFlight_.load(); }
    UpdateStatus GetStatus() const;

    // Consumes newly downloaded & validated database if available
    std::optional<LawDatabase> TakeUpdatedDatabase();

private:
    void WorkerProc(
        std::filesystem::path cacheDir,
        std::string serverId,
        std::string currentAppVersion,
        HWND notifyHwnd,
        UINT notifyMsg);

    std::wstring baseUrl_ = kDefaultBaseUrl;
    std::atomic<bool> inFlight_{false};
    std::thread worker_;

    mutable std::mutex mutex_;
    UpdateStatus status_;
    std::optional<LawDatabase> pendingDb_;
};

}  // namespace mcodex
