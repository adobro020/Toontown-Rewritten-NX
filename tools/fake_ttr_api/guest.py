# SPDX-License-Identifier: GPL-2.0-only
"""The fake TTR API for the guest's Python tests (tests/guest/python), on
the bench and for the console.

    python3 -m tools.fake_ttr_api.guest --data DIR --cache DIR --advertise IP
            [--bind ADDR] [--port N] [--live] [--fixture FILE.bz2]

Writes, then serves until stopped:

  DIR(data)/nx2-test/config.json   where the guest finds the fake server
                                   (IP, ports, host names, files and their
                                   SHA-1s), the fixture's checks, and whether
                                   the one live TTR request is allowed
  DIR(data)/nx2-test/ca.pem        the throwaway CA the guest trusts
  DIR(cache)/nx2-fixture.bz2       the 100 MB patch fixture (copied)

Two TLS listeners: the fake API (``--port``, the success scenario) and the
same with a certificate that is not valid yet (``--port`` + 1, or any free
port), which stands for a client whose clock is wrong. Both certificates
come from one CA, so only the clock tells them apart.

``--advertise`` is the address the guest connects to: 10.0.2.2 on the bench
(gx's NAT gives the host's loopback there) or the Mac's address on the
network for the console. Nothing here talks to TTR's servers; ``--live`` only
tells the guest's one live test (t_live.py) that it may make its single GET
(CLAUDE.md rule 5; the human's choice per run).
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import shutil
import signal
import ssl
import tempfile
import threading
import time
from http.server import ThreadingHTTPServer
from pathlib import Path

from .certs import issue_cert
from .server import CDN_HOST, HOSTS, LOGIN_HOST, MANIFEST_PATH, MIRROR_HOSTS, FakeTTR, _Handler

GUEST_DATA = "/mnt/data"
GUEST_CACHE = "/mnt/cache"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--data", required=True, type=Path)
    parser.add_argument("--cache", required=True, type=Path)
    parser.add_argument("--advertise", required=True)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=0)
    parser.add_argument("--live", action="store_true")
    parser.add_argument("--fixture", type=Path)
    args = parser.parse_args()

    test_dir = args.data / "nx2-test"
    test_dir.mkdir(parents=True, exist_ok=True)
    args.cache.mkdir(parents=True, exist_ok=True)
    fixture = None
    if args.fixture:
        meta = json.loads(args.fixture.with_name(args.fixture.name + ".json").read_text())
        target = args.cache / "nx2-fixture.bz2"
        if not target.exists() or target.stat().st_size != meta["size_compressed"]:
            shutil.copyfile(args.fixture, target)
        fixture = {"path": f"{GUEST_CACHE}/nx2-fixture.bz2", **meta}

    with tempfile.TemporaryDirectory() as tmp:
        fake = FakeTTR(Path(tmp), "success", bind=(args.bind, args.port)).start()
        now = datetime.datetime.now(datetime.timezone.utc)
        cert, key = issue_cert(fake.certs, list(HOSTS), now + datetime.timedelta(hours=2),
                               now + datetime.timedelta(hours=20), "future")
        handler = type("FutureHandler", (_Handler,), {"fake": fake})
        future = ThreadingHTTPServer((args.bind, args.port + 1 if args.port else 0), handler)
        ctx = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
        ctx.load_cert_chain(cert, key)
        future.socket = ctx.wrap_socket(future.socket, server_side=True)
        future.daemon_threads = True
        threading.Thread(target=future.serve_forever, daemon=True).start()

        shutil.copyfile(fake.certs.ca_pem, test_dir / "ca.pem")
        config = {
            "fake": {
                "ip": args.advertise,
                "port": fake.port,
                "future_port": future.server_address[1],
                "ca": f"{GUEST_DATA}/nx2-test/ca.pem",
                "login_host": LOGIN_HOST,
                "cdn_host": CDN_HOST,
                "mirror_hosts": list(MIRROR_HOSTS),
                "manifest_path": MANIFEST_PATH,
                "downloads": {name: hashlib.sha1(data).hexdigest()
                              for name, data in sorted(fake.fixture.downloads.items())},
            },
            "fixture": fixture,
            "live": bool(args.live),
            "written_at": time.time(),
        }
        tmp_config = test_dir / "config.json.tmp"
        tmp_config.write_text(json.dumps(config, indent=1) + "\n")
        tmp_config.replace(test_dir / "config.json")
        print(f"fake TTR API for the guest: {args.bind}:{fake.port} (not yet valid: "
              f"{future.server_address[1]}), guest connects to {args.advertise}; "
              f"live TTR request {'allowed' if args.live else 'off'}", flush=True)

        stop = threading.Event()
        signal.signal(signal.SIGTERM, lambda *_: stop.set())
        signal.signal(signal.SIGINT, lambda *_: stop.set())
        stop.wait()
        future.shutdown()
        fake.stop()
        if fake.errors:
            print("fake TTR API: unexpected requests:", *fake.errors, sep="\n  ")
        print(f"fake TTR API: {len(fake.requests)} requests served", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
