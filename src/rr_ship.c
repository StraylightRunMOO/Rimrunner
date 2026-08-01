#include "rr_ship.h"

lg_vec3_t rr_ship_pos(lg_world_t *w, const rr_ship_t *s) {
    return lg_get_position(w, s->ent);
}

lg_vec3_t rr_ship_vel(lg_world_t *w, const rr_ship_t *s) {
    return lg_get_velocity(w, s->ent);
}

lg_quat_t rr_ship_rot(lg_world_t *w, const rr_ship_t *s) {
    return lg_get_rotation(w, s->ent);
}

void rr_ship_spawn(lg_world_t *w, rr_ship_t *s, const rr_canyon_t *canyon,
                   float z, float lateral, rr_role_t role, int team,
                   bool is_player) {
    float cx = rr_canyon_center_x(canyon, z);
    float fy = rr_canyon_floor_y(canyon, z);
    lg_vec3_t pos = lg_vec3(cx + lateral, fy + 22.0f, z);

    if (!s->used) {
        s->ent = lg_entity_create(w);
        lg_body_t body = lg_body(800.0f);
        body.type = LG_BODY_DYNAMIC;
        body.allow_sleep = false;
        lg_set_body(w, s->ent, &body);
    }

    lg_entity_t keep_ent = s->ent;
    uint64_t keep_seed = s->bot_seed ? s->bot_seed
                                     : (uint64_t)(team + 1) * 0xD1B54A32D192ED03ull;
    *s = (rr_ship_t){
        .used = true,
        .ent = keep_ent,
        .state = RR_SHIP_ALIVE,
        .role = role,
        .team = team,
        .is_player = is_player,
        .speed = g_tune.speed_min + 20.0f,
        .hp = 1.0f,
        .invuln = g_tune.invuln_time,
        .bot_seed = keep_seed,
    };

    lg_set_position(w, s->ent, pos);
    lg_set_rotation(w, s->ent, lg_quat_identity()); /* facing +Z downrange */
    lg_set_velocity(w, s->ent, lg_vec3(0.0f, 0.0f, s->speed));
}

bool rr_ship_step(lg_world_t *w, rr_ship_t *s, const rr_canyon_t *canyon,
                  float dt) {
    if (s->state != RR_SHIP_ALIVE) return false;

    const rr_input_t *in = &s->input;
    lg_quat_t rot = lg_get_rotation(w, s->ent);

    /* --- attitude: stick rates applied in body frame ---------------------- */
    float p = rr_clampf(in->pitch, -1.0f, 1.0f) * g_tune.pitch_rate * dt;
    float r = rr_clampf(in->roll,  -1.0f, 1.0f) * g_tune.roll_rate  * dt;
    /* coordinated turn: bank feeds yaw, plus a bit of rudder */
    lg_vec3_t up = rr_quat_up(rot);
    float bank = rr_clampf(lg_vec3_dot(rr_quat_right(rot), lg_vec3(0, 1, 0)), -1.0f, 1.0f);
    float y = (-bank * 1.15f + rr_clampf(in->yaw, -1.0f, 1.0f) * g_tune.yaw_rate) * dt;

    lg_quat_t dq_pitch = lg_quat_from_axis_angle(lg_vec3(1, 0, 0), -p);
    lg_quat_t dq_roll  = lg_quat_from_axis_angle(lg_vec3(0, 0, 1), -r);
    lg_quat_t dq_yaw   = lg_quat_from_axis_angle(lg_vec3(0, 1, 0),  y);
    /* body-frame compose: rot * (yaw * pitch * roll) */
    lg_quat_t dq = lg_quat_mul(dq_yaw, lg_quat_mul(dq_pitch, dq_roll));
    rot = lg_quat_norm(lg_quat_mul(rot, dq));
    lg_set_rotation(w, s->ent, rot);

    /* --- speed ------------------------------------------------------------- */
    float max_speed = g_tune.speed_max * (in->boost ? g_tune.boost_mult : 1.0f);
    float target = rr_lerpf(g_tune.speed_min, max_speed,
                            rr_clampf(in->throttle, 0.0f, 1.0f));
    float ds = target - s->speed;
    float max_ds = g_tune.accel * dt;
    s->speed += rr_clampf(ds, -max_ds * 1.6f, max_ds); /* brakes bite harder */

    /* --- velocity: fly where the nose points, with low-speed sag ----------- */
    lg_vec3_t fwd = rr_quat_fwd(rot);
    lg_vec3_t vel = lg_vec3_scale(fwd, s->speed);
    float sag = g_tune.gravity_sag *
        rr_clampf(1.0f - s->speed / g_tune.speed_max, 0.0f, 1.0f);
    vel.y -= sag;
    lg_set_velocity(w, s->ent, vel);

    (void)up;

    /* --- timers ------------------------------------------------------------ */
    if (s->gun_cooldown > 0.0f) s->gun_cooldown -= dt;
    if (s->invuln > 0.0f) s->invuln -= dt;

    /* --- terrain contact (checked against post-integration position by the
     *     caller stepping the world; here we test the current position so the
     *     order caller-steps-world-then-ships also works) ------------------- */
    lg_vec3_t pos = lg_get_position(w, s->ent);
    float ground = rr_canyon_height(canyon, pos.x, pos.z);
    if (pos.y - g_tune.crash_radius <= ground) {
        return true;
    }

    /* cache exposure for SAM logic + HUD */
    s->exposure = rr_canyon_exposure(canyon, pos, g_tune.rim_margin);
    return false;
}
