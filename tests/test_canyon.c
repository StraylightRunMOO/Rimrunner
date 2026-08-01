/* Canyon generation: determinism, geometric invariants, chunk topology. */

#include "greatest.h"
#include "rr_canyon.h"
#include "rr_tune.h"

TEST canyon_deterministic_from_seed(void) {
    rr_canyon_t a, b;
    rr_canyon_init(&a, 42u);
    rr_canyon_init(&b, 42u);
    for (float z = -500.0f; z < 3000.0f; z += 37.7f) {
        ASSERT_EQ(rr_canyon_center_x(&a, z), rr_canyon_center_x(&b, z));
        ASSERT_EQ(rr_canyon_height(&a, 13.0f, z), rr_canyon_height(&b, 13.0f, z));
    }
    PASS();
}

TEST canyon_seeds_differ(void) {
    rr_canyon_t a, b;
    rr_canyon_init(&a, 1u);
    rr_canyon_init(&b, 2u);
    int same = 0, total = 0;
    for (float z = 0.0f; z < 2000.0f; z += 53.0f) {
        if (fabsf(rr_canyon_center_x(&a, z) - rr_canyon_center_x(&b, z)) < 0.01f) {
            same++;
        }
        total++;
    }
    ASSERT(same < total / 2);
    PASS();
}

TEST canyon_floor_is_low_and_rim_is_high(void) {
    rr_canyon_t c;
    rr_canyon_init(&c, 7u);
    for (float z = 0.0f; z < 4000.0f; z += 91.0f) {
        float cx = rr_canyon_center_x(&c, z);
        float floor_h = rr_canyon_height(&c, cx, z);
        float rim = rr_canyon_rim_y(&c, z);
        /* the floor along the centerline sits far below the rim */
        ASSERT(rim - floor_h > 30.0f);
        /* far outside the canyon the terrain reaches plateau altitude */
        float plateau = rr_canyon_height(&c, cx + 200.0f, z);
        ASSERT(rim - plateau < 25.0f);
    }
    PASS();
}

TEST canyon_walls_rise_monotonically_enough(void) {
    /* Sampling outward from the centerline, terrain must climb from floor
     * to plateau — the canyon is carved, not random. */
    rr_canyon_t c;
    rr_canyon_init(&c, 99u);
    for (float z = 100.0f; z < 1500.0f; z += 331.0f) {
        float cx = rr_canyon_center_x(&c, z);
        float inner = rr_canyon_height(&c, cx, z);
        float outer = rr_canyon_height(&c, cx + 150.0f, z);
        ASSERT(outer > inner + 25.0f);
    }
    PASS();
}

TEST canyon_exposure_sign(void) {
    rr_canyon_t c;
    rr_canyon_init(&c, 5u);
    float z = 250.0f;
    float rim = rr_canyon_rim_y(&c, z);
    lg_vec3_t below = lg_vec3(rr_canyon_center_x(&c, z), rim - 20.0f, z);
    lg_vec3_t above = lg_vec3(rr_canyon_center_x(&c, z), rim + 20.0f, z);
    ASSERT(rr_canyon_exposure(&c, below, 4.0f) < 0.0f);
    ASSERT(rr_canyon_exposure(&c, above, 4.0f) > 0.0f);
    PASS();
}

TEST chunk_vertices_cover_grid_and_match_heightfield(void) {
    rr_canyon_t c;
    rr_canyon_init(&c, 11u);
    static rr_terr_vert_t verts[RR_CHUNK_VERTS];
    rr_canyon_build_chunk(&c, 5, verts);

    /* corners span the advertised extents */
    const float z0 = 5 * RR_CHUNK_LEN;
    ASSERT_IN_RANGE(-RR_TERRAIN_XSPAN * 0.5f, verts[0].px, 0.001f);
    ASSERT_IN_RANGE(z0, verts[0].pz, 0.001f);
    rr_terr_vert_t last = verts[RR_CHUNK_VERTS - 1];
    ASSERT_IN_RANGE(RR_TERRAIN_XSPAN * 0.5f, last.px, 0.001f);
    ASSERT_IN_RANGE(z0 + RR_CHUNK_LEN, last.pz, 0.001f);

    /* every vertex height equals the analytic field (mesh == collision) */
    for (int i = 0; i < RR_CHUNK_VERTS; i += 97) {
        float h = rr_canyon_height(&c, verts[i].px, verts[i].pz);
        ASSERT_IN_RANGE(h, verts[i].py, 0.001f);
        /* normals are unit-ish and upward-ish on average terrain */
        float nl = sqrtf(verts[i].nx * verts[i].nx + verts[i].ny * verts[i].ny
                       + verts[i].nz * verts[i].nz);
        ASSERT_IN_RANGE(1.0f, nl, 0.01f);
        ASSERT(verts[i].ny > 0.0f);
    }
    PASS();
}

TEST chunk_borders_are_seamless(void) {
    /* last row of chunk N equals first row of chunk N+1 */
    rr_canyon_t c;
    rr_canyon_init(&c, 21u);
    static rr_terr_vert_t a[RR_CHUNK_VERTS], b[RR_CHUNK_VERTS];
    rr_canyon_build_chunk(&c, 2, a);
    rr_canyon_build_chunk(&c, 3, b);
    const int row = RR_CHUNK_QUADS_X + 1;
    const rr_terr_vert_t *last_row = &a[RR_CHUNK_QUADS_Z * row];
    for (int i = 0; i < row; i++) {
        ASSERT_EQ(last_row[i].px, b[i].px);
        ASSERT_EQ(last_row[i].py, b[i].py);
        ASSERT_EQ(last_row[i].pz, b[i].pz);
    }
    PASS();
}

TEST chunk_indices_in_bounds(void) {
    const uint32_t *idx = rr_canyon_chunk_indices();
    for (int i = 0; i < RR_CHUNK_INDICES; i++) {
        ASSERT(idx[i] < RR_CHUNK_VERTS);
    }
    PASS();
}

SUITE(canyon) {
    RUN_TEST(canyon_deterministic_from_seed);
    RUN_TEST(canyon_seeds_differ);
    RUN_TEST(canyon_floor_is_low_and_rim_is_high);
    RUN_TEST(canyon_walls_rise_monotonically_enough);
    RUN_TEST(canyon_exposure_sign);
    RUN_TEST(chunk_vertices_cover_grid_and_match_heightfield);
    RUN_TEST(chunk_borders_are_seamless);
    RUN_TEST(chunk_indices_in_bounds);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    rr_tune_reset();
    RUN_SUITE(canyon);
    GREATEST_MAIN_END();
}
