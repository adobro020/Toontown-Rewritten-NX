# SPDX-License-Identifier: GPL-2.0-only
"""The login screen's news (guest/adapter/nx2_news.py, ADR 0031)."""
from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "guest" / "adapter"))
import nx2_news  # noqa: E402

POST = {
    "title": "A &amp; B",
    "postId": 3,
    "author": "Someone",
    "body": "<p>Hello <em>there</em>! </p>\r\n<p><img src=\"x.png\"></p>\r\n"
            "<p>Line one<br>line two</p><ul><li>a</li><li>b</li></ul>",
    "date": "December 4, 2026 at 12:00 PM",
}


class Resp:
    def __init__(self, status: int, data: Any) -> None:
        self.status_code = status
        self._data = data

    def json(self) -> Any:
        if isinstance(self._data, Exception):
            raise self._data
        return self._data


def run(tmp_path: Path, get: Any) -> tuple[str, list[dict[str, Any]], list[str]]:
    sent: list[dict[str, Any]] = []
    logs: list[str] = []
    what = nx2_news.fetch(str(tmp_path), sent.append, logs.append, get=get)
    return what, sent, logs


def test_text_from_html() -> None:
    assert nx2_news.to_text(POST["body"]) == "Hello there!\n\nLine one\nline two\n\n• a\n• b"


def test_live_post_sent_and_cached(tmp_path: Path) -> None:
    asked: list[str] = []

    def get(url: str, timeout: float) -> Resp:
        asked.append(url)
        assert timeout == nx2_news.TIMEOUT
        return Resp(200, POST)

    what, sent, logs = run(tmp_path, get)
    assert what == "live"
    assert asked == ["https://www.toontownrewritten.com/api/news"]
    assert sent == [{"type": "news", "title": "A & B", "author": "Someone",
                     "date": "December 4, 2026 at 12:00 PM",
                     "body": "Hello there!\n\nLine one\nline two\n\n• a\n• b", "source": "live"}]
    assert json.loads((tmp_path / "news.json").read_text())["postId"] == 3
    assert logs == ["news: post 3 (40 characters)"]


@pytest.mark.parametrize("answer", [Resp(503, None), Resp(200, ValueError("bad json")),
                                    Resp(200, ["not", "a", "post"]), Resp(200, {"title": "no body"}),
                                    OSError("network down")])
def test_failure_sends_the_cached_post(tmp_path: Path, answer: Any) -> None:
    (tmp_path / "news.json").write_text(json.dumps(POST))

    def get(url: str, timeout: float) -> Resp:
        if isinstance(answer, Exception):
            raise answer
        return answer

    what, sent, logs = run(tmp_path, get)
    assert what == "cache"
    assert [m["source"] for m in sent] == ["cache"]
    assert "the last post kept" in logs[0]


def test_failure_without_cache_sends_nothing(tmp_path: Path) -> None:
    def get(url: str, timeout: float) -> Resp:
        raise OSError("down")

    what, sent, logs = run(tmp_path, get)
    assert (what, sent) == ("none", [])
    assert logs == ["news: not fetched (OSError); none to show"]


def test_cache_first_then_live(tmp_path: Path) -> None:
    (tmp_path / "news.json").write_text(json.dumps(dict(POST, postId=2, title="Old")))
    what, sent, _ = run(tmp_path, lambda url, timeout: Resp(200, POST))
    assert what == "live"
    assert [(m["title"], m["source"]) for m in sent] == [("Old", "cache"), ("A & B", "live")]
    assert json.loads((tmp_path / "news.json").read_text())["postId"] == 3


def test_long_body_cut(tmp_path: Path) -> None:
    post = dict(POST, body="<p>" + "word " * 2000 + "</p>")
    _, sent, _ = run(tmp_path, lambda url, timeout: Resp(200, post))
    body = sent[0]["body"]
    assert len(body) <= nx2_news.BODY_MAX + 2 and body.endswith("…")
