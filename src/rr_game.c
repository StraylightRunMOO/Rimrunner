#include "rr_game.h"

#include <stdio.h>

void rr_game_push_msg(rr_game_t *g, const char *text) {
    /* shift up, newest last */
    memmove(&g->messages[0], &g->messages[1],
            sizeof(rr_msg_t) * (RR_MSG_MAX - 1));
    rr_msg_t *m = &g->messages[RR_MSG_MAX - 1];
    snprintf(m->text, RR_MSG_LEN, "%s", text);
    m->ttl = 5.0f;
}

void rr_game_init(rr_game_t *g, uint32_t seed) {
    memset(g, 0, sizeof(*g));
    rr_tune_reset();
    g->seed = seed;
    g->player_slot = -1;
    g->winner = -1;
    g->chase_a = g->chase_b = -1;

    rr_canyon_init(&g->canyon, seed);

    lg_world_config_t cfg = {
        .gravity = { 0.0f, 0.0f, 0.0f },   /* flight model handles sag  */
        .time_step = RR_FIXED_DT,
        .enable_sleeping = false,
        .enable_collision = false,         /* game-specific collision   */
        .max_entities = 256,
        .max_bodies = 256,
        .max_colliders = 8,
    };
    g->world = lg_world_create(&cfg);

    rr_combat_init(&g->combat, &g->canyon, seed);
    g->mode = RR_MODE_MENU;
}

void rr_game_shutdown(rr_game_t *g) {
    if (g->world) {
        lg_world_destroy(g->world);
        g->world = NULL;
    }
}

static void rr_clear_ships(rr_game_t *g) {
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        if (g->ships[i].used) {
            lg_entity_destroy(g->world, g->ships[i].ent);
        }
    }
    memset(g->ships, 0, sizeof(g->ships));
    memset(g->score, 0, sizeof(g->score));
}

void rr_game_to_menu(rr_game_t *g) {
    rr_clear_ships(g);
    g->mode = RR_MODE_MENU;
    g->paused = false;
}

void rr_game_start_chase(rr_game_t *g, bool with_player) {
    rr_clear_ships(g);
    rr_combat_init(&g->combat, &g->canyon, g->seed);
    g->mode = RR_MODE_CHASE;
    g->time = 0.0f;
    g->winner = -1;
    g->paused = false;

    /* slot 0: runner, slot 1: seeker starting behind */
    rr_ship_spawn(g->world, &g->ships[0], &g->canyon, 60.0f, 0.0f,
                  RR_ROLE_RUNNER, 0, with_player);
    rr_ship_spawn(g->world, &g->ships[1], &g->canyon, -40.0f, 8.0f,
                  RR_ROLE_SEEKER, 1, false);
    g->player_slot = with_player ? 0 : -1;
    g->chase_a = 0;
    g->chase_b = 1;
    rr_game_push_msg(g, with_player
        ? "You are the RUNNER. Survive. Stay under the rim."
        : "Attract mode: bot vs bot.");
}

void rr_game_start_waves(rr_game_t *g) {
    rr_clear_ships(g);
    rr_combat_init(&g->combat, &g->canyon, g->seed);
    g->mode = RR_MODE_WAVES;
    g->time = 0.0f;
    g->winner = -1;
    g->paused = false;
    g->wave = 0;
    g->wave_alive = 0;
    g->wave_break = 2.5f;
    g->lives = 3;
    g->wave_score = 0;

    rr_ship_spawn(g->world, &g->ships[0], &g->canyon, 40.0f, 0.0f,
                  RR_ROLE_NONE, 0, true);
    g->player_slot = 0;
    rr_game_push_msg(g, "WAVE ASSAULT — clear the canyon.");
}

/* ---------------------------------------------------------------- helpers */

static int rr_other_duelist(const rr_game_t *g, int slot) {
    return slot == g->chase_a ? g->chase_b : g->chase_a;
}

static void rr_swap_roles(rr_game_t *g) {
    rr_ship_t *a = &g->ships[g->chase_a];
    rr_ship_t *b = &g->ships[g->chase_b];
    rr_role_t ra = a->role;
    a->role = b->role;
    b->role = ra;
    a->runner_timer = 0.0f;
    b->runner_timer = 0.0f;
    rr_game_push_msg(g, "ROLES SWITCHED");
}

