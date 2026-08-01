#include "rr_render.h"
#include "rr_jobs.h"

#include <stdatomic.h>
#include <stdlib.h>

#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"
#include "sokol_log.h"

/* ============================================================= shaders === */

static const char *TERRAIN_VS =
    "#version 330\n"
    "uniform vec4 vs_params[4];\n" /* mvp columns */
    "layout(location=0) in vec3 a_pos;\n"
    "layout(location=1) in vec3 a_nrm;\n"
    "out vec3 v_world;\n"
    "out vec3 v_nrm;\n"
    "void main(){\n"
    "  mat4 mvp = mat4(vs_params[0], vs_params[1], vs_params[2], vs_params[3]);\n"
    "  v_world = a_pos;\n"
    "  v_nrm = a_nrm;\n"
    "  gl_Position = mvp * vec4(a_pos, 1.0);\n"
    "}\n";

static const char *TERRAIN_FS =
    "#version 330\n"
    "uniform vec4 fs_params[4];\n"
    /* [0].xyz cam pos, [0].w fog density
       [1].xyz sun dir,  [1].w time
       [2].xyz fog color
       [3].x rim height reference */
    "in vec3 v_world;\n"
    "in vec3 v_nrm;\n"
    "out vec4 frag_color;\n"
    "void main(){\n"
    "  vec3 cam = fs_params[0].xyz;\n"
    "  vec3 sun = normalize(fs_params[1].xyz);\n"
    "  float h = v_world.y;\n"
    "  float rim = max(fs_params[3].x, 1.0);\n"
    "  float t = clamp(h / rim, 0.0, 1.0);\n"
    /* canyon rock ramp: deep red -> orange -> pale tan */
    "  vec3 c0 = vec3(0.38, 0.17, 0.13);\n"
    "  vec3 c1 = vec3(0.70, 0.38, 0.20);\n"
    "  vec3 c2 = vec3(0.86, 0.72, 0.53);\n"
    "  vec3 albedo = mix(c0, c1, smoothstep(0.0, 0.55, t));\n"
    "  albedo = mix(albedo, c2, smoothstep(0.55, 1.0, t));\n"
    /* strata banding, following height with a lazy wobble */
    "  float band = sin(h * 0.85 + sin(v_world.x * 0.021 + v_world.z * 0.017) * 1.7);\n"
    "  albedo *= 0.93 + 0.07 * band;\n"
    /* slope tint: faces catching the sun go warmer */
    "  float ndl = max(dot(normalize(v_nrm), sun), 0.0);\n"
    "  float sky = 0.30 + 0.24 * clamp(v_nrm.y, 0.0, 1.0);\n"
    "  vec3 lit = albedo * (sky + ndl * vec3(1.00, 0.86, 0.68) * 0.95);\n"
    /* depth cue: canyon floor sits in cool shadow haze */
    "  float depth_shade = smoothstep(0.85, 0.1, t);\n"
    "  lit = mix(lit, lit * vec3(0.72, 0.76, 0.92), depth_shade * 0.35);\n"
    /* distance fog */
    "  float d = distance(cam, v_world);\n"
    "  float fog = 1.0 - exp(-d * fs_params[0].w);\n"
    "  vec3 col = mix(lit, fs_params[2].xyz, fog);\n"
    "  frag_color = vec4(col, 1.0);\n"
    "}\n";

static const char *OBJECT_VS =
    "#version 330\n"
    "uniform vec4 vs_params[8];\n" /* [0..3] mvp, [4..7] model */
    "layout(location=0) in vec3 a_pos;\n"
    "layout(location=1) in vec3 a_nrm;\n"
    "out vec3 v_world;\n"
    "out vec3 v_nrm;\n"
    "void main(){\n"
    "  mat4 mvp = mat4(vs_params[0], vs_params[1], vs_params[2], vs_params[3]);\n"
    "  mat4 model = mat4(vs_params[4], vs_params[5], vs_params[6], vs_params[7]);\n"
    "  v_world = (model * vec4(a_pos, 1.0)).xyz;\n"
    "  v_nrm = mat3(model) * a_nrm;\n"
    "  gl_Position = mvp * vec4(a_pos, 1.0);\n"
    "}\n";

static const char *OBJECT_FS =
    "#version 330\n"
    "uniform vec4 fs_params[4];\n"
    /* [0].xyz cam pos, [0].w fog density
       [1].xyz sun dir
       [2].xyz fog color
       [3].xyz base color, [3].w emissive */
    "in vec3 v_world;\n"
    "in vec3 v_nrm;\n"
    "out vec4 frag_color;\n"
    "void main(){\n"
    "  vec3 cam = fs_params[0].xyz;\n"
    "  vec3 sun = normalize(fs_params[1].xyz);\n"
    "  vec3 base = fs_params[3].xyz;\n"
    "  vec3 n = normalize(v_nrm);\n"
    "  float ndl = max(dot(n, sun), 0.0);\n"
    "  vec3 view = normalize(cam - v_world);\n"
    "  float rimlight = pow(1.0 - max(dot(n, view), 0.0), 3.0);\n"
    "  vec3 lit = base * (0.32 + 0.85 * ndl) + rimlight * vec3(0.25);\n"
    "  lit = mix(lit, base, fs_params[3].w);\n" /* emissive override */
    "  float d = distance(cam, v_world);\n"
    "  float fog = 1.0 - exp(-d * fs_params[0].w);\n"
    "  frag_color = vec4(mix(lit, fs_params[2].xyz, fog), 1.0);\n"
    "}\n";

