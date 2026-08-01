#include "rr_combat.h"

static void rr_push_event(rr_combat_t *cb, rr_event_type_t type, int a, int b) {
    if (cb->event_count < RR_MAX_EVENTS) {
        cb->events[cb->event_count++] = (rr_event_t){ type, a, b };
    }
}

/* Deterministic site placement: segment i sits near z = i * RR_SAM_SPACING,
 * alternating rim sides, jittered by the canyon seed. */
static rr_sam_site_t rr_make_site(const rr_canyon_t *canyon, int segment) {
    float z = ((float)segment + 0.5f) * RR_SAM_SPACING;
    uint32_t h = rr_hash_u32((uint32_t)segment * 0x9E3779B9u ^ canyon->seed);
    float jitter = ((float)(h & 0xFFFF) / 65535.0f - 0.5f) * 120.0f;
    z += jitter;

    float side = (segment & 1) ? 1.0f : -1.0f;
    float cx = rr_canyon_center_x(canyon, z);
    float hw = rr_canyon_half_width(canyon, z);
    float x = cx + side * (hw + canyon->wall_run + 26.0f);
    float y = rr_canyon_height(canyon, x, z);

    rr_sam_site_t s = {0};
    s.pos = lg_vec3(x, y, z);
    return s;
}

void rr_combat_init(rr_combat_t *cb, const rr_canyon_t *canyon, uint32_t seed) {
    memset(cb, 0, sizeof(*cb));
    rr_rng_seed(&cb->rng, (uint64_t)seed << 17 | 0x5AFEu);
    cb->site_base_chunk = INT32_MIN; /* force initial window fill */
    rr_combat_update_sites(cb, canyon, 0.0f);
}

void rr_combat_update_sites(rr_combat_t *cb, const rr_canyon_t *canyon, float z) {
    int center = (int)floorf(z / RR_SAM_SPACING);
    int base = center - RR_MAX_SAM_SITES / 2;
    if (base == cb->site_base_chunk) return;

    /* Rebuild only slots whose segment changed (window scroll). */
    for (int i = 0; i < RR_MAX_SAM_SITES; i++) {
        int seg = base + i;
        int old_seg = cb->site_base_chunk == INT32_MIN
                      ? INT32_MIN : cb->site_base_chunk + i;
        if (seg != old_seg) {
            cb->sites[i] = rr_make_site(canyon, seg);
        }
    }
    cb->site_base_chunk = base;
}

void rr_combat_fire_gun(rr_combat_t *cb, lg_world_t *w, rr_ship_t *ships,
                        int shooter) {
    rr_ship_t *s = &ships[shooter];
    if (s->state != RR_SHIP_ALIVE || s->gun_cooldown > 0.0f) return;

    for (int i = 0; i < RR_MAX_PROJECTILES; i++) {
        rr_projectile_t *p = &cb->projectiles[i];
        if (p->alive) continue;
        lg_quat_t rot = rr_ship_rot(w, s);
        lg_vec3_t fwd = rr_quat_fwd(rot);
        lg_vec3_t pos = lg_vec3_add(rr_ship_pos(w, s), lg_vec3_scale(fwd, 3.0f));
        *p = (rr_projectile_t){
            .alive = true,
            .pos = pos,
            .vel = lg_vec3_add(rr_ship_vel(w, s),
                               lg_vec3_scale(fwd, g_tune.gun_speed)),
            .ttl = g_tune.gun_ttl,
            .owner = shooter,
        };
        s->gun_cooldown = 1.0f / g_tune.gun_rate;
        return;
    }
}

static void rr_step_projectiles(rr_combat_t *cb, lg_world_t *w,
                                rr_ship_t *ships, int ship_count,
                                const rr_canyon_t *canyon, float dt) {
    for (int i = 0; i < RR_MAX_PROJECTILES; i++) {
        rr_projectile_t *p = &cb->projectiles[i];
        if (!p->alive) continue;

        p->pos = lg_vec3_add(p->pos, lg_vec3_scale(p->vel, dt));
        p->ttl -= dt;
        if (p->ttl <= 0.0f ||
            p->pos.y < rr_canyon_height(canyon, p->pos.x, p->pos.z)) {
            p->alive = false;
            continue;
        }

        for (int si = 0; si < ship_count; si++) {
            rr_ship_t *s = &ships[si];
            if (!s->used || s->state != RR_SHIP_ALIVE) continue;
            if (si == p->owner || s->invuln > 0.0f) continue;
            lg_vec3_t sp = rr_ship_pos(w, s);
            if (lg_vec3_dist_sq(p->pos, sp) <=
                g_tune.gun_hit_radius * g_tune.gun_hit_radius) {
                p->alive = false;
                rr_push_event(cb, RR_EV_SHIP_SHOT, si, p->owner);
                break;
            }
        }
    }
}

