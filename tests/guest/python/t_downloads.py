# SPDX-License-Identifier: GPL-2.0-only
"""Eight downloads at once from the fake TTR API's mirrors with tqdm's
``thread_map`` (the launcher's patcher downloads on a thread pool), each
checked by SHA-1. Eight threads on gx, eight TLS sessions through the NAT.
"""

from __future__ import annotations

import hashlib
import io
import sys

import nx2test
import requests
from tqdm.contrib.concurrent import thread_map


def main() -> int:
    t = nx2test.Test("py-downloads")
    cfg = nx2test.config()
    fake = cfg["fake"]
    names = sorted(fake["downloads"])
    jobs = [(fake["mirror_hosts"][i % 2], names[i % len(names)]) for i in range(8)]
    session = requests.Session()

    def fetch(job: tuple[str, str]) -> tuple[str, str, int]:
        host, name = job
        r = session.get(f"https://{host}/patches/{name}", verify=fake["ca"], timeout=30)
        r.raise_for_status()
        return name, hashlib.sha1(r.content).hexdigest(), len(r.content)

    with nx2test.fake_hosts(cfg):
        with nx2test.timed() as took:
            results = t.run("thread_map of 8 downloads",
                            lambda: thread_map(fetch, jobs, max_workers=8,
                                               file=io.StringIO(), desc="downloads"))
    if results:
        t.check("8 downloads came back", len(results) == 8, str(len(results)))
        for name, digest, size in results:
            t.check(f"{name} ({size} bytes) matches its SHA-1", digest == fake["downloads"][name])
        total = sum(r[2] for r in results)
        nx2test.metric("downloads.seconds", took[0], "s")
        nx2test.metric("downloads.bytes", total, "bytes")
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
