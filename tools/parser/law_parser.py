"""Robust parser for Russian Majestic RP forum legislation (УК, АК, ДК, ПК)."""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from typing import Any


# ---------------------------------------------------------------------------
# Regular expressions for real forum formatting
# ---------------------------------------------------------------------------

# Leading decorative bullets / icons often pasted on forums
_LEADING_BULLET_RE = re.compile(r"^[•▪▸◆►●○▫■□✦✧➤➔➜\-\u2013\u2014*·]+\s*")

# Chapter / Section headers (note: requires Roman or Arabic numeral right after Глава/Раздел,
# so lines like "Глава Департамента..." are NOT treated as chapter headers!)
_CHAPTER_HEADER_RE = re.compile(
    r"^(?P<kind>раздел|глава|подраздел)\s+(?P<num>[IVXLCDM]+|\d+)\s*[.:—–-]?\s*(?P<title>.*)$",
    re.IGNORECASE,
)

# Standalone structural sub-headings / governor signatures to ignore
_IGNORE_LINE_RE = re.compile(
    r"^(?:"
    r"основная\s+часть"
    r"|общая\s+часть"
    r"|особенная\s+часть"
    r"|подписано\s+губернатором\b.*"
    r"|утверждено\s+губернатором\b.*"
    r"|нажмите,\s*чтобы\s+раскрыть.*"
    r")$",
    re.IGNORECASE,
)

# Article headers with explicit prefix:
#   "Статья 1.8.1. Название", "Статья 1.6 Название", "Статья 4.", "Ст. 12.8.", "УК 6.1"
_ARTICLE_HEADER_TMPL = (
    r"^(?:"
    r"(?:статья|ст\.)\s*(?:№\s*)?"
    r"|(?:{code_prefixes})\s+(?:(?:статья|ст\.)\s*)?(?:№\s*)?"
    r")"
    r"(?P<number>\d+(?:\.\d+)*)"
    r"(?:\s*[.)])?"
    r"(?:\s*[\-—–:]\s*|\s+|$)"
    r"(?P<rest>.*)$"
)

# Bare multi-segment article headers used in UK Chapters 2–18:
#   "2.1 Преступлением...", "2.4.4.1 Длящимся...", "6.1 Нанесение...", "10.5 (R) Вымогательство...", "16.13.1 (F) ..."
# Segments are 1-2 digits without leading zeros so money like "3.000$" never matches.
_BARE_ARTICLE_HEADER_RE = re.compile(
    r"^(?P<number>[1-9]\d?(?:\.[1-9]\d?)+)"
    r"(?:\s*[.)])?"
    r"(?:\s*[\-—–:]\s*|\s+)"
    r"(?P<rest>\S.*)$"
)

# Part headers:
#   "ч.1.", "ч. 1", "ч.1.1", "Часть 1.", "ч. 2 (R/F) ...", "12.8 ч.1 ..."
_PART_HEADER_RE = re.compile(
    r"^(?:(?:\d+(?:\.\d+)*)\s+)?(?:ч\.|часть)\s*(?P<num>\d+(?:\.\d+)*)\s*[.)]?\s*(?:[\-—–:]\s*)?(?P<rest>.*)$",
    re.IGNORECASE,
)

# Punkt headers (used as parts in PK): "Пункт 1.", "Пункт 2.1."
_PUNKT_HEADER_RE = re.compile(
    r"^пункт\s*(?P<num>\d+(?:\.\d+)*)\s*[.)]?\s*(?:[\-—–:]\s*)?(?P<rest>.*)$",
    re.IGNORECASE,
)

# Notes and exceptions:
#   "Примечание:", "Примечание 1:", "Примечание №1:", "Примечание No.1:",
#   "Общее примечание к статье 13.1:", "Примечание к статьям 15.6, 15.7 и 15.8:",
#   "Примечания:", "Пояснение:", "Исключение:", "Исключения:", "Исключение для USSS:"
_NOTE_RE = re.compile(
    r"^(?P<prefix>(?:общее\s+)?(?:примечани[ея]|пояснени[ея]|исключени[ея])"
    r"(?:\s+(?:(?:№|No\.?)\s*\d+|\d+|к\s+стать[ея]м?\s+[\d.,\sи]+|для\s+[^:.\n]{2,35}))?)"
    r"\s*(?:[:—–-]|\.(?=\s|$))\s*(?P<rest>.*)$",
    re.IGNORECASE,
)

