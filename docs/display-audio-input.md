# Display, audio and input (Phase 8)

How an x86-64 program under Box64 on gx gets a screen, speakers and
controls: aarch64 shim libraries in the guest's root that Box64 wraps in
place of the native ones, on the host's bridge. Decisions: ADR 0015 (GL),
ADR 0016 (audio), ADR 0017 (input, controls, display modes). Controls and
the display setting for players: `docs/controls.md`. The console's run:
`docs/hardware/phase-08-checklist.md`.

```
x86-64 program (TTREngine, our tests)
  │ Box64 (interpreter) wraps by name
  ├── libX11.so.6 + libXrandr/Xcursor/Xi/Xext (+ empty libxcb, Xau, Xdmcp, Xrender, Xfixes)
  │      guest/shims/x11 ── NX2HOST_INPUT_POLL / _SET ──▶ host/bridge/input.c ◀── pad, touch, mice,
  │                                                                              keyboards (nx_av.c),
  │                                                                              the bench's script
  ├── libOpenGL.so.0, libGLX.so.0 → libGL.so.1 (one file)
  │      guest/shims/gl: GLX ── NX2HOST_GL_* ──▶ host/bridge/gl.c ──▶ EGL (OunceVK / Mesa)
  │                      gl* ── a stub per function → gx_hostcall ──▶ the host's GL function, directly
  └── libopenal.so.1 → Debian's OpenAL Soft 1.19.1 (unmodified)
         └── libasound.so.2: guest/shims/alsa ── NX2HOST_AUDIO_* ──▶ host/bridge/audio.c ──▶ audout / file sink
```

## The per-draw path (the PR's review note)

A GL call from the program: Box64's wrapper for the function (its
signature table) calls the shim's `glDrawArrays`, five instructions
(`guest/shims/gl/thunks.h`): load the host function's address from its slot,
load `gx_hostcall`'s, branch. `gx_hostcall` (`tramp.S`, Chromium NX) finds
the thread's host stack and thread pointer in a fixed table, copies eight
words of stack arguments, calls the host's function, and returns. **No
lock, no allocation, no copy of the data, no bridge call** on this path:
the slots are written once, when the library loads, before any call. The
bridge's calls (`nx2_bridge_call`, with its registry, its guest-memory
checks and, in the services, a lock) are for what happens a few times per
frame at most: make-current, swap, the input poll, audio writes.

Measured (the mini game loop, `tests/guest/x86_64/display/mini-loop.c`; 64
cubes of client arrays, 593 GL calls per frame; Apple M4, bench container,
interpreter-only Box64):

| | plain | nx2-like |
|---|---|---|
| frames per second (llvmpipe, a pbuffer; glFinish each frame) | 1,744 | 1,873 |
| one GL call as the program sees it (2,000 `glGetError`) | 0.11 µs | 0.10 µs |
| GL calls' share of a frame | 0.07 ms, 12 % | 0.06 ms, 11 % |

The console's interpreter-mode frame rate of the same loop is the baseline
for Phase 10 (pending the hardware run; the console ran Box64's interpreter
4.6× slower than this machine in Phase 7).

## Symbol coverage

`make shim-coverage` (also the first check of `tests/bench/display.sh
plain`): every import of the engine (`docs/recon/engine-91bff107-imports.txt`)
against what the guest gives Box64 for it.

| Imported from | Given by | Imports | Exported | Missing |
|---|---|---|---|---|
| libX11.so.6 | guest/shims/x11 → libX11.so.6 | 179 | 179 | none |
| libOpenGL.so.0 | guest/shims/gl → libGL.so.1 | 86 | 86 | none |
| libGLX.so.0 | guest/shims/gl → libGL.so.1 | 14 | 14 | none |
| glXGetProcAddress | guest/shims/gl → libGL.so.1 | 174 | 174 | none |
| libopenal.so.1 | Debian OpenAL Soft 1.19.1 | 26 | 26 | none |
| libasound.so.2 (for OpenAL Soft, libsndio) | guest/shims/alsa → libasound.so.2 | 96 | 96 | none |

