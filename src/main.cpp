#include "app/OverlayApp.h"
#include "app/SingleInstance.h"

#include <Windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <cwchar>

namespace {

bool HasCommandLineFlag(const wchar_t* flag) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) return false;
    bool found = false;
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], flag) == 0) {
            found = true;
            break;
        }
    }
    LocalFree(argv);
    return found;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    // Belt-and-suspenders Per-Monitor DPI v2 (also declared in app.manifest)
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    mcodex::SingleInstance singleInstance;
    if (!singleInstance.AcquireOrActivateExisting()) {
        return 0;
    }

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool startMinimized = HasCommandLineFlag(L"--minimized");

    int exitCode = 1;
    {
        mcodex::OverlayApp app(hInstance, singleInstance.ActivateMessageId(), startMinimized);
        if (app.Initialize()) {
            exitCode = app.RunMessageLoop();
        }
    }

    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
    return exitCode;
}
