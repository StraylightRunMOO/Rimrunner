#include "rr_bots.h"

void rr_bot_steer_toward(lg_quat_t rot, lg_vec3_t desired_dir,
                         rr_input_t *out) {
    lg_vec3_t fwd = rr_quat_fwd(rot);
    lg_vec3_t right = rr_quat_right(rot);
    lg_vec3_t up = rr_quat_up(rot);

    lg_vec3_t want = lg_vec3_norm(desired_dir);

    /* Error decomposed into body axes. */
    float e_right = lg_vec3_dot(want, right);
    float e_up    = lg_vec3_dot(want, up);
    float e_fwd   = lg_vec3_dot(want, fwd);

    /* Behind us? Commit to a hard turn. */
    if (e_fwd < 0.0f) {
        e_right = rr_signf(e_right) * 1.0f;
    }

    /* Bank toward the lateral error, pull pitch toward the vertical error.
     * When wings are banked, "up" error partly becomes pitch demand. */
    out->roll  = rr_clampf(e_right * 2.4f, -1.0f, 1.0f);
    out->pitch = rr_clampf(e_up * 2.2f, -1.0f, 1.0f);
    out->yaw   = rr_clampf(e_right * 0.5f, -1.0f, 1.0f);
}

/* Probe terrain along the flight path; returns a climb urgency 0..1. */
static float rr_bot_terrain_urgency(lg_world_t *w, rr_ship_t *s,
                                    const rr_canyon_t *canyon,
                                    lg_vec3_t *out_avoid_dir) {
    lg_vec3_t pos = rr_ship_pos(w, s);
    lg_vec3_t vel = rr_ship_vel(w, s);
    float speed = fmaxf(lg_vec3_len(vel), 1.0f);
    lg_vec3_t dir = lg_vec3_scale(vel, 1.0f / speed);

    float urgency = 0.0f;
    lg_vec3_t avoid = lg_vec3_zero();

    const float horizons[2] = { 0.6f, 1.4f }; /* seconds ahead */
    for (int i = 0; i < 2; i++) {
        lg_vec3_t probe = lg_vec3_add(pos, lg_vec3_scale(dir, speed * horizons[i]));
        float ground = rr_canyon_height(canyon, probe.x, probe.z);
        float clearance = probe.y - ground;
        float need = 6.0f + speed * 0.06f;
        if (clearance < need) {
            float u = rr_clampf(1.0f - clearance / need, 0.0f, 1.0f);
            if (u > urgency) urgency = u;
            /* Steering back toward the canyon center is the primary escape —
             * climbing is a last resort (over the rim means SAMs). */
            float cx = rr_canyon_center_x(canyon, probe.z);
            float lateral = rr_clampf((cx - probe.x) * 0.06f, -1.6f, 1.6f);
            float climb = 0.30f + 0.9f * u * u; /* only dominant when dire */
            avoid = lg_vec3_norm(lg_vec3(lateral, climb, 0.45f));
        }
    }
    *out_avoid_dir = avoid;
    return urgency;
}

static void rr_bot_chase_common(lg_world_t *w, rr_ship_t *s,
                                const rr_canyon_t *canyon,
                                lg_vec3_t desired, float throttle, float dt) {
    lg_vec3_t avoid_dir;
    float urgency = rr_bot_terrain_urgency(w, s, canyon, &avoid_dir);
    if (urgency > 0.15f) {
        desired = lg_vec3_norm(lg_vec3_lerp(desired, avoid_dir, urgency));
    }

    /* Stay under the rim: the closer to the ceiling, the harder the push
     * down — only a truly dire terrain conflict overrides it. */
    lg_vec3_t pos = rr_ship_pos(w, s);
    float ceiling = rr_canyon_rim_y(canyon, pos.z) - g_tune.rim_margin - 6.0f;
    if (pos.y > ceiling - 8.0f && urgency < 0.85f) {
        float over = rr_clampf((pos.y - (ceiling - 8.0f)) / 12.0f, 0.0f, 1.0f);
        desired.y = fminf(desired.y, -0.15f - 0.5f * over);
        desired = lg_vec3_norm(desired);
    }

    rr_bot_steer_toward(rr_ship_rot(w, s), desired, &s->input);
    s->input.throttle = throttle;
    (void)dt;
}

static void rr_bot_runner(lg_world_t *w, rr_ship_t *ships, int self, int enemy,
                          const rr_canyon_t *canyon, float dt) {
    rr_ship_t *s = &ships[self];
    lg_vec3_t pos = rr_ship_pos(w, s);

    /* Course: down-canyon, weaving around the centerline, hugging low. */
    s->bot_phase += dt * 0.55f;
    float z_ahead = pos.z + 90.0f;
    float cx = rr_canyon_center_x(canyon, z_ahead);
    float hw = rr_canyon_half_width(canyon, z_ahead);
    float weave = sinf(s->bot_phase) * hw * 0.45f;

    float floor_ahead = rr_canyon_floor_y(canyon, z_ahead);
    float alt_target = floor_ahead + 14.0f;

    /* Pressure response: seeker close behind -> weave harder, go faster. */
    float threat = 0.0f;
    if (enemy >= 0 && ships[enemy].used && ships[enemy].state == RR_SHIP_ALIVE) {
        float d = lg_vec3_dist(pos, rr_ship_pos(w, &ships[enemy]));
        threat = rr_clampf(1.0f - d / 400.0f, 0.0f, 1.0f);
    }
    weave *= 1.0f + threat * 0.9f;
    /* never weave into the wall band, no matter the panic */
    float weave_cap = hw * 0.62f;
    weave = rr_clampf(weave, -weave_cap, weave_cap);
    alt_target += sinf(s->bot_phase * 1.7f) * (4.0f + threat * 7.0f);

    lg_vec3_t aim = lg_vec3(cx + weave, alt_target, z_ahead);
    lg_vec3_t desired = lg_vec3_norm(lg_vec3_sub(aim, pos));

    rr_bot_chase_common(w, s, canyon, desired, 0.75f + threat * 0.25f, dt);
    /* Panic boost only when the seeker is right on the tail — leaving a
     * window where a committed seeker is simply faster. The runner's real
     * defenses are the weave, the walls, and baiting SAM exposure. */
    s->input.boost = threat > 0.88f;
    s->input.fire = false;
}

