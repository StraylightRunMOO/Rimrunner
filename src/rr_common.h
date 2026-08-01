/* Shared C11 basics: attributes, asserts, deterministic RNG, small helpers.
 * Sim code includes this + rr_math.h only — never sokol/imgui headers. */

#ifndef RR_COMMON_H
#define RR_COMMON_H

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

#define RR_CACHELINE 64

#if defined(__GNUC__) || defined(__clang__)
#define RR_LIKELY(x)   __builtin_expect(!!(x), 1)
#define RR_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define RR_LIKELY(x)   (x)
#define RR_UNLIKELY(x) (x)
#endif

#define RR_ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))

static inline float rr_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float rr_lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline float rr_smoothstep(float e0, float e1, float x) {
    float t = rr_clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/* Exponential smoothing that is stable for any dt. */
static inline float rr_damp(float current, float target, float rate, float dt) {
    return rr_lerpf(target, current, expf(-rate * dt));
}

static inline float rr_signf(float v) { return v < 0.0f ? -1.0f : 1.0f; }

static inline float rr_wrap_pi(float a) {
    while (a >  (float)M_PI) a -= 2.0f * (float)M_PI;
    while (a < -(float)M_PI) a += 2.0f * (float)M_PI;
    return a;
}

/* --- deterministic RNG (splitmix64 core, float helpers) -------------------- */

typedef struct { uint64_t state; } rr_rng_t;

static inline void rr_rng_seed(rr_rng_t *rng, uint64_t seed) {
    rng->state = seed ? seed : 0x9E3779B97F4A7C15ull;
}

static inline uint64_t rr_rng_next(rr_rng_t *rng) {
    uint64_t z = (rng->state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

/* Uniform [0,1) */
static inline float rr_rng_f32(rr_rng_t *rng) {
    return (float)((rr_rng_next(rng) >> 40) * (1.0 / 16777216.0));
}

/* Uniform [lo,hi) */
static inline float rr_rng_range(rr_rng_t *rng, float lo, float hi) {
    return lo + (hi - lo) * rr_rng_f32(rng);
}

/* Stateless integer hash → [0,1) float. Used by terrain noise so that any
 * (cell, seed) query is deterministic and order-independent. */
static inline uint32_t rr_hash_u32(uint32_t x) {
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static inline float rr_hash_f32(int32_t ix, int32_t iz, uint32_t seed) {
    uint32_t h = rr_hash_u32((uint32_t)ix * 0x8DA6B343u
                           ^ (uint32_t)iz * 0xD8163841u
                           ^ seed * 0xCB1AB31Fu);
    return (float)(h >> 8) * (1.0f / 16777216.0f);
}

#endif /* RR_COMMON_H */
