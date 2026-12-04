"""Schema & anti-DDoS-stub validator plus manifest.json SHA-256 generator."""

from __future__ import annotations

import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path
from typing import Any


EXPECTED_SCHEMA_VERSION = 1
VALID_JURISDICTIONS = {"", "R", "F", "R/F"}
VALID_AGG_MODES = {"max", "sum", "sum_capped"}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def validate_server_db(
    db: dict[str, Any],
    min_articles_by_code: dict[str, int] | None = None,
) -> list[str]:
    """Validate generated server JSON against SPEC.md schema and anti-DDoS thresholds."""
    errors: list[str] = []

    if db.get("schema_version") != EXPECTED_SCHEMA_VERSION:
        errors.append(
            f"schema_version должен быть {EXPECTED_SCHEMA_VERSION}, получено: {db.get('schema_version')}"
        )

    server = db.get("server")
    if not isinstance(server, dict):
        errors.append("Отсутствует объект 'server'.")
        return errors

    for req in ("id", "name", "updated_at", "calc_rules"):
        if req not in server:
            errors.append(f"Отсутствует поле server.{req}.")

    calc = server.get("calc_rules", {})
    if isinstance(calc, dict):
        for mode_field in ("stars_mode", "term_mode", "fine_mode"):
            if calc.get(mode_field) not in VALID_AGG_MODES:
                errors.append(f"Некорректное значение server.calc_rules.{mode_field}: {calc.get(mode_field)}")
        for num_field in (
            "max_stars",
            "max_term_minutes",
            "year_to_minutes",
            "month_to_minutes",
            "criminal_record_min_stars",
            "bail_per_star",
        ):
            val = calc.get(num_field)
            if not isinstance(val, int) or val < 0:
                errors.append(f"Поле server.calc_rules.{num_field} должно быть целым >= 0.")
        bail_map = calc.get("bail_by_stars")
        if bail_map is not None:
            if not isinstance(bail_map, dict):
                errors.append("Поле server.calc_rules.bail_by_stars должно быть объектом.")
            else:
                for k, v in bail_map.items():
                    if not str(k).isdigit() or (v is not None and (not isinstance(v, int) or v < 0)):
                        errors.append(f"Некорректная запись server.calc_rules.bail_by_stars['{k}']={v}.")

    timers = db.get("timers")
    if not isinstance(timers, list) or not timers:
        errors.append("Массив 'timers' пуст или отсутствует.")
    else:
        for idx, t in enumerate(timers):
            if not isinstance(t, dict) or not t.get("id") or not t.get("label"):
                errors.append(f"timers[{idx}]: отсутствуют id/label.")
            elif not isinstance(t.get("duration_sec"), int) or t["duration_sec"] <= 0:
                errors.append(f"timers[{idx}]: duration_sec должен быть > 0.")

    codes = db.get("codes")
    if not isinstance(codes, list) or not codes:
        errors.append("Массив 'codes' пуст или отсутствует.")
        return errors

    code_ids: set[str] = set()
    for idx, c in enumerate(codes):
        cid = c.get("id")
        if not cid or not c.get("short_name") or not c.get("name") or not c.get("source_url"):
            errors.append(f"codes[{idx}]: отсутствуют обязательные поля id/short_name/name/source_url.")
        else:
            code_ids.add(cid)

    articles = db.get("articles")
    if not isinstance(articles, list) or not articles:
        errors.append("Массив 'articles' пуст (возможно, сработала DDoS-заглушка).")
        return errors

    counts_by_code: dict[str, int] = {cid: 0 for cid in code_ids}
    seen_article_ids: set[str] = set()
    max_stars = calc.get("max_stars", 5) if isinstance(calc, dict) else 5

    for idx, art in enumerate(articles):
        aid = art.get("id")
        cid = art.get("code")
        if not aid or not cid or not art.get("number"):
            errors.append(f"articles[{idx}]: отсутствуют id/code/number.")
            continue
        if aid in seen_article_ids:
            errors.append(f"Дублирующийся article.id: {aid}")
        seen_article_ids.add(aid)

        if cid not in code_ids:
            errors.append(f"articles[{idx}] ({aid}): неизвестный code '{cid}'.")
        else:
            counts_by_code[cid] += 1

        parts = art.get("parts")
        if not isinstance(parts, list) or not parts:
            errors.append(f"Статья {aid}: массив parts пуст.")
            continue

        for p_idx, part in enumerate(parts):
            jur = part.get("jurisdiction", "")
            if jur not in VALID_JURISDICTIONS:
                errors.append(f"Статья {aid} parts[{p_idx}]: некорректная юрисдикция '{jur}'.")

            pun = part.get("punishment")
            if not isinstance(pun, dict):
                errors.append(f"Статья {aid} parts[{p_idx}]: отсутствует объект punishment.")
                continue

            stars = pun.get("stars", 0)
            if not isinstance(stars, int) or not (0 <= stars <= max_stars):
                errors.append(f"Статья {aid} parts[{p_idx}]: stars={stars} вне [0..{max_stars}].")

            fmin = pun.get("fine_min", 0)
            fmax = pun.get("fine_max", 0)
            if not isinstance(fmin, int) or not isinstance(fmax, int) or fmin < 0 or fmin > fmax:
                errors.append(f"Статья {aid} parts[{p_idx}]: некорректный штраф [{fmin}, {fmax}].")

            for term_key in ("prison_years", "prison_months"):
                tv = pun.get(term_key, 0)
                if not isinstance(tv, int) or tv < 0:
                    errors.append(f"Статья {aid} parts[{p_idx}]: некорректное поле {term_key}={tv}.")

    for cid, count in counts_by_code.items():
        threshold = (min_articles_by_code or {}).get(cid, 1)
        if count < threshold:
            errors.append(
                f"Кодекс '{cid}': найдено {count} статей (минимум по порогу: {threshold}). "
                "Возможна страница-заглушка DDoS или изменение формата шапок статей."
            )

    return errors


