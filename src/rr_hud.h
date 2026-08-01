/* HUD, menus, pause/results screens and the live tuning window, all through
 * cimgui. Mutates the game only through its public controls (mode starts,
 * pause flag, g_tune). */

#ifndef RR_HUD_H
#define RR_HUD_H

#include "rr_game.h"

typedef struct {
    bool show_tuning;
    bool invert_y;
    float mouse_sens;
    bool request_quit;
} rr_hud_state_t;

extern rr_hud_state_t g_hud;

void rr_hud_init(void);

/* Call inside the simgui frame, before simgui_render(). */
void rr_hud_frame(rr_game_t *g, int width, int height);

#endif /* RR_HUD_H */