static const char *SPRITE_VS =
    "#version 330\n"
    "uniform vec4 vs_params[4];\n" /* mvp */
    "layout(location=0) in vec3 a_pos;\n"
    "layout(location=1) in vec2 a_uv;\n"
    "layout(location=2) in vec4 a_col;\n"
    "out vec2 v_uv;\n"
    "out vec4 v_col;\n"
    "void main(){\n"
    "  mat4 mvp = mat4(vs_params[0], vs_params[1], vs_params[2], vs_params[3]);\n"
    "  v_uv = a_uv;\n"
    "  v_col = a_col;\n"
    "  gl_Position = mvp * vec4(a_pos, 1.0);\n"
    "}\n";

static const char *SPRITE_FS =
    "#version 330\n"
    "in vec2 v_uv;\n"
    "in vec4 v_col;\n"
    "out vec4 frag_color;\n"
    "void main(){\n"
    "  vec2 p = v_uv * 2.0 - 1.0;\n"
    "  float m = clamp(1.0 - dot(p, p), 0.0, 1.0);\n"
    "  frag_color = vec4(v_col.rgb * v_col.a * m * m, 0.0);\n" /* additive */
    "}\n";

static const char *SKY_VS =
    "#version 330\n"
    "layout(location=0) in vec2 a_pos;\n"
    "out vec2 v_ndc;\n"
    "void main(){\n"
    "  v_ndc = a_pos;\n"
    "  gl_Position = vec4(a_pos, 0.99999, 1.0);\n"
    "}\n";

static const char *SKY_FS =
    "#version 330\n"
    "uniform vec4 fs_params[4];\n"
    /* [0].xyz cam right, [0].w tan(fovy/2)*aspect
       [1].xyz cam up,    [1].w tan(fovy/2)
       [2].xyz cam fwd
       [3].xyz sun dir */
    "in vec2 v_ndc;\n"
    "out vec4 frag_color;\n"
    "void main(){\n"
    "  vec3 dir = normalize(fs_params[2].xyz\n"
    "      + fs_params[0].xyz * (v_ndc.x * fs_params[0].w)\n"
    "      + fs_params[1].xyz * (v_ndc.y * fs_params[1].w));\n"
    "  vec3 sun = normalize(fs_params[3].xyz);\n"
    "  float y = clamp(dir.y, -0.2, 1.0);\n"
    "  vec3 zenith  = vec3(0.35, 0.52, 0.72);\n"
    "  vec3 horizon = vec3(0.87, 0.74, 0.60);\n"
    "  vec3 col = mix(horizon, zenith, smoothstep(0.0, 0.45, y));\n"
    "  col = mix(vec3(0.80, 0.66, 0.52), col, smoothstep(-0.2, 0.05, y));\n"
    "  float s = max(dot(dir, sun), 0.0);\n"
    "  col += vec3(1.0, 0.85, 0.6) * (pow(s, 400.0) * 1.2 + pow(s, 8.0) * 0.12);\n"
    "  frag_color = vec4(col, 1.0);\n"
    "}\n";

/* ======================================================= mesh building === */

typedef struct { float p[3]; float n[3]; } rr_obj_vert_t;

typedef struct {
    rr_obj_vert_t *v;
    int count, cap;
} rr_meshb_t;

static void rr_meshb_tri(rr_meshb_t *m, lg_vec3_t a, lg_vec3_t b, lg_vec3_t c) {
    if (m->count + 3 > m->cap) return;
    lg_vec3_t n = lg_vec3_norm(
        lg_vec3_cross(lg_vec3_sub(b, a), lg_vec3_sub(c, a)));
    lg_vec3_t pts[3] = { a, b, c };
    for (int i = 0; i < 3; i++) {
        m->v[m->count++] = (rr_obj_vert_t){
            { pts[i].x, pts[i].y, pts[i].z }, { n.x, n.y, n.z } };
    }
}

/* double-sided thin fin */
static void rr_meshb_fin(rr_meshb_t *m, lg_vec3_t a, lg_vec3_t b, lg_vec3_t c) {
    rr_meshb_tri(m, a, b, c);
    rr_meshb_tri(m, a, c, b);
}

/* The ship: dart fuselage + inverted-Y tail (dorsal spine up, two ventral
 * fins splayed down). Nose points +Z. */
