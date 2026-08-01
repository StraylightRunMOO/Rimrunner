/* Game orchestration: modes, fixed-step update, scoring, role switching,
 * the wave director. Pure simulation — no rendering types anywhere, so the
 * whole layer runs headless in tests. */

#ifndef RR_GAME_H
#define RR_GAME_H

#include "rr_combat.h"
#include "rr_bots.h"

typedef enum {
    RR_MODE_MENU = 0,
    RR_MODE_CHASE,     /* runner vs seeker, swap on kill        */
    RR_MODE_WAVES,     /* solo vs escalating enemy waves        */
    RR_MODE_RESULTS,
} rr_mode_t;

#define RR_FIXED_DT (1.0f / 120.0f)
#define RR_MSG_MAX  6
#define RR_MSG_LEN  96

typedef struct {
    char  text[RR_MSG_LEN];
    float ttl;
} rr_msg_t;

typedef struct {
    lg_world_t   *world;
    rr_canyon_t   canyon;
    rr_combat_t   combat;
    rr_ship_t     ships[RR_MAX_SHIPS];
    rr_mode_t     mode;
    bool          paused;
    float         time;          /* sim seconds since mode start        */
    uint32_t      seed;

    /* chase mode */
    int           player_slot;   /* -1 when player not present (tests)  */
    int           chase_a, chase_b;   /* the two duelists               */
    int           score[RR_MAX_SHIPS];
    int           winner;        /* slot or -1                          */

    /* wave mode */
    int           wave;
    int           wave_alive;    /* enemies still up                    */
    float         wave_break;    /* countdown between waves             */
    int           lives;
    int           wave_score;

    /* HUD feed */
    rr_msg_t      messages[RR_MSG_MAX];
} rr_game_t;

void rr_game_init(rr_game_t *g, uint32_t seed);
void rr_game_shutdown(rr_game_t *g);

/* with_player=false runs bot-vs-bot (attract mode / tests). */
void rr_game_start_chase(rr_game_t *g, bool with_player);
void rr_game_start_waves(rr_game_t *g);
void rr_game_to_menu(rr_game_t *g);

/* One fixed RR_FIXED_DT step. player_input applies to the player slot. */
void rr_game_step(rr_game_t *g, const rr_input_t *player_input);

/* Convenience for HUD: the ship the camera should follow. */
int rr_game_camera_ship(const rr_game_t *g);

void rr_game_push_msg(rr_game_t *g, const char *text);

#endif /* RR_GAME_H */
