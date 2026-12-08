# SPDX-License-Identifier: GPL-2.0-only
#
# Toontown-Rewritten-NX (unofficial) - the game's latest news post for the login screen
# (ADR 0031). Simple TTR Launcher shows no news; this is the one address the
# app asks that upstream does not (the owner's decision, 2026-12-07): TTR's
# public news API, once per start, from a thread of its own so the login is
# never held up by it. The last post that came is kept in cache/news.json and
# sent while the new one is on its way, or instead of it when the network is
# down.
from __future__ import annotations

import html
import json
import os
import threading
from html.parser import HTMLParser
from typing import Any, Callable

NEWS_URL = "https://www.toontownrewritten.com/api/news"
CACHE_NAME = "news.json"
TIMEOUT = 10
BODY_MAX = 3500         # protocol texts are cut at 4 KB (docs/protocol.md)
FIELD_MAX = 200


class _Text(HTMLParser):
    """The post's HTML as plain text: paragraphs become blank lines, line
    breaks new lines, images and everything else nothing."""

    BLOCKS = {"p", "div", "h1", "h2", "h3", "h4", "ul", "ol", "blockquote"}

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.parts: list[str] = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        if tag == "br":
            self.parts.append("\n")
        elif tag == "li":
            self.parts.append("\n• ")
        elif tag in self.BLOCKS:
            self.parts.append("\n\n")

    def handle_endtag(self, tag: str) -> None:
        if tag in self.BLOCKS:
            self.parts.append("\n\n")

    def handle_data(self, data: str) -> None:
        self.parts.append(data)


def to_text(body: str) -> str:
    p = _Text()
    p.feed(body)
    p.close()
    text = "".join(p.parts).replace("\r", "").replace(" ", " ")
    lines = [" ".join(line.split()) for line in text.split("\n")]
    out: list[str] = []
    for line in lines:
        if line or (out and out[-1]):
            out.append(line)
    while out and not out[-1]:
        out.pop()
    return "\n".join(out)


def _field(post: dict[str, Any], name: str, cap: int = FIELD_MAX) -> str:
    v = post.get(name)
    return html.unescape(v)[:cap] if isinstance(v, str) else ""


def message(post: dict[str, Any], source: str) -> dict[str, Any] | None:
    """The protocol's `news` message for a post of the API, or None if the
    post is not one."""
    title = _field(post, "title")
    body = post.get("body")
    if not title or not isinstance(body, str):
        return None
    text = to_text(body)
    if len(text) > BODY_MAX:
        text = text[:BODY_MAX].rsplit(" ", 1)[0] + " …"
    return {"type": "news", "title": title, "author": _field(post, "author"),
            "date": _field(post, "date"), "body": text, "source": source}


def _read_cache(path: str) -> dict[str, Any] | None:
    try:
        with open(path, encoding="utf-8") as f:
            post = json.load(f)
        return post if isinstance(post, dict) else None
    except (OSError, ValueError):
        return None


def _write_cache(path: str, post: dict[str, Any]) -> None:
    keep = {k: post[k] for k in ("title", "author", "date", "body", "postId") if k in post}
    tmp = path + ".new"
    try:
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(keep, f)
        os.replace(tmp, path)
    except OSError:
        pass


def fetch(cache_dir: str, send: Callable[[dict[str, Any]], None],
          log: Callable[[str], None], get: Callable[..., Any] | None = None) -> str:
    """Sends the cached post, then the live one. Returns what happened, for
    the log and the tests: "live", "cache" or "none"."""
    path = os.path.join(cache_dir, CACHE_NAME)
    cached = _read_cache(path)
    sent_cache = False
    if cached is not None:
        m = message(cached, "cache")
        if m:
            send(m)
            sent_cache = True
    try:
        if get is None:
            import requests
            get = requests.get
        r = get(NEWS_URL, timeout=TIMEOUT)
        if getattr(r, "status_code", 0) != 200:
            raise ValueError(f"HTTP {getattr(r, 'status_code', '?')}")
        post = r.json()
        if not isinstance(post, dict):
            raise ValueError("not an object")
        m = message(post, "live")
        if m is None:
            raise ValueError("not a post")
    except Exception as e:  # noqa: BLE001 - the news is never worth stopping for
        log(f"news: not fetched ({type(e).__name__}); "
            f"{'the last post kept' if sent_cache else 'none to show'}")
        return "cache" if sent_cache else "none"
    if cached is None or cached.get("postId") != post.get("postId") or \
            cached.get("body") != post.get("body"):
        _write_cache(path, post)
    send(m)
    log(f"news: post {post.get('postId', '?')} ({len(m['body'])} characters)")
    return "live"


def start(cache_dir: str, send: Callable[[dict[str, Any]], None],
          log: Callable[[str], None]) -> threading.Thread:
    t = threading.Thread(target=fetch, args=(cache_dir, send, log), name="news", daemon=True)
    t.start()
    return t