static int rr_build_ship_mesh(rr_obj_vert_t *out, int cap) {
    rr_meshb_t m = { out, 0, cap };
    lg_vec3_t nose = lg_vec3(0.0f, 0.05f, 4.2f);
    lg_vec3_t right = lg_vec3(1.15f, -0.05f, 0.4f);
    lg_vec3_t left  = lg_vec3(-1.15f, -0.05f, 0.4f);
    lg_vec3_t top   = lg_vec3(0.0f, 0.62f, 0.2f);
    lg_vec3_t belly = lg_vec3(0.0f, -0.42f, 0.6f);
    lg_vec3_t tail  = lg_vec3(0.0f, 0.12f, -2.6f);

    /* nose cap */
    rr_meshb_tri(&m, nose, top, right);
    rr_meshb_tri(&m, nose, right, belly);
    rr_meshb_tri(&m, nose, belly, left);
    rr_meshb_tri(&m, nose, left, top);
    /* aft to tail */
    rr_meshb_tri(&m, tail, right, top);
    rr_meshb_tri(&m, tail, belly, right);
    rr_meshb_tri(&m, tail, left, belly);
    rr_meshb_tri(&m, tail, top, left);

    /* dorsal spine (the stem of the inverted Y) */
    rr_meshb_fin(&m, lg_vec3(0.0f, 0.45f, -0.2f),
                     lg_vec3(0.0f, 1.55f, -2.6f),
                     lg_vec3(0.0f, 0.30f, -2.3f));
    /* ventral fins (the two arms), splayed down and out */
    rr_meshb_fin(&m, lg_vec3(0.25f, -0.25f, -0.3f),
                     lg_vec3(1.75f, -1.45f, -2.4f),
                     lg_vec3(0.35f, -0.20f, -2.2f));
    rr_meshb_fin(&m, lg_vec3(-0.25f, -0.25f, -0.3f),
                     lg_vec3(-0.35f, -0.20f, -2.2f),
                     lg_vec3(-1.75f, -1.45f, -2.4f));
    return m.count;
}

static int rr_build_missile_mesh(rr_obj_vert_t *out, int cap) {
    rr_meshb_t m = { out, 0, cap };
    lg_vec3_t nose = lg_vec3(0, 0, 1.8f);
    lg_vec3_t tail = lg_vec3(0, 0, -1.4f);
    lg_vec3_t r0 = lg_vec3(0.28f, 0, 0.2f);
    lg_vec3_t r1 = lg_vec3(0, 0.28f, 0.2f);
    lg_vec3_t r2 = lg_vec3(-0.28f, 0, 0.2f);
    lg_vec3_t r3 = lg_vec3(0, -0.28f, 0.2f);
    rr_meshb_tri(&m, nose, r1, r0);
    rr_meshb_tri(&m, nose, r2, r1);
    rr_meshb_tri(&m, nose, r3, r2);
    rr_meshb_tri(&m, nose, r0, r3);
    rr_meshb_tri(&m, tail, r0, r1);
    rr_meshb_tri(&m, tail, r1, r2);
    rr_meshb_tri(&m, tail, r2, r3);
    rr_meshb_tri(&m, tail, r3, r0);
    return m.count;
}

static int rr_build_sam_mesh(rr_obj_vert_t *out, int cap) {
    rr_meshb_t m = { out, 0, cap };
    /* squat pyramid base */
    float s = 6.0f, h = 5.0f;
    lg_vec3_t apex = lg_vec3(0, h, 0);
    lg_vec3_t b0 = lg_vec3( s, 0,  s);
    lg_vec3_t b1 = lg_vec3(-s, 0,  s);
    lg_vec3_t b2 = lg_vec3(-s, 0, -s);
    lg_vec3_t b3 = lg_vec3( s, 0, -s);
    rr_meshb_tri(&m, apex, b0, b1);
    rr_meshb_tri(&m, apex, b1, b2);
    rr_meshb_tri(&m, apex, b2, b3);
    rr_meshb_tri(&m, apex, b3, b0);
    /* radar mast */
    lg_vec3_t mtop = lg_vec3(0, h + 5.0f, 0);
    rr_meshb_fin(&m, lg_vec3(-1.6f, h + 2.0f, 0), mtop, lg_vec3(1.6f, h + 2.0f, 0));
    return m.count;
}

/* ==================================================== chunk streaming === */

#define RR_RING_SLOTS   22
#define RR_CHUNKS_BACK  3
#define RR_CHUNKS_AHEAD 17

typedef enum { SLOT_EMPTY = 0, SLOT_BUILDING, SLOT_READY, SLOT_UPLOADED } rr_slot_state_t;

typedef struct {
    int             ci;
    atomic_int      state;
    rr_terr_vert_t *verts;              /* RR_CHUNK_VERTS, owned          */
    sg_buffer       vbuf;
    const rr_canyon_t *canyon;          /* for the job                    */
} rr_chunk_slot_t;

/* ============================================================== state === */

#define RR_MAX_PARTICLES 1024
typedef struct {
    bool alive;
    lg_vec3_t pos, vel;
    float life, life0, size;
    float r, g, b;
    bool gravity;
} rr_particle_t;

typedef struct { float p[3]; float uv[2]; float c[4]; } rr_sprite_vert_t;
#define RR_MAX_SPRITE_VERTS (RR_MAX_PARTICLES * 6 + RR_MAX_PROJECTILES * 6 + 64 * 6)

static struct {
    bool up;

    sg_pipeline pip_terrain, pip_object, pip_sprite, pip_sky;
    sg_buffer   terrain_ibuf;
    sg_buffer   sky_vbuf;
    sg_buffer   mesh_vbuf;        /* ship+missile+sam packed              */
    int ship_off, ship_cnt, mis_off, mis_cnt, sam_off, sam_cnt;
    sg_buffer   sprite_vbuf;

    rr_chunk_slot_t slots[RR_RING_SLOTS];

    /* camera */
    lg_vec3_t cam_pos, cam_target;
    lg_vec3_t cam_up;
    lg_mat4_t view_proj;
    float     fov;

    /* particles */
    rr_particle_t particles[RR_MAX_PARTICLES];
    rr_rng_t prng;
    rr_ship_state_t prev_ship_state[RR_MAX_SHIPS];

    rr_sprite_vert_t sprite_verts[RR_MAX_SPRITE_VERTS];
} R;

/* ------------------------------------------------------------------------- */

