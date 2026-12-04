#include "app/SingleInstance.h"

namespace mcodex {

namespace {

constexpr wchar_t kMutexName[] = L"Local\\MajesticCodex_SingleInstance_Mutex_v1";
constexpr wchar_t kActivateMsgName[] = L"MajesticCodex_ActivateExisting_v1";

}  // namespace

SingleInstance::SingleInstance() {
    activateMsg_ = RegisterWindowMessageW(kActivateMsgName);
}

SingleInstance::~SingleInstance() {
    if (mutex_ != nullptr) {
        CloseHandle(mutex_);
        mutex_ = nullptr;
    }
}

bool SingleInstance::AcquireOrActivateExisting() {
    mutex_ = CreateMutexW(nullptr, FALSE, kMutexName);
    if (mutex_ == nullptr) {
        return true;
    }

    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(kMainWindowClassName, nullptr); existing != nullptr) {
            DWORD pid = 0;
            GetWindowThreadProcessId(existing, &pid);
            if (pid != 0) {
                AllowSetForegroundWindow(pid);
            }
            if (activateMsg_ != 0) {
                PostMessageW(existing, activateMsg_, 0, 0);
            }
        }
        return false;
    }

    return true;
}

}  // namespace mcodex
