<p align="center">
  <img src="docs/assets/icon_preview.png" alt="Majestic Codex Icon" width="144" />
</p>

<h1 align="center">Majestic Codex</h1>

<p align="center">
  Автономный C++20 оверлей-справочник законов (УК, АК, ДК, ПК), калькулятор задержаний и панель таймеров Процессуального кодекса для игроков государственных структур <b>Majestic RP</b>.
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
  <a href="README_EN.md">English Documentation</a> &bull;
  <a href="https://github.com/dxrk666/Majestic-Codex/releases/latest">Скачать v1.0.0</a> &bull;
  <a href="SECURITY.md">Безопасность</a> &bull;
  <a href="THIRD_PARTY_NOTICES.md">Лицензии 3rd-party</a> &bull;
  <a href="https://github.com/dxrk666/Majestic-Upscaler">Majestic Upscaler</a> &bull;
  <a href="https://github.com/dxrk666/Majestic-Doctor">Majestic Doctor</a>
</p>

> **Автономное настольное окно:** приложение работает как самостоятельный полупрозрачный оверлей Windows (Win32 + Direct3D 11 + DirectComposition + Direct2D) с правами обычного пользователя (`asInvoker`), **никогда** не обращается к процессу, памяти и файлам GTA V / alt:V, не модифицирует системный реестр (0 импортов `ADVAPI32.dll`) и потребляет **0% GPU и 0% CPU** в простое.

---

## Интерфейс

<p align="center">
  <img src="docs/screenshots/overlay-main.jpg" alt="Majestic Codex — основной оверлей (424 статьи, карточка и таймеры ПК)" width="880" />
</p>

<p align="center">
  <img src="docs/screenshots/overlay-search-calc.jpg" alt="Majestic Codex — Spotlight-поиск с авто-раскладкой и калькулятор задержаний" width="880" />
</p>

<p align="center">
  <img src="docs/screenshots/overlay-cheatsheets.jpg" alt="Majestic Codex — вкладка Шпаргалка (Миранда, ордер AS и таблица залога)" width="880" />
</p>

---

## Быстрый старт