static sg_shader rr_make_shader(const char *vs, const char *fs,
                                int vs_vec4s, int fs_vec4s) {
    sg_shader_desc d = {0};
    d.vertex_func.source = vs;
    d.fragment_func.source = fs;
    int slot = 0;
    if (vs_vec4s > 0) {
        d.uniform_blocks[slot].stage = SG_SHADERSTAGE_VERTEX;
        d.uniform_blocks[slot].size = (size_t)vs_vec4s * 16;
        d.uniform_blocks[slot].glsl_uniforms[0].type = SG_UNIFORMTYPE_FLOAT4;
        d.uniform_blocks[slot].glsl_uniforms[0].array_count = vs_vec4s;
        d.uniform_blocks[slot].glsl_uniforms[0].glsl_name = "vs_params";
        slot++;
    }
    if (fs_vec4s > 0) {
        d.uniform_blocks[slot].stage = SG_SHADERSTAGE_FRAGMENT;
        d.uniform_blocks[slot].size = (size_t)fs_vec4s * 16;
        d.uniform_blocks[slot].glsl_uniforms[0].type = SG_UNIFORMTYPE_FLOAT4;
        d.uniform_blocks[slot].glsl_uniforms[0].array_count = fs_vec4s;
        d.uniform_blocks[slot].glsl_uniforms[0].glsl_name = "fs_params";
    }
    return sg_make_shader(&d);
}

bool rr_render_init(void) {
    /* terrain index buffer (shared by all chunks) */
    R.terrain_ibuf = sg_make_buffer(&(sg_buffer_desc){
        .usage.index_buffer = true,
        .data = { rr_canyon_chunk_indices(),
                  RR_CHUNK_INDICES * sizeof(uint32_t) },
        .label = "terrain-indices",
    });

    /* chunk slots */
    for (int i = 0; i < RR_RING_SLOTS; i++) {
        rr_chunk_slot_t *s = &R.slots[i];
        s->ci = INT32_MIN;
        atomic_store(&s->state, SLOT_EMPTY);
        s->verts = malloc(RR_CHUNK_VERTS * sizeof(rr_terr_vert_t));
        if (!s->verts) return false;
        s->vbuf = sg_make_buffer(&(sg_buffer_desc){
            .usage = { .vertex_buffer = true, .dynamic_update = true },
            .size = RR_CHUNK_VERTS * sizeof(rr_terr_vert_t),
            .label = "terrain-chunk",
        });
    }

    /* object meshes packed into one buffer */
    static rr_obj_vert_t mesh_tmp[1024];
    int off = 0;
    R.ship_off = off;
    R.ship_cnt = rr_build_ship_mesh(mesh_tmp + off, 1024 - off);
    off += R.ship_cnt;
    R.mis_off = off;
    R.mis_cnt = rr_build_missile_mesh(mesh_tmp + off, 1024 - off);
    off += R.mis_cnt;
    R.sam_off = off;
    R.sam_cnt = rr_build_sam_mesh(mesh_tmp + off, 1024 - off);
    off += R.sam_cnt;
    R.mesh_vbuf = sg_make_buffer(&(sg_buffer_desc){
        .data = { mesh_tmp, (size_t)off * sizeof(rr_obj_vert_t) },
        .label = "object-meshes",
    });

    /* sky fullscreen triangle */
    static const float sky_tri[] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
    R.sky_vbuf = sg_make_buffer(&(sg_buffer_desc){
        .data = SG_RANGE(sky_tri), .label = "sky-tri",
    });

    /* sprite stream buffer */
    R.sprite_vbuf = sg_make_buffer(&(sg_buffer_desc){
        .usage = { .vertex_buffer = true, .stream_update = true },
        .size = sizeof(R.sprite_verts),
        .label = "sprites",
    });

    /* pipelines */
    sg_shader sh_terrain = rr_make_shader(TERRAIN_VS, TERRAIN_FS, 4, 4);
    R.pip_terrain = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = sh_terrain,
        .layout.attrs = {
            [0].format = SG_VERTEXFORMAT_FLOAT3,
            [1].format = SG_VERTEXFORMAT_FLOAT3,
        },
        .index_type = SG_INDEXTYPE_UINT32,
        /* heightfields have no visible backside; culling only risks losing
         * the floor to a winding-convention mismatch */
        .cull_mode = SG_CULLMODE_NONE,
        .depth = { .compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = true },
        .label = "terrain",
    });

    sg_shader sh_obj = rr_make_shader(OBJECT_VS, OBJECT_FS, 8, 4);
    R.pip_object = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = sh_obj,
        .layout.attrs = {
            [0].format = SG_VERTEXFORMAT_FLOAT3,
            [1].format = SG_VERTEXFORMAT_FLOAT3,
        },
        .cull_mode = SG_CULLMODE_BACK,
        .depth = { .compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = true },
        .label = "objects",
    });

    sg_shader sh_sprite = rr_make_shader(SPRITE_VS, SPRITE_FS, 4, 0);
    R.pip_sprite = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = sh_sprite,
        .layout.attrs = {
            [0].format = SG_VERTEXFORMAT_FLOAT3,
            [1].format = SG_VERTEXFORMAT_FLOAT2,
            [2].format = SG_VERTEXFORMAT_FLOAT4,
        },
        .colors[0].blend = {
            .enabled = true,
            .src_factor_rgb = SG_BLENDFACTOR_ONE,
            .dst_factor_rgb = SG_BLENDFACTOR_ONE,
            .src_factor_alpha = SG_BLENDFACTOR_ONE,
            .dst_factor_alpha = SG_BLENDFACTOR_ONE,
        },
        .depth = { .compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = false },
        .label = "sprites",
    });

    sg_shader sh_sky = rr_make_shader(SKY_VS, SKY_FS, 0, 4);
    R.pip_sky = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = sh_sky,
        .layout.attrs = { [0].format = SG_VERTEXFORMAT_FLOAT2 },
        .depth = { .compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = false },
        .label = "sky",
    });

    rr_rng_seed(&R.prng, 0xC0FFEEull);
    R.cam_up = lg_vec3(0, 1, 0);
    R.fov = 1.15f;
    R.up = true;
    return true;
}

