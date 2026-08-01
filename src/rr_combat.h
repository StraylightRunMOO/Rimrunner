/* Weapons + the SAM threat.
 *
 * Projectiles and missiles are fixed pools stepped kinematically (no lagrange
 * entities — they are short-lived and their collision is game-specific sphere
 * tests). SAM sites live on the rim: while a ship flies above rim-margin
 * inside a site's range, that site's lock builds; at full lock it launches a
 * proportional-navigation missile. Dive back below the rim and locks decay —
 * the Top Gun rule: the canyon is cover.
 *
 * Outcomes surface as events; scoring is the game layer's business. */

#ifndef RR_COMBAT_H
#define RR_COMBAT_H

#include "rr_ship.h"

#define RR_MAX_PROJECTILES 256
#define RR_MAX_MISSILES    16
#define RR_MAX_SAM_SITES   64
#define RR_MAX_EVENTS      32
#define RR_SAM_SPACING     340.0f  /* one site per this many meters of rim */

typedef struct {
    bool      alive;
    lg_vec3_t pos;
    lg_vec3_t vel;
    float     ttl;
    int       owner;        /* ship slot index, -1 none */
} rr_projectile_t;

typedef struct {
    bool      alive;
    lg_vec3_t pos;
    lg_vec3_t vel;
    float     ttl;
    int       target;       /* ship slot index            */
    int       site;         /* launching site index       */
    float     memory;       /* tracking grace remaining when target hides */
    bool      tracking;
} rr_missile_t;

typedef struct {
    lg_vec3_t pos;          /* on the rim plateau                   */
    float     lock[RR_MAX_SHIPS];  /* 0..1 lock progress per ship   */
    float     cooldown;
} rr_sam_site_t;

typedef enum {
    RR_EV_NONE = 0,
    RR_EV_SHIP_SHOT,        /* a = victim slot, b = shooter slot     */
    RR_EV_SHIP_SAMMED,      /* a = victim slot, b = site index       */
    RR_EV_SHIP_CRASHED,     /* a = victim slot                       */
    RR_EV_SAM_LAUNCH,       /* a = target slot, b = site index       */
} rr_event_type_t;

typedef struct {
    rr_event_type_t type;
    int a, b;
} rr_event_t;

typedef struct {
    rr_projectile_t projectiles[RR_MAX_PROJECTILES];
    rr_missile_t    missiles[RR_MAX_MISSILES];
    rr_sam_site_t   sites[RR_MAX_SAM_SITES];
    int             site_base_chunk;  /* first rim segment covered by sites[] */
    rr_event_t      events[RR_MAX_EVENTS];
    int             event_count;
    rr_rng_t        rng;
} rr_combat_t;

void rr_combat_init(rr_combat_t *cb, const rr_canyon_t *canyon, uint32_t seed);

/* Keep the SAM site window centered on z (sites are placed deterministically
 * from the canyon seed, so scrolling the window is cheap + repeatable). */
void rr_combat_update_sites(rr_combat_t *cb, const rr_canyon_t *canyon, float z);

/* Fire the ship's gun if off cooldown (call from game when input.fire). */
void rr_combat_fire_gun(rr_combat_t *cb, lg_world_t *w, rr_ship_t *ships,
                        int shooter);

/* One fixed step: advances projectiles/missiles/site logic, tests hits,
 * appends events. `ships` is the full slot array. */
void rr_combat_step(rr_combat_t *cb, lg_world_t *w, rr_ship_t *ships,
                    int ship_count, const rr_canyon_t *canyon, float dt);

/* Drain events (returns count, copies into out). */
int rr_combat_drain_events(rr_combat_t *cb, rr_event_t *out, int max);

/* Site world position for rendering; count of active sites. */
int rr_combat_active_sites(const rr_combat_t *cb, const rr_sam_site_t **out);

#endif /* RR_COMBAT_H */
