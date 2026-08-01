#include "rr_canyon.h"

void rr_canyon_init(rr_canyon_t *c, uint32_t seed) {
    rr_rng_t rng;
    rr_rng_seed(&rng, (uint64_t)seed * 0x9E3779B97F4A7C15ull + 1u);
    *c = (rr_canyon_t){
        .seed = seed,
        /* Wavelength/amplitude pairs are tuned to keep the required turn
         * radius (~ amp * (2*pi/wavelen)^-2) well above what the flight
         * model can fly at top speed (~130 m). */
        .amp     = { 55.0f, 22.0f, 5.0f },
        .wavelen = { rr_rng_range(&rng, 900.0f, 1200.0f),
                     rr_rng_range(&rng, 380.0f, 480.0f),
                     rr_rng_range(&rng, 190.0f, 240.0f) },
        .phase   = { rr_rng_range(&rng, 0.0f, 6.28318f),
                     rr_rng_range(&rng, 0.0f, 6.28318f),
                     rr_rng_range(&rng, 0.0f, 6.28318f) },
        .half_width_base = 34.0f,
        .half_width_var  = 12.0f,
        .wall_run        = 42.0f,
        .rim_height_base = 62.0f,
        .rim_height_var  = 10.0f,
        .floor_rough     = 2.6f,
        .plateau_rough   = 5.0f,
    };
}

float rr_canyon_center_x(const rr_canyon_t *c, float z) {
    float x = 0.0f;
    for (int i = 0; i < 3; i++) {
        x += c->amp[i] * sinf(z * (6.2831853f / c->wavelen[i]) + c->phase[i]);
    }
    return x;
}

float rr_canyon_half_width(const rr_canyon_t *c, float z) {
    /* Slow breathing of the canyon width; occasionally narrows to a squeeze. */
    float n = rr_vnoise2(z * 0.004f, 3.7f, c->seed ^ 0xA53Cu);
    return c->half_width_base + (n * 2.0f - 1.0f) * c->half_width_var;
}

float rr_canyon_floor_y(const rr_canyon_t *c, float z) {
    /* Gentle undulation around y=0. */
    float n = rr_vnoise2(z * 0.006f, 9.1f, c->seed ^ 0x11u);
    return (n * 2.0f - 1.0f) * 4.0f;
}

float rr_canyon_rim_y(const rr_canyon_t *c, float z) {
    float n = rr_vnoise2(z * 0.003f, 17.3f, c->seed ^ 0x77u);
    return rr_canyon_floor_y(c, z) + c->rim_height_base
         + (n * 2.0f - 1.0f) * c->rim_height_var;
}

float rr_canyon_height(const rr_canyon_t *c, float x, float z) {
    float cx    = rr_canyon_center_x(c, z);
    float hw    = rr_canyon_half_width(c, z);
    float floor_y = rr_canyon_floor_y(c, z);
    float rim_y   = rr_canyon_rim_y(c, z);

    float d = fabsf(x - cx);

    /* Wall profile: flat floor to hw, then an eased climb over wall_run,
     * shaped to read as stacked rock shelves. */
    float t = rr_smoothstep(hw, hw + c->wall_run, d);
    /* Bias walls steeper near the bottom (cliff-like). */
    t = powf(t, 0.72f);

    float h = rr_lerpf(floor_y, rim_y, t);

    /* Shelving: quantize the wall band into strata steps, fading out on the
     * floor and the plateau so both stay flyable/flat-ish. */
    float band = sinf(h * 0.55f + rr_vnoise2(x * 0.05f, z * 0.05f, c->seed ^ 0x5EDu) * 3.0f);
    float wallness = t * (1.0f - t) * 4.0f; /* 0 at floor/plateau, 1 mid-wall */
    h += band * 1.8f * wallness;

    /* Floor detail: low rolling noise, a bit rockier near the walls. */
    float floor_n = rr_fbm2(x * 0.03f, z * 0.03f, c->seed ^ 0xF100u, 3);
    h += (floor_n * 2.0f - 1.0f) * c->floor_rough * (1.0f - t) * (0.4f + 0.6f * t);

    /* Plateau detail: bigger dunes/mesas beyond the rim. */
    float plat_n = rr_fbm2(x * 0.012f, z * 0.012f, c->seed ^ 0xB33Fu, 3);
    h += (plat_n * 2.0f - 1.0f) * c->plateau_rough * t * t;

    return h;
}

float rr_canyon_exposure(const rr_canyon_t *c, lg_vec3_t pos, float rim_margin) {
    float ceiling = rr_canyon_rim_y(c, pos.z) - rim_margin;
    return pos.y - ceiling;
}

void rr_canyon_build_chunk(const rr_canyon_t *c, int ci, rr_terr_vert_t *out_verts) {
    const float z0 = (float)ci * RR_CHUNK_LEN;
    const float dz = RR_CHUNK_LEN / (float)RR_CHUNK_QUADS_Z;
    const float x0 = -RR_TERRAIN_XSPAN * 0.5f;
    const float dx = RR_TERRAIN_XSPAN / (float)RR_CHUNK_QUADS_X;
    const float eps = 1.5f;

    rr_terr_vert_t *v = out_verts;
    for (int iz = 0; iz <= RR_CHUNK_QUADS_Z; iz++) {
        float z = z0 + (float)iz * dz;
        for (int ix = 0; ix <= RR_CHUNK_QUADS_X; ix++) {
            float x = x0 + (float)ix * dx;
            float h = rr_canyon_height(c, x, z);
            /* central differences for the normal */
            float hx1 = rr_canyon_height(c, x + eps, z);
            float hx0 = rr_canyon_height(c, x - eps, z);
            float hz1 = rr_canyon_height(c, x, z + eps);
            float hz0 = rr_canyon_height(c, x, z - eps);
            lg_vec3_t n = lg_vec3_norm(lg_vec3(hx0 - hx1, 2.0f * eps, hz0 - hz1));
            *v++ = (rr_terr_vert_t){ x, h, z, n.x, n.y, n.z };
        }
    }
}

const uint32_t *rr_canyon_chunk_indices(void) {
    static uint32_t indices[RR_CHUNK_INDICES];
    static bool built = false;
    if (!built) {
        uint32_t *p = indices;
        const uint32_t row = RR_CHUNK_QUADS_X + 1;
        for (uint32_t iz = 0; iz < RR_CHUNK_QUADS_Z; iz++) {
            for (uint32_t ix = 0; ix < RR_CHUNK_QUADS_X; ix++) {
                uint32_t a = iz * row + ix;
                uint32_t b = a + 1;
                uint32_t cidx = a + row;
                uint32_t d = cidx + 1;
                *p++ = a; *p++ = cidx; *p++ = b;
                *p++ = b; *p++ = cidx; *p++ = d;
            }
        }
        built = true;
    }
    return indices;
}