void rr_render_shutdown(void) {
    if (!R.up) return;
    for (int i = 0; i < RR_RING_SLOTS; i++) {
        /* jobs system is shut down by the app before render shutdown, so no
         * builder can still be touching these buffers */
        free(R.slots[i].verts);
        R.slots[i].verts = NULL;
    }
    R.up = false;
}

/* ------------------------------------------------------- chunk streaming */

static void rr_chunk_build_job(void *arg) {
    rr_chunk_slot_t *slot = arg;
    rr_canyon_build_chunk(slot->canyon, slot->ci, slot->verts);
    atomic_store(&slot->state, SLOT_READY);
}

static rr_chunk_slot_t *rr_find_slot(int ci) {
    for (int i = 0; i < RR_RING_SLOTS; i++) {
        if (R.slots[i].ci == ci) return &R.slots[i];
    }
    return NULL;
}

static void rr_request_chunks(const rr_game_t *g, int cam_ci) {
    for (int ci = cam_ci - RR_CHUNKS_BACK; ci <= cam_ci + RR_CHUNKS_AHEAD; ci++) {
        if (rr_find_slot(ci)) continue;

        /* pick a reusable slot: farthest uploaded/empty one outside range */
        rr_chunk_slot_t *victim = NULL;
        int worst = -1;
        for (int i = 0; i < RR_RING_SLOTS; i++) {
            rr_chunk_slot_t *s = &R.slots[i];
            int st = atomic_load(&s->state);
            if (st == SLOT_BUILDING || st == SLOT_READY) continue;
            if (s->ci == INT32_MIN) { victim = s; break; }
            bool outside = s->ci < cam_ci - RR_CHUNKS_BACK ||
                           s->ci > cam_ci + RR_CHUNKS_AHEAD;
            int dist = abs(s->ci - cam_ci);
            if (outside && dist > worst) {
                worst = dist;
                victim = s;
            }
        }
        if (!victim) return;

        victim->ci = ci;
        victim->canyon = &g->canyon;
        atomic_store(&victim->state, SLOT_BUILDING);
        if (!rr_jobs_submit(rr_chunk_build_job, victim)) {
            /* jobs saturated or unavailable: build inline (still correct) */
            rr_chunk_build_job(victim);
        }
    }
}

/* ------------------------------------------------------------- particles */

static void rr_particle_spawn(lg_vec3_t pos, lg_vec3_t vel, float life,
                              float size, float r, float g, float b,
                              bool gravity) {
    for (int i = 0; i < RR_MAX_PARTICLES; i++) {
        rr_particle_t *p = &R.particles[i];
        if (p->alive) continue;
        *p = (rr_particle_t){ true, pos, vel, life, life, size, r, g, b,
                              gravity };
        return;
    }
}

static void rr_particles_step(const rr_game_t *g, float dt) {
    /* explosions on state transitions */
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        const rr_ship_t *s = &g->ships[i];
        if (s->used && s->state == RR_SHIP_EXPLODING &&
            R.prev_ship_state[i] == RR_SHIP_ALIVE) {
            lg_vec3_t pos = rr_ship_pos(g->world, (rr_ship_t *)s);
            for (int k = 0; k < 70; k++) {
                lg_vec3_t v = lg_vec3(rr_rng_range(&R.prng, -1, 1),
                                      rr_rng_range(&R.prng, -0.6f, 1.2f),
                                      rr_rng_range(&R.prng, -1, 1));
                v = lg_vec3_scale(lg_vec3_norm(v),
                                  rr_rng_range(&R.prng, 8.0f, 46.0f));
                float heat = rr_rng_f32(&R.prng);
                rr_particle_spawn(pos, v, rr_rng_range(&R.prng, 0.5f, 1.6f),
                                  rr_rng_range(&R.prng, 0.5f, 1.7f),
                                  1.0f, 0.35f + 0.5f * heat, 0.12f, true);
            }
        }
        R.prev_ship_state[i] = s->used ? s->state : RR_SHIP_DEAD;
    }

    /* missile smoke */
    for (int i = 0; i < RR_MAX_MISSILES; i++) {
        const rr_missile_t *m = &g->combat.missiles[i];
        if (!m->alive) continue;
        rr_particle_spawn(m->pos,
                          lg_vec3(rr_rng_range(&R.prng, -1, 1),
                                  rr_rng_range(&R.prng, 0, 2),
                                  rr_rng_range(&R.prng, -1, 1)),
                          0.8f, 1.1f, 0.75f, 0.72f, 0.68f, false);
    }

    /* integrate */
    for (int i = 0; i < RR_MAX_PARTICLES; i++) {
        rr_particle_t *p = &R.particles[i];
        if (!p->alive) continue;
        p->life -= dt;
        if (p->life <= 0.0f) { p->alive = false; continue; }
        if (p->gravity) p->vel.y -= 22.0f * dt;
        p->pos = lg_vec3_add(p->pos, lg_vec3_scale(p->vel, dt));
    }
}

