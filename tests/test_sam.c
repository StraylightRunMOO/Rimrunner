/* SAM sites: the lock/launch state machine and missile behavior.
 * The Top Gun rule under test: above the rim you get locked and shot;
 * dive back below and locks decay, missiles go stupid. */

#include "greatest.h"
#include "rr_combat.h"

typedef struct {
    lg_world_t *w;
    rr_canyon_t canyon;
    rr_combat_t cb;
    rr_ship_t ships[RR_MAX_SHIPS];
} fixture_t;

static fixture_t F;

static void fx_setup(void *unused) {
    (void)unused;
    rr_tune_reset();
    lg_world_config_t cfg = {
        .gravity = { 0, 0, 0 },
        .time_step = 1.0f / 120.0f,
        .enable_sleeping = false,
        .enable_collision = false,
        .max_entities = 64,
        .max_bodies = 64,
        .max_colliders = 4,
    };
    F.w = lg_world_create(&cfg);
    rr_canyon_init(&F.canyon, 8u);
    rr_combat_init(&F.cb, &F.canyon, 8u);
    memset(F.ships, 0, sizeof(F.ships));
}

static void fx_teardown(void *unused) {
    (void)unused;
    lg_world_destroy(F.w);
    F.w = NULL;
}

/* Park a ship at a fixed position each step (position pinned, no flight). */
static void pin_ship(int slot, lg_vec3_t pos, bool exposed_flag) {
    rr_ship_t *s = &F.ships[slot];
    if (!s->used) {
        rr_ship_spawn(F.w, s, &F.canyon, pos.z, 0.0f, RR_ROLE_RUNNER, slot,
                      false);
        s->invuln = 0.0f;
    }
    lg_set_position(F.w, s->ent, pos);
    lg_set_velocity(F.w, s->ent, lg_vec3(0, 0, 0));
    s->exposure = exposed_flag ? 5.0f : -5.0f;
    s->invuln = 0.0f;
}

/* Nearest site to a z coordinate (they alternate rim sides). */
static const rr_sam_site_t *nearest_site(float z, int *out_idx) {
    const rr_sam_site_t *sites;
    int n = rr_combat_active_sites(&F.cb, &sites);
    const rr_sam_site_t *best = NULL;
    float bd = 1e30f;
    for (int i = 0; i < n; i++) {
        float d = fabsf(sites[i].pos.z - z);
        if (d < bd) { bd = d; best = &sites[i]; if (out_idx) *out_idx = i; }
    }
    return best;
}

TEST exposed_ship_gets_locked_then_launched_at(void) {
    int site_idx = -1;
    const rr_sam_site_t *site = nearest_site(400.0f, &site_idx);
    ASSERT(site != NULL);

    lg_vec3_t pos = lg_vec3(site->pos.x, site->pos.y + 60.0f, site->pos.z);
    pin_ship(0, pos, true);

    /* run just under the lock time: no launch yet */
    int steps_almost = (int)(g_tune.sam_lock_time * 120.0f) - 12;
    for (int i = 0; i < steps_almost; i++) {
        pin_ship(0, pos, true);
        rr_combat_step(&F.cb, F.w, F.ships, RR_MAX_SHIPS, &F.canyon,
                       1.0f / 120.0f);
    }
    rr_event_t evs[RR_MAX_EVENTS];
    int n = rr_combat_drain_events(&F.cb, evs, RR_MAX_EVENTS);
    for (int i = 0; i < n; i++) {
        ASSERT(evs[i].type != RR_EV_SAM_LAUNCH);
    }
    ASSERT(F.ships[0].sam_warn > 0.5f);   /* HUD warning is live */

    /* push past lock: launch must occur */
    bool launched = false;
    for (int i = 0; i < 60 && !launched; i++) {
        pin_ship(0, pos, true);
        rr_combat_step(&F.cb, F.w, F.ships, RR_MAX_SHIPS, &F.canyon,
                       1.0f / 120.0f);
        n = rr_combat_drain_events(&F.cb, evs, RR_MAX_EVENTS);
        for (int k = 0; k < n; k++) {
            if (evs[k].type == RR_EV_SAM_LAUNCH && evs[k].a == 0) {
                launched = true;
            }
        }
    }
    ASSERT(launched);
    PASS();
}

