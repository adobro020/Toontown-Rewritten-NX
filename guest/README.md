# guest/

aarch64 Linux code that runs inside gx.

- `adapter/` (Python, in the image at `/opt/Toontown-Rewritten-NX/adapter`, on every guest
  interpreter's path):
  - `nx2_runtime.py` — the runtime policy, set up by `sitecustomize.py` at
    every start: no processes (C7), loudly (`ProcessesUnsupported`).
  - `nx2_keyring.py` — a `keyring` backend: one file on `data/`, encrypted
    with a key derived (Argon2id) from a user secret given by a callback.
  - `nx2host.py` — the host bridge (`libnx2host.so`) through ctypes, without
    callbacks (C2).
  - Phase 5 adds the adapter that drives the unmodified launcher.
- `shims/` — `libnx2host.so`, the guest half of the bridge (Phase 3), and
  Phase 8's libraries Box64 wraps in place of the native ones
  (`shims/build.sh`; `docs/display-audio-input.md`):
  - `x11/` — `libX11.so.6` (Xlib without a server: one screen, windows that
    fill it, events from the host's input service) and the extension
    libraries the engine opens (`libXrandr`, `libXcursor`, `libXi`,
    `libXext`; empty `libxcb`, `libXau`, `libXdmcp`, `libXrender`,
    `libXfixes` for Box64's wrappers);
  - `gl/` — `libGL.so.1` (also `libGLX.so.0`, `libOpenGL.so.0`): GLX on the
    host's EGL, every GL function a direct call to the host's (ADR 0015),
    frame captures;
  - `alsa/` — `libasound.so.2` for OpenAL Soft, to the host's audio out
    (ADR 0016), and `alsoft.conf`.
