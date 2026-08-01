/* Procedural winding canyon.
 *
 * The canyon runs along +Z forever, carved into a high desert plateau.
 * A noise-driven centerline sweeps in X; terrain height at any (x,z) blends
 * from canyon floor to plateau across the wall profile. Everything is a pure
 * function of (params, x, z) — deterministic from the seed, safe to query
 * from any thread, and cheap enough to sample for AI probes and collision.
 *
 * Coordinates: meters. +Y up. Floor sits near y=0, the rim near y=~60. */

#ifndef RR_CANYON_H
#define RR_CANYON_H

#include "rr_math.h"

typedef struct {
    uint32_t seed;
    /* centerline sweep: sum of three sines (amplitude m, wavelength m) */
    float amp[3];
    float wavelen[3];
    float phase[3];
    /* cross-section */
    float half_width_base;  /* floor half-width before variation  */
    float half_width_var;   /* +- variation                       */
    float wall_run;         /* horizontal distance floor -> rim   */
    float rim_height_base;  /* plateau height above floor         */
    float rim_height_var;
    float floor_rough;      /* floor noise amplitude              */
    float plateau_rough;    /* plateau noise amplitude            */
} rr_canyon_t;

/* Terrain chunking (for meshes + streaming). Grid is global and uniform so
 * chunk borders share exact vertex positions — no seams. */
#define RR_CHUNK_LEN      64.0f   /* z-extent of one chunk               */
#define RR_CHUNK_QUADS_Z  32
#define RR_CHUNK_QUADS_X  96
#define RR_TERRAIN_XSPAN  384.0f  /* full x extent, centered on x=0      */
#define RR_CHUNK_VERTS    ((RR_CHUNK_QUADS_X + 1) * (RR_CHUNK_QUADS_Z + 1))
#define RR_CHUNK_INDICES  (RR_CHUNK_QUADS_X * RR_CHUNK_QUADS_Z * 6)

typedef struct {
    float px, py, pz;
    float nx, ny, nz;
} rr_terr_vert_t;

void  rr_canyon_init(rr_canyon_t *c, uint32_t seed);

float rr_canyon_center_x(const rr_canyon_t *c, float z);
float rr_canyon_half_width(const rr_canyon_t *c, float z);
float rr_canyon_floor_y(const rr_canyon_t *c, float z);
float rr_canyon_rim_y(const rr_canyon_t *c, float z);

/* Terrain height at (x,z) — the collision + rendering ground truth. */
float rr_canyon_height(const rr_canyon_t *c, float x, float z);

/* How far above the safe ceiling a position is (meters). Positive means the
 * ship pokes above rim - rim_margin and SAM radar can see it. */
float rr_canyon_exposure(const rr_canyon_t *c, lg_vec3_t pos, float rim_margin);

/* Fill out_verts (RR_CHUNK_VERTS entries) for chunk index ci (z spans
 * [ci*RR_CHUNK_LEN, (ci+1)*RR_CHUNK_LEN]). Pure function; thread-safe. */
void rr_canyon_build_chunk(const rr_canyon_t *c, int ci, rr_terr_vert_t *out_verts);

/* Shared index buffer for every chunk (RR_CHUNK_INDICES entries). */
const uint32_t *rr_canyon_chunk_indices(void);

#endif /* RR_CANYON_H */
