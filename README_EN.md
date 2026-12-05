<p align="center">
  <img src="docs/assets/icon_preview.png" alt="Majestic Codex Icon" width="144" />
</p>

<h1 align="center">Majestic Codex</h1>

<p align="center">
  Autonomous C++20 Windows x64 overlay for <b>Majestic RP</b> government faction players — instant legal reference (Criminal, Administrative, Traffic &amp; Procedural Codes), detention calculator, and procedural timers with a click-through Direct2D mini-HUD.
</p>

<p align="center">
  <a href="https://github.com/dxrk666/Majestic-Codex/actions/workflows/build.yml"><img src="https://github.com/dxrk666/Majestic-Codex/actions/workflows/build.yml/badge.svg" alt="CI Build" /></a>
  <a href="https://github.com/dxrk666/Majestic-Codex/actions/workflows/data-validate.yml"><img src="https://github.com/dxrk666/Majestic-Codex/actions/workflows/data-validate.yml/badge.svg" alt="Data Validate" /></a>
  <a href="https://github.com/dxrk666/Majestic-Codex/releases/latest"><img src="https://img.shields.io/badge/release-v1.0.0-C24155" alt="Release v1.0.0" /></a>
  <img src="https://img.shields.io/badge/platform-Windows%20x64-0078D6" alt="Windows x64" />
  <a href="SECURITY.md"><img src="https://img.shields.io/badge/idle-0%25%20GPU%20%2F%20CPU-4D9E7A" alt="0% GPU/CPU Idle" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue" alt="MIT License" /></a>
</p>

<p align="center">
  <a href="README.md">Русская документация</a> &bull;
  <a href="https://github.com/dxrk666/Majestic-Codex/releases/latest">Download v1.0.0</a> &bull;
  <a href="SECURITY.md">Security Policy</a> &bull;
  <a href="THIRD_PARTY_NOTICES.md">Third-Party Notices</a> &bull;
  <a href="https://github.com/dxrk666/Majestic-Upscaler">Majestic Upscaler</a> &bull;
  <a href="https://github.com/dxrk666/Majestic-Doctor">Majestic Doctor</a>
</p>

> **Autonomous Desktop Window:** Majestic Codex runs as an unprivileged (`asInvoker`) standalone Windows overlay (Win32 + Direct3D 11 + DirectComposition + Direct2D), **never** accesses the GTA V / alt:V process, memory, or game files, makes **zero** Windows Registry writes (0 `ADVAPI32.dll` imports), and consumes **0% GPU and 0% CPU** while idle.

---

## Interface

<p align="center">
  <img src="docs/screenshots/overlay-main.jpg" alt="Majestic Codex — main overlay (424 articles, detail card, and timers)" width="880" />
</p>

<p align="center">
  <img src="docs/screenshots/overlay-search-calc.jpg" alt="Majestic Codex — Spotlight search with EN-to-RU layout fix and detention calculator" width="880" />
</p>

<p align="center">
  <img src="docs/screenshots/overlay-cheatsheets.jpg" alt="Majestic Codex — Cheatsheets tab (Miranda rights, AS warrant, and bail table)" width="880" />
</p>

---

## Quick Start

