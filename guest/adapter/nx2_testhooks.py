# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): test hooks of debug builds only. Not in a release
image (tools/stage_adapter.py leaves this file out), and used only when the
adapter is started with ``--test-redirect <config>``, which its log's first
line names.

The config (JSON, written by tools/drive.py next to the fake server's CA):

  {"ip": "10.0.2.2", "port": 28780,          where the fake TTR API listens
   "ca": "/mnt/data/nx2-test/ca.pem",         the fake's throwaway CA
   "hosts": ["www.toontownrewritten.com", ...],   names sent there
   "refuse_first": 0,                         connections refused first
                                              ("network down", then up)
   "sleep_scale": 0.0,                        the launcher's waits (retry,
                                              queue) multiplied by this
   "wipe_game": false}                        empty the install directory
                                              first (a fresh install each
                                              run), only if it is inside
                                              NX2_CACHE (the console's flow)

Every connection to a name in ``hosts`` on port 443 goes to ip:port, at
urllib3's socket layer (tools/fake_ttr_api/redirect.py's method); every other
destination is refused, so a test can never reach TTR (rule 5). TLS runs end
to end with the real names, against the fake's CA only.
"""

from __future__ import annotations

import json
import os
import threading
import types
from typing import Any


def install(path: str, helper: types.ModuleType, launcher: types.ModuleType) -> str:
    with open(path, encoding="utf-8") as f:
        cfg = json.load(f)
    import urllib3.util.connection as u3conn

    names = set(cfg["hosts"])
    target = (cfg["ip"], int(cfg["port"]))
    refuse = [int(cfg.get("refuse_first", 0))]
    lock = threading.Lock()
    original = u3conn.create_connection

    def create_connection(address: tuple[str, int], *args: Any, **kwargs: Any) -> Any:
        host, port = address
        if host not in names or port != 443:
            raise ConnectionRefusedError(f"test redirect: {host}:{port} is not a fake TTR host")
        with lock:
            down = refuse[0] > 0
            refuse[0] -= down
        if down:
            raise ConnectionRefusedError("test redirect: network down")
        return original(target, *args, **kwargs)

    u3conn.create_connection = create_connection  # type: ignore[assignment]
    for k in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"):
        os.environ.pop(k, None)
    os.environ["REQUESTS_CA_BUNDLE"] = cfg["ca"]

    scale = float(cfg.get("sleep_scale", 1.0))
    if scale != 1.0:
        import time as real_time
        scaled = types.ModuleType("time", "the launcher's time: waits scaled (test hook)")
        scaled.__getattr__ = lambda name: getattr(real_time, name)  # type: ignore[attr-defined]
        scaled.sleep = lambda s: real_time.sleep(max(0.0, s * scale))  # type: ignore[attr-defined]
        helper.time = scaled
        launcher.time = scaled
    wiped = ""
    if cfg.get("wipe_game"):
        import shutil
        game = os.path.realpath(os.environ.get("NX2_GAME", "/mnt/game"))
        cache = os.path.realpath(os.environ.get("NX2_CACHE", "/mnt/cache"))
        if game.startswith(cache + os.sep) and os.path.isdir(game):
            shutil.rmtree(game)
            wiped = f", {game} emptied"
        os.makedirs(game, exist_ok=True)
    return (f"{len(names)} TTR host names -> {target[0]}:{target[1]}, CA {cfg['ca']}, "
            f"refuse first {refuse[0]}, waits x{scale:g}{wiped}")