# Jurisdiction badges: (R), (F), (R/F), (F/R), [R], [F], [R/F], Cyrillic (Р)/(Ф)
_JURISDICTION_RE = re.compile(
    r"[\(\[\{]\s*(?P<jur>(?:R|F|Р|Ф)(?:\s*/\s*(?:R|F|Р|Ф))?)\s*[\)\]\}]",
    re.IGNORECASE,
)

# Standalone punishment lines
_PUNISHMENT_LINE_START_RE = re.compile(
    r"^(?:"
    r"(?:дополнительное\s+)?наказани[ея]\s*(?:(?:№|No\.?)\s*\d+\s*)?[:—–-]"
    r"|мера\s+наказания\s*[:—–-]"
    r"|санкция\s*[:—–-]"
    r"|приоритет\s+розыска\s*(?:[:—–-]|от\s+[★⭐✪\d])"
    r"|уровень\s+розыска\s*(?:[:—–-]|от\s+[★⭐✪\d])"
    r"|выход\s+под\s+залог\s*[:—–-]"
    r"|залог\s*[:—–-]\s*(?:запрещ|нет|не\s+предусмотрен|\$|\d)"
    r"|судимость\s*[:—–-]\s*(?:да|нет|есть|отсутствует|присутствует|выда[её]тся|предусмотрена|не\s+предусмотрена)"
    r"|наказывается\b"
    r"|[★⭐✪]{1,5}"
    r")",
    re.IGNORECASE,
)

# Explicit inline sanction separator inside a part sentence (never matches mere noun "наказание")
_INLINE_PUNISHMENT_RE = re.compile(
    r"(?:^|(?<=[\s.;,]))(?:"
    r"(?:дополнительное\s+)?наказани[ея]\s*(?:(?:№|No\.?)\s*\d+\s*)?[:—–-]\s*"
    r"|(?:мера\s+наказания|санкция)\s*[:—–-]\s*"
    r"|(?:[—–-]\s*)?наказывается\b"
    r"|приоритет\s+розыска\s*(?:[:—–-]|от\s+[★⭐✪\d])"
    r")",
    re.IGNORECASE,
)

# Stars
_STARS_RANGE_RE = re.compile(r"\bот\s+(?P<min>[★⭐✪]+)\s+до\s+(?P<max>[★⭐✪]+)", re.IGNORECASE)
_STARS_SYMBOL_RE = re.compile(r"[★⭐✪]")
_STARS_NUMERIC_RE = re.compile(
    r"(?:приоритет\s+розыска|уровень\s+розыска)\s*[:—–-]?\s*(?:от\s+\d+\s+до\s+)?(?P<n>[1-5])\b"
    r"|\b(?P<n2>[1-5])\s*(?:зв[её]зд[аы]?|ур\.\s*розыска|[★⭐✪])",
    re.IGNORECASE,
)

# Prison years / months
_YEARS_RANGE_RE = re.compile(
    r"\bот\s+(?P<min>\d+)(?:-[а-яё]+)?\s+до\s+(?P<max>\d+)(?:-[а-яё]+)?\s*(?:лет|года|год)\b",
    re.IGNORECASE,
)
_YEARS_SINGLE_RE = re.compile(
    r"(?:\bдо\s+|\bна\s+|\bсроком\s+(?:до\s+|на\s+)?)?(?P<val>\d+)(?:-[а-яё]+)?\s*(?:лет|года|год)\b",
    re.IGNORECASE,
)
_MONTHS_RANGE_RE = re.compile(
    r"\bот\s+(?P<min>\d+)(?:-[а-яё]+)?\s+до\s+(?P<max>\d+)(?:-[а-яё]+)?\s*(?:месяц(?:ев|а)?|мес\.?)\b",
    re.IGNORECASE,
)
_MONTHS_SINGLE_RE = re.compile(
    r"(?:\bдо\s+|\bна\s+|\bсроком\s+(?:до\s+|на\s+)?)?(?P<val>\d+)(?:-[а-яё]+)?\s*(?:месяц(?:ев|а)?|мес\.?)\b",
    re.IGNORECASE,
)

