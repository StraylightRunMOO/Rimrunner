/* Bot pilots. Each bot writes an rr_input_t for its ship every step — the
 * same interface the human uses, so bots obey identical flight limits. */

#ifndef RR_BOTS_H
#define RR_BOTS_H

#include "rr_ship.h"

/* Compute input for ship `self` (slot index) given the full slot array.
 * `target` is the slot the bot cares about (chase opponent or the player in
 * wave mode), or -1. Writes ships[self].input. */
void rr_bot_think(lg_world_t *w, rr_ship_t *ships, int self, int target,
                  const rr_canyon_t *canyon, float dt);

/* Steering core, exposed for tests: given position/rotation/desired direction,
 * produce stick inputs that bank toward it. */
void rr_bot_steer_toward(lg_quat_t rot, lg_vec3_t desired_dir,
                         rr_input_t *out);

#endif /* RR_BOTS_H */
