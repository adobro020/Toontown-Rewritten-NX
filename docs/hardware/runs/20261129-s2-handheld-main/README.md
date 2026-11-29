# 2026-11-29, session 2: handheld, main build, commit 1245e9ac9526

The session's lines from `logs/probe.log` and `logs/probe-results.jsonl`
(pulled with `make logs`, read in full, no secrets). Safe set and lifecycle
only, to re-measure with the updated probe.

- `jit.region_count`: again 270 live 4 KB regions, then `0xce01` (kernel
  OutOfResource). The process's system resource read 2,088,960 of 2,097,152
  bytes before the first region and did not move while 270 were created:
  this process's kernel resource is not what each region costs. 831 memory
  blocks at the peak (about 3 per region), far from C6's ten thousand. RX
  addresses ranged over the whole 512 GB address space (0x8eee7000 to
  0x7f36714000). JIT.md says RO's 512 is its own record limit and that
  "kernel mapping and available memory limits can be lower"; which process
  ran out (this one or RO, which keeps an alias of every region) is not
  known from here.
- `lifecycle.home_sleep`: two pauses of 17.4 s and 25.9 s (HOME, then sleep),
  focus "in focus" after each; no applet hook call, no focus change seen in
  between. The program is simply stopped while out of focus and resumes
  without a message; the counter keeps running through the pause.
