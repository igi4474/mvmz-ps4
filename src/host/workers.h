#pragma once
// Worker pool (DESIGN 5.5): jobs run on worker threads; their completions run on the JS thread
// when the runtime drains the pool, once per frame before the tasks.
#include "quickjs.h"

typedef struct MvmzJob MvmzJob;
// run: on a worker thread; no JS. done: on the JS thread; cancelled 1 at shutdown (free only,
// do not call into JS). Both get the job's data pointer.
typedef void (*MvmzJobRun)(void *data);
typedef void (*MvmzJobDone)(JSContext *ctx, void *data, int cancelled);

void mvmz_workers_start(int threads);
void mvmz_workers_submit(MvmzJobRun run, MvmzJobDone done, void *data);
// Runs the completions of finished jobs (wait_all: waits for every job submitted before the call
// and completes them in submission order: deterministic, for the virtual clock). Jobs submitted
// by these completions wait for the next drain either way. Returns how many completed.
int mvmz_workers_drain(JSContext *ctx, int wait_all);
int mvmz_workers_pending(void);   // submitted and not yet completed
// Waits for running jobs, cancels the rest (done with cancelled = 1), stops the threads.
void mvmz_workers_stop(JSContext *ctx);