# Money amounts: "$40,000", "$5000", "3.000$", "40 000$", "от 20.000 до 60.000$"
_MONEY_TOKEN = (
    r"(?:"
    r"\$\s*\d[\d\s.,]*\d|\$\s*\d+"
    r"|\d[\d\s.,]*\d\s*(?:\$|доллар(?:ов|а)?)"
    r"|\d+\s*(?:\$|доллар(?:ов|а)?)"
    r")"
)
_NUM_GROUPED = r"\d{1,3}(?:[\s.,]\d{3})+|\d{3,}"
_MONEY_RANGE_RE = re.compile(
    rf"(?:\bот\s+)?(?P<min>{_MONEY_TOKEN})\s*(?:до|[-—–])\s*(?P<max>{_MONEY_TOKEN})",
    re.IGNORECASE,
)
# Matches "от 20.000 до 60.000$" where $ appears only on the upper bound
_MONEY_RANGE_RIGHT_CURRENCY_RE = re.compile(
    rf"\bот\s+(?P<min>{_NUM_GROUPED})\s+до\s+(?P<max>{_MONEY_TOKEN})",
    re.IGNORECASE,
)
_MONEY_UPTO_RE = re.compile(rf"\bдо\s+(?P<max>{_MONEY_TOKEN})", re.IGNORECASE)
_MONEY_SINGLE_RE = re.compile(rf"(?P<val>{_MONEY_TOKEN})", re.IGNORECASE)

_FINE_BARE_RANGE_RE = re.compile(
    r"штраф[^.;\n]{0,45}?\bот\s+(?P<min>\d[\d\s.,]{2,})\s+до\s+(?P<max>\d[\d\s.,]{2,})",
    re.IGNORECASE,
)
_FINE_BARE_UPTO_RE = re.compile(
    r"штраф[^.;\n]{0,45}?\bдо\s+(?P<max>\d[\d\s.,]{2,})",
    re.IGNORECASE,
)
_FINE_BARE_SINGLE_RE = re.compile(
    r"штраф[^.;\n]{0,45}?(?:размере|на\s+сумму|:)\s*(?P<val>\d[\d\s.,]{2,})",
    re.IGNORECASE,
)

# Bail
_BAIL_DENIED_RE = re.compile(
    r"(?:выход\s+под\s+залог\s*[:—–-]?\s*(?:запрещ[её]н|нет|отсутствует|не\s+предусмотрен)"
    r"|без\s+права\s+(?:на\s+)?(?:выход\s+под\s+)?залог"
    r"|залог\s*[:—–-]?\s*(?:запрещ[её]н|нет|не\s+предусмотрен))",
    re.IGNORECASE,
)
_BAIL_AMOUNT_RE = re.compile(
    rf"(?:выход\s+под\s+залог|залог)\s*(?:[:—–-]|в\s+размере|составляет)?\s*(?P<val>{_MONEY_TOKEN}|\d[\d\s.,]{{3,}})",
    re.IGNORECASE,
)

# Criminal record
_CRIMINAL_RECORD_NO_RE = re.compile(
    r"(?:без\s+судимости|судимость\s*[:—–-]?\s*(?:нет|отсутствует|не\s+выда[её]тся|не\s+предусмотрена))",
    re.IGNORECASE,
)
_CRIMINAL_RECORD_YES_RE = re.compile(
    r"(?:судимость\s*[:—–-]?\s*(?:да|есть|присутствует|выда[её]тся|предусмотрена)"
    r"|с\s+(?:занесением\s+)?судимост"
    r"|влеч[её]т\s+(?:за\s+собой\s+)?судимость)",
    re.IGNORECASE,
)

# Alternative fine conjunctions vs cumulative conjunctions
_ALT_FINE_RE = re.compile(
    r"(?:\bили\b|\bлибо\b|или\s+же|в\s+качестве\s+альтернатив|альтернативн|/\s*(?:уголовн\w*\s+)?штраф)",
    re.IGNORECASE,
)
_CUMULATIVE_FINE_RE = re.compile(
    r"(?:\bа\s+также\s+(?:уголовн\w*\s+|административн\w*\s+)?штраф"
    r"|\bс\s+наложением\s+штрафа"
    r"|\bи\s+(?:уголовн\w*\s+|административн\w*\s+)?штраф"
    r"|\bплюс\s+штраф)",
    re.IGNORECASE,
)


