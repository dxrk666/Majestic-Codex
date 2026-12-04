"""XenForo 2 HTML extraction: pagination discovery, OP-only filtering, and bbWrapper text normalization."""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from html.parser import HTMLParser
from typing import Iterable
from urllib.parse import urljoin

try:
    from bs4 import BeautifulSoup, NavigableString, Tag  # type: ignore

    HAS_BS4 = True
except ImportError:  # pragma: no cover - exercised when bs4 is not installed
    HAS_BS4 = False


_VOID_TAGS = frozenset(
    {
        "area",
        "base",
        "br",
        "col",
        "embed",
        "hr",
        "img",
        "input",
        "link",
        "meta",
        "param",
        "source",
        "track",
        "wbr",
    }
)

_SKIP_TAGS = frozenset({"script", "style", "noscript", "template", "svg"})

_BLOCK_TAGS = frozenset(
    {
        "address",
        "article",
        "aside",
        "blockquote",
        "dd",
        "details",
        "div",
        "dl",
        "dt",
        "fieldset",
        "figcaption",
        "figure",
        "footer",
        "form",
        "h1",
        "h2",
        "h3",
        "h4",
        "h5",
        "h6",
        "header",
        "hr",
        "li",
        "main",
        "nav",
        "ol",
        "p",
        "pre",
        "section",
        "table",
        "tbody",
        "tfoot",
        "thead",
        "tr",
        "ul",
    }
)

_DDOS_MARKERS = (
    "ddos protection by react",
    "checking your browser",
    "react-ddos",
    "please wait while your request is being verified",
)


@dataclass
class ForumPost:
    post_id: str
    author: str
    user_id: str | None
    text: str
    page_num: int
    timestamp: str | None = None
    last_edit: str | None = None


@dataclass
class ThreadExtractionResult:
    op_author: str
    op_user_id: str | None
    total_posts: int
    kept_posts: list[ForumPost]
    skipped_posts: int
    latest_timestamp: str | None


class DDoSProtectionError(RuntimeError):
    """Raised when fetched/loaded HTML looks like a DDoS challenge stub instead of a XenForo thread."""


# ---------------------------------------------------------------------------
# Lightweight stdlib DOM fallback (mirrors the subset of BS4 API we need)
# ---------------------------------------------------------------------------


@dataclass
class _Node:
    tag: str  # "#document", "#text", or lowercase tag name
    attrs: dict[str, str] = field(default_factory=dict)
    children: list[_Node] = field(default_factory=list)
    text: str = ""

    @property
    def classes(self) -> set[str]:
        raw = self.attrs.get("class", "")
        return set(raw.split()) if raw else set()

    def iter_elements(self) -> Iterable[_Node]:
        if self.tag not in ("#document", "#text"):
            yield self
        for child in self.children:
            yield from child.iter_elements()

    def find_all(self, tag: str | None = None, class_name: str | None = None) -> list[_Node]:
        out: list[_Node] = []
        for el in self.iter_elements():
            if tag is not None and el.tag != tag:
                continue
            if class_name is not None and class_name not in el.classes:
                continue
            out.append(el)
        return out

    def find_first(self, tag: str | None = None, class_name: str | None = None) -> _Node | None:
        for el in self.iter_elements():
            if tag is not None and el.tag != tag:
                continue
            if class_name is not None and class_name not in el.classes:
                continue
            return el
        return None


class _StdlibDOMBuilder(HTMLParser):
    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.root = _Node("#document")
        self._stack: list[_Node] = [self.root]

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        tag_l = tag.lower()
        attr_map = {k.lower(): (v if v is not None else "") for k, v in attrs}
        node = _Node(tag=tag_l, attrs=attr_map)
        self._stack[-1].children.append(node)
        if tag_l not in _VOID_TAGS:
            self._stack.append(node)

    def handle_startendtag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        tag_l = tag.lower()
        attr_map = {k.lower(): (v if v is not None else "") for k, v in attrs}
        node = _Node(tag=tag_l, attrs=attr_map)
        self._stack[-1].children.append(node)

    def handle_endtag(self, tag: str) -> None:
        tag_l = tag.lower()
        if tag_l in _VOID_TAGS:
            return
        for idx in range(len(self._stack) - 1, 0, -1):
            if self._stack[idx].tag == tag_l:
                del self._stack[idx:]
                break

    def handle_data(self, data: str) -> None:
        if data:
            self._stack[-1].children.append(_Node(tag="#text", text=data))


