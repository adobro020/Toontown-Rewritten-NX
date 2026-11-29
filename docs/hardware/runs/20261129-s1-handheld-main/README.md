# 2026-11-29, session 1: handheld, main build, commit 6a79fdd6b600

Raw files from `sdmc:/switch/ttr-nx2/logs/`, pulled with `make logs` and
read in full before committing (no secrets: no key=value secrets, no
tokens, no addresses of the owner's network). The safe, graphics, audio and
input, and lifecycle sets ran; the memory build, docked mode and the
destructive probes did not run in this session.

Findings that changed the probe (next build): `jit.region_count` stopped at
270 with `0xce01` (kernel OutOfResource), so the next build records the
process's system resource per region; the default and 2.1 GL requests came
back core, so extensions are now listed by the profile the context really
has; the lifecycle probe saw one hook call and a 29 s pause, so it now also
polls the focus state.

Owner's notes (2026-11-29, in chat): the one-second tone was heard
(`audio.tone` confirmed by ear). The owner did slide a Joy-Con 2 during
`input.joycon_mouse`, yet no movement was seen: the probe found one Nmouse
device and every sample it compared had x = y = 0. So the "nothing seen in
time" there is not a skipped step but an open question about how Nmouse
samples are read (raw samples, flags and the WithDelta form were not
recorded); for Phase 8 (input).
