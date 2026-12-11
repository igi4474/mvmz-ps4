// Worker pool (see workers.h). One mutex; jobs in a FIFO list that keeps submission order, each
// marked queued / running / finished. Workers take the oldest queued job; the drain completes
// finished jobs (all, in order, when wait_all).
#include "host/workers.h"

#include <pthread.h>
#include <stdlib.h>

#include "host/log.h"

enum { J_QUEUED, J_RUNNING, J_FINISHED, J_CANCELLED };

struct MvmzJob {
    MvmzJobRun run;
    MvmzJobDone done;
    void *data;
    int state;
    MvmzJob *next;
};

#define MAX_THREADS 8
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_work = PTHREAD_COND_INITIALIZER;   // a job was queued, or stop
static pthread_cond_t g_fin = PTHREAD_COND_INITIALIZER;    // a job finished
static MvmzJob *g_head, *g_tail;
static pthread_t g_threads[MAX_THREADS];
static int g_nthreads, g_stop, g_pending;

static void *worker(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_lock);
    for (;;) {
        MvmzJob *j = g_head;
        while (j && j->state != J_QUEUED)
            j = j->next;
        if (!j) {
            if (g_stop)
                break;
            pthread_cond_wait(&g_work, &g_lock);
            continue;
        }
        j->state = J_RUNNING;
        pthread_mutex_unlock(&g_lock);
        j->run(j->data);
        pthread_mutex_lock(&g_lock);
        j->state = J_FINISHED;
        pthread_cond_broadcast(&g_fin);
    }
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

void mvmz_workers_start(int threads)
{
    if (g_nthreads)
        return;
    if (threads > MAX_THREADS)
        threads = MAX_THREADS;
    g_stop = 0;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);   // libvorbis decodes on it
    for (int i = 0; i < threads; i++)
        if (pthread_create(&g_threads[g_nthreads], &a, worker, NULL) == 0)
            g_nthreads++;
    pthread_attr_destroy(&a);
    if (g_nthreads < threads)
        mvmz_log("workers: %d of %d threads started", g_nthreads, threads);
}

void mvmz_workers_submit(MvmzJobRun run, MvmzJobDone done, void *data)
{
    MvmzJob *j = calloc(1, sizeof *j);
    if (!j)
        abort();
    j->run = run;
    j->done = done;
    j->data = data;
    if (!g_nthreads) {   // no pool (not started): run here, complete at the next drain
        run(data);
        j->state = J_FINISHED;
    }
    pthread_mutex_lock(&g_lock);
    if (g_tail)
        g_tail->next = j;
    else
        g_head = j;
    g_tail = j;
    g_pending++;
    pthread_cond_signal(&g_work);
    pthread_mutex_unlock(&g_lock);
}

int mvmz_workers_pending(void)
{
    pthread_mutex_lock(&g_lock);
    int n = g_pending;
    pthread_mutex_unlock(&g_lock);
    return n;
}

// Unlinks and returns the next job to complete, or NULL. Lock held.
static MvmzJob *take_finished(int in_order)
{
    MvmzJob *prev = NULL;
    for (MvmzJob *j = g_head; j; prev = j, j = j->next) {
        if (j->state != J_FINISHED) {
            if (in_order)
                return NULL;
            continue;
        }
        if (prev)
            prev->next = j->next;
        else
            g_head = j->next;
        if (g_tail == j)
            g_tail = prev;
        g_pending--;
        return j;
    }
    return NULL;
}

int mvmz_workers_drain(JSContext *ctx, int wait_all)
{
    int n = 0;
    pthread_mutex_lock(&g_lock);
    if (wait_all) {
        // the jobs submitted before this drain, in order; jobs their completions submit wait for
        // the next drain, as they would in real time (a stream decodes one chunk per frame)
        int limit = g_pending;
        while (limit-- > 0) {
            while (g_head && g_head->state != J_FINISHED)
                pthread_cond_wait(&g_fin, &g_lock);
            MvmzJob *j = take_finished(1);
            if (!j)
                break;
            pthread_mutex_unlock(&g_lock);
            j->done(ctx, j->data, 0);
            free(j);
            n++;
            pthread_mutex_lock(&g_lock);
        }
    } else {
        // only what is finished now; jobs submitted by these completions wait for the next drain
        int limit = g_pending;
        MvmzJob *j;
        while (limit-- > 0 && (j = take_finished(0))) {
            pthread_mutex_unlock(&g_lock);
            j->done(ctx, j->data, 0);
            free(j);
            n++;
            pthread_mutex_lock(&g_lock);
        }
    }
    pthread_mutex_unlock(&g_lock);
    return n;
}

void mvmz_workers_stop(JSContext *ctx)
{
    pthread_mutex_lock(&g_lock);
    for (MvmzJob *j = g_head; j; j = j->next)
        if (j->state == J_QUEUED)
            j->state = J_CANCELLED;   // never run
    g_stop = 1;
    pthread_cond_broadcast(&g_work);
    pthread_mutex_unlock(&g_lock);
    for (int i = 0; i < g_nthreads; i++)
        pthread_join(g_threads[i], NULL);
    g_nthreads = 0;
    // every job is finished or cancelled now; free them without calling into JS
    MvmzJob *j = g_head;
    g_head = g_tail = NULL;
    g_pending = 0;
    while (j) {
        MvmzJob *next = j->next;
        j->done(ctx, j->data, 1);
        free(j);
        j = next;
    }
}
