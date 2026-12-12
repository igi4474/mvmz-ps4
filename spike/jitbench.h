#pragma once
// JIT gain microbenchmark (see jitbench.c): interpreter vs template JIT vs native C, logged.
// Returns 0, or -1 if no executable memory or the three disagree.
int jitbench_run(void);
