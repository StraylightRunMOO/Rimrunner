/* Single translation unit holding the sokol + sokol_imgui implementations.
 * This is the "vendored bridge": sokol headers and cimgui are fetched by CMake,
 * and this one C file wires them together against the GL 3.3 core backend
 * (cross-platform: WGL on Windows, GLX on Linux — no sokol-shdc toolchain
 * required since our shaders are hand-written GLSL 330). */

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#define SOKOL_IMPL
#define SOKOL_GLCORE
#include "sokol_log.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"
#include "sokol_time.h"

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#define SOKOL_IMGUI_IMPL
#include "sokol_imgui.h"
