#include "app/AppConfig.h"

#include <Windows.h>
#include <ShlObj.h>
#include <ShObjIdl.h>
#include <wrl/client.h>

#include <algorithm>
#include <fstream>

#include <nlohmann/json.hpp>

namespace mcodex {

namespace {

constexpr wchar_t kStartupShortcutName[] = L"Majestic_Codex.lnk";

std::filesystem::path GetExecutablePath() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return {};
        }
        if (len < buf.size() - 1) {
            buf.resize(len);
            return std::filesystem::path(buf);
        }
        buf.resize(buf.size() * 2);
    }
}

std::filesystem::path GetStartupShortcutPath() {
    PWSTR startupDir = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Startup, 0, nullptr, &startupDir)) &&
        startupDir != nullptr) {
        std::filesystem::path p = std::filesystem::path(startupDir) / kStartupShortcutName;
        CoTaskMemFree(startupDir);
        return p;
    }
    return {};
}

}  // namespace

StoragePaths ResolveStoragePaths() {
    StoragePaths out;
    const auto exePath = GetExecutablePath();
    out.exeDir = exePath.parent_path();

    const bool hasPortableFlag =
        std::filesystem::exists(out.exeDir / L"portable.flag") ||
        std::filesystem::exists(out.exeDir / L"settings.json");

    if (hasPortableFlag) {
        out.isPortable = true;
        out.dataRoot = out.exeDir / L"data_local";
    } else {
        PWSTR localAppData = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) &&
            localAppData != nullptr) {
            out.dataRoot = std::filesystem::path(localAppData) / L"MajesticCodex";
            CoTaskMemFree(localAppData);
        } else {
            out.dataRoot = out.exeDir / L"data_local";
        }
    }

    out.cacheDir = out.dataRoot / L"cache";
    out.settingsFile = out.dataRoot / L"settings.json";

    std::error_code ec;
    std::filesystem::create_directories(out.cacheDir, ec);
    return out;
}

AppConfig LoadAppConfig(const StoragePaths& paths) {
    AppConfig cfg;
    cfg.autostartEnabled = QueryWindowsAutostart();

    std::ifstream ifs(paths.settingsFile, std::ios::binary);
    if (!ifs.is_open()) {
        return cfg;
    }

    bool needsMigrationSave = false;
    try {
        nlohmann::json j = nlohmann::json::parse(ifs);
        const int cfgVersion =
            (j.contains("config_version") && j["config_version"].is_number_integer())
                ? j["config_version"].get<int>()
                : 1;
        if (j.contains("server_id") && j["server_id"].is_string()) {
            cfg.serverId = j["server_id"].get<std::string>();
        }
        if (j.contains("hotkey_modifiers") && j["hotkey_modifiers"].is_number_unsigned()) {
            cfg.hotkeyModifiers = j["hotkey_modifiers"].get<uint32_t>() & (MOD_ALT | MOD_CONTROL | MOD_SHIFT);
        }
        if (j.contains("hotkey_vk") && j["hotkey_vk"].is_number_unsigned()) {
            cfg.hotkeyVk = j["hotkey_vk"].get<uint32_t>();
        }
        if (j.contains("background_opacity") && j["background_opacity"].is_number()) {
            cfg.backgroundOpacity = std::clamp(j["background_opacity"].get<float>(), 0.60f, 0.98f);
        }
        // Upgrade legacy low-opacity test configs (< 0.88) once to the crisp 94% Obsidian default
        if (cfgVersion < 2) {
            if (cfg.backgroundOpacity < 0.88f) {
                cfg.backgroundOpacity = 0.94f;
            }
            needsMigrationSave = true;
        }
        if (j.contains("pinned") && j["pinned"].is_boolean()) {
            cfg.pinned = j["pinned"].get<bool>();
        }
        if (j.contains("has_saved_position") && j["has_saved_position"].is_boolean()) {
            cfg.hasSavedPosition = j["has_saved_position"].get<bool>();
        }
        if (j.contains("window_x") && j["window_x"].is_number_integer()) {
            cfg.windowX = j["window_x"].get<int>();
        }
        if (j.contains("window_y") && j["window_y"].is_number_integer()) {
            cfg.windowY = j["window_y"].get<int>();
        }
        if (j.contains("window_width") && j["window_width"].is_number_integer()) {
            cfg.windowWidth = std::clamp(j["window_width"].get<int>(), 680, 1800);
        }
        if (j.contains("window_height") && j["window_height"].is_number_integer()) {
            cfg.windowHeight = std::clamp(j["window_height"].get<int>(), 460, 1200);
        }
        if (j.contains("hud_corner") && j["hud_corner"].is_number_integer()) {
            const int c = std::clamp(j["hud_corner"].get<int>(), 0, 3);
            cfg.hudCorner = static_cast<HudCorner>(c);
        }
        if (j.contains("timer_sound_enabled") && j["timer_sound_enabled"].is_boolean()) {
            cfg.timerSoundEnabled = j["timer_sound_enabled"].get<bool>();
        }
    } catch (...) {
        // Keep defaults on malformed settings file
    }

    if (needsMigrationSave) {
        ifs.close();
        SaveAppConfig(paths, cfg);
    }

    return cfg;
}

