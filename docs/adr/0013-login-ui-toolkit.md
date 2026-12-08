# 0013 — The login UI: a software-drawn toolkit, EGL/GLES on the console, SDL2 on the Mac

Date: 2026-11-30. Status: accepted (Phase 6). Inputs:
`prompts/phase-06-native-login-ui.md` (design constraints, "If blocked"),
`docs/hardware/probe-summary.md` (EGL, GLES 3.2, keyboard applet, touch),
Budgets items 5 and 7, `docs/ui.md`.

## Context

The login UI is native code in the one Horizon process, the host side of the
launcher protocol. It must draw on the console, build on the Mac against SDL2
with a mock bridge, and be tested with golden images in CI. The prompt says to
use the SDL2 portlib if it builds unchanged under the devkit, with GLES
through OunceVK, and to fall back to EGL/GLES with libounce input if SDL2 does
not work under kaiHEN.

Checked on 2026-11-30 in the pinned devkit image (`toontown-rewritten-nx/ounce-devkit`):
`switch-sdl2 2.28.5-4` is already in the base image, and a small SDL2 program
(window, GL context, swap) **compiles and links** against libounce, OunceVK's
`libEGL.a` and `-lglapi -ldrm_nouveau` (a 16 MB ELF). It was not run on the
console. What linking does not show: that library was built by devkitPro
against libnx's headers, not libounce's, so its view of shared structures
(`PadState`, the touch state, `SwkbdInline`) is unverified; it pumps
`appletMainLoop()` itself and turns an exit request into `SDL_QUIT`; and its
text input is the inline keyboard, which has no password mode.

## Options

1. **SDL2 on both**: SDL's window, GL context, input and text input.
2. **Draw with GLES directly** (glyph atlas, rectangles as quads) on both.
3. **Draw in software into a framebuffer**, shown as one texture: EGL and
   GLES 3 through OunceVK plus libounce's pad, touch, keyboard and applet
   calls on the console; SDL2 (window, mouse as touch) on the Mac.

## Decision

Option 3.

- **The same pixels everywhere.** The toolkit (`host/gui/tk_*.c`) decides
  every pixel with integer arithmetic (and `-ffp-contract=off` for the font
  rasteriser), so a screen is the same bytes on the console, the Mac and CI.
  Measured: all 43 golden images are byte-identical between macOS Clang
  (arm64), Debian GCC 12 (arm64) and Debian GCC 12 (x86-64, as CI). Golden
  images then test what the console will show, not a Mac approximation.
- **Every console call it needs ran on this console in Phase 1**: EGL on the
  default window with a GLES 3.2 context, the pad, the touch screen, the
  keyboard applet in text and password modes. SDL2 would add an unrun layer
  whose ABI match with libounce is unverified, where a mismatch is a silent
  fault (C1), and its text input cannot do password mode (rule 4), so the
  keyboard applet is called directly anyway.
- **Cheap on the GPU, cheap to release.** One texture, one quad, two tiny
  shaders. Only rows that changed are uploaded (`tk_diff_rows`). The handoff
  releases glyphs, framebuffers, the texture, the context and the surface in
  a few calls (`gui_nx.c`, `display_release`).
- **Few, permissive dependencies**: stb_truetype and stb_image_write
  (public domain or MIT), Nayuki's QR Code generator (MIT), the Atkinson
  Hyperlegible font (SIL OFL 1.1), all vendored with their licences in
  `host/gui/third_party/` and `host/gui/assets/fonts/`. SDL2 is used on the
  Mac only (Homebrew; not shipped).

The UI runs on a thread of its own with an 8 MB stack (Zink compiles shaders
on the calling thread; Budgets item 5) at priority 0x2C, above the guest's
0x3B. Protocol lines cross through mutex-guarded queues (`gq.c`): inbound
from the pipe reader, outbound to a sender thread that writes into LKL's pipe
(a write can wait for the kernel; the UI never does).

## Consequences

- Text quality is that of stb_truetype at 28–112 px (no hinting, no
  kerning); at these sizes on a 1080p panel it reads well (golden images).
  Non-Latin text from upstream would show the font's missing-glyph box.
- Full redraws cost CPU (a 1080p frame is 8 MB): the UI redraws only when
  its state changes and uploads only changed rows. The frame-time counter
  measures it on the console (the Phase 6 criterion: p95 under 20 ms during
  a 200 MB download).
- The framebuffer is 1920×1080 (720p when the system's default display says
  so) and kept on dock and undock; the system scales it for the TV. The UI
  scales everything by height/1080, tested at 720p on the Mac.
- The touch screen's coordinate range on Switch 2 is not measured yet: the
  UI assumes Switch 1's 1280×720 and switches to 1920×1080 at the first
  coordinate beyond it, logging the first raw points (Phase 6 hardware run).
- Phase 8's display path for the engine is separate (GL for the game); this
  toolkit is not reused there.
- If SDL2 becomes attractive later (other platforms), only `nx/gui_nx.c`
  changes: the toolkit and the screens do not depend on how pixels reach the
  panel.
