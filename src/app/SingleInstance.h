#pragma once

#include <Windows.h>

namespace mcodex {

inline constexpr wchar_t kMainWindowClassName[] = L"MajesticCodex_MainOverlay_WndClass";

class SingleInstance {
public:
    SingleInstance();
    ~SingleInstance();

    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;

    // Returns true if this process is the primary instance.
    // If false, notifies the already-running instance to raise its window.
    bool AcquireOrActivateExisting();

    UINT ActivateMessageId() const { return activateMsg_; }

private:
    HANDLE mutex_ = nullptr;
    UINT activateMsg_ = 0;
};

}  // namespace mcodex
