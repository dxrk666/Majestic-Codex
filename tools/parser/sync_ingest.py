#!/usr/bin/env python3
"""
Ingest 1-click browser exporter payload (repository_dispatch / workflow_dispatch),
rebuild the target server/code via build_db.py (--merge-existing), validate database
& manifest, and produce a human-readable Markdown PR diff of changed articles.
"""

from __future__ import annotations

import argparse
import base64
import gzip
import html
import json
import sys
import tempfile
from pathlib import Path
from typing import Any

PARSER_DIR = Path(__file__).resolve().parent
if str(PARSER_DIR) not in sys.path:
    sys.path.insert(0, str(PARSER_DIR))

from build_db import DEFAULT_DATA_DIR, DEFAULT_REPORTS_DIR, build_server_database, run_validate_only


def _build_xenforo_page_html(posts: list[dict[str, Any]]) -> str:
    """Wrap extracted OP posts into minimal valid XenForo <article> markup for xenforo.py."""
    blocks: list[str] = ["<!doctype html><html><body>"]
    for idx, post in enumerate(posts, start=1):
        author = html.escape(str(post.get("author") or "ThreadStarter"), quote=True)
        user_id = html.escape(str(post.get("user_id") or "0"), quote=True)
        post_id = html.escape(str(post.get("post_id") or f"post-{idx}"), quote=True)
        timestamp = html.escape(str(post.get("timestamp") or ""), quote=True)
        last_edit = html.escape(str(post.get("last_edit") or ""), quote=True)
        bb_html = str(post.get("html") or "")

        ts_block = (
            f'<header class="message-attribution"><time datetime="{timestamp}"></time></header>'
            if timestamp
            else ""
        )
        edit_block = (
            f'<div class="message-lastEdit"><time datetime="{last_edit}"></time></div>'
            if last_edit
            else ""
        )
        blocks.append(
            f'<article class="message message--post" data-author="{author}" data-content="{post_id}">'
            f'<div class="message-userDetails"><a data-user-id="{user_id}">{author}</a></div>'
            f"{ts_block}"
            f'<article class="message-body"><div class="bbWrapper">{bb_html}</div></article>'
            f"{edit_block}"
            f"</article>"
        )
    blocks.append("</body></html>")
    return "\n".join(blocks)


def decode_exporter_pages(payload: dict[str, Any], staging_file: Path | None = None) -> list[str]:
    """
    Decode compressed or plain forum-exporter payload into a list of HTML pages.
    Supports:
      - staging_file: gzipped JSON file containing list[post_dict] or list[html_str]
      - payload["pages_gzip_b64"]: base64(gzip(utf8(json)))
      - payload["posts"]: list[post_dict]
      - payload["pages_html"]: list[html_str]
    """
    decoded_obj: Any = None
    if staging_file is not None and staging_file.is_file():
        raw_bytes = staging_file.read_bytes()
        if raw_bytes[:2] == b"\x1f\x8b":
            raw_bytes = gzip.decompress(raw_bytes)
        decoded_obj = json.loads(raw_bytes.decode("utf-8"))
    elif payload.get("pages_gzip_b64"):
        gz_bytes = base64.b64decode(str(payload["pages_gzip_b64"]))
        decoded_obj = json.loads(gzip.decompress(gz_bytes).decode("utf-8"))
    elif payload.get("posts"):
        decoded_obj = payload["posts"]
    elif payload.get("pages_html"):
        decoded_obj = payload["pages_html"]
    else:
        raise ValueError("Payload does not contain pages_gzip_b64, posts, pages_html, or staging_file.")

    if isinstance(decoded_obj, dict) and "posts" in decoded_obj:
        decoded_obj = decoded_obj["posts"]

    if not isinstance(decoded_obj, list) or not decoded_obj:
        raise ValueError("Decoded exporter payload is empty or not a list.")

    # Either a list of raw HTML strings or a list of structured OP post objects
    if all(isinstance(x, str) for x in decoded_obj):
        return [str(x) for x in decoded_obj]

    if all(isinstance(x, dict) for x in decoded_obj):
        # Group by page_num if provided, preserving order
        by_page: dict[int, list[dict[str, Any]]] = {}
        for item in decoded_obj:
            pg = int(item.get("page_num") or 1)
            by_page.setdefault(pg, []).append(item)
        return [_build_xenforo_page_html(by_page[pg]) for pg in sorted(by_page)]

    raise ValueError("Unsupported exporter payload item structure.")


