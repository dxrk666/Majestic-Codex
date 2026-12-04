"""Unit tests for Majestic Codex forum parser, XenForo extractor, overrides, and validator."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

PARSER_DIR = Path(__file__).resolve().parent.parent
if str(PARSER_DIR) not in sys.path:
    sys.path.insert(0, str(PARSER_DIR))

from build_db import build_server_database
from law_parser import parse_code_text, parse_punishment
from overrides import apply_keywords, apply_server_overrides
from sync_ingest import ingest_payload
from validator import build_manifest, validate_server_db, verify_manifest
from xenforo import (
    DDoSProtectionError,
    extract_max_page,
    extract_next_page_url,
    extract_op_posts,
    normalize_typographic_quotes,
)


# Exact Unicode codepoint ranges loaded by src/render/DCompRenderer.cpp (BuildGlyphRanges + Segoe UI Symbol fallback)
LOADED_FONT_RANGES: tuple[tuple[int, int], ...] = (
    (0x0020, 0x00FF),  # ImGui GetGlyphRangesDefault (Basic Latin + Latin-1 Supplement: « » §)
    (0x0400, 0x052F),  # Cyrillic + Cyrillic Supplement
    (0x2DE0, 0x2DFF),  # Cyrillic Extended-A
    (0xA640, 0xA69F),  # Cyrillic Extended-B
    (0x2010, 0x2027),  # General Punctuation (‐ – — ‘ ’ “ ” „ • …)
    (0x20BD, 0x20BD),  # ₽
    (0x2116, 0x2116),  # №
    (0x2190, 0x21BA),  # Arrows (← ↑ → ↓ ↗ ↺)
    (0x25B6, 0x25CF),  # Geometric indicators (▶ ▾ ●)
    (0x2605, 0x2606),  # Stars (★ ☆)
    (0x2713, 0x2715),  # Check / cross (✓ ✔ ✕)
)


def _is_codepoint_in_font_atlas(cp: int) -> bool:
    if cp in (0x09, 0x0A, 0x0D):  # whitespace controls
        return True
    return any(lo <= cp <= hi for lo, hi in LOADED_FONT_RANGES)


PAGE_1_HTML = """<!doctype html>
<html>
<head>
  <link rel="next" href="/threads/ugolovnyi-kodeks-shtata-san-andreas.3637184/page-2">
</head>
<body>
  <ul class="pageNav-main">
    <li><a href="/threads/ugolovnyi-kodeks-shtata-san-andreas.3637184/page-2">2</a></li>
  </ul>
  <article class="message message--post js-post" data-author="Governor LA" data-content="post-1001">
    <div class="message-cell message-cell--user">
      <div class="message-userDetails">
        <h4 class="message-name"><a href="/members/gov.777/" data-user-id="777">Governor LA</a></h4>
      </div>
    </div>
    <div class="message-cell message-cell--main">
      <header class="message-attribution"><time datetime="2026-03-01T10:00:00+03:00"></time></header>
      <div class="message-content">
        <article class="message-body">
          <div class="bbWrapper">
            <b>Раздел I. Общая часть</b><br>
            <b>Статья 1.6</b> Основные принципы закона.<br>
            Закон един для всех граждан штата.<br><br>
            <div class="bbCodeSpoiler">
              <button class="bbCodeSpoiler-button"><span>Глава 6. Преступления против жизни</span></button>
              <div class="bbCodeSpoiler-content">
                <b>УК 6.1</b> (R) Нанесение телесных повреждений.<br>
                Наказание: ★★ до 2-х лет лишения свободы, или же уголовный штраф от 10.000$ до 20.000$.<br>
                Примечание 1: Учитывается умысел.<br>
                Исключение 1: Необходимая самооборона.<br><br>
                <b>Статья 12.8.1.</b> Незаконный оборот оружия и спецсредств.<br>
                ч. 1 (R/F) Незаконное хранение оружия.<br>
                ★★★ 3 года лишения свободы, или уголовный штраф $20,000 - $40,000.<br>
                ч.2. (F) Незаконное хранение спецсредств государственного образца (дефибриллятор, бронежилет).<br>
                Наказание: ★★★★ 4 года лишения свободы. Судимость: Да. Выход под залог: $100,000.<br>
                Примечание: Относится к гос. имуществу.<br>
              </div>
            </div>
          </div>
        </article>
      </div>
      <div class="message-lastEdit"><time datetime="2026-03-10T18:30:00+03:00"></time></div>
    </div>
  </article>

  <!-- Reply from another user (MUST be ignored!) -->
  <article class="message message--post js-post" data-author="RandomCommenter" data-content="post-1002">
    <div class="message-cell message-cell--user">
      <div class="message-userDetails">
        <h4 class="message-name"><a href="/members/random.999/" data-user-id="999">RandomCommenter</a></h4>
      </div>
    </div>
    <div class="message-cell message-cell--main">
      <div class="message-content">
        <article class="message-body">
          <div class="bbWrapper">
            Статья 99.9. Фейковая статья от комментатора!<br>
            Наказание: ★★★★★ 5 лет лишения свободы.
          </div>
        </article>
      </div>
    </div>
  </article>
