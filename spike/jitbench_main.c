// PC: the JIT gain microbenchmark (spike/jitbench.c) on its own.
#include "host/log.h"
#include "spike/jitbench.h"

int main(void)
{
    return jitbench_run() == 0 ? 0 : 1;
}
