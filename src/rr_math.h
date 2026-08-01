/* Math layer on top of lagrange: the mat4 pieces the renderer needs
 * (multiply, perspective, look-at, rigid inverse) plus value noise / fbm for
 * terrain. lagrange's math.h supplies vec3/quat/mat4 storage (column-major)
 * and the basic constructors; its camera.h is unfinished upstream so the
 * camera matrices live here instead. */

#ifndef RR_MATH_H
#define RR_MATH_H

#include "rr_common.h"

#include <lagrange/types.h>
#include <lagrange/math.h>

/* --- mat4 (column-major, matching lagrange + OpenGL) ----------------------- */

static inline lg_mat4_t rr_mat4_mul(lg_mat4_t a, lg_mat4_t b) {
    lg_mat4_t r;
    for (int c = 0; c < 4; c++) {
        for (int row = 0; row < 4; row++) {
            r.m[c * 4 + row] =
                a.m[0 * 4 + row] * b.m[c * 4 + 0] +
                a.m[1 * 4 + row] * b.m[c * 4 + 1] +
                a.m[2 * 4 + row] * b.m[c * 4 + 2] +
                a.m[3 * 4 + row] * b.m[c * 4 + 3];
        }
    }
    return r;
}

static inline lg_mat4_t rr_mat4_perspective(float fovy_rad, float aspect,
                                            float znear, float zfar) {
    float f = 1.0f / tanf(fovy_rad * 0.5f);
    lg_mat4_t m = {{0}};
    m.m[0]  = f / aspect;
    m.m[5]  = f;
    m.m[10] = (zfar + znear) / (znear - zfar);
    m.m[11] = -1.0f;
    m.m[14] = (2.0f * zfar * znear) / (znear - zfar);
    return m;
}

static inline lg_mat4_t rr_mat4_look_at(lg_vec3_t eye, lg_vec3_t target,
                                        lg_vec3_t up) {
    lg_vec3_t f = lg_vec3_norm(lg_vec3_sub(target, eye)); /* view forward */
    lg_vec3_t s = lg_vec3_norm(lg_vec3_cross(f, up));     /* right */
    lg_vec3_t u = lg_vec3_cross(s, f);                    /* corrected up */
    lg_mat4_t m = lg_mat4_identity();
    m.m[0] = s.x;  m.m[4] = s.y;  m.m[8]  = s.z;
    m.m[1] = u.x;  m.m[5] = u.y;  m.m[9]  = u.z;
    m.m[2] = -f.x; m.m[6] = -f.y; m.m[10] = -f.z;
    m.m[12] = -lg_vec3_dot(s, eye);
    m.m[13] = -lg_vec3_dot(u, eye);
    m.m[14] =  lg_vec3_dot(f, eye);
    m.m[3] = 0.0f; m.m[7] = 0.0f; m.m[11] = 0.0f; m.m[15] = 1.0f;
    return m;
}

/* Inverse of a rotation+translation matrix (no scale). */
static inline lg_mat4_t rr_mat4_inv_rigid(lg_mat4_t m) {
    lg_mat4_t r = lg_mat4_identity();
    /* transpose rotation */
    r.m[0] = m.m[0]; r.m[4] = m.m[1]; r.m[8]  = m.m[2];
    r.m[1] = m.m[4]; r.m[5] = m.m[5]; r.m[9]  = m.m[6];
    r.m[2] = m.m[8]; r.m[6] = m.m[9]; r.m[10] = m.m[10];
    /* -R^T * t */
    float tx = m.m[12], ty = m.m[13], tz = m.m[14];
    r.m[12] = -(r.m[0] * tx + r.m[4] * ty + r.m[8]  * tz);
    r.m[13] = -(r.m[1] * tx + r.m[5] * ty + r.m[9]  * tz);
    r.m[14] = -(r.m[2] * tx + r.m[6] * ty + r.m[10] * tz);
    return r;
}

/* Standard column-major rotation matrix from a unit quaternion.
 * (lagrange's lg_mat4_rotation stores the TRANSPOSE of this — its column 0
 * for a +Z rotation is (cos, -sin, 0) — so we build our own and use it
 * consistently for body axes, model matrices, and rendering.) */
static inline lg_mat4_t rr_mat4_from_quat(lg_quat_t q) {
    lg_quat_t n = lg_quat_norm(q);
    float xx = n.x * n.x, yy = n.y * n.y, zz = n.z * n.z;
    float xy = n.x * n.y, xz = n.x * n.z, yz = n.y * n.z;
    float wx = n.w * n.x, wy = n.w * n.y, wz = n.w * n.z;
    lg_mat4_t m = {{
        1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz),        2.0f * (xz - wy),        0.0f,
        2.0f * (xy - wz),        1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx),        0.0f,
        2.0f * (xz + wy),        2.0f * (yz - wx),        1.0f - 2.0f * (xx + yy), 0.0f,
        0.0f,                    0.0f,                    0.0f,                    1.0f
    }};
    return m;
}

static inline lg_mat4_t rr_mat4_model(lg_vec3_t pos, lg_quat_t rot) {
    lg_mat4_t m = rr_mat4_from_quat(rot);
    m.m[12] = pos.x; m.m[13] = pos.y; m.m[14] = pos.z;
    return m;
}

/* Body axes in world space. Ship model space: +Z nose, +Y canopy, +X right. */
static inline lg_vec3_t rr_quat_fwd(lg_quat_t q) {
    lg_mat4_t r = rr_mat4_from_quat(q);
    return lg_vec3(r.m[8], r.m[9], r.m[10]);
}

static inline lg_vec3_t rr_quat_up(lg_quat_t q) {
    lg_mat4_t r = rr_mat4_from_quat(q);
    return lg_vec3(r.m[4], r.m[5], r.m[6]);
}

static inline lg_vec3_t rr_quat_right(lg_quat_t q) {
    lg_mat4_t r = rr_mat4_from_quat(q);
    return lg_vec3(r.m[0], r.m[1], r.m[2]);
}

/* --- value noise / fbm ------------------------------------------------------ */

static inline float rr_vnoise2(float x, float z, uint32_t seed) {
    float fx = floorf(x), fz = floorf(z);
    int32_t ix = (int32_t)fx, iz = (int32_t)fz;
    float tx = x - fx, tz = z - fz;
    float sx = tx * tx * (3.0f - 2.0f * tx);
    float sz = tz * tz * (3.0f - 2.0f * tz);
    float a = rr_hash_f32(ix,     iz,     seed);
    float b = rr_hash_f32(ix + 1, iz,     seed);
    float c = rr_hash_f32(ix,     iz + 1, seed);
    float d = rr_hash_f32(ix + 1, iz + 1, seed);
    return rr_lerpf(rr_lerpf(a, b, sx), rr_lerpf(c, d, sx), sz);
}

/* Fractal Brownian motion, ~[0,1]. */
static inline float rr_fbm2(float x, float z, uint32_t seed, int octaves) {
    float sum = 0.0f, amp = 0.5f, freq = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; i++) {
        sum += amp * rr_vnoise2(x * freq, z * freq, seed + (uint32_t)i * 101u);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.02f;
    }
    return sum / norm;
}

#endif /* RR_MATH_H */
