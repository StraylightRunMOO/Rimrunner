#include "rr_tune.h"

rr_tune_t g_tune;

rr_tune_t rr_tune_defaults(void) {
    return (rr_tune_t){
        .speed_min         = 35.0f,
        .speed_max         = 110.0f,
        .boost_mult        = 1.45f,
        .accel             = 55.0f,
        .pitch_rate        = 1.9f,
        .roll_rate         = 3.2f,
        .yaw_rate          = 0.7f,
        .turn_follow       = 6.0f,
        .gravity_sag       = 6.0f,
        .crash_radius      = 1.6f,

        .sam_range         = 900.0f,
        .sam_lock_time     = 1.8f,
        .sam_unlock_rate   = 1.6f,
        .sam_cooldown      = 5.5f,
        .sam_missile_speed = 170.0f,
        .sam_missile_turn  = 3.5f,
        .sam_missile_ttl   = 12.0f,
        .sam_fuse_radius   = 7.0f,
        .sam_memory        = 1.2f,
        .rim_margin        = 4.0f,

        .gun_speed         = 420.0f,
        .gun_rate          = 9.0f,
        .gun_ttl           = 1.4f,
        .gun_hit_radius    = 3.2f,

        .score_kill        = 100,
        .score_forced      = 40,
        .score_seeker_down = 25,
        .score_survive     = 50,
        .survive_time      = 60.0f,
        .score_win         = 500,

        .respawn_delay     = 2.5f,
        .invuln_time       = 3.0f,
    };
}

void rr_tune_reset(void) {
    g_tune = rr_tune_defaults();
}