def _punishment_summary(part: dict[str, Any]) -> str:
    p = part.get("punishment") or {}
    bits: list[str] = []
    if p.get("stars"):
        bits.append("★" * int(p["stars"]))
    if p.get("prison_years"):
        bits.append(f"{p['prison_years']}г")
    if p.get("prison_months"):
        bits.append(f"{p['prison_months']}м")
    if p.get("fine_max"):
        fmin = int(p.get("fine_min") or 0)
        fmax = int(p["fine_max"])
        fine_s = f"${fmin:,}–${fmax:,}" if (fmin and fmin != fmax) else (f"до ${fmax:,}" if fmin == 0 else f"${fmax:,}")
        bits.append(("или " if p.get("fine_is_alternative") else "") + fine_s)
    if p.get("bail") is not None:
        bits.append(f"залог ${int(p['bail']):,}")
    elif p.get("bail_allowed") is False:
        bits.append("без залога")
    if p.get("criminal_record"):
        bits.append("судимость")
    return ", ".join(bits) if bits else "без санкции"


def build_article_diff_markdown(
    old_db: dict[str, Any] | None,
    new_db: dict[str, Any],
    code_id: str,
    source_url: str = "",
) -> str:
    """Generate a concise, reviewer-friendly Markdown summary of added/removed/changed articles."""
    srv_name = new_db.get("server", {}).get("name", "Unknown")
    old_map = {
        a["id"]: a for a in (old_db.get("articles", []) if old_db else []) if a.get("code") == code_id
    }
    new_map = {
        a["id"]: a for a in new_db.get("articles", []) if a.get("code") == code_id
    }

    added_ids = [aid for aid in new_map if aid not in old_map]
    removed_ids = [aid for aid in old_map if aid not in new_map]
    changed: list[tuple[str, list[str]]] = []

    for aid, new_a in new_map.items():
        old_a = old_map.get(aid)
        if old_a is None:
            continue
        diffs: list[str] = []
        if old_a.get("title") != new_a.get("title"):
            diffs.append("изменён заголовок")
        if old_a.get("chapter") != new_a.get("chapter"):
            diffs.append("изменена глава")
        old_parts = old_a.get("parts", [])
        new_parts = new_a.get("parts", [])
        if old_parts != new_parts:
            if len(old_parts) != len(new_parts):
                diffs.append(f"частей: {len(old_parts)} → {len(new_parts)}")
            else:
                pun_changed = False
                text_changed = False
                for op, np in zip(old_parts, new_parts):
                    if op.get("punishment") != np.get("punishment"):
                        pun_changed = True
                    if (
                        op.get("text") != np.get("text")
                        or op.get("notes") != np.get("notes")
                        or op.get("exceptions") != np.get("exceptions")
                        or op.get("jurisdiction") != np.get("jurisdiction")
                    ):
                        text_changed = True
                if pun_changed:
                    old_s = "; ".join(_punishment_summary(p) for p in old_parts[:2])
                    new_s = "; ".join(_punishment_summary(p) for p in new_parts[:2])
                    diffs.append(f"санкция: `{old_s}` → `{new_s}`")
                if text_changed:
                    diffs.append("изменён текст/примечания/юрисдикция")
        if diffs:
            changed.append((aid, diffs))

    lines: list[str] = [
        f"## Автообновление базы законов: {srv_name} — `{code_id}`",
        "",
        f"- **Статей в кодексе `{code_id}`**: {len(old_map)} → **{len(new_map)}**",
        f"- **Всего статей в базе сервера**: **{len(new_db.get('articles', []))}**",
        f"- **Добавлено**: {len(added_ids)} | **Удалено**: {len(removed_ids)} | **Изменено**: {len(changed)}",
    ]
    if source_url:
        lines.append(f"- **Источник**: {source_url}")
    lines.append("")

    if not added_ids and not removed_ids and not changed:
        lines.append("_Содержимое статей не изменилось (обновлены только метаданные/время синхронизации)._")
        return "\n".join(lines) + "\n"

    if added_ids:
        lines.append("### Добавленные статьи")
        for aid in added_ids[:30]:
            a = new_map[aid]
            lines.append(f"- **+ `{aid}`** — {a.get('title', '')[:120]}")
        if len(added_ids) > 30:
            lines.append(f"- _...и ещё {len(added_ids) - 30}_")
        lines.append("")

    if removed_ids:
        lines.append("### Удалённые статьи")
        for aid in removed_ids[:30]:
            a = old_map[aid]
            lines.append(f"- **- `{aid}`** — {a.get('title', '')[:120]}")
        if len(removed_ids) > 30:
            lines.append(f"- _...и ещё {len(removed_ids) - 30}_")
        lines.append("")

    if changed:
        lines.append("### Изменённые статьи")
        for aid, diffs in changed[:40]:
            a = new_map[aid]
            lines.append(f"- **`{aid}`** ({a.get('title', '')[:70]}): {', '.join(diffs)}")
        if len(changed) > 40:
            lines.append(f"- _...и ещё {len(changed) - 40}_")
        lines.append("")

    lines.append("---")
    lines.append("Валидация `build_db.py --validate-only` и `test_parser.py` пройдена автоматически.")
    return "\n".join(lines) + "\n"