def _parse_stdlib(html: str) -> _Node:
    parser = _StdlibDOMBuilder()
    parser.feed(html)
    parser.close()
    return parser.root


def _stdlib_node_to_text(node: _Node) -> str:
    chunks: list[str] = []

    def walk(cur: _Node) -> None:
        if cur.tag == "#text":
            chunks.append(cur.text)
            return
        if cur.tag in _SKIP_TAGS:
            return
        classes = cur.classes
        # Skip attributed reply quotes from other users inside a post
        if cur.tag == "blockquote" and "bbCodeBlock--quote" in classes and cur.attrs.get("data-quote"):
            return
        # Skip XenForo UI expand links ("Нажмите, чтобы раскрыть...")
        if "bbCodeBlock-expandLink" in classes:
            return
        if cur.tag == "br":
            chunks.append("\n")
            return
        is_block = cur.tag in _BLOCK_TAGS
        if is_block:
            chunks.append("\n")
        if cur.tag == "td" or cur.tag == "th":
            chunks.append(" ")
        for ch in cur.children:
            walk(ch)
        if cur.tag == "td" or cur.tag == "th":
            chunks.append(" ")
        if is_block:
            chunks.append("\n")

    walk(node)
    return _normalize_bb_text("".join(chunks))


def _bs4_node_to_text(node: Tag) -> str:
    chunks: list[str] = []

    def walk(cur: Tag | NavigableString) -> None:
        if isinstance(cur, NavigableString):
            chunks.append(str(cur))
            return
        tag = (cur.name or "").lower()
        if tag in _SKIP_TAGS:
            return
        classes = set(cur.get("class") or [])
        if tag == "blockquote" and "bbCodeBlock--quote" in classes and cur.get("data-quote"):
            return
        if "bbCodeBlock-expandLink" in classes:
            return
        if tag == "br":
            chunks.append("\n")
            return
        is_block = tag in _BLOCK_TAGS
        if is_block:
            chunks.append("\n")
        if tag in ("td", "th"):
            chunks.append(" ")
        for ch in cur.children:
            walk(ch)
        if tag in ("td", "th"):
            chunks.append(" ")
        if is_block:
            chunks.append("\n")

    walk(node)
    return _normalize_bb_text("".join(chunks))


_CURLY_OR_MIXED_QUOTE_PAIR_RE = re.compile(
    r'["\u201c\u201d\u201e\u201f]([^"\u201c\u201d\u201e\u201f\n]{1,240}?)["\u201c\u201d\u201e\u201f]'
)


def normalize_typographic_quotes(text: str) -> str:
    """
    Normalize crooked/mismatched typographic quotes (e.g. `”Закон..."` or `“Wrong Way”`)
    into clean paired Russian guillemets `«...»`, and normalize curly apostrophes.
    """
    if not text:
        return text
    out = (
        text.replace("\u2018", "'")
        .replace("\u2019", "'")
        .replace("\u201a", "'")
        .replace("\u201b", "'")
    )
    # Only rewrite pairs when at least one quote in the line is a curly/typographic quote,
    # or convert paired quotes cleanly into «...» and collapse any leftover unpaired curly mark to ".
    if any(q in out for q in ("\u201c", "\u201d", "\u201e", "\u201f")):
        out = _CURLY_OR_MIXED_QUOTE_PAIR_RE.sub(r"«\1»", out)
        out = (
            out.replace("\u201c", '"')
            .replace("\u201d", '"')
            .replace("\u201e", '"')
            .replace("\u201f", '"')
        )
    return out


