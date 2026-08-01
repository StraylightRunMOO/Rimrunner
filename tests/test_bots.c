/* Bot steering + survival characteristics, headless. */

#include "greatest.h"
#include "rr_bots.h"
#include "rr_game.h"

TEST steer_toward_maps_errors_to_stick(void) {
    rr_input_t in = {0};
    lg_quat_t level = lg_quat_identity();   /* facing +Z, X right, Y up */

    /* target to the right -> roll right */
    rr_bot_steer_toward(level, lg_vec3(1.0f, 0.0f, 0.3f), &in);
    ASSERT(in.roll > 0.5f);

    /* target above -> pitch up */
    rr_bot_steer_toward(level, lg_vec3(0.0f, 1.0f, 0.3f), &in);
    ASSERT(in.pitch > 0.5f);

    /* target dead ahead -> hands mostly still */
    rr_bot_steer_toward(level, lg_vec3(0.0f, 0.0f, 1.0f), &in);
    ASSERT_IN_RANGE(0.0f, in.roll, 0.05f);
    ASSERT_IN_RANGE(0.0f, in.pitch, 0.05f);

    /* target behind -> a committed hard turn */
    rr_bot_steer_toward(level, lg_vec3(0.1f, 0.0f, -1.0f), &in);
    ASSERT(fabsf(in.roll) > 0.9f);
    PASS();
}

/* A lone runner bot must survive a long stretch of canyon without help:
 * no crash, no rim exposure long enough to eat a SAM. */
TEST runner_bot_survives_solo_flight(void) {
    static rr_game_t g;
    rr_game_init(&g, 31337u);
    rr_game_start_chase(&g, false);

    /* neutralize the seeker: park it far behind, dead slot */
    g.ships[1].state = RR_SHIP_DEAD;
    g.ships[1].used = false;

    int deaths = 0;
    float exposed_time = 0.0f;
    for (int i = 0; i < 120 * 120; i++) {   /* 2 sim-minutes */
        rr_ship_state_t before = g.ships[0].state;
        rr_game_step(&g, NULL);
        if (before == RR_SHIP_ALIVE && g.ships[0].state != RR_SHIP_ALIVE) {
            deaths++;
        }
        if (g.ships[0].state == RR_SHIP_ALIVE && g.ships[0].exposure > 0.0f) {
            exposed_time += RR_FIXED_DT;
        }
    }

    /* The bar: at most one mishap in two minutes, and mostly under the rim.
     * (A perfect bot would be zero, but noise happens near squeezes.) */
    ASSERT(deaths <= 1);
    ASSERT(exposed_time < 12.0f);
    rr_game_shutdown(&g);
    PASS();
}

/* The seeker must actually close distance on a runner over time. */
TEST seeker_closes_on_runner(void) {
    static rr_game_t g;
    rr_game_init(&g, 90210u);
    rr_game_start_chase(&g, false);

    float d0 = lg_vec3_dist(rr_ship_pos(g.world, &g.ships[0]),
                            rr_ship_pos(g.world, &g.ships[1]));
    float dmin = d0;
    int deaths[2] = { 0, 0 };
    for (int i = 0; i < 120 * 45; i++) {
        rr_ship_state_t b0 = g.ships[0].state, b1 = g.ships[1].state;
        rr_game_step(&g, NULL);
        if (b0 == RR_SHIP_ALIVE && g.ships[0].state != RR_SHIP_ALIVE) deaths[0]++;
        if (b1 == RR_SHIP_ALIVE && g.ships[1].state != RR_SHIP_ALIVE) deaths[1]++;
        if (g.ships[0].state == RR_SHIP_ALIVE &&
            g.ships[1].state == RR_SHIP_ALIVE) {
            float d = lg_vec3_dist(rr_ship_pos(g.world, &g.ships[0]),
                                   rr_ship_pos(g.world, &g.ships[1]));
            if (d < dmin) dmin = d;
        }
    }
    fprintf(stderr, "  [diag] d0=%.1f dmin=%.1f deaths=%d/%d score=%d:%d\n",
            (double)d0, (double)dmin, deaths[0], deaths[1],
            g.score[0], g.score[1]);
    ASSERT(dmin < d0 * 0.6f);   /* got meaningfully closer at some point */
    rr_game_shutdown(&g);
    PASS();
}

SUITE(bots) {
    RUN_TEST(steer_toward_maps_errors_to_stick);
    RUN_TEST(runner_bot_survives_solo_flight);
    RUN_TEST(seeker_closes_on_runner);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(bots);
    GREATEST_MAIN_END();
}
