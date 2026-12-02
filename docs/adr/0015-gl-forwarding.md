# 0015 — OpenGL: forward to the host's desktop GL compatibility context

Date: 2026-12-01. Status: accepted (Phase 8). Inputs:
`prompts/phase-08-display-audio-input.md` (decision 1),
`docs/hardware/probe-summary.md` (Graphics), `docs/recon/engine-91bff107.md`
§3 and §5, `docs/recon/engine-91bff107-imports.txt`, STATUS Budgets item 4.

## Context

The engine (Panda3D, `glxGraphicsPipe`) reaches GL through GLVND: 86 GL and
14 GLX functions imported, 174 more found with `glXGetProcAddress`
(fixed-function calls such as `glAlphaFunc`, `glCallList`, `glColorMaterial`
beside FBOs, VAOs, samplers, sync objects, `glTexStorage*`,
`glDispatchCompute`). It ran with Mesa capped at GL 1.5 and 2.1 (Phase 2).
The console's OunceVK (Mesa, Zink over NVK) gives **GL 4.6 Compatibility
Profile** with fixed-function drawing, 297 extensions, but only when EGL is
asked for a compatibility profile; otherwise a core context (Phase 1).

## Options

1. **Forward**: the guest's `libGL.so.1` calls the host's GL functions one
   to one; GLX is answered on the host's EGL.
2. **gl4es** (MIT) as the guest's `libGL` over the host's GLES 3.2.

The prompt's test, run here (2026-12-01): the engine's 260 GL entry points
(the 86 imports and the GL ones of the 174) against each.

- The console's GL 4.6 compatibility: all 260 are GL ≤ 4.6 core or
  compatibility functions, or `GL_EXT_stencil_two_side`
  (`glActiveStencilFaceEXT`), which Mesa's compatibility profile offers.
  On the bench (Mesa 22.3, llvmpipe, the same request) all resolve and our
  tests draw with fixed-function, VBOs, GLSL 1.20 and 3.30 and FBOs.
- gl4es at `8b1a3da5d2331d0f88b70be25963182d46eed857` (2026-11-11): of the
  260, **51 have no implementation** (samplers, sync objects,
  `glBindBufferBase`, integer uniforms, DSA, compute, indirect draws,
  viewport and scissor arrays, tessellation, buffer storage, texture
  buffers, `glFramebufferTexture`, `glActiveStencilFaceEXT`, ...) and **4 are
  stubs that do nothing**: `glDrawBuffer`, `glReadBuffer`,
  `glPrioritizeTextures` and `glColorMaterial` (`src/gl/wrap/glstub.c`).
  `glColorMaterial` is a static import of the engine and `glDrawBuffer`/
  `glReadBuffer` are how Panda3D picks the buffers of its windows and
  off-screen buffers. gl4es would also add a translation layer's CPU work
  to every call, on a console where the CPU is already the bottleneck (the
  interpreter is 4.6x slower than the bench, STATUS question 10).

## Decision

**Forward.** Every GL function is a stub in the guest's `libGL.so.1` that
loads the host function's address from a slot and branches to
`gx_hostcall` (`guest/shims/gl/thunks.h`, after Chromium NX's
`gx/guest/hostlib.c`): the call runs on the calling thread's host stack
with its arguments as they are; no bridge call, no copy, no lock. The slots
are filled by name when the library loads (1,120 names: `GL/gl.h` and the
`GL_VERSION_1_2`...`4_6` sections of `GL/glext.h`); other names get spare
stubs from `glXGetProcAddress`. Guest pointers are host pointers (one
address space), so client arrays, `glTexImage2D` data and mapped buffers
work as they are.

GLX is the shim's (`guest/shims/gl/glx.c`) on the bridge's gl namespace
(`host/bridge/gl.c`): two framebuffer configurations, one window (the
screen), pbuffers and GLX pixmaps as host pbuffers, make-current per thread
(EGL binds a context to a thread; the call runs on that thread), swap with
interval. **Every context is a compatibility context of 3.3 or later**
(the host asks EGL for `EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR` =
compatibility), whatever the program asks, core or 2.1 included.

What cannot cross the bridge is taken out: a debug-message callback would
be the host calling into the guest, which `gx_hostcall` cannot do, so
`glDebugMessageCallback*` are taken and never called and
`GL_ARB_debug_output`, `GL_KHR_debug`, `GL_AMD_debug_output` leave the
extension string (`glGetStringi` answers a placeholder name for them, so
`GL_NUM_EXTENSIONS` stays true).

If the host lacks a feature the engine needs (Phase 9 will tell), the
prompt's fallback applies: implement that one feature in the shim, or
switch to gl4es, and record which.

## Consequences

- One host call per GL call, as cheap as a native call plus two branches
  and `gx_hostcall`'s thread lookup (the mini game loop measures it: bench
  0.1 µs per call as the x86 program sees it, Box64's wrapper included).
- A bad pointer from the guest faults in the host, which the console does
  not survive (C1). The bench's call log (`gx-bench -G`) names every host
  GL call; on the console `gx_hostcall_tracing` is the same mechanism.
- Frame captures (`NX2_GL_CAPTURE`) are the shim's: it reads the back buffer
  with the program's state saved and put back.
- The bench's window is a pbuffer; swapping finishes the frame there so its
  frame rate counts drawing as the console's does.
