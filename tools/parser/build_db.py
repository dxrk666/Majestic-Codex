#!/usr/bin/env python3
"""
Majestic Codex — Forum Law Parser & Database Builder CLI.

Examples:
  # Fetch all configured codes (UK, AK, DK, PK) for Los Angeles via Playwright
  # and cache raw HTML into tools/parser/.raw_html/los-angeles/
  python tools/parser/build_db.py --server los-angeles --fetch

  # Fetch only UK and AK (with visible browser window if needed)
  python tools/parser/build_db.py --server los-angeles --fetch --codes UK,AK --headed

  # Re-parse offline from cached raw HTML (zero requests to forum)
  python tools/parser/build_db.py --server los-angeles --from-html

  # Validate generated databases & manifest.json (CI mode)
  python tools/parser/build_db.py --validate-only
"""

from __future__ import annotations

import argparse
import json
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

# Ensure sibling modules resolve cleanly when invoked as `python tools/parser/build_db.py`
PARSER_DIR = Path(__file__).resolve().parent
if str(PARSER_DIR) not in sys.path:
    sys.path.insert(0, str(PARSER_DIR))

from fetcher import ForumFetcher, load_raw_html_pages
from law_parser import UnparsedWarning, parse_code_text
from overrides import apply_keywords, apply_server_overrides
from validator import build_manifest, validate_server_db, verify_manifest
from xenforo import extract_op_posts, normalize_typographic_quotes


REPO_ROOT = PARSER_DIR.parent.parent
DEFAULT_DATA_DIR = REPO_ROOT / "data"
DEFAULT_RAW_DIR = PARSER_DIR / ".raw_html"
DEFAULT_REPORTS_DIR = PARSER_DIR / ".reports"