static void rr_kill_ship(rr_game_t *g, int slot, rr_death_t cause) {
    rr_ship_t *s = &g->ships[slot];
    if (s->state != RR_SHIP_ALIVE) return;
    s->state = RR_SHIP_EXPLODING;
    s->state_timer = 0.9f;
    s->last_death = cause;
}

static void rr_respawn_chase_ship(rr_game_t *g, int slot) {
    rr_ship_t *s = &g->ships[slot];
    int other = rr_other_duelist(g, slot);
    float z;
    float lateral = 0.0f;
    if (other >= 0 && g->ships[other].used &&
        g->ships[other].state == RR_SHIP_ALIVE) {
        lg_vec3_t op = rr_ship_pos(g->world, &g->ships[other]);
        /* Runner respawns ahead of the seeker; seeker behind the runner.
         * Close enough that the hunt is back on within seconds. */
        z = op.z + (s->role == RR_ROLE_RUNNER ? 180.0f : -180.0f);
    } else {
        z = 60.0f;
    }
    rr_ship_spawn(g->world, s, &g->canyon, z, lateral, s->role, s->team,
                  s->is_player);
}

/* ------------------------------------------------------------- chase mode */

static void rr_chase_handle_events(rr_game_t *g) {
    rr_event_t evs[RR_MAX_EVENTS];
    int n = rr_combat_drain_events(&g->combat, evs, RR_MAX_EVENTS);
    char buf[RR_MSG_LEN];

    for (int i = 0; i < n; i++) {
        rr_event_t *e = &evs[i];
        switch (e->type) {
        case RR_EV_SHIP_SHOT: {
            int victim = e->a, shooter = e->b;
            rr_kill_ship(g, victim, RR_DEATH_GUN);
            bool victim_was_runner = g->ships[victim].role == RR_ROLE_RUNNER;
            if (victim_was_runner) {
                g->score[shooter] += g_tune.score_kill;
                snprintf(buf, sizeof buf, "SPLASH! Seeker +%d", g_tune.score_kill);
                rr_game_push_msg(g, buf);
                rr_swap_roles(g);
            } else {
                /* runner shot the seeker (head-on luck) */
                g->score[shooter] += g_tune.score_seeker_down;
                snprintf(buf, sizeof buf, "Runner bites back +%d",
                         g_tune.score_seeker_down);
                rr_game_push_msg(g, buf);
            }
            break;
        }
        case RR_EV_SHIP_SAMMED: {
            int victim = e->a;
            rr_kill_ship(g, victim, RR_DEATH_SAM);
            int other = rr_other_duelist(g, victim);
            if (g->ships[victim].role == RR_ROLE_RUNNER) {
                g->score[other] += g_tune.score_forced;
                snprintf(buf, sizeof buf, "Runner ate a SAM — seeker +%d",
                         g_tune.score_forced);
                rr_game_push_msg(g, buf);
                rr_swap_roles(g);
            } else {
                g->score[other] += g_tune.score_seeker_down;
                snprintf(buf, sizeof buf, "Seeker got SAMmed — runner +%d",
                         g_tune.score_seeker_down);
                rr_game_push_msg(g, buf);
            }
            break;
        }
        case RR_EV_SAM_LAUNCH:
            if (g->player_slot >= 0 && e->a == g->player_slot) {
                rr_game_push_msg(g, "SAM LAUNCH — GET DOWN!");
            }
            break;
        default: break;
        }
    }
}

static void rr_chase_handle_crash(rr_game_t *g, int slot) {
    char buf[RR_MSG_LEN];
    rr_kill_ship(g, slot, RR_DEATH_TERRAIN);
    int other = rr_other_duelist(g, slot);
    if (g->ships[slot].role == RR_ROLE_RUNNER) {
        g->score[other] += g_tune.score_forced;
        snprintf(buf, sizeof buf, "Runner into the rocks — seeker +%d",
                 g_tune.score_forced);
        rr_game_push_msg(g, buf);
        rr_swap_roles(g);
    } else {
        g->score[other] += g_tune.score_seeker_down;
        snprintf(buf, sizeof buf, "Seeker cratered — runner +%d",
                 g_tune.score_seeker_down);
        rr_game_push_msg(g, buf);
    }
}

