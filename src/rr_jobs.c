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

/* NOTE ON DESIGN: suspenders' README calls suspenders_spawn a thread-safe
 * entry point, but in v1.1.0 `suspenders_initialized` is thread-LOCAL, so a
 * spawn from any thread that didn't run suspenders_init() fails with
 * SUSPENDERS_NOTINIT. So no scheduler call ever crosses a thread here:
 * submissions go through our own SPSC ring, and the keeper coroutine (on the
 * scheduler thread) drains it and spawns locally. */

#define RR_JOBQ_CAP 64u   /* power of two */

typedef struct {
    rr_job_fn fn;
    void     *arg;
} rr_job_box_t;

static struct {
    bool          up;
    rr_thread_t   thread;
    atomic_int    pending;   /* submitted but not yet finished             */
    atomic_bool   stop;
    atomic_bool   ready;
    /* SPSC ring: game thread produces, keeper consumes */
    rr_job_box_t  ring[RR_JOBQ_CAP];
    atomic_uint   head;      /* producer writes ring[head % CAP], then ++  */
    atomic_uint   tail;      /* consumer reads  ring[tail % CAP], then ++  */
} s_jobs;

typedef struct {
    rr_job_fn fn;
    void     *arg;
} rr_job_run_t;

static void rr_job_trampoline(void *arg) {
    rr_job_run_t *run = arg;
    rr_job_fn fn = run->fn;
    void *fnarg = run->arg;
    memento_thread_heap_t *heap = memento_thread_heap_get();
    memento_thread_heap_free(heap, run, sizeof(*run));
    fn(fnarg);
    atomic_fetch_sub(&s_jobs.pending, 1);
}

/* Runs on the scheduler thread: drain the ring, spawn a coroutine per job,
 * nap, repeat — until told to stop and the ring is empty. */
static void rr_keeper(void *arg) {
    (void)arg;
    atomic_store(&s_jobs.ready, true);
    memento_thread_heap_t *heap = memento_thread_heap_get();
    for (;;) {
        unsigned tail = atomic_load_explicit(&s_jobs.tail, memory_order_relaxed);
        unsigned head = atomic_load_explicit(&s_jobs.head, memory_order_acquire);
        while (tail != head) {
            rr_job_box_t box = s_jobs.ring[tail % RR_JOBQ_CAP];
            atomic_store_explicit(&s_jobs.tail, ++tail, memory_order_release);
            rr_job_run_t *run = memento_thread_heap_alloc(heap, sizeof(*run));
            if (run) {
                run->fn = box.fn;
                run->arg = box.arg;
                if (!suspenders_go(rr_job_trampoline, run)) {
                    memento_thread_heap_free(heap, run, sizeof(*run));
                    box.fn(box.arg);                 /* degrade: run inline */
                    atomic_fetch_sub(&s_jobs.pending, 1);
                }
            } else {
                box.fn(box.arg);
                atomic_fetch_sub(&s_jobs.pending, 1);
            }
            head = atomic_load_explicit(&s_jobs.head, memory_order_acquire);
        }
        if (atomic_load(&s_jobs.stop) && tail == head) break;
        suspenders_sleep_ns(2 * 1000 * 1000); /* 2 ms */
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
    atomic_store(&s_jobs.head, 0u);
    atomic_store(&s_jobs.tail, 0u);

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

    unsigned head = atomic_load_explicit(&s_jobs.head, memory_order_relaxed);
    unsigned tail = atomic_load_explicit(&s_jobs.tail, memory_order_acquire);
    if (head - tail >= RR_JOBQ_CAP) return false;   /* ring full */

    s_jobs.ring[head % RR_JOBQ_CAP] = (rr_job_box_t){ .fn = fn, .arg = arg };
    atomic_fetch_add(&s_jobs.pending, 1);
    atomic_store_explicit(&s_jobs.head, head + 1, memory_order_release);
    return true;
}

int rr_jobs_pending(void) {
    return atomic_load(&s_jobs.pending);
}
