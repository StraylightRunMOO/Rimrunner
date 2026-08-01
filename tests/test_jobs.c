/* rr_jobs: suspenders-backed background jobs. This is the load-bearing test
 * for terrain streaming — a job submitted from the main thread must complete
 * on the scheduler thread within a bounded time. */

#include "greatest.h"

#include "rr_jobs.h"
#include "rr_canyon.h"

#include <stdatomic.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
static void rr_sleep_ms(int ms) { Sleep((DWORD)ms); }
#else
#include <unistd.h>
static void rr_sleep_ms(int ms) { usleep(ms * 1000); }
#endif

static atomic_int s_ran;

static void bump_job(void *arg) {
    (void)arg;
    atomic_fetch_add(&s_ran, 1);
}

TEST jobs_run_and_drain(void) {
    ASSERT(rr_jobs_init());
    atomic_store(&s_ran, 0);

    for (int i = 0; i < 8; i++) {
        ASSERT(rr_jobs_submit(bump_job, NULL));
    }

    /* bounded wait: 2 seconds is orders of magnitude beyond reasonable */
    int waited = 0;
    while (atomic_load(&s_ran) < 8 && waited < 2000) {
        rr_sleep_ms(10);
        waited += 10;
    }
    ASSERT_EQ_FMT(8, atomic_load(&s_ran), "%d");
    ASSERT_EQ_FMT(0, rr_jobs_pending(), "%d");
    PASS();
}

typedef struct {
    rr_canyon_t     canyon;
    rr_terr_vert_t *verts;
    atomic_int      done;
} chunk_job_t;

static void chunk_job(void *arg) {
    chunk_job_t *j = arg;
    rr_canyon_build_chunk(&j->canyon, 3, j->verts);
    atomic_store(&j->done, 1);
}

TEST jobs_chunk_build_matches_inline(void) {
    static rr_terr_vert_t inline_verts[RR_CHUNK_VERTS];
    static rr_terr_vert_t job_verts[RR_CHUNK_VERTS];
    static chunk_job_t j;

    rr_canyon_init(&j.canyon, 1234u);
    rr_canyon_build_chunk(&j.canyon, 3, inline_verts);

    j.verts = job_verts;
    atomic_store(&j.done, 0);
    ASSERT(rr_jobs_submit(chunk_job, &j));

    int waited = 0;
    while (!atomic_load(&j.done) && waited < 2000) {
        rr_sleep_ms(10);
        waited += 10;
    }
    ASSERT(atomic_load(&j.done));
    ASSERT_EQ(0, memcmp(inline_verts, job_verts, sizeof(inline_verts)));
    PASS();
}

SUITE(jobs) {
    RUN_TEST(jobs_run_and_drain);
    RUN_TEST(jobs_chunk_build_matches_inline);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(jobs);
    rr_jobs_shutdown();
    GREATEST_MAIN_END();
}