static void rr_step_sites(rr_combat_t *cb, lg_world_t *w, rr_ship_t *ships,
                          int ship_count, float dt) {
    for (int i = 0; i < RR_MAX_SAM_SITES; i++) {
        rr_sam_site_t *site = &cb->sites[i];
        if (site->cooldown > 0.0f) site->cooldown -= dt;

        for (int si = 0; si < ship_count; si++) {
            rr_ship_t *s = &ships[si];
            float *lock = &site->lock[si];
            if (!s->used || s->state != RR_SHIP_ALIVE || s->invuln > 0.0f) {
                *lock = 0.0f;
                continue;
            }

            lg_vec3_t sp = rr_ship_pos(w, s);
            float dx = sp.x - site->pos.x, dz = sp.z - site->pos.z;
            bool in_range = dx * dx + dz * dz <=
                            g_tune.sam_range * g_tune.sam_range;
            bool exposed = s->exposure > 0.0f;

            if (in_range && exposed) {
                *lock += dt / g_tune.sam_lock_time;
                if (*lock >= 1.0f && site->cooldown <= 0.0f) {
                    /* launch */
                    for (int mi = 0; mi < RR_MAX_MISSILES; mi++) {
                        rr_missile_t *m = &cb->missiles[mi];
                        if (m->alive) continue;
                        lg_vec3_t to = lg_vec3_norm(lg_vec3_sub(sp, site->pos));
                        *m = (rr_missile_t){
                            .alive = true,
                            .pos = lg_vec3_add(site->pos, lg_vec3(0, 3.0f, 0)),
                            .vel = lg_vec3_scale(to, g_tune.sam_missile_speed * 0.5f),
                            .ttl = g_tune.sam_missile_ttl,
                            .target = si,
                            .site = i,
                            .memory = g_tune.sam_memory,
                            .tracking = true,
                        };
                        site->cooldown = g_tune.sam_cooldown;
                        *lock = 0.35f; /* re-lock is faster than cold lock */
                        rr_push_event(cb, RR_EV_SAM_LAUNCH, si, i);
                        break;
                    }
                }
            } else {
                *lock -= dt * g_tune.sam_unlock_rate / g_tune.sam_lock_time;
            }
            *lock = rr_clampf(*lock, 0.0f, 1.0f);

            if (*lock > s->sam_warn) s->sam_warn = *lock;
        }
    }
}

static void rr_step_missiles(rr_combat_t *cb, lg_world_t *w, rr_ship_t *ships,
                             int ship_count, const rr_canyon_t *canyon,
                             float dt) {
    (void)ship_count;
    for (int i = 0; i < RR_MAX_MISSILES; i++) {
        rr_missile_t *m = &cb->missiles[i];
        if (!m->alive) continue;

        rr_ship_t *t = &ships[m->target];
        bool target_ok = t->used && t->state == RR_SHIP_ALIVE;

        if (target_ok && t->exposure <= 0.0f) {
            /* target dove below the rim: radar memory drains */
            m->memory -= dt;
            if (m->memory <= 0.0f) m->tracking = false;
        } else if (target_ok) {
            m->memory = g_tune.sam_memory;
        } else {
            m->tracking = false;
        }

        if (m->tracking && target_ok) {
            /* proportional navigation (simplified): steer velocity toward an
             * intercept point led by target velocity. */
            lg_vec3_t tp = rr_ship_pos(w, t);
            lg_vec3_t tv = rr_ship_vel(w, t);
            float dist = lg_vec3_dist(m->pos, tp);
            float lead = dist / fmaxf(g_tune.sam_missile_speed, 1.0f);
            lg_vec3_t aim = lg_vec3_add(tp, lg_vec3_scale(tv, lead * 0.8f));
            lg_vec3_t want = lg_vec3_norm(lg_vec3_sub(aim, m->pos));
            lg_vec3_t cur = lg_vec3_norm(m->vel);
            lg_vec3_t dir = lg_vec3_norm(
                lg_vec3_add(cur, lg_vec3_scale(
                    lg_vec3_sub(want, cur), g_tune.sam_missile_turn * dt)));
            float speed = fminf(lg_vec3_len(m->vel) + 120.0f * dt,
                                g_tune.sam_missile_speed);
            m->vel = lg_vec3_scale(dir, speed);
        }

        m->pos = lg_vec3_add(m->pos, lg_vec3_scale(m->vel, dt));
        m->ttl -= dt;

        if (m->ttl <= 0.0f ||
            m->pos.y < rr_canyon_height(canyon, m->pos.x, m->pos.z)) {
            m->alive = false;
            continue;
        }

        if (target_ok && t->invuln <= 0.0f) {
            lg_vec3_t tp = rr_ship_pos(w, t);
            if (lg_vec3_dist_sq(m->pos, tp) <=
                g_tune.sam_fuse_radius * g_tune.sam_fuse_radius) {
                m->alive = false;
                rr_push_event(cb, RR_EV_SHIP_SAMMED, m->target, m->site);
            }
        }
    }
}

void rr_combat_step(rr_combat_t *cb, lg_world_t *w, rr_ship_t *ships,
                    int ship_count, const rr_canyon_t *canyon, float dt) {
    /* sam_warn is recomputed every step from live locks */
    for (int si = 0; si < ship_count; si++) ships[si].sam_warn = 0.0f;

    rr_step_projectiles(cb, w, ships, ship_count, canyon, dt);
    rr_step_sites(cb, w, ships, ship_count, dt);
    rr_step_missiles(cb, w, ships, ship_count, canyon, dt);
}

int rr_combat_drain_events(rr_combat_t *cb, rr_event_t *out, int max) {
    int n = cb->event_count < max ? cb->event_count : max;
    memcpy(out, cb->events, (size_t)n * sizeof(rr_event_t));
    cb->event_count = 0;
    return n;
}

int rr_combat_active_sites(const rr_combat_t *cb, const rr_sam_site_t **out) {
    *out = cb->sites;
    return RR_MAX_SAM_SITES;
}
