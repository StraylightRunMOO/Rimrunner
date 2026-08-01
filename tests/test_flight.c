/* Flight model invariants over the lagrange world. */

#include "greatest.h"
#include "rr_ship.h"

static lg_world_t *make_world(void) {
    lg_world_config_t cfg = {
        .gravity = { 0, 0, 0 },
        .time_step = 1.0f / 120.0f,
        .enable_sleeping = false,
        .enable_collision = false,
        .max_entities = 32,
        .max_bodies = 32,
        .max_colliders = 4,
    };
    return lg_world_create(&cfg);
}

TEST ship_cruises_forward(void) {
    rr_tune_reset();
    lg_world_t *w = make_world();
    rr_canyon_t c;
    rr_canyon_init(&c, 3u);
    rr_ship_t s = {0};
    rr_ship_spawn(w, &s, &c, 100.0f, 0.0f, RR_ROLE_RUNNER, 0, false);

    float z0 = rr_ship_pos(w, &s).z;
    s.input = (rr_input_t){ .throttle = 0.8f };
    for (int i = 0; i < 240; i++) {          /* 2 seconds */
        /* keep the straight-flying ship inside the (curving) corridor so
         * this test isolates cruise behavior from wall collisions */
        lg_vec3_t p = rr_ship_pos(w, &s);
        p.x = rr_canyon_center_x(&c, p.z);
        lg_set_position(w, s.ent, p);
        ASSERT_FALSE(rr_ship_step(w, &s, &c, 1.0f / 120.0f));
        lg_world_step(w);
    }
    float z1 = rr_ship_pos(w, &s).z;
    ASSERT(z1 - z0 > 100.0f);                /* well over 50 m/s average */
    ASSERT(s.speed <= g_tune.speed_max + 1.0f);
    lg_world_destroy(w);
    PASS();
}

TEST throttle_bounds_speed(void) {
    rr_tune_reset();
    lg_world_t *w = make_world();
    rr_canyon_t c;
    rr_canyon_init(&c, 3u);
    rr_ship_t s = {0};
    rr_ship_spawn(w, &s, &c, 100.0f, 0.0f, RR_ROLE_RUNNER, 0, false);

    s.input = (rr_input_t){ .throttle = 0.0f };
    for (int i = 0; i < 1200; i++) {
        rr_ship_step(w, &s, &c, 1.0f / 120.0f);
        lg_world_step(w);
    }
    ASSERT_IN_RANGE(g_tune.speed_min, s.speed, 2.0f);

    s.input = (rr_input_t){ .throttle = 1.0f, .boost = true };
    for (int i = 0; i < 1200; i++) {
        rr_ship_step(w, &s, &c, 1.0f / 120.0f);
        lg_world_step(w);
        /* keep it airborne for the duration of the speed test */
        lg_vec3_t p = rr_ship_pos(w, &s);
        p.y = rr_canyon_floor_y(&c, p.z) + 25.0f;
        lg_set_position(w, s.ent, p);
    }
    ASSERT_IN_RANGE(g_tune.speed_max * g_tune.boost_mult, s.speed, 3.0f);
    lg_world_destroy(w);
    PASS();
}

TEST pull_up_gains_altitude(void) {
    rr_tune_reset();
    lg_world_t *w = make_world();
    rr_canyon_t c;
    rr_canyon_init(&c, 3u);
    rr_ship_t s = {0};
    rr_ship_spawn(w, &s, &c, 100.0f, 0.0f, RR_ROLE_RUNNER, 0, false);

    float y0 = rr_ship_pos(w, &s).y;
    s.input = (rr_input_t){ .throttle = 1.0f, .pitch = 0.6f };
    for (int i = 0; i < 120; i++) {
        rr_ship_step(w, &s, &c, 1.0f / 120.0f);
        lg_world_step(w);
    }
    ASSERT(rr_ship_pos(w, &s).y > y0 + 10.0f);
    lg_world_destroy(w);
    PASS();
}

TEST bank_and_pull_turns(void) {
    rr_tune_reset();
    lg_world_t *w = make_world();
    rr_canyon_t c;
    rr_canyon_init(&c, 3u);
    rr_ship_t s = {0};
    rr_ship_spawn(w, &s, &c, 100.0f, 0.0f, RR_ROLE_RUNNER, 0, false);

    /* roll right for a moment, then hold: bank-to-yaw should curve course */
    s.input = (rr_input_t){ .throttle = 0.8f, .roll = 1.0f };
    for (int i = 0; i < 40; i++) {
        rr_ship_step(w, &s, &c, 1.0f / 120.0f);
        lg_world_step(w);
    }
    s.input = (rr_input_t){ .throttle = 0.8f };
    for (int i = 0; i < 300; i++) {
        rr_ship_step(w, &s, &c, 1.0f / 120.0f);
        lg_world_step(w);
        lg_vec3_t p = rr_ship_pos(w, &s);       /* stay off the walls */
        p.y = rr_canyon_floor_y(&c, p.z) + 30.0f;
        lg_set_position(w, s.ent, p);
    }
    lg_vec3_t fwd = rr_quat_fwd(rr_ship_rot(w, &s));
    ASSERT(fwd.x > 0.25f);   /* nose swung right of straight downrange */
    lg_world_destroy(w);
    PASS();
}

TEST flying_into_ground_reports_crash(void) {
    rr_tune_reset();
    lg_world_t *w = make_world();
    rr_canyon_t c;
    rr_canyon_init(&c, 3u);
    rr_ship_t s = {0};
    rr_ship_spawn(w, &s, &c, 100.0f, 0.0f, RR_ROLE_RUNNER, 0, false);

    s.input = (rr_input_t){ .throttle = 1.0f, .pitch = -1.0f }; /* dive */
    bool crashed = false;
    for (int i = 0; i < 1200 && !crashed; i++) {
        crashed = rr_ship_step(w, &s, &c, 1.0f / 120.0f);
        lg_world_step(w);
    }
    ASSERT(crashed);
    lg_world_destroy(w);
    PASS();
}

TEST respawn_restores_flight(void) {
    rr_tune_reset();
    lg_world_t *w = make_world();
    rr_canyon_t c;
    rr_canyon_init(&c, 3u);
    rr_ship_t s = {0};
    rr_ship_spawn(w, &s, &c, 100.0f, 0.0f, RR_ROLE_RUNNER, 0, false);
    lg_entity_t ent0 = s.ent;

    /* respawn reuses the lagrange entity and restores a sane state */
    rr_ship_spawn(w, &s, &c, 900.0f, 4.0f, RR_ROLE_SEEKER, 1, false);
    ASSERT_EQ(ent0, s.ent);
    ASSERT_EQ(RR_SHIP_ALIVE, s.state);
    ASSERT_EQ(RR_ROLE_SEEKER, s.role);
    ASSERT(s.invuln > 0.0f);
    lg_vec3_t p = rr_ship_pos(w, &s);
    ASSERT_IN_RANGE(900.0f, p.z, 0.01f);
    ASSERT(p.y > rr_canyon_height(&c, p.x, p.z));
    lg_world_destroy(w);
    PASS();
}

SUITE(flight) {
    RUN_TEST(ship_cruises_forward);
    RUN_TEST(throttle_bounds_speed);
    RUN_TEST(pull_up_gains_altitude);
    RUN_TEST(bank_and_pull_turns);
    RUN_TEST(flying_into_ground_reports_crash);
    RUN_TEST(respawn_restores_flight);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(flight);
    GREATEST_MAIN_END();
}
