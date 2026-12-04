"""Playwright multi-page XenForo fetcher + offline raw HTML reader."""

from __future__ import annotations

import json
import re
import time
from datetime import datetime, timezone
from pathlib import Path

from xenforo import (
    DDoSProtectionError,
    extract_max_page,
    extract_next_page_url,
    looks_like_ddos_stub,
)


DEFAULT_USER_AGENT = (
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
    "AppleWebKit/537.36 (KHTML, like Gecko) "
    "Chrome/131.0.0.0 Safari/537.36"
)


def _natural_page_sort_key(path: Path) -> tuple[int, str]:
    m = re.search(r"(\d+)", path.stem)
    return (int(m.group(1)) if m else 0, path.name.lower())


def load_raw_html_pages(from_html_dir: Path, server_id: str, code_id: str) -> list[str]:
    """
    Load saved HTML pages for a specific code from disk.

    Supported directory layouts:
      1. <from_html_dir>/<code_id>/page_*.html (exact --fetch output when pointing to .raw_html/<server>)
      2. <from_html_dir>/<server_id>/<code_id>/page_*.html (pointing to .raw_html root)
      3. <from_html_dir>/<code_id>.html (single manually saved HTML page)
      4. <from_html_dir>/<code_id>_*.html (multiple manually saved pages)
    """
    candidates_dirs = [
        from_html_dir / code_id,
        from_html_dir / code_id.lower(),
        from_html_dir / server_id / code_id,
        from_html_dir / server_id / code_id.lower(),
    ]
    for d in candidates_dirs:
        if d.is_dir():
            files = sorted(
                [p for p in d.iterdir() if p.is_file() and p.suffix.lower() in (".html", ".htm")],
                key=_natural_page_sort_key,
            )
            if files:
                return [p.read_text(encoding="utf-8", errors="replace") for p in files]

    # Single or prefixed HTML files directly in from_html_dir
    if from_html_dir.is_dir():
        prefix_files = sorted(
            [
                p
                for p in from_html_dir.iterdir()
                if p.is_file()
                and p.suffix.lower() in (".html", ".htm")
                and (
                    p.stem.casefold() == code_id.casefold()
                    or p.stem.casefold().startswith(f"{code_id.casefold()}_")
                    or p.stem.casefold().startswith(f"{code_id.casefold()}-")
                )
            ],
            key=_natural_page_sort_key,
        )
        if prefix_files:
            return [p.read_text(encoding="utf-8", errors="replace") for p in prefix_files]

    raise FileNotFoundError(
        f"Не найдены HTML-файлы для кодекса '{code_id}' в '{from_html_dir}'. "
        f"Ожидается папка '{from_html_dir / code_id}' с файлами page_001.html..."
    )


class ForumFetcher:
    """
    Fetches XenForo threads via Playwright Chromium, waits for React DDoS JS
    verification, traverses ALL thread pages, and caches raw HTML to disk.
    """

    def __init__(
        self,
        headed: bool = False,
        timeout_sec: int = 40,
        page_delay_sec: float = 1.2,
        max_pages: int = 50,
    ) -> None:
        self.headed = headed
        self.timeout_ms = timeout_sec * 1000
        self.page_delay_sec = page_delay_sec
        self.max_pages = max_pages
        self._pw = None
        self._browser = None
        self._context = None
        self._page = None

    def __enter__(self) -> ForumFetcher:
        try:
            from playwright.sync_api import sync_playwright  # type: ignore
        except ImportError as exc:
            raise RuntimeError(
                "Пакет 'playwright' не установлен. Установите зависимости:\n"
                "  pip install -r tools/parser/requirements.txt\n"
                "  playwright install chromium"
            ) from exc

        self._pw = sync_playwright().start()
        self._browser = self._pw.chromium.launch(headless=not self.headed)
        self._context = self._browser.new_context(
            viewport={"width": 1280, "height": 840},
            locale="ru-RU",
            user_agent=DEFAULT_USER_AGENT,
        )
        self._page = self._context.new_page()
        self._page.set_default_timeout(self.timeout_ms)
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        if self._context is not None:
            self._context.close()
        if self._browser is not None:
            self._browser.close()
        if self._pw is not None:
            self._pw.stop()

    def _fetch_single_page(self, url: str) -> tuple[str, str]:
        assert self._page is not None
        self._page.goto(url, wait_until="domcontentloaded", timeout=self.timeout_ms)

        # Wait until XenForo thread content appears (after React DDoS JS challenge redirects/reloads)
        try:
            self._page.wait_for_selector(".message-body .bbWrapper", timeout=self.timeout_ms)
        except Exception as exc:
            html_snapshot = self._page.content()
            if looks_like_ddos_stub(html_snapshot):
                raise DDoSProtectionError(
                    f"Не удалось пройти React DDoS Protection за {self.timeout_ms // 1000}с на {url}. "
                    "Попробуйте запустить с флагом --headed или сохранить HTML вручную и использовать --from-html."
                ) from exc
            raise RuntimeError(
                f"На странице {url} не появился блок .message-body .bbWrapper за {self.timeout_ms // 1000}с."
            ) from exc

        # Give minor dynamic content a tiny settle window
        self._page.wait_for_timeout(400)
        return self._page.content(), self._page.url

    def fetch_thread(self, url: str, save_dir: Path | None = None) -> list[str]:
        """Fetch all pages of a XenForo thread and optionally save raw HTML snapshots."""
        pages_html: list[str] = []
        visited: set[str] = set()
        current_url: str | None = url
        page_idx = 0

        if save_dir is not None:
            save_dir.mkdir(parents=True, exist_ok=True)
            # Remove stale page snapshots from previous fetches
            for old_file in save_dir.glob("page_*.html"):
                old_file.unlink(missing_ok=True)

        est_total = 1
        while current_url and page_idx < self.max_pages:
            norm_url = current_url.split("#", 1)[0]
            if norm_url in visited:
                break
            visited.add(norm_url)
            page_idx += 1

            print(f"    [fetch] Страница {page_idx}/{est_total}: {norm_url}")
            html, final_url = self._fetch_single_page(norm_url)
            visited.add(final_url.split("#", 1)[0])
            pages_html.append(html)

            if page_idx == 1:
                est_total = extract_max_page(html)

            if save_dir is not None:
                out_file = save_dir / f"page_{page_idx:03d}.html"
                out_file.write_text(html, encoding="utf-8")

            next_url = extract_next_page_url(html, final_url)
            if next_url and next_url.split("#", 1)[0] not in visited:
                current_url = next_url
                if self.page_delay_sec > 0:
                    time.sleep(self.page_delay_sec)
            else:
                current_url = None

        if save_dir is not None:
            meta = {
                "source_url": url,
                "fetched_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
                "page_count": len(pages_html),
            }
            (save_dir / "meta.json").write_text(
                json.dumps(meta, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
            )

        return pages_html