/* ------------------------------------------------------------- sprites --- */

static int rr_emit_quad(rr_sprite_vert_t *out, int n, lg_vec3_t center,
                        lg_vec3_t axis_a, lg_vec3_t axis_b,
                        float r, float g, float b, float a) {
    if (n + 6 > RR_MAX_SPRITE_VERTS) return n;
    lg_vec3_t p0 = lg_vec3_add(lg_vec3_sub(center, axis_a), lg_vec3_neg(axis_b));
    lg_vec3_t p1 = lg_vec3_add(lg_vec3_add(center, axis_a), lg_vec3_neg(axis_b));
    lg_vec3_t p2 = lg_vec3_add(lg_vec3_add(center, axis_a), axis_b);
    lg_vec3_t p3 = lg_vec3_add(lg_vec3_sub(center, axis_a), axis_b);
    const float uv[4][2] = { {0,0},{1,0},{1,1},{0,1} };
    const lg_vec3_t pts[4] = { p0, p1, p2, p3 };
    const int order[6] = { 0, 1, 2, 0, 2, 3 };
    for (int i = 0; i < 6; i++) {
        const lg_vec3_t *p = &pts[order[i]];
        out[n++] = (rr_sprite_vert_t){
            { p->x, p->y, p->z },
            { uv[order[i]][0], uv[order[i]][1] },
            { r, g, b, a } };
    }
    return n;
}

/* ------------------------------------------------------------ uniforms --- */

typedef struct { float v[16]; } rr_ub4_t;
typedef struct { float v[32]; } rr_ub8_t;

static rr_ub4_t rr_pack_mat4(lg_mat4_t m) {
    rr_ub4_t u;
    memcpy(u.v, m.m, sizeof(u.v));
    return u;
}

static const float SUN_DIR[3] = { 0.45f, 0.62f, -0.35f };
static const float FOG_COLOR[3] = { 0.85f, 0.72f, 0.58f };
static const float FOG_DENSITY = 0.00115f;

static rr_ub4_t rr_pack_scene_fs(lg_vec3_t cam, float rim_ref, float time) {
    rr_ub4_t u = {{
        cam.x, cam.y, cam.z, FOG_DENSITY,
        SUN_DIR[0], SUN_DIR[1], SUN_DIR[2], time,
        FOG_COLOR[0], FOG_COLOR[1], FOG_COLOR[2], 0.0f,
        rim_ref, 0.0f, 0.0f, 0.0f,
    }};
    return u;
}

/* =============================================================== frame === */

void rr_render_reset_camera(const rr_game_t *g) {
    int slot = rr_game_camera_ship(g);
    if (slot < 0) {
        R.cam_pos = lg_vec3(0, 90, -60);
        R.cam_target = lg_vec3(0, 20, 100);
        return;
    }
    const rr_ship_t *s = &g->ships[slot];
    lg_vec3_t pos = rr_ship_pos(g->world, (rr_ship_t *)s);
    lg_quat_t rot = rr_ship_rot(g->world, (rr_ship_t *)s);
    lg_vec3_t fwd = rr_quat_fwd(rot);
    R.cam_pos = lg_vec3_add(pos, lg_vec3_add(lg_vec3_scale(fwd, -11.0f),
                                             lg_vec3(0, 3.4f, 0)));
    R.cam_target = lg_vec3_add(pos, lg_vec3_scale(fwd, 30.0f));
    R.cam_up = lg_vec3(0, 1, 0);
}

static void rr_update_camera(const rr_game_t *g, float aspect, float dt) {
    static int last_slot = -2;
    int slot = rr_game_camera_ship(g);
    if (slot != last_slot) {
        /* followed ship changed (death/respawn/mode): snap, don't swoop */
        last_slot = slot;
        rr_render_reset_camera(g);
    }
    if (slot >= 0) {
        const rr_ship_t *s = &g->ships[slot];
        lg_vec3_t pos = rr_ship_pos(g->world, (rr_ship_t *)s);
        lg_quat_t rot = rr_ship_rot(g->world, (rr_ship_t *)s);
        lg_vec3_t fwd = rr_quat_fwd(rot);
        lg_vec3_t sup = rr_quat_up(rot);

        lg_vec3_t want_pos = lg_vec3_add(pos,
            lg_vec3_add(lg_vec3_scale(fwd, -11.0f), lg_vec3_scale(sup, 3.4f)));
        lg_vec3_t want_tgt = lg_vec3_add(pos, lg_vec3_scale(fwd, 30.0f));

        float k = 1.0f - expf(-10.0f * dt);
        R.cam_pos = lg_vec3_lerp(R.cam_pos, want_pos, k);
        R.cam_target = lg_vec3_lerp(R.cam_target, want_tgt, 1.0f - expf(-16.0f * dt));

        /* partial bank-follow keeps the horizon readable */
        lg_vec3_t want_up = lg_vec3_norm(
            lg_vec3_lerp(lg_vec3(0, 1, 0), sup, 0.35f));
        R.cam_up = lg_vec3_norm(lg_vec3_lerp(R.cam_up, want_up, k));

        /* keep the camera out of the ground */
        float ground = rr_canyon_height(&g->canyon, R.cam_pos.x, R.cam_pos.z);
        if (R.cam_pos.y < ground + 1.2f) R.cam_pos.y = ground + 1.2f;

        float speed = lg_vec3_len(rr_ship_vel(g->world, (rr_ship_t *)s));
        float want_fov = 1.10f + 0.25f * rr_clampf(
            (speed - g_tune.speed_max) /
            (g_tune.speed_max * (g_tune.boost_mult - 1.0f) + 1.0f),
            0.0f, 1.0f);
        R.fov = rr_lerpf(R.fov, want_fov, k);
    }

    lg_mat4_t view = rr_mat4_look_at(R.cam_pos, R.cam_target, R.cam_up);
    lg_mat4_t proj = rr_mat4_perspective(R.fov, aspect, 0.5f, 2600.0f);
    R.view_proj = rr_mat4_mul(proj, view);
}