@dataclass
class UnparsedWarning:
    code: str
    article_number: str
    part: str
    reason: str
    raw: str

    def to_dict(self) -> dict[str, str]:
        return {
            "key": f"{self.code}:{self.article_number}:{self.part}",
            "code": self.code,
            "article_number": self.article_number,
            "part": self.part,
            "reason": self.reason,
            "raw": self.raw,
        }


def _normalize_jurisdiction(raw_jur: str) -> str:
    cleaned = raw_jur.upper().replace(" ", "").replace("Р", "R").replace("Ф", "F")
    if cleaned in ("R/F", "F/R"):
        return "R/F"
    if cleaned in ("R", "F"):
        return cleaned
    return ""


def _extract_jurisdiction(text: str) -> tuple[str, str]:
    """Extract first (R)/(F)/(R/F) badge and return (jurisdiction, text_without_badge)."""
    m = _JURISDICTION_RE.search(text)
    if not m:
        return "", text
    jur = _normalize_jurisdiction(m.group("jur"))
    without = (text[: m.start()] + " " + text[m.end() :]).strip()
    without = re.sub(r"\s{2,}", " ", without)
    return jur, without


def _parse_money_int(token: str) -> int | None:
    cleaned = re.sub(r"[^\d]", "", token)
    if not cleaned:
        return None
    val = int(cleaned)
    return val if val > 0 else None


def _strip_bail_clauses(text: str) -> str:
    out = _BAIL_AMOUNT_RE.sub(" ", text)
    out = _BAIL_DENIED_RE.sub(" ", out)
    return out


