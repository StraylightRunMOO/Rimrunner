/* Live-tunable gameplay constants. One global instance; the tuning window
 * (F1 in game) edits it, tests rely on rr_tune_defaults() for determinism. */

#ifndef RR_TUNE_H
#define RR_TUNE_H

#include "rr_common.h"

typedef struct {
    /* flight */
    float speed_min;        /* m/s — ships stall-clamp here             */
    float speed_max;        /* m/s at full throttle                     */
    float boost_mult;       /* speed_max multiplier while boosting      */
    float accel;            /* m/s^2 toward target speed                */
    float pitch_rate;       /* rad/s at full stick                      */
    float roll_rate;        /* rad/s at full stick                      */
    float yaw_rate;         /* rad/s at full rudder                     */
    float turn_follow;      /* how fast velocity aligns to nose (1/s)   */
    float gravity_sag;      /* m/s^2 downward pull at low speed         */
    float crash_radius;     /* m — hull clearance vs terrain            */

    /* SAM sites */
    float sam_range;        /* m horizontal engagement range            */
    float sam_lock_time;    /* s of exposure before launch              */
    float sam_unlock_rate;  /* lock decay multiplier when hidden        */
    float sam_cooldown;     /* s between launches per site              */
    float sam_missile_speed;/* m/s                                      */
    float sam_missile_turn; /* pro-nav gain                             */
    float sam_missile_ttl;  /* s                                        */
    float sam_fuse_radius;  /* m proximity fuse                         */
    float sam_memory;       /* s a missile keeps tracking a hidden ship */
    float rim_margin;       /* m below rim that still counts as safe    */

    /* guns */
    float gun_speed;        /* m/s muzzle velocity                      */
    float gun_rate;         /* rounds/s                                 */
    float gun_ttl;          /* s tracer lifetime                        */
    float gun_hit_radius;   /* m                                       */

    /* chase mode scoring */
    int   score_kill;        /* seeker guns down runner (swap)          */
    int   score_forced;      /* runner crashes / eats SAM (swap)        */
    int   score_seeker_down; /* seeker dies; runner rewarded (no swap)  */
    int   score_survive;     /* runner survival bonus                   */
    float survive_time;      /* s of continuous runner survival         */
    int   score_win;         /* first to this wins                      */

    /* respawn */
    float respawn_delay;    /* s                                        */
    float invuln_time;      /* s after respawn                          */
} rr_tune_t;

extern rr_tune_t g_tune;

rr_tune_t rr_tune_defaults(void);
void rr_tune_reset(void);

#endif /* RR_TUNE_H */
