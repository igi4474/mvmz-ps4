#pragma once
// Runs Octane benchmarks from `dir` (NULL/0 names = default set). Returns 0 if all passed.
int jsbench_run(const char *dir, int nnames, const char *const *names);