def parse_punishment(
    raw_punishment: str,
    code_id: str,
    article_number: str,
    part_label: str,
    has_punishments: bool = True,
) -> tuple[dict[str, Any], list[UnparsedWarning]]:
    """Parse structured punishment fields from a punishment clause/block."""
    warnings: list[UnparsedWarning] = []
    raw = raw_punishment.strip()
    result: dict[str, Any] = {
        "stars": 0,
        "prison_years": 0,
        "prison_months": 0,
        "fine_min": 0,
        "fine_max": 0,
        "fine_is_alternative": False,
        "bail": None,
        "bail_allowed": True,
        "criminal_record": False,
        "raw": raw,
    }
    if not raw or not has_punishments:
        return result, warnings

    # 1. Stars (handle ranges like "от ★ до ★★★★★" before counting all symbols)
    m_star_rng = _STARS_RANGE_RE.search(raw)
    if m_star_rng:
        result["stars"] = min(5, len(m_star_rng.group("max")))
    else:
        star_symbols = _STARS_SYMBOL_RE.findall(raw)
        if star_symbols:
            result["stars"] = min(5, len(star_symbols))
        else:
            m_star = _STARS_NUMERIC_RE.search(raw)
            if m_star:
                n = m_star.group("n") or m_star.group("n2")
                if n:
                    result["stars"] = int(n)

    # 2. Bail
    if _BAIL_DENIED_RE.search(raw):
        result["bail_allowed"] = False
        result["bail"] = None
    else:
        m_bail = _BAIL_AMOUNT_RE.search(raw)
        if m_bail:
            bail_val = _parse_money_int(m_bail.group("val"))
            if bail_val is not None:
                result["bail"] = bail_val
                result["bail_allowed"] = True

    # 3. Criminal record
    if _CRIMINAL_RECORD_NO_RE.search(raw):
        result["criminal_record"] = False
    elif _CRIMINAL_RECORD_YES_RE.search(raw):
        result["criminal_record"] = True

    # 4. Prison term (years & months)
    m_yr_rng = _YEARS_RANGE_RE.search(raw)
    if m_yr_rng:
        yr_val = int(m_yr_rng.group("max"))
        if 1 <= yr_val <= 20:
            result["prison_years"] = yr_val
    else:
        for m_yr in _YEARS_SINGLE_RE.finditer(raw):
            yr_val = int(m_yr.group("val"))
            if 1 <= yr_val <= 20:
                result["prison_years"] = yr_val
                break

    m_mo_rng = _MONTHS_RANGE_RE.search(raw)
    if m_mo_rng:
        mo_val = int(m_mo_rng.group("max"))
        if 1 <= mo_val <= 120:
            result["prison_months"] = mo_val
    else:
        for m_mo in _MONTHS_SINGLE_RE.finditer(raw):
            mo_val = int(m_mo.group("val"))
            if 1 <= mo_val <= 120:
                result["prison_months"] = mo_val
                break

    # 5. Fines (after stripping bail clauses so bail isn't counted as fine)
    no_bail = _strip_bail_clauses(raw)
    fine_min = 0
    fine_max = 0

    m_rng = _MONEY_RANGE_RE.search(no_bail)
    if m_rng:
        v1 = _parse_money_int(m_rng.group("min")) or 0
        v2 = _parse_money_int(m_rng.group("max")) or 0
        fine_min, fine_max = min(v1, v2), max(v1, v2)
    else:
        m_rng_rc = _MONEY_RANGE_RIGHT_CURRENCY_RE.search(no_bail)
        if m_rng_rc:
            v1 = _parse_money_int(m_rng_rc.group("min")) or 0
            v2 = _parse_money_int(m_rng_rc.group("max")) or 0
            fine_min, fine_max = min(v1, v2), max(v1, v2)
        else:
            m_upto = _MONEY_UPTO_RE.search(no_bail)
            if m_upto:
                v = _parse_money_int(m_upto.group("max")) or 0
                fine_min, fine_max = 0, v
            else:
                m_single = _MONEY_SINGLE_RE.search(no_bail)
                if m_single:
                    v = _parse_money_int(m_single.group("val")) or 0
                    fine_min, fine_max = v, v
                elif "штраф" in no_bail.lower():
                    m_br = _FINE_BARE_RANGE_RE.search(no_bail)
                    if m_br:
                        v1 = _parse_money_int(m_br.group("min")) or 0
                        v2 = _parse_money_int(m_br.group("max")) or 0
                        fine_min, fine_max = min(v1, v2), max(v1, v2)
                    else:
                        m_bu = _FINE_BARE_UPTO_RE.search(no_bail)
                        if m_bu:
                            v = _parse_money_int(m_bu.group("max")) or 0
                            fine_min, fine_max = 0, v
                        else:
                            m_bs = _FINE_BARE_SINGLE_RE.search(no_bail)
                            if m_bs:
                                v = _parse_money_int(m_bs.group("val")) or 0
                                fine_min, fine_max = v, v

    result["fine_min"] = fine_min
    result["fine_max"] = fine_max

    # 6. Alternative fine detection
    has_prison = result["stars"] > 0 or result["prison_years"] > 0 or result["prison_months"] > 0
    has_fine = result["fine_max"] > 0
    if has_prison and has_fine:
        if _ALT_FINE_RE.search(no_bail) and not _CUMULATIVE_FINE_RE.search(no_bail):
            result["fine_is_alternative"] = True

    # 7. Diagnostics -> unparsed_warnings
    if not has_prison and not has_fine:
        warnings.append(
            UnparsedWarning(
                code=code_id,
                article_number=article_number,
                part=part_label,
                reason="no_structured_punishment_extracted",
                raw=raw,
            )
        )
    elif code_id == "UK":
        if result["stars"] > 0 and result["prison_years"] == 0 and result["prison_months"] == 0:
            warnings.append(
                UnparsedWarning(
                    code=code_id,
                    article_number=article_number,
                    part=part_label,
                    reason="stars_without_prison_term",
                    raw=raw,
                )
            )
        elif (result["prison_years"] > 0 or result["prison_months"] > 0) and result["stars"] == 0:
            warnings.append(
                UnparsedWarning(
                    code=code_id,
                    article_number=article_number,
                    part=part_label,
                    reason="prison_term_without_stars",
                    raw=raw,
                )
            )

    return result, warnings


def _split_inline_punishment(body_text: str) -> tuple[str, str]:
    m = _INLINE_PUNISHMENT_RE.search(body_text)
    if not m:
        return body_text, ""
    left = body_text[: m.start()].rstrip(" —–-:,")
    right = body_text[m.start() :].lstrip(" —–-")
    return left, right


@dataclass
class _PartDraft:
    part: str
    jurisdiction: str
    body_lines: list[str] = field(default_factory=list)
    punishment_lines: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)
    exceptions: list[str] = field(default_factory=list)


@dataclass
class _ArticleDraft:
    raw_number: str
    number: str
    article_id: str
    chapter: str
    title: str
    default_jurisdiction: str
    parts: list[_PartDraft] = field(default_factory=list)
    preamble_lines: list[str] = field(default_factory=list)