**Answered as a failure, logged once by name** (18 of the 179 X11
imports): `XCopyArea`, `XCopyPlane`, `XDrawArc`, `XDrawLine`, `XDrawLines`,
`XDrawPoint`, `XDrawRectangle`, `XDrawString`, `XDrawString16`, `XFillArc`,
`XFillPolygon`, `XFillRectangle`, `XFillRectangles`, `XPutImage` (X drawing:
nothing is drawn by X here, the program draws with GL; they return as if
drawn), `XGetImage` (a black image: the screen is GL's), `XLoadFont`,
`XLoadQueryFont`, `XCreateFontSet` (no X fonts: `None`/`NULL`, as for a
missing font). Panda3D draws its windows with GL and its text with its own
fonts; these imports serve X-drawn fallbacks it does not take on a GL
window. Approximations, not failures: regions are bounding boxes; the
clipboard has no owner (`XConvertSelection` answers with no property);
`XSendEvent` to the root window (window-manager requests) is answered by
the full-screen arrangement itself.

The engine's run-time libraries: `libXcursor.so.1`, `libXi.so.6`,
`libXrandr.so.2` are ours; `libXxf86dga.so.1` is not given (as in the
reference run, where it failed to load and the engine carried on: no DGA,
no relative pointer by DGA).

## Tests (`make bench`, `make test-nx2like`: `tests/bench/display.sh`)

| Test | What it checks |
|---|---|
| coverage | the table above (plain mode) |
| gl-triangle | fixed-function triangle, client arrays; the context is compatibility although 2.1 was asked; `GL_KHR_debug` not offered; frame 3 against `golden/gl-triangle.png` |
| gl-scene | VBO cube, mipmapped checker texture, one light, fog, a display-list ground, clip plane, polygon offset outline; golden image |
| gl-shader | GLSL 1.20 with the fixed-function built-ins and GLSL 3.30 with a VAO, attributes, a uniform; golden image |
| gl-rtt | FBO with a colour texture and depth renderbuffer, mipmaps, `glGetTexImage` read back; golden image |
| input-echo | 23 scripted events in order through the profile: keys, Shift, a pad button, the left stick, touch motion and click, a mouse's movement, text with `é` and `!`, a mode change, Escape |
| audio-tone | 1 s of 440 Hz through OpenAL Soft, read back from the sink: frequency, length, both sides |
| audio-stream | 3 s of queued 0.1 s buffers at 44.1 kHz (OpenAL Soft resamples): order 300/600/900 Hz, no gap; the source never ran dry |
| mini-loop | the loop above, 8 s |
| list | the display list in one process (`/etc/bench-display.txt`): contexts, streams and windows end with each program |
| constraints | nx2-like: nothing writable and executable, no code among data, no shared memory |

Every run also requires the host's count of audio underruns to be zero.
Frames are compared per pixel (a channel off by more than 16 is a bad
pixel; at most 0.5 % bad and a mean difference under 2): GPUs round the
last bit differently. `GOLDEN_UPDATE=1 tests/bench/display.sh plain`
takes new golden images (look at them first). The C unit tests
(`tests/unit/test_av_c.py`, `make test`) cover the profile, the sticks, the
pointer, text, the queue, the mixer and the underrun rule.

## Not done in Phase 8

- **The cursor is not drawn.** No X server draws one, and the shim does
  not; touch works without one, a mouse or the right stick does not show
  where it points. Phase 9 decides with the engine on screen (Panda3D can
  draw its own; otherwise the shim draws the X cursor's image before each
  swap).
- **Relative pointer mode** is not offered (Panda3D's comes from DGA, which
  is absent); the service has the mode for when it is needed.
- **The Panda3D rehearsal** (prompt work item 8, optional) is not done: it
  would need a Panda3D build for x86-64 Linux and a program for it; the
  test programs above cover the GL, X11 and OpenAL paths the engine uses.
- **The game's default key bindings** are not read yet (ADR 0017): the
  built-in profile is provisional.
- **On the console nothing of this has run**: `runtime/host/nx_av.c` is
  compiled, not run. The checklist is its first run.
