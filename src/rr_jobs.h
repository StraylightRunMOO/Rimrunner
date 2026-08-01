/* Background jobs on a dedicated suspenders scheduler thread.
 *
 * The renderer streams terrain chunks: each build lands here as a coroutine
 * on the jobs thread via suspenders_go from the game thread (foreign-thread
 * safe since suspenders v1.1.1), fills a caller-owned buffer, and flips a
 * caller-owned atomic flag. Job args must stay valid until the job runs.
 *
 * Ordering contract: rr_jobs_shutdown() must be the LAST teardown call in the
 * app — suspenders_shutdown() also shuts memento down behind our back, so any
 * later allocator use would explode. */

#ifndef RR_JOBS_H
#define RR_JOBS_H

#include "rr_common.h"

typedef void (*rr_job_fn)(void *arg);

bool rr_jobs_init(void);
void rr_jobs_shutdown(void);

/* Queue fn(arg) on the jobs thread. arg must stay valid until the job runs.
 * Returns false if the system is not up (caller should run inline). */
bool rr_jobs_submit(rr_job_fn fn, void *arg);

/* Jobs currently queued or running (approximate, for HUD/debug). */
int rr_jobs_pending(void);

#endif /* RR_JOBS_H */
