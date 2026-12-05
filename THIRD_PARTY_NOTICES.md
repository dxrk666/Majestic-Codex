# Third-Party Notices & Open-Source Licenses

The original source code of **Majestic Codex** (`src/`, `tests/`, `tools/`, `resources/app.*`, `CMakeLists.txt`) is licensed under the **MIT License** (see [LICENSE](LICENSE)).

The project statically compiles and embeds the following third-party open-source components, each governed by its own license terms listed below.

---

## 1. Compile-Time C/C++ Dependencies (Fetched via CMake `FetchContent`)

### Dear ImGui (`v1.91.8`)
- **Copyright:** Copyright (c) 2014–2025 Omar Cornut
- **License:** MIT License
- **Upstream:** https://github.com/ocornut/imgui

### FreeType (`VER-2-13-3`)
- **Copyright:** Copyright (c) 1996–2024 The FreeType Project (www.freetype.org)
- **License:** FreeType License (FTL) / GNU General Public License v2 (used under FTL)
- **Upstream:** https://github.com/freetype/freetype

### nlohmann/json (`v3.11.3`)
- **Copyright:** Copyright (c) 2013–2023 Niels Lohmann
- **License:** MIT License
- **Upstream:** https://github.com/nlohmann/json

---

## 2. Embedded Font Asset (`resources/fonts/Inter-Regular.ttf`)

### Inter Typeface
- **Copyright:** Copyright (c) 2020 The Inter Project Authors
- **License:** SIL Open Font License 1.1 (OFL-1.1)
- **Upstream:** https://github.com/rsms/inter

---

## 3. Optional Offline Parser Dependencies (`tools/parser/requirements.txt`)

Used exclusively by maintainers during offline/CI law database parsing (never linked into `Majestic_Codex.exe`):
- **Beautiful Soup 4** — MIT License (https://www.crummy.com/software/BeautifulSoup/)
- **Playwright for Python** — Apache License 2.0 (https://github.com/microsoft/playwright-python)
- **Pillow** (`tools/build_icons.py` asset generator only) — MIT-CMU License (https://github.com/python-pillow/Pillow)
