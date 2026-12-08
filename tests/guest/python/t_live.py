# SPDX-License-Identifier: GPL-2.0-only
"""The one request to TTR's real servers in a test run (CLAUDE.md rule 5;
the phase prompt allows exactly one public, unauthenticated GET documented
in ToontownRewritten/api-doc): ``GET /api/population`` (population.md at
api-doc e18126c), with a descriptive User-Agent as that page asks. DNS
through gx's NAT, TLS checked against certifi's store as requests does by
default.

Off unless the run allows it (config "live", from tools/fake_ttr_api/guest.py
--live): then the test prints SKIP and passes, and the runner reports the
skip. Nothing of the answer but its shape is printed.
"""

from __future__ import annotations

import socket
import sys

import nx2test
import requests

URL = "https://www.toontownrewritten.com/api/population"
AGENT = "Toontown-Rewritten-NX-guest-test/0.4 (unofficial homebrew; one request per test run)"


def main() -> int:
    t = nx2test.Test("py-live")
    if not nx2test.config().get("live"):
        print("SKIP live TTR request not allowed for this run (--live / TTR_LIVE=1)")
        return t.finish()
    with nx2test.timed() as dns:
        addresses = t.run("DNS for www.toontownrewritten.com",
                          lambda: socket.getaddrinfo("www.toontownrewritten.com", 443,
                                                     type=socket.SOCK_STREAM))
    if addresses:
        t.check("DNS answered", len(addresses) > 0, f"{len(addresses)} addresses")
        nx2test.metric("live.dns", dns[0] * 1000, "ms")
    with nx2test.timed() as took:
        r = t.run("GET /api/population",
                  lambda: requests.get(URL, headers={"User-Agent": AGENT}, timeout=30))
    if r is not None:
        body = t.run("the answer is JSON", r.json) if r.status_code == 200 else None
        t.check("HTTP 200 with a total population",
                r.status_code == 200 and isinstance(body, dict)
                and isinstance(body.get("totalPopulation"), int),
                f"HTTP {r.status_code}")
        nx2test.metric("live.get", took[0] * 1000, "ms")
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
