#pragma once
// Phase 2 measurement: can the process map executable memory? (see execmem.c)
// Returns a bit mask: 1 = RWX mmap, 2 = RW then mprotect RX, 4 = PS4 JIT shared memory.
int execmem_probe(void);
