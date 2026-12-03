# 0023 — The bench's live view: frames over HTTP to a browser

Date: 2026-12-02. Status: accepted (Phase 9). Inputs: work item 3 of
`prompts/phase-09-first-boot.md` ("the host display forwarded"),
`runtime/host/bench_av.c`, `docs/recon/human-run.md` (Phase 2's VNC run).

## Context

The bench's display is a pbuffer of Mesa's surfaceless EGL: right for the
tests (frames are checked through captures), blind for a person. The Phase 9
rehearsal needs a person to see the title, pick a toon and walk, with the
real game, through our shims and the host's GL service, in nx2-like mode.

## Options

1. **An X server in the container (Xvfb + VNC)**, as Phase 2 did for stock
   Box64. Not our path: the guest has no X server, only our shim, which
   talks to the host's GL service. A VNC server would show nothing of it.
2. **A window on the Mac** (SDL on the host side). gx-bench runs in a Linux
   container; a Mac window needs X forwarding to XQuartz or a second program
   on the Mac fed by a socket: more parts, and the GL would be the Mac's.
3. **Frames over HTTP**: the GL service reads the window (in its own context,
   where it already draws the pointer, ADR 0021) about ten times a second
   while a page asks; a small server in gx-bench (`-V <port>`) sends them as
   JPEG to a browser page, and the page sends keys, pointer and buttons back
   into the input service, the same calls as the `-K` script.

## Decision

Option 3 (`runtime/host/bench_view.c`, `bench_jpeg.c` with the vendored
stb_image_write). `make bench-play` publishes the port on the Mac's
127.0.0.1 only. The console has no such hook (`want_frame` and `frame` are
NULL in its `gl_platform`).

## Consequences

- What the person sees is the host's real frame, pointer included, after
  everything the console would run; at 10 frames a second, which is enough
  to play slowly and keeps the cost (one `glReadPixels` of the window per
  frame sent) away from the engine's own frame rate.
- The browser's keys are mapped by their physical code to X keysyms
  (US layout, as the shim's keyboard map); text typed through an input
  method is not sent (the game needs key events).
- `tests/bench/display.sh` checks the view (the page, a frame of the
  window's size, input events reaching the program) so that the rehearsal
  tool does not rot.