</body>
</html>
"""

PAGE_2_HTML = """<!doctype html>
<html>
<head></head>
<body>
  <!-- Second OP post on page 2 (MUST be included!) -->
  <article class="message message--post js-post" data-author="Governor LA" data-content="post-2001">
    <div class="message-cell message-cell--user">
      <div class="message-userDetails">
        <h4 class="message-name"><a href="/members/gov.777/" data-user-id="777">Governor LA</a></h4>
      </div>
    </div>
    <div class="message-cell message-cell--main">
      <header class="message-attribution"><time datetime="2026-03-11T12:00:00+03:00"></time></header>
      <div class="message-content">
        <article class="message-body">
          <div class="bbWrapper">
            Глава 17. Преступления против власти<br>
            Статья 17.1. (F) Посягательство на жизнь сотрудника правоохранительного органа.<br>
            Наказание: ★★★★★ 5 лет лишения свободы. Выход под залог запрещён. Судимость: Да.<br><br>
            Статья 4. Нестандартное наказание.<br>
            Наказание: Предупреждение либо изъятие лицензии.<br>
          </div>
        </article>
      </div>
    </div>
  </article>
</body>
</html>
"""

AK_PAGE_1_HTML = """<!doctype html>
<html>
<body>
  <article class="message message--post" data-author="Governor LA" data-content="post-3001">
    <div class="message-userDetails"><a data-user-id="777">Governor LA</a></div>
    <article class="message-body">
      <div class="bbWrapper">
        Статья 2.2. Мелкое хулиганство в общественных местах.<br>
        Наказание: административный штраф от 3.000$ до 7.000$.<br><br>
        Статья 5.1. Оскорбление гражданина.<br>
        Наказывается штрафом $5000 либо до 10-ти месяцев заключения.<br>
      </div>
    </article>
  </article>
