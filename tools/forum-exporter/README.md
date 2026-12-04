# Majestic Codex — 1-клик расширение Forum Exporter (Manifest V3)

Локальное расширение для **Microsoft Edge** и **Google Chrome** (без публикации в магазине) для обновления законов за 1 клик без ручного `Ctrl+S`.

## Как работает
1. Вы открываете нужную тему кодекса на `forum.majestic-rp.ru` в обычной вкладке браузера (пройдя стандартную проверку форума).
2. Нажимаете иконку **Majestic Codex** на панели браузера — расширение само определяет сервер и кодекс по `thread_id` из `threads_config.json`.
3. В рамках вашей активной сессии браузера догружает все страницы темы, отбирает **только посты автора темы (ТС)**, сжимает HTML (`gzip`) и отправляет событие `repository_dispatch` (`sync-laws`) в GitHub Actions.
4. Воркфлоу `.github/workflows/sync-laws.yml` запускает `build_db.py --merge-existing`, валидатор, `test_parser.py` и автоматически открывает **Pull Request** с наглядным списком добавленных, удалённых и изменённых статей.

---

## Установка в режиме разработчика (1 минута)

### Microsoft Edge / Google Chrome
1. Откройте `edge://extensions` (в Edge) или `chrome://extensions` (в Chrome).
2. Включите переключатель **Режим разработчика (Developer mode)**.
3. Нажмите **Загрузить распакованное расширение (Load unpacked)** и выберите папку `tools/forum-exporter/`.
4. Закрепите иконку расширения на панели инструментов.

---

## Создание Fine-Grained PAT (минимальные права)
1. На GitHub откройте **Settings → Developer settings → Personal access tokens → Fine-grained tokens → Generate new token**.
2. В разделе **Repository access** выберите **Only select repositories** → ваш репозиторий `dxrk666/Majestic-Codex`.
3. В **Repository permissions** выдайте только:
   - **Contents**: `Read and write` (требуется для `repository_dispatch` и временной ветки на очень больших кодексах);
   - **Metadata**: `Read-only` (выбирается автоматически).
4. Скопируйте токен (`github_pat_...`), откройте попап расширения → **Настройки GitHub**, укажите `dxrk666/Majestic-Codex` и вставьте токен. Токен хранится **исключительно локально** в `chrome.storage.local`.

---

## Добавление нового сервера
Добавьте `thread_id` тем нового сервера в `tools/forum-exporter/threads_config.json` (а конфиг самого сервера — в `data/sources/<server>.json`).