def _utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _load_json(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


def _normalize_quotes_recursive(obj: Any) -> Any:
    if isinstance(obj, str):
        return normalize_typographic_quotes(obj)
    if isinstance(obj, list):
        return [_normalize_quotes_recursive(item) for item in obj]
    if isinstance(obj, dict):
        return {k: _normalize_quotes_recursive(v) for k, v in obj.items()}
    return obj


def _write_json(path: Path, payload: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )


def run_validate_only(data_dir: Path) -> int:
    servers_dir = data_dir / "servers"
    all_errors: list[str] = []

    if not servers_dir.is_dir() or not list(servers_dir.glob("*.json")):
        print("Нет сгенерированных баз в data/servers/*.json для проверки.", file=sys.stderr)
        return 1

    for srv_file in sorted(servers_dir.glob("*.json")):
        db = _load_json(srv_file)
        srv_id = db.get("server", {}).get("id", srv_file.stem)
        source_path = data_dir / "sources" / f"{srv_id}.json"
        min_by_code: dict[str, int] = {}
        if source_path.is_file():
            src = _load_json(source_path)
            for c in src.get("codes", []):
                min_by_code[c["id"]] = int(c.get("min_articles", 1))
        errs = validate_server_db(db, min_articles_by_code=min_by_code)
        if errs:
            all_errors.extend([f"[{srv_file.name}] {e}" for e in errs])
        else:
            print(f"[OK] {srv_file.name}: {len(db.get('articles', []))} статей.")

    m_errs = verify_manifest(data_dir)
    all_errors.extend([f"[manifest.json] {e}" for e in m_errs])

    if all_errors:
        print("\nОшибки валидации:", file=sys.stderr)
        for e in all_errors:
            print(f"  - {e}", file=sys.stderr)
        return 1

    print("[OK] Все базы и data/manifest.json прошли валидацию.")
    return 0


def build_server_database(
    server_id: str,
    mode: str,
    data_dir: Path,
    raw_dir: Path,
    reports_dir: Path,
    from_html_dir: Path | None = None,
    selected_codes: list[str] | None = None,
    headed: bool = False,
    timeout_sec: int = 40,
    skip_validate: bool = False,
    merge_existing: bool = False,
) -> int:
    source_path = data_dir / "sources" / f"{server_id}.json"
    if not source_path.is_file():
        print(f"Ошибка: не найден конфиг сервера {source_path}", file=sys.stderr)
        return 1

    source_cfg = _load_json(source_path)
    keywords_path = data_dir / "overrides" / "keywords.json"
    keywords_cfg = _load_json(keywords_path) if keywords_path.is_file() else {}
    server_ov_path = data_dir / "overrides" / f"{server_id}.json"
    server_ov_cfg = _load_json(server_ov_path) if server_ov_path.is_file() else {}

    all_codes_cfg: list[dict[str, Any]] = source_cfg["codes"]
    if selected_codes:
        want = {c.strip().upper() for c in selected_codes if c.strip()}
        codes_cfg = [c for c in all_codes_cfg if c["id"].upper() in want]
        unknown = want - {c["id"].upper() for c in codes_cfg}
        if unknown:
            print(
                f"Ошибка: неизвестные коды {sorted(unknown)} для сервера '{server_id}'. "
                f"Доступны: {[c['id'] for c in all_codes_cfg]}",
                file=sys.stderr,
            )
            return 1
    else:
        codes_cfg = all_codes_cfg

    now_iso = _utc_now_iso()
    out_codes: list[dict[str, Any]] = []
    out_articles: list[dict[str, Any]] = []
    all_warnings: list[UnparsedWarning] = []
    min_articles_by_code: dict[str, int] = {}

    effective_from_html = from_html_dir or (raw_dir / server_id)

    print(f"=== Majestic Codex DB Builder | Сервер: {source_cfg['server']['name']} ({server_id}) ===")
    print(f"Режим: {mode} | Кодексы: {', '.join(c['id'] for c in codes_cfg)}")

    fetcher_ctx = ForumFetcher(headed=headed, timeout_sec=timeout_sec) if mode == "fetch" else None
    try:
        if fetcher_ctx is not None:
            fetcher_ctx.__enter__()

        for code_cfg in codes_cfg:
            code_id = code_cfg["id"]
            short_name = code_cfg["short_name"]
            url = code_cfg["source_url"]
            has_jur = bool(code_cfg.get("has_jurisdiction", False))
            has_pun = bool(code_cfg.get("has_punishments", True))
            allow_bare = bool(code_cfg.get("allow_bare_numbers", False))
            chap_scoped = bool(code_cfg.get("chapter_scoped_numbers", False))
            allow_punkt = bool(code_cfg.get("allow_punkt_parts", False))
            min_articles_by_code[code_id] = int(code_cfg.get("min_articles", 1))

            print(f"\n--> [{code_id}] {code_cfg['name']}")
            if mode == "fetch":
                assert fetcher_ctx is not None
                save_dir = raw_dir / server_id / code_id
                pages_html = fetcher_ctx.fetch_thread(url, save_dir=save_dir)
                print(f"    Сырой HTML сохранён в: {save_dir} ({len(pages_html)} стр.)")
            else:
                pages_html = load_raw_html_pages(effective_from_html, server_id, code_id)
                print(f"    Загружено из HTML: {len(pages_html)} стр. ({effective_from_html})")

            extracted = extract_op_posts(pages_html)
            print(
                f"    Автор темы (ТС): '{extracted.op_author}' (uid={extracted.op_user_id or 'n/a'}) | "
                f"Постов ТС: {len(extracted.kept_posts)} / {extracted.total_posts} "
                f"(пропущено чужих: {extracted.skipped_posts})"
            )

            articles, warnings = parse_code_text(
                posts_text=[p.text for p in extracted.kept_posts],
                code_id=code_id,
                code_short_name=short_name,
                has_jurisdiction=has_jur,
                has_punishments=has_pun,
                allow_bare_numbers=allow_bare,
                chapter_scoped_numbers=chap_scoped,
                allow_punkt_parts=allow_punkt,
            )
            print(f"    Распознано статей: {len(articles)} | Предупреждений парсинга: {len(warnings)}")

            out_codes.append(
                {
                    "id": code_id,
                    "short_name": short_name,
                    "name": code_cfg["name"],
                    "has_jurisdiction": has_jur,
                    "has_punishments": has_pun,
                    "source_url": url,
                    "updated_at": extracted.latest_timestamp or now_iso,
                }
            )
            out_articles.extend(articles)
            all_warnings.extend(warnings)
    finally:
        if fetcher_ctx is not None:
            fetcher_ctx.__exit__(None, None, None)

    # Enrich keywords and apply manual per-server overrides
    apply_keywords(out_articles, keywords_cfg)
    stale_overrides = apply_server_overrides(out_articles, server_ov_cfg)

    out_server_path = data_dir / "servers" / f"{server_id}.json"

    # Optional single-code merge mode (used by sync-laws.yml when updating 1 thread at a time)
    if merge_existing and selected_codes and out_server_path.is_file():
        existing_db = _load_json(out_server_path)
        updated_ids = {c["id"] for c in out_codes}
        code_order = {c["id"]: idx for idx, c in enumerate(all_codes_cfg)}

        merged_codes_by_id: dict[str, dict[str, Any]] = {
            c["id"]: c for c in existing_db.get("codes", []) if c["id"] not in updated_ids
        }
        for c in out_codes:
            merged_codes_by_id[c["id"]] = c
        out_codes = sorted(
            merged_codes_by_id.values(),
            key=lambda c: code_order.get(c["id"], 999),
        )

        kept_articles = [
            a for a in existing_db.get("articles", []) if a.get("code") not in updated_ids
        ]
        by_code_articles: dict[str, list[dict[str, Any]]] = {}
        for a in kept_articles + out_articles:
            by_code_articles.setdefault(a["code"], []).append(a)
        out_articles = []
        for c in out_codes:
            out_articles.extend(by_code_articles.get(c["id"], []))

        for c in all_codes_cfg:
            if c["id"] in merged_codes_by_id:
                min_articles_by_code.setdefault(c["id"], int(c.get("min_articles", 1)))

        # Re-check overrides against full merged article list to avoid false stale warnings
        stale_overrides = apply_server_overrides(out_articles, server_ov_cfg)

    server_db: dict[str, Any] = _normalize_quotes_recursive(
        {
            "schema_version": 1,
            "server": {
                "id": source_cfg["server"]["id"],
                "name": source_cfg["server"]["name"],
                "updated_at": now_iso,
                "calc_rules": source_cfg["server"]["calc_rules"],
            },
            "timers": source_cfg["timers"],
            "codes": out_codes,
            "articles": out_articles,
            "cheatsheets": source_cfg.get("cheatsheets", []),
        }
    )

    # Write unparsed_warnings report
    reports_dir.mkdir(parents=True, exist_ok=True)
    report_path = reports_dir / f"{server_id}_unparsed.json"
    _write_json(
        report_path,
        {
            "server": server_id,
            "generated_at": now_iso,
            "total_articles": len(out_articles),
            "warning_count": len(all_warnings),
            "stale_overrides": stale_overrides,
            "unparsed_warnings": [w.to_dict() for w in all_warnings],
        },
    )

    print("\n=== Отчёт unparsed_warnings ===")
    print(f"Всего статей: {len(out_articles)} | Предупреждений: {len(all_warnings)}")
    print(f"Подробный отчёт сохранён: {report_path}")
    for w in all_warnings[:25]:
        part_disp = f" {w.part}" if w.part else ""
        preview = w.raw.replace("\n", " ")[:110]
        print(f"  [!] {w.code} {w.article_number}{part_disp} ({w.reason}): {preview}")
    if len(all_warnings) > 25:
        print(f"  ... и ещё {len(all_warnings) - 25} (см. {report_path})")

    if stale_overrides:
        print("\n[!] Неприменённые ключи в overrides (возможно, изменились номера статей):")
        for sk in stale_overrides:
            print(f"  - {sk}")

    # Validate before publishing
    validation_errors = validate_server_db(server_db, min_articles_by_code=min_articles_by_code)
    if validation_errors:
        print("\n[ОШИБКА ВАЛИДАЦИИ]:", file=sys.stderr)
        for err in validation_errors:
            print(f"  - {err}", file=sys.stderr)
        if not skip_validate:
            print(
                "База НЕ записана (защита от неполного/битого парсинга). "
                "Для отладки можно повторить с --skip-validate.",
                file=sys.stderr,
            )
            return 2

    out_server_path = data_dir / "servers" / f"{server_id}.json"
    _write_json(out_server_path, server_db)

    manifest = build_manifest(data_dir)
    manifest_path = data_dir / "manifest.json"
    _write_json(manifest_path, manifest)

    print(f"\n[OK] База записана: {out_server_path}")
    print(f"[OK] Манифест обновлён: {manifest_path}")
    return 0


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="Majestic Codex — сборщик базы законов с форума Majestic RP."
    )
    p.add_argument("--server", default="los-angeles", help="ID сервера из data/sources/<id>.json")

    mode_group = p.add_mutually_exclusive_group(required=True)
    mode_group.add_argument(
        "--fetch",
        action="store_true",
        help="Скачать темы форума через Playwright и сохранить сырой HTML в tools/parser/.raw_html/",
    )
    mode_group.add_argument(
        "--from-html",
        nargs="?",
        const="__DEFAULT__",
        default=None,
        help="Собрать базу офлайн из сохранённого HTML (по умолчанию: tools/parser/.raw_html/<server>)",
    )
    mode_group.add_argument(
        "--validate-only",
        action="store_true",
        help="Только проверить существующие data/servers/*.json и data/manifest.json",
    )

    p.add_argument(
        "--codes",
        default=None,
        help="Список кодов через запятую, например UK,AK (по умолчанию — все кодексы сервера)",
    )
    p.add_argument(
        "--headed",
        action="store_true",
        help="Открыть видимое окно Chromium (удобно при отладке React DDoS Protection)",
    )
    p.add_argument(
        "--timeout",
        type=int,
        default=40,
        help="Таймаут ожидания прохождения DDoS-проверки на страницу, сек (по умолчанию 40)",
    )
    p.add_argument(
        "--data-dir",
        type=Path,
        default=DEFAULT_DATA_DIR,
        help="Путь к папке data/ (по умолчанию: <repo>/data)",
    )
    p.add_argument(
        "--raw-dir",
        type=Path,
        default=DEFAULT_RAW_DIR,
        help="Папка для кэширования сырого HTML (по умолчанию: tools/parser/.raw_html)",
    )
    p.add_argument(
        "--merge-existing",
        action="store_true",
        help="При обновлении части кодексов (--codes) сохранить остальные кодексы из существующего JSON сервера",
    )
    p.add_argument(
        "--skip-validate",
        action="store_true",
        help="Записать JSON даже при предупреждениях/ошибках валидатора (только для локальной отладки)",
    )
    return p.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if hasattr(sys.stderr, "reconfigure"):
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")

    args = parse_args(argv)
    if args.validate_only:
        return run_validate_only(args.data_dir)

    selected_codes = [c.strip() for c in args.codes.split(",") if c.strip()] if args.codes else None
    mode = "fetch" if args.fetch else "from-html"
    from_html_dir: Path | None = None
    if args.from_html is not None and args.from_html != "__DEFAULT__":
        from_html_dir = Path(args.from_html)

    return build_server_database(
        server_id=args.server,
        mode=mode,
        data_dir=args.data_dir,
        raw_dir=args.raw_dir,
        reports_dir=DEFAULT_REPORTS_DIR,
        from_html_dir=from_html_dir,
        selected_codes=selected_codes,
        headed=args.headed,
        timeout_sec=args.timeout,
        skip_validate=args.skip_validate,
        merge_existing=args.merge_existing,
    )


if __name__ == "__main__":
    raise SystemExit(main())