bool SaveAppConfig(const StoragePaths& paths, const AppConfig& cfg) {
    std::error_code ec;
    std::filesystem::create_directories(paths.dataRoot, ec);

    nlohmann::json j = {
        {"config_version", 2},
        {"server_id", cfg.serverId},
        {"hotkey_modifiers", cfg.hotkeyModifiers},
        {"hotkey_vk", cfg.hotkeyVk},
        {"background_opacity", std::clamp(cfg.backgroundOpacity, 0.60f, 0.98f)},
        {"pinned", cfg.pinned},
        {"has_saved_position", cfg.hasSavedPosition},
        {"window_x", cfg.windowX},
        {"window_y", cfg.windowY},
        {"window_width", cfg.windowWidth},
        {"window_height", cfg.windowHeight},
        {"hud_corner", static_cast<int>(cfg.hudCorner)},
        {"timer_sound_enabled", cfg.timerSoundEnabled},
    };

    const auto tmpPath = paths.settingsFile.wstring() + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        const std::string dump = j.dump(2) + "\n";
        ofs.write(dump.data(), static_cast<std::streamsize>(dump.size()));
        if (!ofs.good()) {
            return false;
        }
    }

    return MoveFileExW(tmpPath.c_str(), paths.settingsFile.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

bool ApplyWindowsAutostart(bool enabled) {
    const auto shortcutPath = GetStartupShortcutPath();
    if (shortcutPath.empty()) {
        return false;
    }

    if (!enabled) {
        std::error_code ec;
        std::filesystem::remove(shortcutPath, ec);
        return !ec;
    }

    const auto exePath = GetExecutablePath();
    if (exePath.empty()) {
        return false;
    }

    Microsoft::WRL::ComPtr<IShellLinkW> shellLink;
    HRESULT hr = CoCreateInstance(
        CLSID_ShellLink,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&shellLink));
    if (FAILED(hr) || !shellLink) {
        return false;
    }

    if (FAILED(shellLink->SetPath(exePath.c_str()))) return false;
    if (FAILED(shellLink->SetArguments(L"--minimized"))) return false;
    if (FAILED(shellLink->SetWorkingDirectory(exePath.parent_path().c_str()))) return false;
    if (FAILED(shellLink->SetDescription(L"Majestic Codex"))) return false;
    if (FAILED(shellLink->SetIconLocation(exePath.c_str(), 0))) return false;

    Microsoft::WRL::ComPtr<IPersistFile> persistFile;
    if (FAILED(shellLink.As(&persistFile)) || !persistFile) {
        return false;
    }

    return SUCCEEDED(persistFile->Save(shortcutPath.c_str(), TRUE));
}

bool QueryWindowsAutostart() {
    const auto shortcutPath = GetStartupShortcutPath();
    if (shortcutPath.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::is_regular_file(shortcutPath, ec);
}

}  // namespace mcodex
