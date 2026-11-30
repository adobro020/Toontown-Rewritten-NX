# guest/

aarch64 Linux code that runs inside gx.

- `adapter/` (Python, in the image at `/opt/ttr-nx2/adapter`, on every guest
  interpreter's path):
  - `nx2_runtime.py` — the runtime policy, set up by `sitecustomize.py` at
    every start: no processes (C7), loudly (`ProcessesUnsupported`).
  - `nx2_keyring.py` — a `keyring` backend: one file on `data/`, encrypted
    with a key derived (Argon2id) from a user secret given by a callback.
  - `nx2host.py` — the host bridge (`libnx2host.so`) through ctypes, without
    callbacks (C2).
  - Phase 5 adds the adapter that drives the unmodified launcher.
- `shims/` — `libnx2host.so`, the guest half of the bridge (Phase 3); the
  libX11, libGL and audio shims come in Phase 8.
