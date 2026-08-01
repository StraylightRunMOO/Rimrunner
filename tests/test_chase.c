/* Chase mode rules: scoring, role switching, and a full bot-vs-bot soak that
 * exercises flight + AI + SAMs + scoring together, headless. */

#include "greatest.h"
#include "rr_game.h"

TEST chase_starts_with_runner_and_seeker(void) {
    static rr_game_t g;
    rr_game_init(&g, 77u);
    rr_game_start_chase(&g, false);
    ASSERT_EQ(RR_MODE_CHASE, g.mode);
    ASSERT_EQ(RR_ROLE_RUNNER, g.ships[0].role);
    ASSERT_EQ(RR_ROLE_SEEKER, g.ships[1].role);
    ASSERT_EQ(0, g.score[0]);
    ASSERT_EQ(0, g.score[1]);
    rr_game_shutdown(&g);
    PASS();
}

/* Force a specific combat event by hand, then let the game react. */
TEST gunning_down_the_runner_scores_and_swaps(void) {
    static rr_game_t g;
    rr_game_init(&g, 78u);
    rr_game_start_chase(&g, false);

    /* seeker (1) shoots runner (0): inject the event via the combat queue */
    g.combat.events[g.combat.event_count++] =
        (rr_event_t){ RR_EV_SHIP_SHOT, 0, 1 };
    rr_game_step(&g, NULL);

    ASSERT_EQ(g_tune.score_kill, g.score[1]);
    ASSERT_EQ(0, g.score[0]);
    /* roles swapped: victim is now seeker */
    ASSERT_EQ(RR_ROLE_SEEKER, g.ships[0].role);
    ASSERT_EQ(RR_ROLE_RUNNER, g.ships[1].role);
    /* victim is dying */
    ASSERT(g.ships[0].state == RR_SHIP_EXPLODING);
    rr_game_shutdown(&g);
    PASS();
}

TEST seeker_death_rewards_runner_without_swap(void) {
    static rr_game_t g;
    rr_game_init(&g, 79u);
    rr_game_start_chase(&g, false);

    g.combat.events[g.combat.event_count++] =
        (rr_event_t){ RR_EV_SHIP_SAMMED, 1, 3 };   /* seeker slot 1 dies */
    rr_game_step(&g, NULL);

    ASSERT_EQ(g_tune.score_seeker_down, g.score[0]);
    ASSERT_EQ(RR_ROLE_RUNNER, g.ships[0].role);     /* no swap */
    ASSERT_EQ(RR_ROLE_SEEKER, g.ships[1].role);
    rr_game_shutdown(&g);
    PASS();
}

TEST runner_crash_rewards_seeker_and_swaps(void) {
    static rr_game_t g;
    rr_game_init(&g, 80u);
    rr_game_start_chase(&g, false);

    /* slam the runner into the ground */
    lg_vec3_t p = rr_ship_pos(g.world, &g.ships[0]);
    p.y = rr_canyon_height(&g.canyon, p.x, p.z) - 1.0f;
    lg_set_position(g.world, g.ships[0].ent, p);
    rr_game_step(&g, NULL);

    ASSERT_EQ(g_tune.score_forced, g.score[1]);
    ASSERT_EQ(RR_ROLE_RUNNER, g.ships[1].role);
    ASSERT_EQ(RR_ROLE_SEEKER, g.ships[0].role);
    rr_game_shutdown(&g);
    PASS();
}

TEST reaching_win_score_ends_match(void) {
    static rr_game_t g;
    rr_game_init(&g, 81u);
    rr_game_start_chase(&g, false);
    g.score[1] = g_tune.score_win - g_tune.score_kill;
    g.combat.events[g.combat.event_count++] =
        (rr_event_t){ RR_EV_SHIP_SHOT, 0, 1 };
    rr_game_step(&g, NULL);
    ASSERT_EQ(RR_MODE_RESULTS, g.mode);
    ASSERT_EQ(1, g.winner);
    rr_game_shutdown(&g);
    PASS();
}

/* The big one: 3 sim-minutes of bot-vs-bot. The match must stay healthy —
 * ships fly, deaths lead to respawns, scores move, nothing wedges. */
TEST bots_soak_three_minutes(void) {
    static rr_game_t g;
    rr_game_init(&g, 4242u);
    rr_game_start_chase(&g, false);

    int steps = 120 * 180;
    for (int i = 0; i < steps && g.mode == RR_MODE_CHASE; i++) {
        rr_game_step(&g, NULL);

        if ((i % 600) == 0) {   /* every 5 sim-seconds: sanity */
            for (int s = 0; s < 2; s++) {
                ASSERT(g.ships[s].used);
                lg_vec3_t p = rr_ship_pos(g.world, &g.ships[s]);
                ASSERT(p.y > -100.0f && p.y < 3000.0f);  /* sane bounds */
                ASSERT(fabsf(p.x) < RR_TERRAIN_XSPAN);   /* on the map */
            }
        }
    }

    /* somebody scored something in 3 minutes of dogfight */
    ASSERT(g.score[0] + g.score[1] > 0);
    /* both ships ended in a live-ish state (not permanently wedged) */
    for (int s = 0; s < 2; s++) {
        ASSERT(g.ships[s].state == RR_SHIP_ALIVE ||
               g.ships[s].state == RR_SHIP_EXPLODING ||
               g.ships[s].state == RR_SHIP_RESPAWNING);
    }
    rr_game_shutdown(&g);
    PASS();
}

/* Determinism: identical seeds + identical (absent) inputs => identical
 * trajectories. This is the property netcode will later rely on. */
TEST botmatch_is_deterministic(void) {
    static rr_game_t g1, g2;
    rr_game_init(&g1, 555u);
    rr_game_init(&g2, 555u);
    rr_game_start_chase(&g1, false);
    rr_game_start_chase(&g2, false);

    for (int i = 0; i < 120 * 20; i++) {
        rr_game_step(&g1, NULL);
        rr_game_step(&g2, NULL);
    }
    for (int s = 0; s < 2; s++) {
        lg_vec3_t p1 = rr_ship_pos(g1.world, &g1.ships[s]);
        lg_vec3_t p2 = rr_ship_pos(g2.world, &g2.ships[s]);
        ASSERT_EQ(p1.x, p2.x);
        ASSERT_EQ(p1.y, p2.y);
        ASSERT_EQ(p1.z, p2.z);
    }
    ASSERT_EQ(g1.score[0], g2.score[0]);
    ASSERT_EQ(g1.score[1], g2.score[1]);
    rr_game_shutdown(&g1);
    rr_game_shutdown(&g2);
    PASS();
}

SUITE(chase) {
    RUN_TEST(chase_starts_with_runner_and_seeker);
    RUN_TEST(gunning_down_the_runner_scores_and_swaps);
    RUN_TEST(seeker_death_rewards_runner_without_swap);
    RUN_TEST(runner_crash_rewards_seeker_and_swaps);
    RUN_TEST(reaching_win_score_ends_match);
    RUN_TEST(bots_soak_three_minutes);
    RUN_TEST(botmatch_is_deterministic);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(chase);
    GREATEST_MAIN_END();
}
