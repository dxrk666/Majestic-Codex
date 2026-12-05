# Security Policy & Process-Isolation Contract

## Autonomous Overlay & Zero Game-Interference Guarantee

`Majestic Codex` is engineered as a transparent, verifiable, standalone Windows desktop utility for **Majestic RP** players:

1. **Zero game process interaction:** The application **never** opens a handle to `GTA5.exe`, alt:V, or Majestic Launcher and **never** calls `OpenProcess`, `ReadProcessMemory`, `WriteProcessMemory`, `VirtualAllocEx`, or `CreateRemoteThread`.
2. **Zero game file mutations:** No files inside GTA V, alt:V, ReShade, or Majestic Launcher directories are ever created, modified, renamed, or deleted.
3. **Zero input hooks or automation:** Global toggle hotkeys use exclusively the standard Win32 `RegisterHotKey` API (`SetWindowsHookEx` and `SendInput` are never linked or called).
4. **Zero Windows Registry persistence (`0` `ADVAPI32.dll` imports):** Optional "Start with Windows" functionality creates or removes a standard shortcut (`Majestic_Codex.lnk --minimized`) in the user's `FOLDERID_Startup` folder via `IShellLinkW` + `IPersistFile`. None of `RegOpenKeyExW`, `RegSetValueExW`, or `RegDeleteValueW` are called or imported.
5. **Least privilege:** The embedded application manifest requests `asInvoker` — Administrator / UAC elevation is never requested or needed.
6. **Minimal, verifiable network scope:** The only network requests in the entire application are optional read-only HTTPS `GET` checks (`WinHTTP`) against `https://raw.githubusercontent.com/dxrk666/Majestic-Codex/main/data/` (`manifest.json` with `ETag` and `<server>.json`). Downloaded server databases are verified against their declared `SHA-256` hash using Windows `BCrypt` CNG and schema-validated before atomic replacement (`MoveFileExW`). No telemetry, analytics, or user data is ever uploaded.
7. **Safe external links:** Clicking "Open on Forum" or "Report Correction" strictly validates that the URL begins with `https://` before invoking `ShellExecuteW`.
8. **Zero background GPU/CPU load:** The Win32 message loop blocks on `GetMessageW` with zero polling loops when hidden or idle. Dear ImGui `.ini` and log files are explicitly disabled (`io.IniFilename = nullptr`, `io.LogFilename = nullptr`).

## Binary & Compiler Hardening

Official Release x64 builds are compiled in GitHub Actions with MSVC static CRT (`/MT`) and full PE hardening mitigations:

- **Compiler:** `/W4 /permissive- /sdl /guard:cf /MT /O2 /GL`
- **Linker:** `/SUBSYSTEM:WINDOWS /GUARD:CF /CETCOMPAT /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /DEPENDENTLOADFLAG:0x800 /INCREMENTAL:NO /BREPRO /LTCG`
- **DLL Search Hardening:** `/DEPENDENTLOADFLAG:0x800` (`LOAD_LIBRARY_SEARCH_SYSTEM32`) restricts implicit DLL loading strictly to `System32`, preventing DLL search-order hijacking from the working or executable directory.

## Independent Verification

Anyone can audit the compiled `Majestic_Codex.exe` locally or review the CI logs of `.github/workflows/build.yml`:

```powershell
python tools/verify_pe.py .\Majestic_Codex.exe
```

Or manually via MSVC `dumpbin`:

```powershell
dumpbin /dependents /imports .\Majestic_Codex.exe
dumpbin /headers /loadconfig .\Majestic_Codex.exe
```

Verify that:
- Only 15 standard Windows system DLLs are imported, with **zero** dynamic CRT DLLs (`vcruntime140*.dll`, `msvcp140*.dll`) and **zero** `ADVAPI32.dll` registry calls.
- None of `OpenProcess`, `ReadProcessMemory`, `WriteProcessMemory`, `SetWindowsHookEx`, `SendInput`, `RegOpenKeyExW`, `RegSetValueExW`, or `RegDeleteValueW` appear in `/imports`.
- `/headers` and `/loadconfig` confirm `Dynamic base`, `High Entropy Virtual Addresses`, `NX compatible`, `Control Flow Guard` (`CF instrumented`), `CET compatible`, `0800 Dependent Load Flag`, and `repro`.
- The file's `SHA-256` matches `SHA256SUMS.txt` published alongside the GitHub Release.

## Reporting Security Issues

If you discover a security issue, parser vulnerability, or suspicious behavior, please open a private GitHub Security Advisory or an issue in this repository with reproduction steps.