static void rr_step_chase(rr_game_t *g, const rr_input_t *player_input) {
    const float dt = RR_FIXED_DT;

    /* pilots */
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        rr_ship_t *s = &g->ships[i];
        if (!s->used) continue;
        if (s->is_player && player_input) {
            s->input = *player_input;
        } else if (s->state == RR_SHIP_ALIVE) {
            rr_bot_think(g->world, g->ships, i, rr_other_duelist(g, i),
                         &g->canyon, dt);
        }
    }

    /* flight + crash detection */
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        rr_ship_t *s = &g->ships[i];
        if (!s->used) continue;
        if (s->state == RR_SHIP_ALIVE) {
            if (s->input.fire) {
                rr_combat_fire_gun(&g->combat, g->world, g->ships, i);
            }
            if (rr_ship_step(g->world, s, &g->canyon, dt)) {
                rr_chase_handle_crash(g, i);
            }
            /* runner survival bonus */
            if (s->role == RR_ROLE_RUNNER && s->state == RR_SHIP_ALIVE) {
                s->runner_timer += dt;
                if (s->runner_timer >= g_tune.survive_time) {
                    s->runner_timer = 0.0f;
                    g->score[i] += g_tune.score_survive;
                    char buf[RR_MSG_LEN];
                    snprintf(buf, sizeof buf, "Runner shook the tail +%d",
                             g_tune.score_survive);
                    rr_game_push_msg(g, buf);
                }
            }
        } else if (s->state == RR_SHIP_EXPLODING) {
            s->state_timer -= dt;
            if (s->state_timer <= 0.0f) {
                s->state = RR_SHIP_RESPAWNING;
                s->state_timer = g_tune.respawn_delay;
            }
        } else if (s->state == RR_SHIP_RESPAWNING) {
            s->state_timer -= dt;
            if (s->state_timer <= 0.0f) {
                rr_respawn_chase_ship(g, i);
            }
        }
    }

    lg_world_step(g->world);
    rr_combat_step(&g->combat, g->world, g->ships, RR_MAX_SHIPS, &g->canyon, dt);
    rr_chase_handle_events(g);

    /* follow the action for SAM site streaming */
    int cam = rr_game_camera_ship(g);
    if (cam >= 0) {
        rr_combat_update_sites(&g->combat, &g->canyon,
                               rr_ship_pos(g->world, &g->ships[cam]).z);
    }

    /* win check */
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        if (g->ships[i].used && g->score[i] >= g_tune.score_win) {
            g->winner = i;
            g->mode = RR_MODE_RESULTS;
            break;
        }
    }
}

/* -------------------------------------------------------------- wave mode */

static int rr_find_free_slot(rr_game_t *g) {
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        if (!g->ships[i].used) return i;
    }
    return -1;
}

static void rr_spawn_wave(rr_game_t *g) {
    g->wave++;
    int count = 2 + g->wave;
    if (count > RR_MAX_SHIPS - 1) count = RR_MAX_SHIPS - 1;

    lg_vec3_t pp = g->player_slot >= 0
        ? rr_ship_pos(g->world, &g->ships[g->player_slot])
        : lg_vec3(0, 20, 0);

    rr_rng_t rng;
    rr_rng_seed(&rng, (uint64_t)g->seed * 977u + (uint64_t)g->wave);

    int spawned = 0;
    for (int k = 0; k < count; k++) {
        int slot = rr_find_free_slot(g);
        if (slot < 0) break;
        float z = pp.z + 380.0f + rr_rng_range(&rng, 0.0f, 240.0f);
        float lat = rr_rng_range(&rng, -0.6f, 0.6f) *
                    rr_canyon_half_width(&g->canyon, z);
        rr_ship_spawn(g->world, &g->ships[slot], &g->canyon, z, lat,
                      RR_ROLE_WAVE_ENEMY, 2 + (slot % 3), false);
        g->ships[slot].bot_seed = rr_rng_next(&rng);
        /* enemies toughen slightly with waves via speed, not hp, for now */
        spawned++;
    }
    g->wave_alive = spawned;

    char buf[RR_MSG_LEN];
    snprintf(buf, sizeof buf, "WAVE %d — %d bandits", g->wave, spawned);
    rr_game_push_msg(g, buf);
}