TEST hiding_below_rim_decays_lock(void) {
    int site_idx = -1;
    const rr_sam_site_t *site = nearest_site(400.0f, &site_idx);
    ASSERT(site != NULL);
    lg_vec3_t pos = lg_vec3(site->pos.x, site->pos.y + 60.0f, site->pos.z);

    /* build most of a lock */
    int steps = (int)(g_tune.sam_lock_time * 120.0f * 0.7f);
    for (int i = 0; i < steps; i++) {
        pin_ship(0, pos, true);
        rr_combat_step(&F.cb, F.w, F.ships, RR_MAX_SHIPS, &F.canyon,
                       1.0f / 120.0f);
    }
    float peak = F.ships[0].sam_warn;
    ASSERT(peak > 0.4f);

    /* dive below the rim: lock must drain without ever launching */
    for (int i = 0; i < 240; i++) {
        pin_ship(0, pos, false);
        rr_combat_step(&F.cb, F.w, F.ships, RR_MAX_SHIPS, &F.canyon,
                       1.0f / 120.0f);
    }
    ASSERT(F.ships[0].sam_warn < 0.05f);
    rr_event_t evs[RR_MAX_EVENTS];
    int n = rr_combat_drain_events(&F.cb, evs, RR_MAX_EVENTS);
    for (int i = 0; i < n; i++) {
        ASSERT(evs[i].type != RR_EV_SAM_LAUNCH);
    }
    PASS();
}

TEST out_of_range_ship_is_ignored(void) {
    int site_idx = -1;
    const rr_sam_site_t *site = nearest_site(400.0f, &site_idx);
    ASSERT(site != NULL);
    /* exposed but far beyond sam_range horizontally */
    lg_vec3_t pos = lg_vec3(site->pos.x + g_tune.sam_range * 3.0f,
                            site->pos.y + 80.0f, site->pos.z);
    for (int i = 0; i < 600; i++) {
        pin_ship(0, pos, true);
        rr_combat_step(&F.cb, F.w, F.ships, RR_MAX_SHIPS, &F.canyon,
                       1.0f / 120.0f);
    }
    /* no site within range should have built any lock on slot 0 */
    const rr_sam_site_t *sites;
    int n = rr_combat_active_sites(&F.cb, &sites);
    for (int i = 0; i < n; i++) {
        float dx = pos.x - sites[i].pos.x, dz = pos.z - sites[i].pos.z;
        if (dx * dx + dz * dz > g_tune.sam_range * g_tune.sam_range) {
            ASSERT(sites[i].lock[0] <= 0.001f);
        }
    }
    PASS();
}

TEST missile_chases_and_kills_exposed_ship(void) {
    int site_idx = -1;
    const rr_sam_site_t *site = nearest_site(400.0f, &site_idx);
    ASSERT(site != NULL);
    lg_vec3_t pos = lg_vec3(site->pos.x, site->pos.y + 60.0f, site->pos.z);

    bool killed = false;
    for (int i = 0; i < 120 * 20 && !killed; i++) {
        pin_ship(0, pos, true);
        rr_combat_step(&F.cb, F.w, F.ships, RR_MAX_SHIPS, &F.canyon,
                       1.0f / 120.0f);
        rr_event_t evs[RR_MAX_EVENTS];
        int n = rr_combat_drain_events(&F.cb, evs, RR_MAX_EVENTS);
        for (int k = 0; k < n; k++) {
            if (evs[k].type == RR_EV_SHIP_SAMMED && evs[k].a == 0) {
                killed = true;
            }
        }
    }
    ASSERT(killed);   /* a stationary exposed target must die */
    PASS();
}

TEST sam_sites_sit_on_the_plateau(void) {
    const rr_sam_site_t *sites;
    int n = rr_combat_active_sites(&F.cb, &sites);
    int checked = 0;
    for (int i = 0; i < n; i++) {
        if (sites[i].pos.z < 0.0f) continue; /* window includes behind-start */
        float rim = rr_canyon_rim_y(&F.canyon, sites[i].pos.z);
        /* sites live at plateau height, near-ish the rim altitude */
        ASSERT_IN_RANGE(rim, sites[i].pos.y, 18.0f);
        checked++;
    }
    ASSERT(checked > 8);
    PASS();
}

SUITE(sam) {
    GREATEST_SET_SETUP_CB(fx_setup, NULL);
    GREATEST_SET_TEARDOWN_CB(fx_teardown, NULL);
    RUN_TEST(exposed_ship_gets_locked_then_launched_at);
    RUN_TEST(hiding_below_rim_decays_lock);
    RUN_TEST(out_of_range_ship_is_ignored);
    RUN_TEST(missile_chases_and_kills_exposed_ship);
    RUN_TEST(sam_sites_sit_on_the_plateau);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(sam);
    GREATEST_MAIN_END();
}