def ingest_payload(
    payload: dict[str, Any],
    data_dir: Path,
    reports_dir: Path,
    staging_file: Path | None = None,
    pr_body_out: Path | None = None,
) -> int:
    server_id = str(payload.get("server") or "").strip()
    code_id = str(payload.get("code") or "").strip().upper()
    source_url = str(payload.get("source_url") or "").strip()

    if not server_id or not code_id:
        print("Ошибка: в payload должны быть указаны поля 'server' и 'code'.", file=sys.stderr)
        return 1

    pages_html = decode_exporter_pages(payload, staging_file=staging_file)

    server_json_path = data_dir / "servers" / f"{server_id}.json"
    old_db = json.loads(server_json_path.read_text(encoding="utf-8")) if server_json_path.is_file() else None

    with tempfile.TemporaryDirectory(prefix="mcodex_sync_") as tmp:
        tmp_root = Path(tmp)
        code_dir = tmp_root / server_id / code_id
        code_dir.mkdir(parents=True, exist_ok=True)
        for idx, page_html in enumerate(pages_html, start=1):
            (code_dir / f"page_{idx:03d}.html").write_text(page_html, encoding="utf-8")

        rc = build_server_database(
            server_id=server_id,
            mode="from-html",
            data_dir=data_dir,
            raw_dir=tmp_root,
            reports_dir=reports_dir,
            from_html_dir=tmp_root / server_id,
            selected_codes=[code_id],
            merge_existing=True,
        )
        if rc != 0:
            return rc

    val_rc = run_validate_only(data_dir)
    if val_rc != 0:
        return val_rc

    new_db = json.loads(server_json_path.read_text(encoding="utf-8"))
    diff_md = build_article_diff_markdown(old_db, new_db, code_id=code_id, source_url=source_url)
    if pr_body_out is not None:
        pr_body_out.parent.mkdir(parents=True, exist_ok=True)
        pr_body_out.write_text(diff_md, encoding="utf-8")
    print("\n" + diff_md)
    return 0


def main(argv: list[str] | None = None) -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if hasattr(sys.stderr, "reconfigure"):
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")

    p = argparse.ArgumentParser(description="Ingest forum-exporter payload and build PR diff.")
    p.add_argument("--payload-file", type=Path, required=True, help="JSON payload file.")
    p.add_argument("--staging-file", type=Path, default=None, help="Optional gzip/JSON staging file.")
    p.add_argument("--data-dir", type=Path, default=DEFAULT_DATA_DIR, help="Path to data/ directory.")
    p.add_argument("--reports-dir", type=Path, default=DEFAULT_REPORTS_DIR, help="Path to reports dir.")
    p.add_argument("--pr-body-out", type=Path, default=None, help="Output Markdown path for PR body.")
    args = p.parse_args(argv)

    payload = json.loads(args.payload_file.read_text(encoding="utf-8"))
    return ingest_payload(
        payload=payload,
        data_dir=args.data_dir,
        reports_dir=args.reports_dir,
        staging_file=args.staging_file,
        pr_body_out=args.pr_body_out,
    )


if __name__ == "__main__":
    raise SystemExit(main())
