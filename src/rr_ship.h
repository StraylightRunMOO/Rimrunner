/* Ships and the flight model.
 *
 * Arcade-plane dynamics on top of a lagrange world: each ship owns a lagrange
 * entity whose body velocity we steer every fixed step (lagrange integrates
 * position; world gravity is zero and collision is ours — terrain contact is
 * death, not a bounce). Orientation is driven kinematically from stick rates
 * for a stable, readable feel. */

#ifndef RR_SHIP_H
#define RR_SHIP_H

#include "rr_math.h"
#include "rr_tune.h"

#include <lagrange.h>

#include "rr_canyon.h"

#define RR_MAX_SHIPS 12

typedef struct {
    float pitch;     /* -1..1, positive pulls the nose up      */
    float roll;      /* -1..1, positive rolls right            */
    float yaw;       /* -1..1, positive yaws right             */
    float throttle;  /*  0..1                                  */
    bool  fire;
    bool  boost;
} rr_input_t;

typedef enum {
    RR_ROLE_NONE = 0,
    RR_ROLE_RUNNER,
    RR_ROLE_SEEKER,
    RR_ROLE_WAVE_ENEMY,
} rr_role_t;

typedef enum {
    RR_SHIP_DEAD = 0,   /* slot unused                      */
    RR_SHIP_ALIVE,
    RR_SHIP_EXPLODING,  /* short visual state, then respawn */
    RR_SHIP_RESPAWNING,
} rr_ship_state_t;

typedef enum {
    RR_DEATH_NONE = 0,
    RR_DEATH_GUN,
    RR_DEATH_SAM,
    RR_DEATH_TERRAIN,
} rr_death_t;

typedef struct {
    bool            used;
    lg_entity_t     ent;
    rr_ship_state_t state;
    rr_role_t       role;
    int             team;         /* color/index                        */
    bool            is_player;
    float           speed;        /* current commanded airspeed m/s     */
    float           hp;
    float           gun_cooldown;
    float           state_timer;  /* explosion/respawn countdown        */
    float           invuln;       /* seconds of spawn protection left   */
    float           exposure;     /* cached rim exposure this step (+ = seen) */
    float           sam_warn;     /* highest lock fraction targeting us */
    rr_death_t      last_death;
    lg_entity_t     killed_by;    /* attacker ship entity (guns only)   */
    float           runner_timer; /* continuous seconds as live runner  */
    rr_input_t      input;        /* last applied input (bots write it) */
    /* bot brain scratch */
    float           bot_phase;
    uint64_t        bot_seed;
} rr_ship_t;

/* Spawn a ship into the world at a canyon-relative position. */
void rr_ship_spawn(lg_world_t *w, rr_ship_t *s, const rr_canyon_t *canyon,
                   float z, float lateral, rr_role_t role, int team,
                   bool is_player);

/* One fixed step of flight dynamics. Reads s->input. Returns true if the ship
 * hit terrain this step (caller decides consequences). */
bool rr_ship_step(lg_world_t *w, rr_ship_t *s, const rr_canyon_t *canyon,
                  float dt);

lg_vec3_t rr_ship_pos(lg_world_t *w, const rr_ship_t *s);
lg_vec3_t rr_ship_vel(lg_world_t *w, const rr_ship_t *s);
lg_quat_t rr_ship_rot(lg_world_t *w, const rr_ship_t *s);

#endif /* RR_SHIP_H */
