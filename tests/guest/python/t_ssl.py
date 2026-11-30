# SPDX-License-Identifier: GPL-2.0-only
"""TLS against the fake TTR API, with the certificate checked:

- an ``ssl`` handshake by hand, then requests (as the launcher calls it),
  trusting the fake's CA: both must work;
- the same server with the stock trust stores (certifi's, which requests
  uses, and the system's, which ``ssl`` uses): must fail, untrusted CA;
- a certificate from the same CA that is not valid yet (a client whose clock
  is wrong sees exactly this): must fail;
- a host name the certificate does not name: must fail;
- the guest's clock agrees with the server's ``Date`` (TLS needs the real
  time; the kernel starts in 1970 until the host sets it).
"""

from __future__ import annotations

import email.utils
import socket
import ssl
import sys
import time

import certifi
import nx2test
import requests


def handshake(cfg: dict, port: int, ctx: ssl.SSLContext, name: str) -> tuple[str, str, bytes]:
    fake = cfg["fake"]
    with socket.create_connection((fake["ip"], port), timeout=20) as raw:
        with ctx.wrap_socket(raw, server_hostname=name) as tls:
            request = (f"GET /api/mirrors HTTP/1.1\r\nHost: {fake['login_host']}\r\n"
                       "Connection: close\r\n\r\n").encode()
            tls.sendall(request)
            body = b""
            while chunk := tls.recv(65536):
                body += chunk
            return tls.version() or "?", (tls.cipher() or ("?",))[0], body


def main() -> int:
    t = nx2test.Test("py-ssl")
    cfg = nx2test.config()
    fake = cfg["fake"]
    print(f"OpenSSL: {ssl.OPENSSL_VERSION}; default paths: {ssl.get_default_verify_paths()}")
    system = ssl.create_default_context()
    t.check("the system's CA bundle loads", system.cert_store_stats()["x509_ca"] > 100,
            str(system.cert_store_stats()))

    trusting = ssl.create_default_context(cafile=fake["ca"])
    with nx2test.timed() as took:
        got = t.run("handshake with the fake's CA",
                    lambda: handshake(cfg, fake["port"], trusting, fake["login_host"]))
    if got:
        version, cipher, body = got
        t.check("handshake and GET", body.startswith(b"HTTP/1.1 200"), body[:40].decode("latin-1"))
        print(f"{version} {cipher}")
        nx2test.metric("ssl.handshake_and_get", took[0] * 1000, "ms")

    t.raises("stock system CA store refuses the fake's certificate",
             lambda: handshake(cfg, fake["port"], system, fake["login_host"]),
             ssl.SSLCertVerificationError, "unable to get local issuer")
    t.raises("a certificate not valid yet is refused (the wrong-clock case)",
             lambda: handshake(cfg, fake["future_port"], trusting, fake["login_host"]),
             ssl.SSLCertVerificationError, "not yet valid")
    t.raises("a name the certificate does not hold is refused",
             lambda: handshake(cfg, fake["port"], trusting, "wrong.fake-ttr.test"),
             ssl.SSLCertVerificationError, "hostname mismatch")

    url = f"https://{fake['login_host']}/api/mirrors"
    with nx2test.fake_hosts(cfg):
        with nx2test.timed() as took:
            r = t.run("requests GET with the fake's CA",
                      lambda: requests.get(url, verify=fake["ca"], timeout=20))
        if r is not None:
            t.check("requests got the mirror list", r.status_code == 200 and
                    isinstance(r.json(), list), f"HTTP {r.status_code}")
            nx2test.metric("ssl.requests_get", took[0] * 1000, "ms")
            served = email.utils.parsedate_to_datetime(r.headers["Date"]).timestamp()
            skew = time.time() - served
            print(f"clock: guest {time.time():.0f}, server {served:.0f}, difference {skew:+.1f} s")
            t.check("the guest's clock is the host's", abs(skew) < 120, f"{skew:+.1f} s")
        t.raises("requests with certifi's store (its default) refuses the fake",
                 lambda: requests.get(url, verify=certifi.where(), timeout=20),
                 requests.exceptions.SSLError, "certificate verify failed")
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
