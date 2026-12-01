# host/gui/ — the login UI (Phase 6)

The native login screens: the host side of the launcher protocol
(`docs/protocol.md`). Screens and flow: `docs/ui.md`. Design: ADR 0013.

| File | What |
|---|---|
| `ui.c`, `ui.h`, `ui_internal.h` | the UI's state: protocol messages in, inputs, commands and answers out, lifecycle |
| `ui_screens.c` | every screen's layout and drawing, the notice and licence texts |
| `tk.h`, `tk_canvas.c`, `tk_text.c`, `tk_widgets.c`, `tk_qr.c` | the toolkit: a software canvas, themes (contrast-checked), text (stb_truetype), widgets with D-pad focus and touch, progress bars, spinner, QR codes |
| `gq.c` | the queues between the guest's pipe reader, the UI and the sender |
| `json.c` | a small JSON reader and writer for protocol lines |
| `frametime.c` | the frame-time counter (log lines and the overlay, MINUS) |
| `nx/gui_nx.c` | the console: EGL + GLES 3 (OunceVK), pad, touch, the system keyboard, applet hooks, the handover |
| `mock/scenario.c` | the headless runner: scenarios through the mock bridge, PNGs, and `--stdio` for the real adapter |
| `mock/mac_sdl.c` | the Mac window (SDL2) |
| `scenarios/*.scn` | the scenarios (every screen, every protocol message type) |
| `golden/*.png` | what each snapshot must look like (byte-identical on macOS Clang and Linux GCC, arm64 and x86-64) |
| `assets/fonts/` | Atkinson Hyperlegible, SIL OFL 1.1 (the only assets: no images, no sounds) |
| `third_party/` | stb_truetype, stb_image_write (public domain or MIT), Nayuki's QR Code generator (MIT), as upstream wrote them |

```bash
make gui-mac        # build, render every screen into build/gui-mac/png, run tests/gui
make gui-mac-run    # the window against the real adapter and the fake TTR API
make gui-golden     # accept the rendered screens after a deliberate change
```

The window's keys: arrows, Return/Space (A), Escape/Backspace (B), + and -;
the mouse is the touch screen; F5 docks/undocks (1080p/720p), F6 switches
the theme, F7 stands for HOME or sleep.