lg_vec3_t rr_render_cam_pos(void) { return R.cam_pos; }

bool rr_render_project(lg_vec3_t world, float w, float h,
                       float *sx, float *sy) {
    const float *m = R.view_proj.m;
    float cx = m[0]*world.x + m[4]*world.y + m[8]*world.z  + m[12];
    float cy = m[1]*world.x + m[5]*world.y + m[9]*world.z  + m[13];
    float cw = m[3]*world.x + m[7]*world.y + m[11]*world.z + m[15];
    if (cw <= 0.01f) return false;
    *sx = (cx / cw * 0.5f + 0.5f) * w;
    *sy = (1.0f - (cy / cw * 0.5f + 0.5f)) * h;
    return true;
}

static void rr_draw_object(lg_vec3_t pos, lg_quat_t rot, float scale,
                           int base, int count, lg_vec3_t color,
                           float emissive, lg_vec3_t cam, float rim_ref,
                           float time) {
    lg_mat4_t model = rr_mat4_model(pos, rot);
    if (scale != 1.0f) {
        lg_mat4_t sc = lg_mat4_scale(lg_vec3(scale, scale, scale));
        model = rr_mat4_mul(model, sc);
    }
    lg_mat4_t mvp = rr_mat4_mul(R.view_proj, model);

    rr_ub8_t vsu;
    memcpy(vsu.v, mvp.m, 16 * sizeof(float));
    memcpy(vsu.v + 16, model.m, 16 * sizeof(float));
    sg_apply_uniforms(0, &SG_RANGE(vsu));

    rr_ub4_t fsu = rr_pack_scene_fs(cam, rim_ref, time);
    fsu.v[12] = color.x; fsu.v[13] = color.y; fsu.v[14] = color.z;
    fsu.v[15] = emissive;
    sg_apply_uniforms(1, &SG_RANGE(fsu));

    sg_draw(base, count, 1);
}

static const lg_vec3_t TEAM_COLORS[6] = {
    { 0.20f, 0.65f, 0.95f },  /* player blue   */
    { 0.95f, 0.30f, 0.25f },  /* hostile red   */
    { 0.85f, 0.55f, 0.15f },
    { 0.55f, 0.85f, 0.25f },
    { 0.80f, 0.30f, 0.80f },
    { 0.90f, 0.80f, 0.25f },
};

