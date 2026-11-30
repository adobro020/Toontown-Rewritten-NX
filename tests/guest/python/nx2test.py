# SPDX-License-Identifier: GPL-2.0-only
"""Shared by the guest's Python tests (Phase 4). Each test is one program
that prints exactly one ``PASS`` or one ``FAIL ...`` line at the end, as
runtime/ext/runlist.c and tests/bench/run.sh expect, after lines of its own:

    check: <what>: ok | FAILED (<why>)
    METRIC <name> <value> <unit>    numbers for docs/perf/python.md
    SKIP <why>                      a part that did not run, and why

The fake TTR API's address and the fixture come from
/mnt/data/nx2-test/config.json (tools/fake_ttr_api/guest.py writes it).
"""

from __future__ import annotations

import contextlib
import json
import os
import sys
import time
import traceback
from collections.abc import Callable, Iterator
from typing import Any

CONFIG = os.environ.get("NX2_TEST_CONFIG", "/mnt/data/nx2-test/config.json")
DATA = os.environ.get("NX2_DATA", "/mnt/data")
CACHE = os.environ.get("NX2_CACHE", "/mnt/cache")
START = time.perf_counter()


def config() -> dict[str, Any]:
    with open(CONFIG, encoding="utf-8") as f:
        return json.load(f)


def metric(name: str, value: float, unit: str) -> None:
    print(f"METRIC {name} {value:.3f} {unit}", flush=True)


class Test:
    """Collects checks; ``finish()`` prints the one PASS or FAIL line."""

    def __init__(self, name: str) -> None:
        self.name = name
        self.failed: list[str] = []
        self.checks = 0

    def check(self, what: str, ok: bool, why: str = "") -> bool:
        self.checks += 1
        print(f"check: {what}: {'ok' if ok else 'FAILED'}{'' if ok or not why else f' ({why})'}",
              flush=True)
        if not ok:
            self.failed.append(what)
        return ok

    def run(self, what: str, fn: Callable[[], Any]) -> Any:
        """Runs ``fn``; an exception is a failed check named ``what``."""
        try:
            return fn()
        except Exception as e:  # noqa: BLE001 - every failure is reported
            traceback.print_exc(file=sys.stdout)
            self.check(what, False, f"{type(e).__name__}: {e}")
            return None

    def raises(self, what: str, fn: Callable[[], Any],
               expect: type[BaseException] | tuple[type[BaseException], ...],
               match: str = "") -> BaseException | None:
        """``fn`` must raise ``expect`` (whose text contains ``match``)."""
        try:
            fn()
        except expect as e:
            ok = match.lower() in str(e).lower()
            self.check(what, ok, f"raised {type(e).__name__}: {e}")
            return e
        except Exception as e:  # noqa: BLE001
            self.check(what, False, f"raised {type(e).__name__}: {e}, not {expect}")
            return e
        self.check(what, False, "nothing was raised")
        return None

    def finish(self) -> int:
        metric(f"{self.name}.seconds", time.perf_counter() - START, "s")
        if self.failed:
            print(f"FAIL {self.name}: {len(self.failed)} of {self.checks} checks: "
                  + "; ".join(self.failed), flush=True)
            return 1
        print(f"{self.name}: {self.checks} checks", flush=True)
        print("PASS", flush=True)
        return 0


@contextlib.contextmanager
def timed() -> Iterator[list[float]]:
    out: list[float] = []
    t = time.perf_counter()
    try:
        yield out
    finally:
        out.append(time.perf_counter() - t)


@contextlib.contextmanager
def fake_hosts(cfg: dict[str, Any]) -> Iterator[None]:
    """requests' connections to TTR's host names go to the fake server
    (tools/fake_ttr_api/redirect.py's method, at urllib3's socket layer);
    any other destination is refused, so no test reaches TTR by accident
    (rule 5). TLS runs end to end with the real names for SNI and the
    certificate check."""
    import urllib3.util.connection as u3conn

    fake = cfg["fake"]
    names = {fake["login_host"], fake["cdn_host"], *fake["mirror_hosts"]}
    original = u3conn.create_connection

    def create_connection(address: tuple[str, int], *args: Any, **kwargs: Any) -> Any:
        host, port = address
        if host in names and port == 443:
            return original((fake["ip"], fake["port"]), *args, **kwargs)
        raise ConnectionRefusedError(f"test refused a connection to {host}:{port}")

    for k in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"):
        os.environ.pop(k, None)
    u3conn.create_connection = create_connection  # type: ignore[assignment]
    try:
        yield
    finally:
        u3conn.create_connection = original  # type: ignore[assignment]
