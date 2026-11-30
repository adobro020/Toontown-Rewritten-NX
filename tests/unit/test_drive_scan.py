# SPDX-License-Identifier: GPL-2.0-only
"""The leak scan of tools/drive.py finds what it must (the control for the
adapter suite's "0 found"): a secret planted plain, in base64 (padded or
not, standard or URL-safe), in any of data/, cache/, logs/ or the install
folder; nothing when there is none."""

from __future__ import annotations

import base64
from pathlib import Path

import pytest

from tools.drive import Session


@pytest.mark.parametrize("where", ["data/launcher/x.json", "cache/tmp/a", "logs/gx.log", "game/f"])
@pytest.mark.parametrize("form", ["plain", "b64", "b64-unpadded", "urlsafe"])
def test_planted_secret_found(tmp_path: Path, where: str, form: str) -> None:
    s = Session(tmp_path / "s")
    secret = "planted-secret-x?>"          # base64 of it has + / and =
    s.secrets.append(secret)
    raw = secret.encode()
    data = {"plain": raw, "b64": base64.b64encode(raw),
            "b64-unpadded": base64.b64encode(raw).rstrip(b"="),
            "urlsafe": base64.urlsafe_b64encode(raw)}[form]
    path = s.root / where
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"before " + data + b" after")
    found = s.scan()
    assert found and all(where in f for f in found), found
    assert secret not in " ".join(found)        # the report never holds the value


def test_nothing_found_when_clean(tmp_path: Path) -> None:
    s = Session(tmp_path / "s")
    s.secrets.append("not-written-anywhere")
    (s.root / "logs" / "gx.log").write_text("nothing here\n")
    assert s.scan() == []