def _normalize_bb_text(raw: str) -> str:
    # Remove zero-width / BOM / bidi artifacts and normalize NBSP
    cleaned = (
        raw.replace("\r\n", "\n")
        .replace("\r", "\n")
        .replace("\xa0", " ")
        .replace("\u200b", "")
        .replace("\ufeff", "")
        .replace("\u200e", "")
        .replace("\u200f", "")
    )
    cleaned = normalize_typographic_quotes(cleaned)
    lines: list[str] = []
    prev_blank = False
    for line in cleaned.split("\n"):
        line = re.sub(r"[ \t]+", " ", line).strip()
        if not line:
            if lines and not prev_blank:
                lines.append("")
            prev_blank = True
        else:
            lines.append(line)
            prev_blank = False
    while lines and not lines[-1]:
        lines.pop()
    return "\n".join(lines)


def looks_like_ddos_stub(html: str) -> bool:
    low = html.lower()
    has_marker = any(m in low for m in _DDOS_MARKERS)
    has_posts = "bbwrapper" in low and ("message--post" in low or "data-content=\"post-" in low)
    return has_marker and not has_posts


def extract_next_page_url(html: str, current_url: str) -> str | None:
    """Return absolute URL of the next page in a XenForo thread, or None on the last page."""
    if HAS_BS4:
        soup = BeautifulSoup(html, "html.parser")
        link_next = soup.find("link", attrs={"rel": "next"})
        if link_next and link_next.get("href"):
            return urljoin(current_url, str(link_next["href"]))
        btn_next = soup.select_one("a.pageNav-jump--next[href]")
        if btn_next and btn_next.get("href"):
            return urljoin(current_url, str(btn_next["href"]))
        return None

    doc = _parse_stdlib(html)
    for link in doc.find_all("link"):
        rel = link.attrs.get("rel", "").lower().split()
        if "next" in rel and link.attrs.get("href"):
            return urljoin(current_url, link.attrs["href"])
    for a in doc.find_all("a", class_name="pageNav-jump--next"):
        if a.attrs.get("href"):
            return urljoin(current_url, a.attrs["href"])
    return None


def extract_max_page(html: str) -> int:
    """Best-effort detection of total page count from XenForo pageNav."""
    pages = [1]
    for m in re.finditer(r"/page-(\d+)(?:[\"/?#]|$)", html):
        pages.append(int(m.group(1)))
    return max(pages)


def _extract_posts_from_page_bs4(html: str, page_num: int) -> list[ForumPost]:
    soup = BeautifulSoup(html, "html.parser")
    articles = soup.select("article.message--post, article.message[data-content^='post-']")
    seen_ids: set[str] = set()
    posts: list[ForumPost] = []
    for art in articles:
        post_id = str(art.get("data-content") or art.get("id") or f"p{page_num}-{len(posts)+1}")
        if post_id in seen_ids:
            continue
        seen_ids.add(post_id)

        author = str(art.get("data-author") or "").strip()
        user_id: str | None = None
        user_link = art.select_one(
            ".message-userDetails a[data-user-id], .message-name a[data-user-id], .message-avatar a[data-user-id]"
        )
        if user_link:
            uid = user_link.get("data-user-id")
            if uid is not None and str(uid).strip():
                user_id = str(uid).strip()
            if not author:
                author = user_link.get_text(" ", strip=True)

        bb = art.select_one(".message-body .bbWrapper") or art.select_one(".bbWrapper")
        if bb is None:
            continue
        text = _bs4_node_to_text(bb)

        timestamp: str | None = None
        time_el = art.select_one(".message-attribution time[datetime]")
        if time_el and time_el.get("datetime"):
            timestamp = str(time_el["datetime"])

        last_edit: str | None = None
        edit_el = art.select_one(".message-lastEdit time[datetime]")
        if edit_el and edit_el.get("datetime"):
            last_edit = str(edit_el["datetime"])

        posts.append(
            ForumPost(
                post_id=post_id,
                author=author,
                user_id=user_id,
                text=text,
                page_num=page_num,
                timestamp=timestamp,
                last_edit=last_edit,
            )
        )
    return posts


