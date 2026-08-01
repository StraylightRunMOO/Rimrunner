/* Wave mode: spawning, escalation, scoring, lives, game over. */

#include "greatest.h"
#include "rr_game.h"

static int count_enemies(const rr_game_t *g) {
    int n = 0;
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        if (g->ships[i].used && g->ships[i].role == RR_ROLE_WAVE_ENEMY) n++;
    }
    return n;
}

TEST first_wave_spawns_enemies(void) {
    static rr_game_t g;
    rr_game_init(&g, 500u);
    rr_game_start_waves(&g);
    ASSERT_EQ(0, g.wave);

    for (int i = 0; i < 120 * 5 && g.wave == 0; i++) {
        rr_game_step(&g, NULL);
    }
    ASSERT_EQ(1, g.wave);
    ASSERT_EQ(3, count_enemies(&g));   /* 2 + wave */
    ASSERT_EQ(3, g.lives);
    rr_game_shutdown(&g);
    PASS();
}

TEST clearing_a_wave_brings_a_bigger_one(void) {
    static rr_game_t g;
    rr_game_init(&g, 501u);
    rr_game_start_waves(&g);
    for (int i = 0; i < 120 * 5 && g.wave == 0; i++) rr_game_step(&g, NULL);
    ASSERT_EQ(1, g.wave);

    /* execute all wave-1 enemies via injected gun events from the player */
    for (int s = 0; s < RR_MAX_SHIPS; s++) {
        if (g.ships[s].used && g.ships[s].role == RR_ROLE_WAVE_ENEMY) {
            g.combat.events[g.combat.event_count++] =
                (rr_event_t){ RR_EV_SHIP_SHOT, s, g.player_slot };
        }
    }
    int score_before = g.wave_score;
    /* let explosions resolve and the next wave arrive */
    for (int i = 0; i < 120 * 8 && g.wave == 1; i++) rr_game_step(&g, NULL);

    ASSERT_EQ(2, g.wave);
    ASSERT_EQ(4, count_enemies(&g));   /* 2 + wave */
    ASSERT(g.wave_score > score_before);
    rr_game_shutdown(&g);
    PASS();
}

TEST player_deaths_burn_lives_then_game_over(void) {
    static rr_game_t g;
    rr_game_init(&g, 502u);
    rr_game_start_waves(&g);
    for (int i = 0; i < 120 * 5 && g.wave == 0; i++) rr_game_step(&g, NULL);

    for (int death = 0; death < 3; death++) {
        ASSERT_EQ(RR_MODE_WAVES, g.mode);
        /* wait until the player is actually alive, then kill them */
        for (int i = 0; i < 120 * 10; i++) {
            if (g.ships[g.player_slot].state == RR_SHIP_ALIVE &&
                g.ships[g.player_slot].invuln <= 0.0f) break;
            rr_game_step(&g, NULL);
        }
        g.combat.events[g.combat.event_count++] =
            (rr_event_t){ RR_EV_SHIP_SAMMED, g.player_slot, 0 };
        rr_game_step(&g, NULL);
        ASSERT_EQ(2 - death, g.lives);
        /* let the respawn cycle play out */
        for (int i = 0; i < 120 * 5 && g.mode == RR_MODE_WAVES &&
                        g.ships[g.player_slot].state != RR_SHIP_ALIVE; i++) {
            rr_game_step(&g, NULL);
        }
    }
    ASSERT_EQ(RR_MODE_RESULTS, g.mode);
    ASSERT_EQ(-1, g.winner);
    rr_game_shutdown(&g);
    PASS();
}

SUITE(waves) {
    RUN_TEST(first_wave_spawns_enemies);
    RUN_TEST(clearing_a_wave_brings_a_bigger_one);
    RUN_TEST(player_deaths_burn_lives_then_game_over);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(waves);
    GREATEST_MAIN_END();
}
