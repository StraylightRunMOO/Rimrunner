/* Renderer: sokol_gfx over the GL core backend. Owns the chase camera,
 * terrain chunk streaming (built on rr_jobs), procedural meshes, particles.
 * Everything here reads game state; nothing here mutates it. */

#ifndef RR_RENDER_H
#define RR_RENDER_H

#include "rr_game.h"

bool rr_render_init(void);
void rr_render_shutdown(void);

/* Renders one frame. Begins the swapchain pass and leaves it OPEN — the
 * caller draws imgui on top, then calls sg_end_pass() + sg_commit().
 * dt_real is wall-clock frame time (camera smoothing), independent of the
 * fixed sim step. */
void rr_render_frame(const rr_game_t *g, int width, int height, float dt_real);

/* Project a world point to pixels; false when behind the camera. */
bool rr_render_project(lg_vec3_t world, float w, float h,
                       float *sx, float *sy);

lg_vec3_t rr_render_cam_pos(void);

/* Snap the camera to the followed ship (on spawn/mode change). */
void rr_render_reset_camera(const rr_game_t *g);

#endif /* RR_RENDER_H */