def _build_article_header_re(code_short_name: str, code_id: str) -> re.Pattern[str]:
    prefixes = {re.escape(code_short_name), re.escape(code_id)}
    for p in ("УК", "АК", "ДК", "ПК"):
        prefixes.add(re.escape(p))
    return re.compile(_ARTICLE_HEADER_TMPL.format(code_prefixes="|".join(sorted(prefixes))), re.IGNORECASE)


def parse_code_text(
    posts_text: list[str],
    code_id: str,
    code_short_name: str,
    has_jurisdiction: bool = False,
    has_punishments: bool = True,
    allow_bare_numbers: bool = False,
    chapter_scoped_numbers: bool = False,
    allow_punkt_parts: bool = False,
) -> tuple[list[dict[str, Any]], list[UnparsedWarning]]:
    """Parse concatenated OP post texts for one code into structured articles + warnings."""
    article_header_re = _build_article_header_re(code_short_name, code_id)

    all_lines: list[str] = []
    for post_text in posts_text:
        if post_text.strip():
            all_lines.extend(post_text.split("\n"))
            all_lines.append("")

    drafts: list[_ArticleDraft] = []
    cur_article: _ArticleDraft | None = None
    cur_part: _PartDraft | None = None
    active_bucket: str = "preamble"

    cur_chapter_num: str = ""
    cur_chapter_title: str = ""
    cur_chapter_full: str = ""
    cur_chapter_has_articles: bool = False
    cur_chapter_orphan_lines: list[str] = []

    def flush_orphan_chapter() -> None:
        """If a chapter (e.g. PK Глава XIII. Терминология) had body text without Статья headers, save it as an article."""
        nonlocal cur_chapter_orphan_lines
        if (
            chapter_scoped_numbers
            and cur_chapter_num
            and not cur_chapter_has_articles
            and cur_chapter_orphan_lines
        ):
            art_id = f"{code_id}:{cur_chapter_num}"
            display_num = f"Гл. {cur_chapter_num}"
            draft = _ArticleDraft(
                raw_number=cur_chapter_num,
                number=display_num,
                article_id=art_id,
                chapter=cur_chapter_full,
                title=cur_chapter_title or cur_chapter_full,
                default_jurisdiction="",
                parts=[
                    _PartDraft(
                        part="",
                        jurisdiction="",
                        body_lines=list(cur_chapter_orphan_lines),
                    )
                ],
            )
            drafts.append(draft)
        cur_chapter_orphan_lines = []

    def ensure_part() -> _PartDraft:
        nonlocal cur_part
        assert cur_article is not None
        if cur_part is None:
            cur_part = _PartDraft(
                part="",
                jurisdiction=cur_article.default_jurisdiction if has_jurisdiction else "",
            )
            if cur_article.preamble_lines:
                cur_part.body_lines.extend(cur_article.preamble_lines)
                cur_article.preamble_lines.clear()
            cur_article.parts.append(cur_part)
        return cur_part

    def match_article_header(line: str) -> tuple[str, str] | None:
        m = article_header_re.match(line)
        if m:
            return m.group("number").strip(), m.group("rest").strip()
        if allow_bare_numbers:
            mb = _BARE_ARTICLE_HEADER_RE.match(line)
            if mb:
                rest = mb.group("rest").strip()
                # Guard against false matches like "10.5 граммов" or "2.5 года"
                if not re.match(r"^(?:лет|года?|месяц|мин|сек|грамм|кг|км|м\b|\$|%|доллар)", rest, re.IGNORECASE):
                    return mb.group("number").strip(), rest
        return None

    for raw_line in all_lines:
        line = _LEADING_BULLET_RE.sub("", raw_line.strip()).strip()
        if not line or _IGNORE_LINE_RE.match(line):
            continue

        # 1. Chapter / Section header terminates current article cleanly
        m_chap = _CHAPTER_HEADER_RE.match(line)
        if m_chap:
            kind = m_chap.group("kind").lower()
            if kind == "глава":
                flush_orphan_chapter()
                cur_chapter_num = m_chap.group("num").upper()
                cur_chapter_title = m_chap.group("title").strip().rstrip(".")
                cur_chapter_full = (
                    f"Глава {cur_chapter_num}. {cur_chapter_title}"
                    if cur_chapter_title
                    else f"Глава {cur_chapter_num}"
                )
                cur_chapter_has_articles = False
                cur_chapter_orphan_lines = []
            cur_article = None
            cur_part = None
            active_bucket = "preamble"
            continue

        # 2. Article header
        art_match = match_article_header(line)
        if art_match is not None:
            raw_number, rest = art_match
            cur_chapter_has_articles = True
            cur_chapter_orphan_lines = []

            if chapter_scoped_numbers and cur_chapter_num:
                art_id = f"{code_id}:{cur_chapter_num}.{raw_number}"
                display_num = f"Гл. {cur_chapter_num} ст. {raw_number}"
            else:
                art_id = f"{code_id}:{raw_number}"
                display_num = raw_number

            jur = ""
            if has_jurisdiction:
                jur, rest = _extract_jurisdiction(rest)

            m_inline_part = _PART_HEADER_RE.match(rest)
            if m_inline_part:
                cur_article = _ArticleDraft(
                    raw_number=raw_number,
                    number=display_num,
                    article_id=art_id,
                    chapter=cur_chapter_full,
                    title="",
                    default_jurisdiction=jur,
                )
                drafts.append(cur_article)
                part_num = f"ч.{m_inline_part.group('num')}"
                p_rest = m_inline_part.group("rest").strip()
                p_jur = jur
                if has_jurisdiction:
                    found_jur, p_rest = _extract_jurisdiction(p_rest)
                    if found_jur:
                        p_jur = found_jur
                cur_part = _PartDraft(part=part_num, jurisdiction=p_jur)
                cur_article.parts.append(cur_part)
                if p_rest:
                    cur_part.body_lines.append(p_rest)
                active_bucket = "body"
            else:
                cur_article = _ArticleDraft(
                    raw_number=raw_number,
                    number=display_num,
                    article_id=art_id,
                    chapter=cur_chapter_full,
                    title=rest,
                    default_jurisdiction=jur,
                )
                drafts.append(cur_article)
                cur_part = None
                active_bucket = "preamble"
            continue

        if cur_article is None:
            if chapter_scoped_numbers and cur_chapter_num and not cur_chapter_has_articles:
                cur_chapter_orphan_lines.append(line)
            continue

        # 3. Part header (ч.1, Часть 2, or Пункт 1 in PK)
        m_part = _PART_HEADER_RE.match(line)
        m_punkt = _PUNKT_HEADER_RE.match(line) if (not m_part and allow_punkt_parts) else None
        if m_part or m_punkt:
            if m_part:
                part_num = f"ч.{m_part.group('num')}"
                p_rest = m_part.group("rest").strip()
            else:
                assert m_punkt is not None
                part_num = f"п.{m_punkt.group('num')}"
                p_rest = m_punkt.group("rest").strip()

            p_jur = cur_article.default_jurisdiction if has_jurisdiction else ""
            if has_jurisdiction:
                found_jur, p_rest = _extract_jurisdiction(p_rest)
                if found_jur:
                    p_jur = found_jur

            if not cur_article.title and cur_article.preamble_lines:
                cur_article.title = " ".join(cur_article.preamble_lines).strip()
                cur_article.preamble_lines.clear()

            cur_part = _PartDraft(part=part_num, jurisdiction=p_jur)
            cur_article.parts.append(cur_part)
            if p_rest:
                if has_punishments and _PUNISHMENT_LINE_START_RE.match(p_rest):
                    cur_part.punishment_lines.append(p_rest)
                    active_bucket = "punishment"
                else:
                    cur_part.body_lines.append(p_rest)
                    active_bucket = "body"
            else:
                active_bucket = "body"
            continue

        # 4. Notes & Exceptions
        m_note = _NOTE_RE.match(line)
        if m_note:
            part = ensure_part()
            prefix_raw = m_note.group("prefix").strip()
            rest = m_note.group("rest").strip()
            prefix_l = prefix_raw.lower()

            # Preserve descriptive prefix if it contains a number or scope (e.g. "№1", "для USSS", "к статье 13.1")
            has_qualifier = bool(re.search(r"(\d|для\s+|к\s+стать)", prefix_l))
            entry = f"{prefix_raw}: {rest}".strip() if (has_qualifier and rest) else (rest or prefix_raw)

            if "исключ" in prefix_l:
                part.exceptions.append(entry)
                active_bucket = "exception"
            else:
                part.notes.append(entry)
                active_bucket = "note"
            continue

        # 5. Dedicated punishment line
        if has_punishments and _PUNISHMENT_LINE_START_RE.match(line):
            part = ensure_part()
            part.punishment_lines.append(line)
            active_bucket = "punishment"
            continue

        # 6. Continuation lines
        if cur_part is None:
            if has_jurisdiction and not cur_article.default_jurisdiction:
                found_jur, stripped = _extract_jurisdiction(line)
                if found_jur:
                    cur_article.default_jurisdiction = found_jur
                    line = stripped
                    if not line:
                        continue
            cur_article.preamble_lines.append(line)
            active_bucket = "preamble"
        else:
            if active_bucket == "note" and cur_part.notes:
                cur_part.notes[-1] = (cur_part.notes[-1] + "\n" + line).strip()
            elif active_bucket == "exception" and cur_part.exceptions:
                cur_part.exceptions[-1] = (cur_part.exceptions[-1] + "\n" + line).strip()
            elif active_bucket == "punishment":
                cur_part.punishment_lines.append(line)
            else:
                if has_jurisdiction and not cur_part.jurisdiction:
                    found_jur, stripped = _extract_jurisdiction(line)
                    if found_jur:
                        cur_part.jurisdiction = found_jur
                        line = stripped
                        if not line:
                            continue
                cur_part.body_lines.append(line)

    flush_orphan_chapter()

    # Finalize drafts into schema objects
    articles_by_id: dict[str, dict[str, Any]] = {}
    ordered_ids: list[str] = []
    all_warnings: list[UnparsedWarning] = []

    for draft in drafts:
        if not draft.parts:
            single_part = _PartDraft(
                part="",
                jurisdiction=draft.default_jurisdiction if has_jurisdiction else "",
                body_lines=list(draft.preamble_lines),
            )
            draft.preamble_lines.clear()
            draft.parts.append(single_part)

        title = draft.title.strip()
        if not title and draft.parts and draft.parts[0].body_lines:
            first_line = draft.parts[0].body_lines[0]
            title = first_line[:140].rstrip(" ,;:")

        if (
            len(draft.parts) == 1
            and not draft.parts[0].body_lines
            and not draft.parts[0].punishment_lines
            and title
        ):
            draft.parts[0].body_lines.append(title)

        final_parts: list[dict[str, Any]] = []
        for p in draft.parts:
            body_text = "\n".join(p.body_lines).strip()
            punishment_text = " ".join(p.punishment_lines).strip()

            # Check only explicit inline punishment clauses (e.g. "... — наказывается ...")
            if has_punishments and not punishment_text and body_text:
                clean_body, inline_pun = _split_inline_punishment(body_text)
                if inline_pun:
                    body_text = clean_body
                    punishment_text = inline_pun

            if (
                has_punishments
                and len(draft.parts) == 1
                and punishment_text
                and title
                and _INLINE_PUNISHMENT_RE.search(title)
            ):
                clean_t, _ = _split_inline_punishment(title)
                if clean_t:
                    title = clean_t

            punishment, part_warnings = parse_punishment(
                raw_punishment=punishment_text,
                code_id=code_id,
                article_number=draft.number,
                part_label=p.part,
                has_punishments=has_punishments,
            )
            all_warnings.extend(part_warnings)

            final_parts.append(
                {
                    "part": p.part,
                    "jurisdiction": p.jurisdiction if has_jurisdiction else "",
                    "text": body_text,
                    "punishment": punishment,
                    "notes": [n for n in p.notes if n],
                    "exceptions": [e for e in p.exceptions if e],
                }
            )

        article_obj: dict[str, Any] = {
            "id": draft.article_id,
            "code": code_id,
            "number": draft.number,
            "chapter": draft.chapter,
            "title": title,
            "keywords": [],
            "parts": final_parts,
        }

        if draft.article_id in articles_by_id:
            prev = articles_by_id[draft.article_id]
            prev_score = sum(len(x["text"]) + len(x["punishment"]["raw"]) for x in prev["parts"])
            new_score = sum(len(x["text"]) + len(x["punishment"]["raw"]) for x in article_obj["parts"])
            if new_score >= prev_score:
                articles_by_id[draft.article_id] = article_obj
        else:
            articles_by_id[draft.article_id] = article_obj
            ordered_ids.append(draft.article_id)

    articles = [articles_by_id[aid] for aid in ordered_ids]
    return articles, all_warnings
