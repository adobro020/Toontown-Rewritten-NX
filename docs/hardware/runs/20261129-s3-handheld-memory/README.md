# 2026-11-29, session 3: handheld, memory build, commit 1245e9ac9526

The session's lines from `logs/probe.log` and `logs/probe-results.jsonl`
(pulled with `make logs`, read in full, no secrets).

- `memory.giveback`: the loader's heap was 9,519,321,088 bytes; 8,982,102,016
  went back to the system, 512 MB kept for the host.
- `memory.physical_giveback`: `svcMapPhysicalMemory` then mapped **8,512 MB**
  in 64 MB steps in 0.6 s before refusing with `0x10801` (kernel
  LimitReached), with 58 MB of the process's memory left. One memory block
  for the whole mapping (23 in all). Unmapping took 8 ms.
- `memory.records`: **not a measurement.** It stopped after 250 pieces
  (272 blocks) because of the probe's own safety rule (stop when the
  process's system resource is over 95 % used). That counter read
  2,088,960 of 2,097,152 bytes before the probe began and never moved (as in
  session 2's JIT count), so the rule fired at the first check. No refusal,
  the SD card answered throughout. The "fail" verdict means "no limit was
  found", not that C6 is refuted.
