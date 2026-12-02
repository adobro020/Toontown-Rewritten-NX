# host/

Native Horizon code linked against libounce, OunceVK and libkaihen: `gui/`
(login UI, Phase 6), `platform/` (memory, threads, audio, sockets, JIT,
logging; Phases 1 and 3) and `bridge/` (hostcalls offered to guests;
Phases 3 and 8). `gui/` holds the login UI from Phase 6 (`gui/README.md`).

`bridge/` from Phase 8: `gl.c` (EGL for the guest's GLX shim, the
resolver that hands the guest the host's GL functions), `audio.c` (streams
mixed for the device, the underrun count), `input.c` (the event queue, the
pointer, the controller profile); `av.h` is their interface to the
machine's half, `runtime/host/bench_av.c` (bench) and
`runtime/host/nx_av.c` (console). `docs/display-audio-input.md`.
