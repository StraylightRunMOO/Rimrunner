#include "rr_jobs.h"

#include <stdatomic.h>

#include "memento.h"
#include "suspenders.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef HANDLE rr_thread_t;
#else
#include <pthread.h>
typedef pthread_t rr_thread_t;
#endif

/* suspenders v1.1.1+: suspenders_spawn / suspenders_go are safe from foreign
 * threads (process-global s_runtime_up). Submissions allocate a small box on
 * the submitter's memento heap and spawn directly onto the scheduler injector;
 * no SPSC ring needed. A tiny keeper coroutine keeps suspenders_run alive
 * until rr_jobs_shutdown signals stop.
 *
 * Ordering: rr_jobs_shutdown must be last — suspenders_shutdown also runs
 * memento_shutdown(). */

static struct {
    bool          up;
    rr_thread_t   thread;
    atomic_int    pending;   /* submitted but not yet finished */
    atomic_bool   stop;
    atomic_bool   ready;
} s_jobs;

typedef struct {
    rr_job_fn fn;
    void     *arg;
} rr_job_run_t;

static void rr_job_trampoline(void *arg) {
    rr_job_run_t *run = arg;
    rr_job_fn fn = run->fn;
    void *fnarg = run->arg;
    /* Box was allocated on the submitter's memento heap; free from the
     * scheduler thread routes through memento's foreign-free path. */
    memento_thread_heap_free(memento_thread_heap_get(), run, sizeof(*run));
    fn(fnarg);
    atomic_fetch_sub(&s_jobs.pending, 1);
}

/* Park on the scheduler thread until stop; drains any residual pending by
 * waiting for active job coroutines to finish via suspenders_run. */
static void rr_keeper(void *arg) {
    (void)arg;
    atomic_store(&s_jobs.ready, true);
    while (!atomic_load(&s_jobs.stop)) {
        suspenders_sleep_ns(2 * 1000 * 1000); /* 2 ms */
    }
    /* After stop: wait for in-flight jobs so run() doesn't exit with
     * pending work mid-trampoline. */
    while (atomic_load(&s_jobs.pending) > 0) {
        suspenders_sleep_ns(1 * 1000 * 1000);
    }
}

#if defined(_WIN32)
static DWORD WINAPI rr_jobs_thread_main(LPVOID arg)
#else
static void *rr_jobs_thread_main(void *arg)
#endif
{
    (void)arg;
    if (suspenders_init(0, 64) != 0) {
        atomic_store(&s_jobs.stop, true);
        atomic_store(&s_jobs.ready, true);
#if defined(_WIN32)
        return 1;
#else
        return NULL;
#endif
    }
    suspenders_go(rr_keeper, NULL);
    suspenders_run();
    suspenders_shutdown(); /* NOTE: also runs memento_shutdown() */
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

bool rr_jobs_init(void) {
    if (s_jobs.up) return true;
    atomic_store(&s_jobs.pending, 0);
    atomic_store(&s_jobs.stop, false);
    atomic_store(&s_jobs.ready, false);

#if defined(_WIN32)
    s_jobs.thread = CreateThread(NULL, 0, rr_jobs_thread_main, NULL, 0, NULL);
    if (!s_jobs.thread) return false;
#else
    if (pthread_create(&s_jobs.thread, NULL, rr_jobs_thread_main, NULL) != 0) {
        return false;
    }
#endif

    while (!atomic_load(&s_jobs.ready)) { /* brief startup spin */ }
    s_jobs.up = !atomic_load(&s_jobs.stop);
    return s_jobs.up;
}

void rr_jobs_shutdown(void) {
    if (!s_jobs.up) return;
    atomic_store(&s_jobs.stop, true);
#if defined(_WIN32)
    WaitForSingleObject(s_jobs.thread, INFINITE);
    CloseHandle(s_jobs.thread);
#else
    pthread_join(s_jobs.thread, NULL);
#endif
    s_jobs.up = false;
}

bool rr_jobs_submit(rr_job_fn fn, void *arg) {
    if (!s_jobs.up || !fn) return false;

    memento_thread_heap_t *heap = memento_thread_heap_get();
    rr_job_run_t *run = (rr_job_run_t *)memento_thread_heap_alloc(heap, sizeof(*run));
    if (!run) return false;
    run->fn = fn;
    run->arg = arg;

    atomic_fetch_add(&s_jobs.pending, 1);
    if (!suspenders_go(rr_job_trampoline, run)) {
        atomic_fetch_sub(&s_jobs.pending, 1);
        memento_thread_heap_free(heap, run, sizeof(*run));
        return false;
    }
    return true;
}

int rr_jobs_pending(void) {
    return atomic_load(&s_jobs.pending);
}
