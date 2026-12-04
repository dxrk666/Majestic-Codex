"""Keyword enrichment (by_article + by_stem) and manual per-server override merging."""

from __future__ import annotations

from typing import Any


_CYR_CODE_ALIASES = {
    "УК": "UK",
    "АК": "AK",
    "ДК": "DK",
    "ПК": "PK",
}


def normalize_ru(text: str) -> str:
    return text.lower().replace("ё", "е")


def _normalize_article_key(key: str) -> str:
    if ":" not in key:
        return key
    code, rest = key.split(":", 1)
    code_up = code.strip().upper()
    code_norm = _CYR_CODE_ALIASES.get(code_up, code_up)
    return f"{code_norm}:{rest.strip()}"


def apply_keywords(articles: list[dict[str, Any]], keywords_cfg: dict[str, Any]) -> None:
    """Enrich articles[].keywords from by_article and by_stem dictionaries without duplicates."""
    raw_by_article: dict[str, list[str]] = keywords_cfg.get("by_article", {})
    by_article = {_normalize_article_key(k): v for k, v in raw_by_article.items()}
    by_stem: list[tuple[str, list[str]]] = [
        (normalize_ru(stem), syns) for stem, syns in keywords_cfg.get("by_stem", {}).items()
    ]

    for art in articles:
        art_id = art["id"]
        seen: set[str] = set()
        merged: list[str] = []

        def add_kw(items: list[str]) -> None:
            for kw in items:
                kw_clean = kw.strip()
                if not kw_clean:
                    continue
                norm = normalize_ru(kw_clean)
                if norm not in seen:
                    seen.add(norm)
                    merged.append(kw_clean)

        add_kw(art.get("keywords", []))
        add_kw(by_article.get(art_id, []))

        haystack_chunks = [art.get("title", "")]
        for part in art.get("parts", []):
            haystack_chunks.append(part.get("text", ""))
            haystack_chunks.extend(part.get("notes", []))
        haystack = normalize_ru(" ".join(haystack_chunks))

        for stem, syns in by_stem:
            if stem and stem in haystack:
                add_kw(syns)

        art["keywords"] = merged


def apply_server_overrides(
    articles: list[dict[str, Any]], overrides_cfg: dict[str, Any]
) -> list[str]:
    """
    Merge manual per-server overrides into parsed articles/parts.
    Returns a list of stale override keys that matched no article/part.
    """
    stale_keys: list[str] = []
    art_map = {a["id"]: a for a in articles}

    art_overrides: dict[str, dict[str, Any]] = overrides_cfg.get("articles", {})
    for raw_key, patch in art_overrides.items():
        key = _normalize_article_key(raw_key)
        target = art_map.get(key)
        if target is None:
            stale_keys.append(f"articles.{raw_key}")
            continue
        if "title" in patch:
            target["title"] = patch["title"]
        if "keywords" in patch:
            target["keywords"] = list(patch["keywords"])
        if "add_keywords" in patch:
            existing = {normalize_ru(k) for k in target.get("keywords", [])}
            for kw in patch["add_keywords"]:
                if normalize_ru(kw) not in existing:
                    target.setdefault("keywords", []).append(kw)
                    existing.add(normalize_ru(kw))

    part_overrides: dict[str, dict[str, Any]] = overrides_cfg.get("parts", {})
    for raw_key, patch in part_overrides.items():
        parts_split = raw_key.split(":", 2)
        if len(parts_split) != 3:
            stale_keys.append(f"parts.{raw_key} (invalid key format, expected CODE:NUMBER:PART)")
            continue
        art_key = _normalize_article_key(f"{parts_split[0]}:{parts_split[1]}")
        part_label = parts_split[2].strip()

        target_art = art_map.get(art_key)
        if target_art is None:
            stale_keys.append(f"parts.{raw_key}")
            continue

        target_part = next(
            (p for p in target_art.get("parts", []) if p.get("part", "") == part_label),
            None,
        )
        if target_part is None:
            stale_keys.append(f"parts.{raw_key}")
            continue

        for field_name in ("jurisdiction", "text", "notes", "exceptions"):
            if field_name in patch:
                target_part[field_name] = patch[field_name]
        if "punishment" in patch and isinstance(patch["punishment"], dict):
            target_part.setdefault("punishment", {}).update(patch["punishment"])

    return stale_keys
