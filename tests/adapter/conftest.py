# SPDX-License-Identifier: GPL-2.0-only
"""The launcher adapter's scenarios (Phase 5), run through tools/drive.py in
one of three places, chosen by NX2_DRIVE_TRANSPORT:

  local       (default) the adapter in this machine's CPython: the macOS tier
              (`make test`), and Linux in CI;
  gx-plain    the adapter in build/rootfs/rootfs.ext4 under gx-bench
  gx-nx2like  (docker/bench-arm64; tests/bench/adapter.sh, `make bench` and
              `make test-nx2like`).

Each test gets its own folders (data/, game/, cache/, logs/), its own fake
TTR API (tools/fake_ttr_api) and its own adapter run. After each test every
file under those folders, and every log, is searched for every secret the
test used (fixture passwords, master passwords, tokens typed, the fake's
tokens and cookie), plain and in base64: a hit fails the test (rule 4).
"""

from __future__ import annotations

import os
import secrets
import shutil
import subprocess
import sys
from collections.abc import Iterator
from pathlib import Path
from typing import Any

import pytest

from tools.drive import Driver, Session

ROOT = Path(__file__).resolve().parents[2]
TRANSPORT = os.environ.get("NX2_DRIVE_TRANSPORT", "local")
LEAKS: list[str] = []      # every hit of every test, for the suite's last check
CHECKED: list[str] = []    # tests whose folders were searched


def pytest_report_header(config: Any) -> str:
    return f"adapter scenarios: transport {TRANSPORT}"


@pytest.fixture(scope="session")
def stub(tmp_path_factory: pytest.TempPathFactory) -> Path | None:
    """The stub engine for this machine (local); the guest has its own
    (/opt/Toontown-Rewritten-NX/tests/stub-engine, rootfs/build.sh)."""
    if TRANSPORT != "local":
        return None
    out = tmp_path_factory.mktemp("stub") / "stub-engine"
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if cc is None:
        pytest.skip("no C compiler for the stub engine")
    subprocess.run([cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-DSTUB_NO_NX2HOST",
                    "-o", str(out), str(ROOT / "tests" / "stub-engine" / "stub_engine.c")],
                   check=True)
    return out


class Run:
    """One test's session, with secrets made for it."""

    def __init__(self, session: Session) -> None:
        self.s = session

    def secret(self, name: str) -> str:
        value = f"{name}-{secrets.token_hex(6)}"
        self.s.secrets.append(value)
        return value

    def fake(self, *args: Any, **kwargs: Any) -> Any:
        return self.s.start_fake(*args, **kwargs)

    def adapter(self, **kwargs: Any) -> Driver:
        d = self.s.start_adapter(**kwargs)
        d.expect("hello")
        d.expect("ready")
        return d

    @property
    def game(self) -> Path:
        return self.s.game

    @property
    def dirs(self) -> Any:
        return self.s.dirs

    def settings_file(self) -> Path:
        return self.s.dirs.data / "launcher" / "launcher.json"


@pytest.fixture
def run(tmp_path: Path, stub: Path | None, request: pytest.FixtureRequest) -> Iterator[Run]:
    yield from _run(tmp_path / "run", stub, request, None)


def _run(root: Path, stub: Path | None, request: pytest.FixtureRequest,
         game_dir: Path | None) -> Iterator[Run]:
    session = Session(root, transport=TRANSPORT, stub=stub, game_dir=game_dir,
                      timeout=float(os.environ.get("NX2_DRIVE_TIMEOUT", "180")))
    r = Run(session)
    try:
        yield r
    finally:
        session.close()
        found = session.scan()
        CHECKED.append(request.node.name)
        LEAKS.extend(f"{request.node.name}: {f}" for f in found)
        assert not found, f"secrets found after the test: {found}"


@pytest.fixture
def small_game(tmp_path: Path) -> Iterator[Path]:
    """An install directory on a file system with about 64 KB free: a real
    ENOSPC for the patcher (macOS: a 2 MB HFS+ image; the bench: a tmpfs the
    container is given, NX2_SMALL_FS)."""
    if TRANSPORT == "local" and sys.platform == "darwin":
        image, mnt = tmp_path / "small.dmg", tmp_path / "small"
        mnt.mkdir()
        subprocess.run(["hdiutil", "create", "-size", "2m", "-fs", "HFS+", "-volname", "nx2small",
                        "-layout", "NONE", "-quiet", str(image)], check=True)
        subprocess.run(["hdiutil", "attach", str(image), "-mountpoint", str(mnt), "-nobrowse",
                        "-quiet"], check=True)
        try:
            yield _fill(mnt / "game")
        finally:
            subprocess.run(["hdiutil", "detach", str(mnt), "-force", "-quiet"], check=False)
    else:
        small = os.environ.get("NX2_SMALL_FS")
        if not small:
            pytest.skip("no small file system here (macOS makes one; the bench sets NX2_SMALL_FS)")
        game = Path(small) / f"game-{secrets.token_hex(4)}"
        try:
            yield _fill(game)
        finally:
            shutil.rmtree(game, ignore_errors=True)


def _fill(game: Path) -> Path:
    game.mkdir(parents=True)
    stat = os.statvfs(game)
    free = stat.f_bavail * stat.f_frsize
    keep = 64 * 1024
    if free > keep:
        with open(game.parent / f"filler-{game.name}", "wb") as f:
            f.write(b"\0" * (free - keep))
    return game


@pytest.fixture
def run_small(tmp_path: Path, stub: Path | None, small_game: Path,
              request: pytest.FixtureRequest) -> Iterator[Run]:
    yield from _run(tmp_path / "run", stub, request, small_game)


def pytest_terminal_summary(terminalreporter: Any) -> None:
    """The suite's leak scan, in one line (Phase 5 acceptance): after every
    test its data/, cache/, logs/ and install folders and every log were
    searched for every secret it used."""
    if CHECKED:
        terminalreporter.write_line(
            f"leak scan ({TRANSPORT}): {len(CHECKED)} tests' data/, cache/, logs/ and install "
            f"folders searched for their secrets (plain and base64): {len(LEAKS)} found")
        for leak in LEAKS:
            terminalreporter.write_line(f"  LEAK {leak}")