1. Скачайте самодостаточный `Majestic_Codex.exe` со страницы [GitHub Releases](https://github.com/dxrk666/Majestic-Codex/releases/latest) (статический CRT `/MT`, внешние DLL и установщик не требуются).
2. *(Опционально)* Сверьте контрольную сумму `SHA-256` с файлом `SHA256SUMS.txt` из релиза:
   ```powershell
   Get-FileHash .\Majestic_Codex.exe -Algorithm SHA256
   ```
3. В настройках графики GTA V выберите режим экрана **«Оконный без рамки» (Windowed Borderless)**.
   > В эксклюзивном полноэкранном режиме (Exclusive Fullscreen) Windows DWM не отображает сторонние окна поверх игры — это штатное поведение ОС.
4. Запустите `Majestic_Codex.exe` и открывайте/скрывайте оверлей клавишей **`Alt + L`** (работает в русской и английской раскладках).
   > **Portable-режим:** по умолчанию настройки и кэш хранятся в `%LOCALAPPDATA%\MajesticCodex\`. Чтобы хранить данные рядом с программой в `data_local\`, создайте пустой файл `portable.flag` возле `Majestic_Codex.exe`.

---

## Возможности

1. **Мгновенный Spotlight-поиск (`< 1 мс` по 424 статьям)**
   - Поиск по номеру статьи и части (`17.1`, `12.8 ч2`, `12 8`, `пк 3.9`).
   - Поиск по разговорным синонимам (`дефик`, `броник`, `встречка`, `оск`, `зот`, `миранда`).
   - **Автоисправление английской раскладки (`EN → RU`):** наберите `jhe;bt` или `ltabr`, не переключая раскладку в GTA V — оверлей сразу поймёт `оружие` / `дефик`.
   - Приоритет статей Особенной части (с реальными санкциями УК/АК/ДК) над справочными статьями Общей части при поиске по словам.

2. **Полная законодательная база сервера Los Angeles (424 статьи)**
   - **Уголовный кодекс (УК — 185 ст.)** с фильтром юрисдикции `Все / R / F`, звёздами розыска, сроками, судимостью и залогом.
   - **Административный кодекс (АК — 86 ст.)** и **Дорожный кодекс (ДК — 74 ст.)** с диапазонами штрафов и примечаниями.
   - **Процессуальный кодекс (ПК — 79 ст.)** с поддержкой нумерации по главам (`Гл. III ст. 9`).
   - Вкладка **«Шпаргалка»** и быстрая кнопка **«Миранда»** в нижней панели: актуальный текст Правила Миранды, уведомление по ордеру типа `AS`, порядок задержания и таблица залога.

3. **Калькулятор задержаний**
   - Расчёт по актуальным правилам сервера Los Angeles: поглощение сроков и звёзд (УК ст. 2.4.2, макс. `5★` / `50 мин`), судимость от `4★` (ст. 2.10), точная таблица залога (ст. 5.5: `1★ = $30,000`, `2★ = $60,000`, `3★ = $90,000`, `4★ = $125,000`, `5★ = без залога`).
   - Переключатель альтернативных наказаний **`Срок / Штраф`** для статей с формулировкой «или уголовный штраф».
   - Копирование списка статей или готовой сводки в буфер обмена за 1 клик.

4. **Таймеры ПК и сквозной мини-HUD (Direct2D)**
   - Пресеты по ПК Гл. III ст. 9: `Адвокат (ответ) 3м`, `Адвокат (приезд) 7м`, `Прокурор 10м`, `Начальство 10м`, `Задержание (лимит) 60м`, а также быстрые `Звонок 3м` и `Конф. беседа 5м`.
   - При сворачивании оверлея активные таймеры отображаются в компактном сквозном мини-HUD в выбранном углу экрана (клики проходят насквозь в игру) с мягким звуковым сигналом по завершении.

5. **Сквозной режим Pin и автообновление базы**
   - Режим **Pin** оставляет окно поверх игры, пропуская клики и поворот камеры напрямую в GTA V.
   - Тихая проверка обновлений базы из `data/manifest.json` через системный `WinHTTP` (`ETag` + проверка целостности `SHA-256` через Windows `BCrypt CNG` + атомарная замена кэша). При отсутствии сети используется встроенная в `.exe` база.

6. **Обновление базы за 1 клик и правки от сообщества**
   - Кнопка **«Сообщить о правке»** внизу карточки статьи открывает предзаполненный GitHub Issue (`.github/ISSUE_TEMPLATE/law_update.yml`) с сервером, кодексом, номером статьи и ссылкой на форум.
   - Локальное расширение Manifest V3 для Edge/Chrome ([`tools/forum-exporter/`](tools/forum-exporter/README.md)) в 1 клик собирает посты автора темы (ТС) в вашей сессии браузера и запускает `sync-laws.yml`, который автоматически валидирует данные и открывает Pull Request с наглядным diff изменённых статей.

---

## Горячие клавиши

| Клавиша | Действие |
| :--- | :--- |
| `Alt + L` *(настраивается)* | Открыть / скрыть оверлей (работает в RU и EN раскладках) |
| `Esc` | Закрыть открытое окно настроек/Миранды или скрыть оверлей с возвратом фокуса в игру |
| `Ctrl + F` | Мгновенно перевести курсор в строку поиска |
| `↑` / `↓` | Навигация по списку найденных статей с клавиатуры |

> **Заметка про UIPI:** приложение запускается строго с правами обычного пользователя (`asInvoker`). Если лаунчер игры запущен от имени администратора, механизм Windows UIPI может ограничивать срабатывание глобальной клавиши поверх окна с повышенными правами — рекомендуется запускать игру без лишних прав администратора.

---

## Сопутствующие проекты

- **[Majestic Upscaler](https://github.com/dxrk666/Majestic-Upscaler)** — ReShade 6 аддон (NVIDIA DLSS / AMD FSR 3.1 / TAA + 3D Motion Vectors) для GTA V Legacy и Majestic RP.
- **[Majestic Doctor](https://github.com/dxrk666/Majestic-Doctor)** — автономная Read-Only утилита диагностики вылетов, конфликтов DLL/модов, `settings.xml` и логов GTA V Legacy / Majestic RP.

---

## Сборка из исходников (Windows x64, MSVC)

Требования: Windows 10/11 (x64), Visual Studio 2022/2026 (MSVC x64, C++20), CMake >= 3.24, Git.

```powershell
git clone https://github.com/dxrk666/Majestic-Codex.git
cd Majestic-Codex
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
python tools/verify_pe.py build/Release/Majestic_Codex.exe
```

Готовый автономный файл (статический CRT `/MT`, 8/8 PE Hardening, без внешних DLL-зависимостей): `build\Release\Majestic_Codex.exe`.

---

## Архитектура

- `src/core/` — чистая C++20-логика: `LawDatabase`, `TextNormalizer` (UTF-8 кириллица и `EN → RU`), `SearchEngine`, `DetentionCalculator`, `TimerManager`, `DatabaseUpdater` (`WinHTTP` + `BCrypt` SHA-256).
- `src/app/` — жизненный цикл Win32-окна (`GetMessageW`, `0% GPU/CPU` в простое), `SingleInstance`, `HotkeyManager` (`RegisterHotKey`), `TrayIcon`, `AppConfig` (JSON-настройки и автозапуск через ярлык `FOLDERID_Startup\Majestic_Codex.lnk`).
- `src/render/` — рендерер на Direct3D 11 + DirectComposition (`DXGI_ALPHA_MODE_PREMULTIPLIED`, `imgui_freetype` + `Inter`, WIC-логотип) и отдельный сквозной `MiniHudWindow` на Direct2D/DirectWrite.
- `src/ui/` — тема «Obsidian Monochrome + Muted Crimson» и интерфейс справочника (`Theme`, `CodexUi`).
- `tools/parser/` & `tools/forum-exporter/` — Python-парсер законов XenForo, валидатор схемы/глифов, генератор `manifest.json` и локальное 1-клик расширение Manifest V3.
- `tests/` — C++20 unit-тесты `CTest` (127 проверок) и Python unit-тесты парсера (`test_parser.py`).

## Дисклеймер

> **Дисклеймер:** **Majestic Codex** — независимый некоммерческий проект от сообщества. Утилита **не является официальным продуктом** и никак не аффилирована с **Majestic RP**, **Rockstar Games**, **Take-Two Interactive** или **alt:V**. Все упомянутые названия и товарные знаки принадлежат их законным правообладателям.
>
> Приложение работает как полностью автономное настольное окно поверх игры (не модифицирует файлы GTA V, не обращается к памяти процесса игры и не даёт игровых преимуществ) и предоставляется «как есть» (**AS IS**) под лицензией MIT без каких-либо гарантий. Законодательная база носит справочный характер — в спорных ситуациях сверяйтесь с официальным разделом форума вашего сервера.

## Безопасность и лицензия

- Подробности контракта изоляции от процесса игры, 8/8 PE Hardening и независимой проверки через `dumpbin` / `tools/verify_pe.py` описаны в [SECURITY.md](SECURITY.md).
- Сведения о сторонних открытых компонентах (`Dear ImGui`, `FreeType`, `nlohmann/json`, `Inter`) вынесены в [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Распространяется под лицензией [MIT](LICENSE).