void rr_render_frame(const rr_game_t *g, int width, int height, float dt_real) {
    if (!R.up) return;
    float aspect = (float)width / (float)(height > 0 ? height : 1);
    rr_update_camera(g, aspect, dt_real);
    rr_particles_step(g, dt_real);

    float rim_ref = g->canyon.rim_height_base;
    float time = g->time;
    lg_vec3_t cam = R.cam_pos;

    int cam_ci = (int)floorf(cam.z / RR_CHUNK_LEN);
    rr_request_chunks(g, cam_ci);

    sg_begin_pass(&(sg_pass){
        .action = {
            .colors[0] = { .load_action = SG_LOADACTION_CLEAR,
                           .clear_value = { FOG_COLOR[0], FOG_COLOR[1],
                                            FOG_COLOR[2], 1.0f } },
        },
        .swapchain = sglue_swapchain(),
    });

    /* --- terrain -------------------------------------------------------- */
    sg_apply_pipeline(R.pip_terrain);
    rr_ub4_t vp = rr_pack_mat4(R.view_proj);
    rr_ub4_t scene = rr_pack_scene_fs(cam, rim_ref, time);
    for (int i = 0; i < RR_RING_SLOTS; i++) {
        rr_chunk_slot_t *s = &R.slots[i];
        int st = atomic_load(&s->state);
        if (st == SLOT_READY) {
            sg_update_buffer(s->vbuf, &(sg_range){
                s->verts, RR_CHUNK_VERTS * sizeof(rr_terr_vert_t) });
            atomic_store(&s->state, SLOT_UPLOADED);
            st = SLOT_UPLOADED;
        }
        if (st != SLOT_UPLOADED) continue;
        if (s->ci < cam_ci - RR_CHUNKS_BACK || s->ci > cam_ci + RR_CHUNKS_AHEAD)
            continue;
        sg_apply_bindings(&(sg_bindings){
            .vertex_buffers[0] = s->vbuf,
            .index_buffer = R.terrain_ibuf,
        });
        sg_apply_uniforms(0, &SG_RANGE(vp));
        sg_apply_uniforms(1, &SG_RANGE(scene));
        sg_draw(0, RR_CHUNK_INDICES, 1);
    }

    /* --- objects -------------------------------------------------------- */
    sg_apply_pipeline(R.pip_object);
    sg_apply_bindings(&(sg_bindings){ .vertex_buffers[0] = R.mesh_vbuf });

    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        const rr_ship_t *s = &g->ships[i];
        if (!s->used || s->state != RR_SHIP_ALIVE) continue;
        lg_vec3_t color = TEAM_COLORS[s->team % 6];
        float em = 0.0f;
        if (s->invuln > 0.0f) {
            em = (sinf(time * 20.0f) > 0.0f) ? 0.8f : 0.0f;
        }
        rr_draw_object(rr_ship_pos(g->world, (rr_ship_t *)s),
                       rr_ship_rot(g->world, (rr_ship_t *)s), 1.0f,
                       R.ship_off, R.ship_cnt, color, em, cam, rim_ref, time);
    }

    for (int i = 0; i < RR_MAX_MISSILES; i++) {
        const rr_missile_t *m = &g->combat.missiles[i];
        if (!m->alive) continue;
        lg_vec3_t dir = lg_vec3_norm(m->vel);
        lg_quat_t rot = lg_quat_from_to(lg_vec3(0, 0, 1), dir);
        rr_draw_object(m->pos, rot, 1.0f, R.mis_off, R.mis_cnt,
                       lg_vec3(0.9f, 0.9f, 0.95f), 0.15f, cam, rim_ref, time);
    }

    const rr_sam_site_t *sites;
    int nsites = rr_combat_active_sites(&g->combat, &sites);
    for (int i = 0; i < nsites; i++) {
        float dz = sites[i].pos.z - cam.z;
        if (dz < -300.0f || dz > 1800.0f) continue;
        /* max lock across ships drives the site's threat glow */
        float hot = 0.0f;
        for (int si = 0; si < RR_MAX_SHIPS; si++) {
            if (sites[i].lock[si] > hot) hot = sites[i].lock[si];
        }
        lg_vec3_t col = lg_vec3_lerp(lg_vec3(0.45f, 0.45f, 0.48f),
                                     lg_vec3(1.0f, 0.15f, 0.1f), hot);
        rr_draw_object(sites[i].pos, lg_quat_identity(), 1.0f,
                       R.sam_off, R.sam_cnt, col, hot * 0.6f, cam, rim_ref,
                       time);
    }

    /* --- sprites (tracers + particles) ---------------------------------- */
    int n = 0;
    lg_vec3_t cam_fwd = lg_vec3_norm(lg_vec3_sub(R.cam_target, R.cam_pos));
    lg_vec3_t cam_right = lg_vec3_norm(lg_vec3_cross(cam_fwd, R.cam_up));
    lg_vec3_t cam_up2 = lg_vec3_cross(cam_right, cam_fwd);

    for (int i = 0; i < RR_MAX_PROJECTILES; i++) {
        const rr_projectile_t *p = &g->combat.projectiles[i];
        if (!p->alive) continue;
        lg_vec3_t dir = lg_vec3_norm(p->vel);
        lg_vec3_t along = lg_vec3_scale(dir, 3.2f);
        lg_vec3_t across = lg_vec3_scale(
            lg_vec3_norm(lg_vec3_cross(dir, cam_fwd)), 0.28f);
        n = rr_emit_quad(R.sprite_verts, n, p->pos, along, across,
                         1.0f, 0.85f, 0.35f, 1.0f);
    }

    for (int i = 0; i < RR_MAX_PARTICLES; i++) {
        const rr_particle_t *p = &R.particles[i];
        if (!p->alive) continue;
        float a = p->life / p->life0;
        lg_vec3_t ax = lg_vec3_scale(cam_right, p->size);
        lg_vec3_t ay = lg_vec3_scale(cam_up2, p->size);
        n = rr_emit_quad(R.sprite_verts, n, p->pos, ax, ay,
                         p->r, p->g, p->b, a * a);
    }

    if (n > 0) {
        sg_update_buffer(R.sprite_vbuf, &(sg_range){
            R.sprite_verts, (size_t)n * sizeof(rr_sprite_vert_t) });
        sg_apply_pipeline(R.pip_sprite);
        sg_apply_bindings(&(sg_bindings){ .vertex_buffers[0] = R.sprite_vbuf });
        sg_apply_uniforms(0, &SG_RANGE(vp));
        sg_draw(0, n, 1);
    }

    /* --- sky (last: depth test keeps it behind everything) --------------- */
    {
        float tanf2 = tanf(R.fov * 0.5f);
        rr_ub4_t sky = {{
            cam_right.x, cam_right.y, cam_right.z, tanf2 * aspect,
            cam_up2.x, cam_up2.y, cam_up2.z, tanf2,
            cam_fwd.x, cam_fwd.y, cam_fwd.z, 0.0f,
            SUN_DIR[0], SUN_DIR[1], SUN_DIR[2], 0.0f,
        }};
        sg_apply_pipeline(R.pip_sky);
        sg_apply_bindings(&(sg_bindings){ .vertex_buffers[0] = R.sky_vbuf });
        sg_apply_uniforms(0, &SG_RANGE(sky));
        sg_draw(0, 3, 1);
    }

    /* Pass intentionally left open: the caller layers imgui (HUD) on top and
     * then ends the pass + commits. */
}