static void rr_bot_seeker(lg_world_t *w, rr_ship_t *ships, int self, int prey,
                          const rr_canyon_t *canyon, float dt) {
    rr_ship_t *s = &ships[self];
    lg_vec3_t pos = rr_ship_pos(w, s);

    if (prey < 0 || !ships[prey].used || ships[prey].state != RR_SHIP_ALIVE) {
        /* No prey: cruise the canyon like a runner without weave. */
        float z_ahead = pos.z + 100.0f;
        lg_vec3_t aim = lg_vec3(rr_canyon_center_x(canyon, z_ahead),
                                rr_canyon_floor_y(canyon, z_ahead) + 18.0f,
                                z_ahead);
        rr_bot_chase_common(w, s, canyon,
                            lg_vec3_norm(lg_vec3_sub(aim, pos)), 0.7f, dt);
        s->input.fire = false;
        return;
    }

    lg_vec3_t tp = rr_ship_pos(w, &ships[prey]);
    lg_vec3_t tv = rr_ship_vel(w, &ships[prey]);
    float dist = lg_vec3_dist(pos, tp);

    /* Lead the target for the gun solution; bias the pursuit line a touch
     * above the runner so chasing a deck-hugger doesn't fly us into it. */
    float tof = dist / g_tune.gun_speed;
    lg_vec3_t aim = lg_vec3_add(tp, lg_vec3_scale(tv, tof));
    aim.y += rr_clampf(dist * 0.03f, 2.0f, 10.0f);
    lg_vec3_t desired = lg_vec3_norm(lg_vec3_sub(aim, pos));

    rr_bot_chase_common(w, s, canyon, desired, 1.0f, dt);
    /* the seeker is the faster ship while chasing — the runner's edge is
     * agility, terrain, and baiting SAMs, not straight-line speed */
    s->input.boost = dist > 40.0f;

    /* Trigger discipline: close + on-nose. */
    lg_vec3_t fwd = rr_quat_fwd(rr_ship_rot(w, s));
    float on_nose = lg_vec3_dot(fwd, desired);
    s->input.fire = (dist < 380.0f && on_nose > 0.992f);
}

static void rr_bot_wave_enemy(lg_world_t *w, rr_ship_t *ships, int self,
                              int player, const rr_canyon_t *canyon, float dt) {
    rr_ship_t *s = &ships[self];
    lg_vec3_t pos = rr_ship_pos(w, s);

    if (player < 0 || !ships[player].used ||
        ships[player].state != RR_SHIP_ALIVE) {
        rr_bot_runner(w, ships, self, -1, canyon, dt);
        return;
    }

    lg_vec3_t tp = rr_ship_pos(w, &ships[player]);
    lg_vec3_t tv = rr_ship_vel(w, &ships[player]);
    float dist = lg_vec3_dist(pos, tp);

    /* Strafing-run pattern: swing wide on approach, line up, fire, break off
     * past the player, loop back. bot_phase tracks the pattern. */
    rr_rng_t r = { s->bot_seed };
    float side = rr_rng_f32(&r) > 0.5f ? 1.0f : -1.0f;

    lg_vec3_t desired;
    bool fire = false;
    if (pos.z < tp.z - 30.0f) {
        /* Behind the player (they flew past): loop ahead again. */
        lg_vec3_t ahead = lg_vec3_add(tp, lg_vec3_scale(tv, 4.0f));
        ahead.x += side * 60.0f;
        ahead.y += 12.0f;
        desired = lg_vec3_norm(lg_vec3_sub(ahead, pos));
    } else if (dist > 300.0f) {
        /* Close in at an offset angle. */
        lg_vec3_t off = lg_vec3(side * 40.0f, 10.0f, -80.0f);
        desired = lg_vec3_norm(lg_vec3_sub(lg_vec3_add(tp, off), pos));
    } else {
        /* Attack run: straight at a led aim point, guns hot. */
        float tof = dist / g_tune.gun_speed;
        lg_vec3_t aim = lg_vec3_add(tp, lg_vec3_scale(tv, tof));
        desired = lg_vec3_norm(lg_vec3_sub(aim, pos));
        lg_vec3_t fwd = rr_quat_fwd(rr_ship_rot(w, s));
        fire = lg_vec3_dot(fwd, desired) > 0.985f;
    }

    rr_bot_chase_common(w, s, canyon, desired, 0.85f, dt);
    s->input.fire = fire;
    s->input.boost = false;
}

void rr_bot_think(lg_world_t *w, rr_ship_t *ships, int self, int target,
                  const rr_canyon_t *canyon, float dt) {
    rr_ship_t *s = &ships[self];
    if (!s->used || s->state != RR_SHIP_ALIVE) return;
    memset(&s->input, 0, sizeof(s->input));

    switch (s->role) {
    case RR_ROLE_RUNNER:     rr_bot_runner(w, ships, self, target, canyon, dt); break;
    case RR_ROLE_SEEKER:     rr_bot_seeker(w, ships, self, target, canyon, dt); break;
    case RR_ROLE_WAVE_ENEMY: rr_bot_wave_enemy(w, ships, self, target, canyon, dt); break;
    default: break;
    }
}