static void rr_step_waves(rr_game_t *g, const rr_input_t *player_input) {
    const float dt = RR_FIXED_DT;
    int player = g->player_slot;

    if (g->wave_alive == 0) {
        g->wave_break -= dt;
        if (g->wave_break <= 0.0f) {
            rr_spawn_wave(g);
            g->wave_break = 3.0f;
        }
    }

    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        rr_ship_t *s = &g->ships[i];
        if (!s->used) continue;
        if (s->is_player && player_input) {
            s->input = *player_input;
        } else if (s->state == RR_SHIP_ALIVE) {
            rr_bot_think(g->world, g->ships, i, player, &g->canyon, dt);
        }
    }

    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        rr_ship_t *s = &g->ships[i];
        if (!s->used) continue;
        if (s->state == RR_SHIP_ALIVE) {
            if (s->input.fire) {
                rr_combat_fire_gun(&g->combat, g->world, g->ships, i);
            }
            if (rr_ship_step(g->world, s, &g->canyon, dt)) {
                rr_kill_ship(g, i, RR_DEATH_TERRAIN);
                if (i != player) {
                    g->wave_score += 5 * g->wave; /* half credit for crashes */
                }
            }
        } else if (s->state == RR_SHIP_EXPLODING) {
            s->state_timer -= dt;
            if (s->state_timer <= 0.0f) {
                if (i == player) {
                    s->state = RR_SHIP_RESPAWNING;
                    s->state_timer = g_tune.respawn_delay;
                } else {
                    /* enemy gone for good */
                    lg_entity_destroy(g->world, s->ent);
                    memset(s, 0, sizeof(*s));
                    g->wave_alive--;
                }
            }
        } else if (s->state == RR_SHIP_RESPAWNING && i == player) {
            s->state_timer -= dt;
            if (s->state_timer <= 0.0f) {
                if (g->lives > 0) {
                    lg_vec3_t old = rr_ship_pos(g->world, s);
                    rr_ship_spawn(g->world, s, &g->canyon, old.z - 120.0f,
                                  0.0f, RR_ROLE_NONE, 0, true);
                } else {
                    g->winner = -1;
                    g->mode = RR_MODE_RESULTS;
                }
            }
        }
    }

    lg_world_step(g->world);
    rr_combat_step(&g->combat, g->world, g->ships, RR_MAX_SHIPS, &g->canyon, dt);

    /* events: score kills, count player deaths */
    rr_event_t evs[RR_MAX_EVENTS];
    int n = rr_combat_drain_events(&g->combat, evs, RR_MAX_EVENTS);
    for (int i = 0; i < n; i++) {
        rr_event_t *e = &evs[i];
        if (e->type == RR_EV_SHIP_SHOT || e->type == RR_EV_SHIP_SAMMED) {
            int victim = e->a;
            rr_kill_ship(g, victim,
                         e->type == RR_EV_SHIP_SHOT ? RR_DEATH_GUN
                                                    : RR_DEATH_SAM);
            if (victim == player) {
                g->lives--;
                char buf[RR_MSG_LEN];
                snprintf(buf, sizeof buf, "SHIP LOST — %d %s left", g->lives,
                         g->lives == 1 ? "life" : "lives");
                rr_game_push_msg(g, buf);
            } else if (e->type == RR_EV_SHIP_SHOT && e->b == player) {
                g->wave_score += 10 * g->wave;
            }
        } else if (e->type == RR_EV_SAM_LAUNCH && e->a == player) {
            rr_game_push_msg(g, "SAM LAUNCH — GET DOWN!");
        }
    }

    if (player >= 0 && g->ships[player].used) {
        rr_combat_update_sites(&g->combat, &g->canyon,
                               rr_ship_pos(g->world, &g->ships[player]).z);
    }
}

/* ------------------------------------------------------------------ public */

void rr_game_step(rr_game_t *g, const rr_input_t *player_input) {
    if (g->paused) return;

    for (int i = 0; i < RR_MSG_MAX; i++) {
        if (g->messages[i].ttl > 0.0f) g->messages[i].ttl -= RR_FIXED_DT;
    }

    switch (g->mode) {
    case RR_MODE_CHASE:  g->time += RR_FIXED_DT; rr_step_chase(g, player_input); break;
    case RR_MODE_WAVES:  g->time += RR_FIXED_DT; rr_step_waves(g, player_input); break;
    default: break;
    }
}

int rr_game_camera_ship(const rr_game_t *g) {
    if (g->player_slot >= 0 && g->ships[g->player_slot].used) {
        return g->player_slot;
    }
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        if (g->ships[i].used && g->ships[i].state == RR_SHIP_ALIVE) return i;
    }
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        if (g->ships[i].used) return i;
    }
    return -1;
}