</body>
</html>
"""


class TestXenForoExtraction(unittest.TestCase):
    def test_pagination_and_op_filtering(self) -> None:
        base_url = "https://forum.majestic-rp.ru/threads/ugolovnyi-kodeks-shtata-san-andreas.3637184/"
        next_url = extract_next_page_url(PAGE_1_HTML, base_url)
        self.assertEqual(
            next_url,
            "https://forum.majestic-rp.ru/threads/ugolovnyi-kodeks-shtata-san-andreas.3637184/page-2",
        )
        self.assertIsNone(extract_next_page_url(PAGE_2_HTML, next_url))
        self.assertEqual(extract_max_page(PAGE_1_HTML), 2)

        res = extract_op_posts([PAGE_1_HTML, PAGE_2_HTML])
        self.assertEqual(res.op_author, "Governor LA")
        self.assertEqual(res.op_user_id, "777")
        self.assertEqual(res.total_posts, 3)
        self.assertEqual(len(res.kept_posts), 2)
        self.assertEqual(res.skipped_posts, 1)
        combined = "\n".join(p.text for p in res.kept_posts)
        self.assertIn("Статья 17.1.", combined)
        self.assertNotIn("Статья 99.9.", combined)

    def test_ddos_stub_rejected(self) -> None:
        ddos_html = "<html><body><h1>DDoS protection by React</h1><p>Checking your browser...</p></body></html>"
        with self.assertRaises(DDoSProtectionError):
            extract_op_posts([ddos_html])


class TestLawParser(unittest.TestCase):
    def test_uk_parsing_and_warnings(self) -> None:
        res = extract_op_posts([PAGE_1_HTML, PAGE_2_HTML])
        articles, warnings = parse_code_text(
            posts_text=[p.text for p in res.kept_posts],
            code_id="UK",
            code_short_name="УК",
            has_jurisdiction=True,
            has_punishments=True,
        )
        by_num = {a["number"]: a for a in articles}
        self.assertEqual(set(by_num.keys()), {"1.6", "6.1", "12.8.1", "17.1", "4"})

        # УК 6.1 (without word "Статья", alternative fine, note + exception)
        a61 = by_num["6.1"]
        self.assertEqual(len(a61["parts"]), 1)
        p61 = a61["parts"][0]
        self.assertEqual(p61["part"], "")
        self.assertEqual(p61["jurisdiction"], "R")
        self.assertEqual(p61["punishment"]["stars"], 2)
        self.assertEqual(p61["punishment"]["prison_years"], 2)
        self.assertEqual(p61["punishment"]["fine_min"], 10000)
        self.assertEqual(p61["punishment"]["fine_max"], 20000)
        self.assertTrue(p61["punishment"]["fine_is_alternative"])
        self.assertEqual(len(p61["notes"]), 1)
        self.assertEqual(len(p61["exceptions"]), 1)

        # Статья 12.8.1 (two parts: ч.1 R/F alternative, ч.2 F bail + criminal_record)
        a1281 = by_num["12.8.1"]
        self.assertEqual(len(a1281["parts"]), 2)
        p1, p2 = a1281["parts"]
        self.assertEqual(p1["part"], "ч.1")
        self.assertEqual(p1["jurisdiction"], "R/F")
        self.assertEqual(p1["punishment"]["stars"], 3)
        self.assertEqual(p1["punishment"]["prison_years"], 3)
        self.assertEqual(p1["punishment"]["fine_min"], 20000)
        self.assertEqual(p1["punishment"]["fine_max"], 40000)
        self.assertTrue(p1["punishment"]["fine_is_alternative"])

        self.assertEqual(p2["part"], "ч.2")
        self.assertEqual(p2["jurisdiction"], "F")
        self.assertEqual(p2["punishment"]["stars"], 4)
        self.assertEqual(p2["punishment"]["prison_years"], 4)
        self.assertEqual(p2["punishment"]["fine_max"], 0)  # Bail must NOT leak into fine!
        self.assertEqual(p2["punishment"]["bail"], 100000)
        self.assertTrue(p2["punishment"]["bail_allowed"])
        self.assertTrue(p2["punishment"]["criminal_record"])
        self.assertEqual(len(p2["notes"]), 1)

        # Статья 17.1 (bail denied)
        p171 = by_num["17.1"]["parts"][0]
        self.assertEqual(p171["jurisdiction"], "F")
        self.assertEqual(p171["punishment"]["stars"], 5)
        self.assertFalse(p171["punishment"]["bail_allowed"])
        self.assertTrue(p171["punishment"]["criminal_record"])

        # Статья 4 should trigger unparsed_warning (raw preserved!)
        self.assertEqual(len(warnings), 1)
        self.assertEqual(warnings[0].article_number, "4")
        self.assertIn("Предупреждение", by_num["4"]["parts"][0]["punishment"]["raw"])

    def test_ak_months_and_fines(self) -> None:
        res = extract_op_posts([AK_PAGE_1_HTML])
        articles, warnings = parse_code_text(
            posts_text=[p.text for p in res.kept_posts],
            code_id="AK",
            code_short_name="АК",
            has_jurisdiction=False,
            has_punishments=True,
        )
        self.assertEqual(len(warnings), 0)
        by_num = {a["number"]: a for a in articles}
        self.assertEqual(by_num["2.2"]["parts"][0]["punishment"]["fine_min"], 3000)
        self.assertEqual(by_num["2.2"]["parts"][0]["punishment"]["fine_max"], 7000)
        p51 = by_num["5.1"]["parts"][0]["punishment"]
        self.assertEqual(p51["fine_min"], 5000)
        self.assertEqual(p51["fine_max"], 5000)
        self.assertEqual(p51["prison_months"], 10)
        self.assertTrue(p51["fine_is_alternative"])

    def test_calendar_year_not_parsed_as_prison_term(self) -> None:
        pun, warns = parse_punishment(
            "Наказание: штраф $5,000 (в редакции от 2025 года).",
            code_id="AK",
            article_number="1.1",
            part_label="",
        )
        self.assertEqual(pun["prison_years"], 0)
        self.assertEqual(pun["fine_min"], 5000)
        self.assertEqual(len(warns), 0)

    def test_cumulative_vs_alternative_fine(self) -> None:
        cum, _ = parse_punishment(
            "Наказание: ★★★ 3 года лишения свободы и уголовный штраф $20,000.",
            code_id="UK",
            article_number="10.1",
            part_label="",
        )
        self.assertFalse(cum["fine_is_alternative"])
        self.assertEqual(cum["fine_max"], 20000)

        alt, _ = parse_punishment(
            "Наказание: ★★★ 3 года лишения свободы или уголовный штраф $20,000.",
            code_id="UK",
            article_number="10.2",
            part_label="",
        )
        self.assertTrue(alt["fine_is_alternative"])
        self.assertEqual(alt["fine_max"], 20000)

    def test_bare_uk_numbers_star_range_and_right_currency_fine(self) -> None:
        text = (
            "Глава 2. Общие термины\n"
            "2.10 Термины:\n"
            "Судимость - правовое состояние лица (★★★★ и выше).\n\n"
            "Глава 16. Преступления против правосудия\n"
            "16.19 Уклонение.\n"
            "ч. 1 (R/F) Уклонение от срока.\n"
            "Приоритет розыска от ★ до ★★★★★\n"
            "Наказание: Лишение свободы сроком от 1 до 5 лет.\n\n"
            "15.2 Неисполнение.\n"
            "ч. 1 (F) Неисполнение акта.\n"
            "Приоритет розыска: ★★★★\n"
            "Наказание: 4 года лишения свободы или уголовный штраф от 20.000 до 60.000$.\n"
        )
        articles, warns = parse_code_text(
            [text],
            code_id="UK",
            code_short_name="УК",
            has_jurisdiction=True,
            has_punishments=True,
            allow_bare_numbers=True,
        )
        self.assertEqual(warns, [])
        by_num = {a["number"]: a for a in articles}
        # Glossary "Судимость - ..." must NOT be treated as a punishment
        self.assertEqual(by_num["2.10"]["parts"][0]["punishment"]["raw"], "")
        self.assertEqual(by_num["16.19"]["parts"][0]["punishment"]["stars"], 5)
        self.assertEqual(by_num["16.19"]["parts"][0]["punishment"]["prison_years"], 5)
        p152 = by_num["15.2"]["parts"][0]["punishment"]
        self.assertEqual(p152["fine_min"], 20000)
        self.assertEqual(p152["fine_max"], 60000)
        self.assertTrue(p152["fine_is_alternative"])

    def test_pk_chapter_scoped_numbers_and_orphan_glossary(self) -> None:
        text = (
            "Глава I. Общие положения\n"
            "Статья 1. Общее понятие.\n"
            "Пункт 1. Первое правило.\n\n"
            "Глава II. Следствие\n"
            "Статья 1. Следствие.\n"
            "Описание следствия.\n\n"
            "Глава XIII. Терминология\n"
            "Подозреваемый - лицо, подозреваемое в преступлении.\n"
        )
        articles, warns = parse_code_text(
            [text],
            code_id="PK",
            code_short_name="ПК",
            has_jurisdiction=False,
            has_punishments=False,
            chapter_scoped_numbers=True,
            allow_punkt_parts=True,
        )
        self.assertEqual(warns, [])
        ids = [a["id"] for a in articles]
        self.assertEqual(ids, ["PK:I.1", "PK:II.1", "PK:XIII"])
        self.assertEqual(articles[0]["parts"][0]["part"], "п.1")
        self.assertEqual(articles[2]["title"], "Терминология")


class TestEndToEndOfflinePipeline(unittest.TestCase):
    def test_from_html_build_overrides_and_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            data_dir = root / "data"
            raw_dir = root / "raw_html"
            reports_dir = root / "reports"

            # Copy real los-angeles source & keywords, adjust min_articles for tiny fixture
            real_data = PARSER_DIR.parent.parent / "data"
            src = json.loads((real_data / "sources" / "los-angeles.json").read_text(encoding="utf-8"))
            for c in src["codes"]:
                c["min_articles"] = 1
            (data_dir / "sources").mkdir(parents=True)
            (data_dir / "sources" / "los-angeles.json").write_text(
                json.dumps(src, ensure_ascii=False, indent=2), encoding="utf-8"
            )
            (data_dir / "overrides").mkdir(parents=True)
            (data_dir / "overrides" / "keywords.json").write_text(
                (real_data / "overrides" / "keywords.json").read_text(encoding="utf-8"),
                encoding="utf-8",
            )
            (data_dir / "overrides" / "los-angeles.json").write_text(
                json.dumps(
                    {
                        "articles": {},
                        "parts": {
                            "UK:4:": {
                                "punishment": {"fine_min": 1000, "fine_max": 2000}
                            }
                        },
                    },
                    ensure_ascii=False,
                ),
                encoding="utf-8",
            )

            # Stage cached raw HTML pages
            (raw_dir / "los-angeles" / "UK").mkdir(parents=True)
            (raw_dir / "los-angeles" / "UK" / "page_001.html").write_text(PAGE_1_HTML, encoding="utf-8")
            (raw_dir / "los-angeles" / "UK" / "page_002.html").write_text(PAGE_2_HTML, encoding="utf-8")
            (raw_dir / "los-angeles" / "AK").mkdir(parents=True)
            (raw_dir / "los-angeles" / "AK" / "page_001.html").write_text(AK_PAGE_1_HTML, encoding="utf-8")

            rc = build_server_database(
                server_id="los-angeles",
                mode="from-html",
                data_dir=data_dir,
                raw_dir=raw_dir,
                reports_dir=reports_dir,
                selected_codes=["UK", "AK"],
            )
            self.assertEqual(rc, 0)

            db = json.loads((data_dir / "servers" / "los-angeles.json").read_text(encoding="utf-8"))
            self.assertEqual(validate_server_db(db, {"UK": 1, "AK": 1}), [])
            self.assertEqual(verify_manifest(data_dir), [])

            by_id = {a["id"]: a for a in db["articles"]}
            # Verify keywords enrichment (by_article + by_stem)
            self.assertIn("дефик", by_id["UK:12.8.1"]["keywords"])
            self.assertIn("оружие", by_id["UK:12.8.1"]["keywords"])
            self.assertIn("хулиганка", by_id["AK:2.2"]["keywords"])
            # Verify manual override merged into UK:4
            self.assertEqual(by_id["UK:4"]["parts"][0]["punishment"]["fine_max"], 2000)

            # Verify sync_ingest (--merge-existing) updates ONLY AK while preserving UK and generating PR diff
            import base64
            import gzip

            ak_updated_posts = [
                {
                    "page_num": 1,
                    "post_id": "post-3001",
                    "author": "Governor LA",
                    "user_id": "777",
                    "timestamp": "2026-03-15T12:00:00+03:00",
                    "html": (
                        "Статья 2.2. Мелкое хулиганство в общественных местах.<br>"
                        "Наказание: административный штраф от 5.000$ до 9.000$.<br><br>"
                        "Статья 5.1. Оскорбление гражданина.<br>"
                        "Наказывается штрафом $5000 либо до 10-ти месяцев заключения.<br><br>"
                        "Статья 9.9. Новая тестовая статья.<br>"
                        "Наказание: административный штраф $1,500."
                    ),
                }
            ]
            gz_b64 = base64.b64encode(
                gzip.compress(json.dumps(ak_updated_posts, ensure_ascii=False).encode("utf-8"))
            ).decode("ascii")
            pr_body_path = root / "pr_body.md"
            sync_rc = ingest_payload(
                payload={
                    "server": "los-angeles",
                    "code": "AK",
                    "source_url": "https://forum.majestic-rp.ru/threads/administrativnyi-kodeks-shtata-san-andreas.3660458/",
                    "pages_gzip_b64": gz_b64,
                },
                data_dir=data_dir,
                reports_dir=reports_dir,
                pr_body_out=pr_body_path,
            )
            self.assertEqual(sync_rc, 0)
            merged_db = json.loads((data_dir / "servers" / "los-angeles.json").read_text(encoding="utf-8"))
            merged_ids = {a["id"] for a in merged_db["articles"]}
            self.assertIn("UK:17.1", merged_ids)  # Preserved from previous DB
            self.assertIn("AK:9.9", merged_ids)   # Newly added
            pr_md = pr_body_path.read_text(encoding="utf-8")
            self.assertIn("AK:9.9", pr_md)
            self.assertIn("AK:2.2", pr_md)


class TestUnicodeAndGlyphCoverage(unittest.TestCase):
    def test_normalize_typographic_quotes(self) -> None:
        self.assertEqual(
            normalize_typographic_quotes('законом \u201dОб официальной документации штата Сан-Андреас".'),
            "законом «Об официальной документации штата Сан-Андреас».",
        )
        self.assertEqual(
            normalize_typographic_quotes("Табличка \u201cWrong Way\u201d запрещает въезд."),
            "Табличка «Wrong Way» запрещает въезд.",
        )
        self.assertEqual(
            normalize_typographic_quotes("Driver\u2019s license"),
            "Driver's license",
        )

    def test_real_server_databases_covered_by_font_atlas(self) -> None:
        servers_dir = PARSER_DIR.parent.parent / "data" / "servers"
        server_files = sorted(servers_dir.glob("*.json"))
        self.assertTrue(server_files, "Expected at least one server database in data/servers/*.json")

        for srv_file in server_files:
            raw = srv_file.read_text(encoding="utf-8")
            missing = sorted({c for c in raw if not _is_codepoint_in_font_atlas(ord(c))})
            self.assertEqual(
                missing,
                [],
                f"{srv_file.name} contains characters outside DCompRenderer glyph ranges: "
                + ", ".join(f"U+{ord(c):04X} ({c!r})" for c in missing),
            )
            # Also verify no crooked curly quotes remain in published databases
            curly_left = sorted({c for c in raw if c in "\u201c\u201d\u201e\u201f\u2018\u2019"})
            self.assertEqual(
                curly_left,
                [],
                f"{srv_file.name} still contains unnormalized curly quotes: {curly_left}",
            )


if __name__ == "__main__":
    unittest.main()