def build_manifest(
    data_dir: Path,
    latest_app_version: str = "1.0.0",
    releases_url: str = "https://github.com/dxrk666/Majestic-Codex/releases",
) -> dict[str, Any]:
    """Scan data/servers/*.json and produce data/manifest.json dictionary."""
    servers_dir = data_dir / "servers"
    entries: list[dict[str, Any]] = []

    if servers_dir.is_dir():
        for path in sorted(servers_dir.glob("*.json")):
            payload = json.loads(path.read_text(encoding="utf-8"))
            srv = payload["server"]
            entries.append(
                {
                    "id": srv["id"],
                    "name": srv["name"],
                    "file": f"servers/{path.name}",
                    "sha256": sha256_file(path),
                    "updated_at": srv["updated_at"],
                    "article_count": len(payload.get("articles", [])),
                    "codes": [c["id"] for c in payload.get("codes", [])],
                }
            )

    # Preserve existing app release metadata if manifest already exists
    manifest_path = data_dir / "manifest.json"
    if manifest_path.is_file():
        try:
            old = json.loads(manifest_path.read_text(encoding="utf-8"))
            latest_app_version = old.get("latest_app_version", latest_app_version)
            releases_url = old.get("releases_url", releases_url)
        except Exception:
            pass

    return {
        "schema_version": EXPECTED_SCHEMA_VERSION,
        "latest_app_version": latest_app_version,
        "releases_url": releases_url,
        "generated_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "servers": entries,
    }


def verify_manifest(data_dir: Path) -> list[str]:
    """Verify existing data/manifest.json matches SHA-256 of all files in data/servers/."""
    errors: list[str] = []
    manifest_path = data_dir / "manifest.json"
    if not manifest_path.is_file():
        return [f"Файл {manifest_path} не найден."]

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    servers_dir = data_dir / "servers"
    listed_files: set[str] = set()

    for entry in manifest.get("servers", []):
        rel_file = entry.get("file", "")
        listed_files.add(rel_file)
        full_path = data_dir / rel_file
        if not full_path.is_file():
            errors.append(f"manifest.json ссылается на отсутствующий файл: {rel_file}")
            continue
        actual_sha = sha256_file(full_path)
        if actual_sha != entry.get("sha256"):
            errors.append(
                f"Несовпадение SHA-256 для {rel_file}: manifest={entry.get('sha256')}, actual={actual_sha}"
            )

    if servers_dir.is_dir():
        for path in sorted(servers_dir.glob("*.json")):
            rel = f"servers/{path.name}"
            if rel not in listed_files:
                errors.append(f"Файл {rel} отсутствует в manifest.json.")

    return errors
