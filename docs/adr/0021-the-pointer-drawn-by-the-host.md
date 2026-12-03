# 0021 — The pointer is drawn by the host, over each frame

Date: 2026-12-02. Status: accepted (Phase 9, issue #35). Inputs: ADRs 0015
and 0017, the Phase 9 bench run of TTREngine.

## Context

No X server draws a cursor (Phase 8). The engine has a cursor of its own:
Panda3D reads TTR's cursor file and sets it through libXcursor
(`XcursorXcFileLoadImages`, `XcursorImagesLoadCursor`, then
`XDefineCursor`). On the bench it said "cursor changing will not work": the
shim had none of those functions. Touch needs no pointer (the finger is
one); a mouse, the Joy-Con 2 mouse and the right stick do.

Options: Panda3D's own software cursor (TTR does not configure one); the GL
shim drawing in the guest before each swap with the program's GL state saved
and put back; the host drawing from a context of its own.

## Decision

1. The X shim gives libXcursor's file loading and image cursors, keeps each
   cursor's pixels (64×64 at most), and sends the defined cursor's image to
   the host (`NX2HOST_INPUT_CURSOR`); a cursor without an image (font,
   glyph) gets the host's own arrow; a clear one hides the pointer.
2. The GL service draws it just before the window's swap, with
   `glDrawPixels` from a context of the host's own made current on the
   window, and the guest's context put back. The engine's GL state is
   never touched, so nothing is saved or restored, and no shader is compiled
   (Zink is slow at that on the console).
3. It is drawn while the program shows a pointer, outside relative mode,
   and when a mouse, the Joy-Con 2 mouse or a stick moved it last. A touch
   hides it until one of those moves it again.

## Consequences

- Two context switches per frame while the pointer shows. To be measured on
  the console (Phase 9 checklist); if costly, the draw can move into the
  guest's GL shim.
- The pointer moves at the engine's frame rate, which under the interpreter
  is low. The recompiler (Phase 10) is the cure.