def _extract_posts_from_page_stdlib(html: str, page_num: int) -> list[ForumPost]:
    doc = _parse_stdlib(html)
    seen_ids: set[str] = set()
    posts: list[ForumPost] = []

    for art in doc.find_all("article"):
        classes = art.classes
        data_content = art.attrs.get("data-content", "")
        if "message--post" not in classes and not (
            "message" in classes and data_content.startswith("post-")
        ):
            continue

        post_id = data_content or art.attrs.get("id", "") or f"p{page_num}-{len(posts)+1}"
        if post_id in seen_ids:
            continue
        seen_ids.add(post_id)

        author = art.attrs.get("data-author", "").strip()
        user_id: str | None = None
        user_scope = (
            art.find_first(class_name="message-userDetails")
            or art.find_first(class_name="message-cell--user")
            or art
        )
        for a in user_scope.find_all("a"):
            uid = a.attrs.get("data-user-id", "").strip()
            if uid:
                user_id = uid
                if not author:
                    author = _stdlib_node_to_text(a).strip()
                break

        bb = art.find_first(class_name="bbWrapper")
        if bb is None:
            continue
        text = _stdlib_node_to_text(bb)

        timestamp: str | None = None
        attr_header = art.find_first(class_name="message-attribution")
        if attr_header:
            t_el = attr_header.find_first("time")
            if t_el and t_el.attrs.get("datetime"):
                timestamp = t_el.attrs["datetime"]

        last_edit: str | None = None
        edit_div = art.find_first(class_name="message-lastEdit")
        if edit_div:
            t_el = edit_div.find_first("time")
            if t_el and t_el.attrs.get("datetime"):
                last_edit = t_el.attrs["datetime"]

        posts.append(
            ForumPost(
                post_id=post_id,
                author=author,
                user_id=user_id,
                text=text,
                page_num=page_num,
                timestamp=timestamp,
                last_edit=last_edit,
            )
        )
    return posts


def extract_posts_from_page(html: str, page_num: int = 1) -> list[ForumPost]:
    """Extract all XenForo posts from a single HTML page."""
    if looks_like_ddos_stub(html):
        raise DDoSProtectionError(
            f"Страница {page_num} похожа на заглушку DDoS-защиты (нет постов XenForo)."
        )
    if HAS_BS4:
        return _extract_posts_from_page_bs4(html, page_num)
    return _extract_posts_from_page_stdlib(html, page_num)


def extract_op_posts(pages_html: list[str]) -> ThreadExtractionResult:
    """
    Extract posts across ALL thread pages and keep ONLY posts authored by the
    thread starter (OP / ТС — author of the very first post on page 1).
    """
    if not pages_html:
        raise ValueError("Не передано ни одной HTML-страницы треда.")

    all_posts: list[ForumPost] = []
    for idx, html in enumerate(pages_html, start=1):
        page_posts = extract_posts_from_page(html, page_num=idx)
        all_posts.extend(page_posts)

    if not all_posts:
        raise DDoSProtectionError(
            "На страницах треда не найдено ни одного поста (.message-body .bbWrapper). "
            "Возможно, страница не прошла JS-проверку DDoS или изменилась вёрстка."
        )

    first_post = all_posts[0]
    op_user_id = first_post.user_id
    op_author = first_post.author

    kept: list[ForumPost] = []
    skipped = 0
    timestamps: list[str] = []

    for post in all_posts:
        is_op = False
        if op_user_id and post.user_id:
            is_op = post.user_id == op_user_id
        elif op_author and post.author:
            is_op = post.author.casefold() == op_author.casefold()
        elif post is first_post:
            is_op = True

        if is_op:
            kept.append(post)
            if post.last_edit:
                timestamps.append(post.last_edit)
            elif post.timestamp:
                timestamps.append(post.timestamp)
        else:
            skipped += 1

    latest_ts = max(timestamps) if timestamps else None
    return ThreadExtractionResult(
        op_author=op_author,
        op_user_id=op_user_id,
        total_posts=len(all_posts),
        kept_posts=kept,
        skipped_posts=skipped,
        latest_timestamp=latest_ts,
    )