1. Download the single self-contained `Majestic_Codex.exe` from [GitHub Releases](https://github.com/dxrk666/Majestic-Codex/releases/latest) (static CRT `/MT`, no installer or external DLLs required).
2. *(Optional)* Verify the `SHA-256` checksum against `SHA256SUMS.txt` from the release:
   ```powershell
   Get-FileHash .\Majestic_Codex.exe -Algorithm SHA256
   ```
3. In GTA V graphics settings, select **Windowed Borderless** display mode.
   > In Exclusive Fullscreen mode, Windows DWM does not composite external desktop windows over the game — this is standard OS behavior.
4. Launch `Majestic_Codex.exe` and toggle the overlay with **`Alt + L`** (works identically on Russian and English keyboard layouts).
   > **Portable mode:** By default, settings and database cache are stored under `%LOCALAPPDATA%\MajesticCodex\`. Create an empty `portable.flag` file next to `Majestic_Codex.exe` to store all state locally in `data_local\`.

---

## Features

1. **Instant Spotlight Search (`< 1 ms` across 424 articles)**
   - Flexible lookup by article and part number (`17.1`, `12.8 ч2`, `12 8`, `пк 3.9`).
   - Colloquial keyword/synonym matching (`дефик`, `броник`, `встречка`, `оск`, `зот`, `миранда`).
   - **Automatic `EN → RU` keyboard layout correction:** typing `jhe;bt` or `ltabr` without switching layouts in GTA V immediately resolves to `оружие` / `дефик`.
   - Actionable Special Part articles with structured punishments rank cleanly ahead of General Part reference notes during word queries.

2. **Full Los Angeles Server Legal Database (424 articles)**
   - **Criminal Code (УК — 185 articles)** with `All / R / F` jurisdiction filter, wanted stars, prison term, criminal record, and bail metadata.
   - **Administrative Code (АК — 86 articles)** and **Traffic Code (ДК — 74 articles)** with fine ranges and statutory notes.
   - **Procedural Code (ПК — 79 articles)** with chapter-scoped numbering (`Гл. III ст. 9`).
   - **Cheatsheets** tab and quick **Miranda** button in the status bar (Miranda warning, AS warrant notice, detention procedure, and bail table).

3. **Detention Calculator**
   - Data-driven server rules (`Los Angeles`): term/star absorption (`max` up to `5★` / `50 min`), criminal record threshold (`4★+`), and exact bail lookup table (`1★ = $30,000`, `2★ = $60,000`, `3★ = $90,000`, `4★ = $125,000`, `5★ = no bail`).
   - Per-article **`Term / Fine`** toggle for offenses carrying an alternative criminal fine.
   - One-click clipboard copy for both compact article lists and full detention summaries.

4. **Procedural Timers & Click-Through Direct2D Mini-HUD**
   - Configurable presets (Lawyer reply 3m / arrival 7m, Prosecutor 10m, Supervisor 10m, Detention limit 60m, Phone call 3m, Confidential talk 5m).
   - When the overlay is hidden, running timers stay visible in a compact click-through Direct2D mini-HUD anchored to your chosen monitor corner, with a gentle synthesized completion chime.

5. **Click-Through Pin Mode & Silent Database Updates**
   - **Pin mode** keeps the overlay visible over the game while forwarding mouse clicks and camera movement directly to GTA V.
   - Background `WinHTTP` check against `data/manifest.json` using `ETag`, `BCrypt` CNG `SHA-256` verification, and atomic cache swap. Offline fallback database is embedded in the executable.

6. **1-Click Law Sync & Community Corrections**
   - The **Report Correction** button inside every article card opens a pre-filled GitHub Issue (`.github/ISSUE_TEMPLATE/law_update.yml`) with server, code, article number, and forum thread URL.
   - A local Manifest V3 browser extension ([`tools/forum-exporter/`](tools/forum-exporter/README.md)) exports thread-starter posts from `forum.majestic-rp.ru` directly to `.github/workflows/sync-laws.yml`, which validates the updated JSON and opens a Pull Request with an article-level diff.

---

## Hotkeys

| Shortcut | Action |
| :--- | :--- |
| `Alt + L` *(customizable)* | Show / hide the overlay (RU & EN layout independent) |
| `Esc` | Close an open modal or hide the overlay and restore focus to the game |
| `Ctrl + F` | Focus the Spotlight search input |
| `↑` / `↓` | Navigate search results via keyboard |

> **UIPI Note:** Majestic Codex runs strictly unprivileged (`asInvoker`). If your game launcher is run as Administrator, Windows UIPI may block global hotkeys while the elevated game window is focused. Running the game without unnecessary elevation resolves this automatically.

---

## Companion Projects

- **[Majestic Upscaler](https://github.com/dxrk666/Majestic-Upscaler)** — ReShade 6 add-on (NVIDIA DLSS / AMD FSR 3.1 / TAA + 3D Motion Vectors) for GTA V Legacy & Majestic RP.
- **[Majestic Doctor](https://github.com/dxrk666/Majestic-Doctor)** — Standalone read-only diagnostic utility for GTA V Legacy, ReShade 6 & Majestic RP crash logs, DLL conflicts, and `settings.xml`.

---

## Building from Source (Windows x64, MSVC)

Prerequisites: Windows 10/11 (x64), Visual Studio 2022/2026 (MSVC x64, C++20), CMake >= 3.24, Git.

```powershell
git clone https://github.com/dxrk666/Majestic-Codex.git
cd Majestic-Codex
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
python tools/verify_pe.py build/Release/Majestic_Codex.exe
```

The single self-contained static-CRT (`/MT`) executable is produced at `build\Release\Majestic_Codex.exe`.

---

## Architecture

- `src/core/` — pure C++20 domain engine (`LawDatabase`, `TextNormalizer`, `SearchEngine`, `DetentionCalculator`, `TimerManager`, `DatabaseUpdater`).
- `src/app/` — event-driven Win32 shell (`GetMessageW`, `0% GPU/CPU` idle), `SingleInstance`, `HotkeyManager` (`RegisterHotKey`), `TrayIcon`, and `AppConfig` (JSON settings + `FOLDERID_Startup` shortcut autostart).
- `src/render/` — Direct3D 11 + DirectComposition renderer (`DXGI_ALPHA_MODE_PREMULTIPLIED`, `imgui_freetype` + `Inter`, WIC logo texture) and click-through Direct2D/DirectWrite `MiniHudWindow`.
- `src/ui/` — "Obsidian Monochrome + Muted Crimson" theme and Dear ImGui UI (`Theme`, `CodexUi`).
- `tools/parser/` & `tools/forum-exporter/` — XenForo Python parser, schema/glyph validator, `manifest.json` generator, and local Manifest V3 browser exporter.
- `tests/` — C++20 `CTest` suite (127 assertions) and Python parser unit tests (`test_parser.py`).

## Disclaimer

> **Disclaimer:** **Majestic Codex** is an independent, non-commercial community project. It is **not an official product** and is not affiliated with, endorsed by, or associated with **Majestic RP**, **Rockstar Games**, **Take-Two Interactive**, or **alt:V**. All product names, logos, and trademarks are property of their respective owners.
>
> The application operates strictly as an autonomous desktop overlay (it does not modify game files, access game process memory, or provide gameplay advantages) and is provided **"AS IS"** under the MIT License without warranties of any kind. Legislation data is provided for convenience — always refer to your server's official forum section in case of disputes.

## Security & License

- Process-isolation guarantees, 8/8 PE hardening flags, and independent `dumpbin` / `tools/verify_pe.py` verification instructions are documented in [SECURITY.md](SECURITY.md).
- Open-source third-party library and font notices are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Licensed under the [MIT License](LICENSE).
