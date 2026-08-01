/* Smoke tests for the fetched dependency stack itself: memento allocators,
 * suspenders coroutines/channels, and lagrange stepping — all on this
 * platform's native toolchain. If these pass, the foundation is sound. */

#include "greatest.h"

#include "memento.h"
#include "suspenders.h"

#include <lagrange.h>

/* ---------------------------------------------------------------- memento */

TEST memento_heap_roundtrip(void) {
    memento_thread_heap_t *heap = memento_thread_heap_get();
    ASSERT(heap != NULL);
    void *p = memento_thread_heap_alloc(heap, 1024);
    ASSERT(p != NULL);
    memset(p, 0xAB, 1024);
    memento_thread_heap_free(heap, p, 1024);
    PASS();
}

TEST memento_arena_save_restore(void) {
    memento_thread_heap_t *heap = memento_thread_heap_get();
    memento_arena_t *arena = memento_arena_create(64 * 1024, heap);
    ASSERT(arena != NULL);

    void *a = memento_arena_alloc(arena, 100, 16);
    ASSERT(a != NULL);
    ASSERT_EQ(0, (uintptr_t)a % 16);

    memento_arena_save_t save = memento_arena_save(arena);
    void *b = memento_arena_alloc(arena, 5000, 64);
    ASSERT(b != NULL);
    memento_arena_restore(arena, &save);

    void *c = memento_arena_alloc(arena, 5000, 64);
    ASSERT(c != NULL);

    memento_arena_destroy(arena);
    PASS();
}

TEST memento_pool_cycle(void) {
    memento_thread_heap_t *heap = memento_thread_heap_get();
    memento_pool_t *pool = memento_pool_create(64, 128, heap);
    ASSERT(pool != NULL);

    void *ptrs[128];
    for (int i = 0; i < 128; i++) {
        ptrs[i] = memento_pool_alloc(pool);
        ASSERT(ptrs[i] != NULL);
    }
    for (int i = 0; i < 128; i++) {
        memento_pool_free(pool, ptrs[i]);
    }
    memento_pool_destroy(pool);
    PASS();
}

/* ------------------------------------------------------------- suspenders */

static void incr_twice(void *arg) {
    int *v = arg;
    (*v)++;
    suspenders_yield();
    (*v)++;
}

TEST suspenders_spawn_run(void) {
    ASSERT_EQ(0, suspenders_init(0, 64));
    int counter = 0;
    ASSERT(suspenders_go(incr_twice, &counter) != NULL);
    suspenders_run();
    suspenders_shutdown();
    ASSERT_EQ(2, counter);
    PASS();
}

typedef struct {
    suspenders_chan_t *ch;
    int sum;
} chan_ctx_t;

static void chan_producer(void *arg) {
    chan_ctx_t *ctx = arg;
    for (int i = 1; i <= 10; i++) {
        suspenders_chan_send(ctx->ch, &i);
    }
    suspenders_chan_close(ctx->ch);
}

static void chan_consumer(void *arg) {
    chan_ctx_t *ctx = arg;
    int v;
    while (suspenders_chan_recv(ctx->ch, &v) == SUSPENDERS_OK) {
        ctx->sum += v;
    }
}

TEST suspenders_channel_roundtrip(void) {
    ASSERT_EQ(0, suspenders_init(0, 64));
    chan_ctx_t ctx = { .ch = suspenders_chan_create(sizeof(int), 4), .sum = 0 };
    ASSERT(ctx.ch != NULL);
    suspenders_go(chan_producer, &ctx);
    suspenders_go(chan_consumer, &ctx);
    suspenders_run();
    suspenders_chan_destroy(ctx.ch);
    suspenders_shutdown();
    ASSERT_EQ(55, ctx.sum);
    PASS();
}

/* --------------------------------------------------------------- lagrange */

TEST lagrange_body_falls(void) {
    lg_world_t *world = lg_world_create(NULL);
    ASSERT(world != NULL);

    lg_entity_t ball = lg_entity_create(world);
    lg_set_position(world, ball, lg_vec3(0.0f, 100.0f, 0.0f));
    lg_body_t body = lg_body(1.0f);
    lg_set_body(world, ball, &body);

    for (int i = 0; i < 60; i++) {
        lg_world_step(world);
    }
    lg_vec3_t pos = lg_get_position(world, ball);
    ASSERT(pos.y < 100.0f);

    lg_world_destroy(world);
    PASS();
}

/* ------------------------------------------------------------------ suite */

SUITE(deps) {
    RUN_TEST(memento_heap_roundtrip);
    RUN_TEST(memento_arena_save_restore);
    RUN_TEST(memento_pool_cycle);
    RUN_TEST(suspenders_spawn_run);
    RUN_TEST(suspenders_channel_roundtrip);
    RUN_TEST(lagrange_body_falls);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    memento_init();
    RUN_SUITE(deps);
    memento_shutdown();
    GREATEST_MAIN_END();
}
