#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace mcodex {

enum class HudCorner : int {
    TopRight = 0,
    TopLeft = 1,
    BottomRight = 2,
    BottomLeft = 3,
};

struct StoragePaths {
    std::filesystem::path exeDir;
    std::filesystem::path dataRoot;
    std::filesystem::path cacheDir;
    std::filesystem::path settingsFile;
    bool isPortable = false;
};

struct AppConfig {
    std::string serverId = "los-angeles";
    uint32_t hotkeyModifiers = 0x0001;  // MOD_ALT
    uint32_t hotkeyVk = 'L';
    float backgroundOpacity = 0.94f;
    bool pinned = false;
    bool hasSavedPosition = false;
    int windowX = 0;
    int windowY = 0;
    int windowWidth = 980;   // logical pixels (96 DPI)
    int windowHeight = 650;  // logical pixels (96 DPI)
    HudCorner hudCorner = HudCorner::TopRight;
    bool timerSoundEnabled = true;
    bool autostartEnabled = false;
};

StoragePaths ResolveStoragePaths();
AppConfig LoadAppConfig(const StoragePaths& paths);
bool SaveAppConfig(const StoragePaths& paths, const AppConfig& cfg);
bool ApplyWindowsAutostart(bool enabled);
bool QueryWindowsAutostart();

}  // namespace mcodex
