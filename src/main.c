/* Rimrunner — canyon chase shooter.
 *
 * Lifecycle order matters:
 *   init:    memento -> jobs (suspenders thread) -> game -> render -> hud
 *   cleanup: render -> game -> jobs LAST (suspenders_shutdown also tears down
 *            memento, so nothing may allocate after it).
 *
 * The sim runs at a fixed 120 Hz regardless of display rate; rendering reads
 * whatever the latest sim state is. */

#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"
#include "sokol_log.h"
#include "sokol_time.h"

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "sokol_imgui.h"

#include "memento.h"

#include "rr_game.h"
#include "rr_render.h"
#include "rr_hud.h"
#include "rr_jobs.h"

static struct {
    rr_game_t game;
    uint64_t  last_ticks;
    float     accumulator;

    /* virtual stick driven by mouse deltas; decays back to center */
    float stick_x, stick_y;
    float throttle;
    bool  key_fire, key_boost;
    float key_yaw;
    bool  mouse_locked;
} app;

static bool rr_in_flight(void) {
    return (app.game.mode == RR_MODE_CHASE || app.game.mode == RR_MODE_WAVES)
        && !app.game.paused;
}

static void rr_sync_mouse_lock(void) {
    bool want = rr_in_flight() && app.game.player_slot >= 0;
    if (want != app.mouse_locked) {
        sapp_lock_mouse(want);
        app.mouse_locked = want;
    }
}

static void init(void) {
    memento_init();
    rr_jobs_init();          /* soft-fails to inline chunk builds */

    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = slog_func,
    });
    simgui_setup(&(simgui_desc_t){ .logger.func = slog_func });
    stm_setup();

    rr_game_init(&app.game, 20260801u);
    rr_render_init();
    rr_hud_init();
    rr_render_reset_camera(&app.game);
    app.throttle = 0.7f;
    app.last_ticks = stm_now();
}

static void frame(void) {
    const int width = sapp_width(), height = sapp_height();
    float dt = (float)stm_sec(stm_laptime(&app.last_ticks));
    if (dt > 0.25f) dt = 0.25f; /* debugger / hitch guard */

    simgui_new_frame(&(simgui_frame_desc_t){
        .width = width, .height = height,
        .delta_time = dt, .dpi_scale = sapp_dpi_scale(),
    });

    /* --- input -> sim ---------------------------------------------------- */
    rr_input_t in = {
        .pitch = rr_clampf(app.stick_y, -1.0f, 1.0f),
        .roll  = rr_clampf(app.stick_x, -1.0f, 1.0f),
        .yaw   = app.key_yaw,
        .throttle = app.throttle,
        .fire  = app.key_fire,
        .boost = app.key_boost,
    };

    /* stick self-centering */
    float decay = expf(-6.5f * dt);
    app.stick_x *= decay;
    app.stick_y *= decay;

    app.accumulator += dt;
    int guard = 0;
    while (app.accumulator >= RR_FIXED_DT && guard++ < 12) {
        rr_game_step(&app.game, &in);
        app.accumulator -= RR_FIXED_DT;
    }

    rr_sync_mouse_lock();

    /* --- draw ------------------------------------------------------------ */
    rr_render_frame(&app.game, width, height, dt);
    rr_hud_frame(&app.game, width, height);
    simgui_render();
    sg_end_pass();
    sg_commit();

    if (g_hud.request_quit) {
        sapp_request_quit();
    }
}

static void event(const sapp_event *ev) {
    /* When a menu-ish screen is up, imgui owns the mouse. */
    bool ui_mode = !rr_in_flight();
    if (simgui_handle_event(ev) && ui_mode) return;

    switch (ev->type) {
    case SAPP_EVENTTYPE_MOUSE_MOVE:
        if (app.mouse_locked) {
            float s = 0.0035f * g_hud.mouse_sens;
            app.stick_x += ev->mouse_dx * s;
            float ypitch = -ev->mouse_dy * s;
            app.stick_y += g_hud.invert_y ? -ypitch : ypitch;
        }
        break;

    case SAPP_EVENTTYPE_MOUSE_DOWN:
        if (ev->mouse_button == SAPP_MOUSEBUTTON_LEFT) app.key_fire = true;
        break;
    case SAPP_EVENTTYPE_MOUSE_UP:
        if (ev->mouse_button == SAPP_MOUSEBUTTON_LEFT) app.key_fire = false;
        break;

    case SAPP_EVENTTYPE_KEY_DOWN:
        if (ev->key_repeat) break;
        switch (ev->key_code) {
        case SAPP_KEYCODE_SPACE:      app.key_fire = true; break;
        case SAPP_KEYCODE_LEFT_SHIFT: app.key_boost = true; break;
        case SAPP_KEYCODE_A:          app.key_yaw = -1.0f; break;
        case SAPP_KEYCODE_D:          app.key_yaw = 1.0f; break;
        case SAPP_KEYCODE_F1:         g_hud.show_tuning = !g_hud.show_tuning; break;
        case SAPP_KEYCODE_ESCAPE:
            if (app.game.mode == RR_MODE_CHASE ||
                app.game.mode == RR_MODE_WAVES) {
                app.game.paused = !app.game.paused;
            }
            break;
        default: break;
        }
        break;

    case SAPP_EVENTTYPE_KEY_UP:
        switch (ev->key_code) {
        case SAPP_KEYCODE_SPACE:      app.key_fire = false; break;
        case SAPP_KEYCODE_LEFT_SHIFT: app.key_boost = false; break;
        case SAPP_KEYCODE_A:
            if (app.key_yaw < 0.0f) app.key_yaw = 0.0f;
            break;
        case SAPP_KEYCODE_D:
            if (app.key_yaw > 0.0f) app.key_yaw = 0.0f;
            break;
        default: break;
        }
        break;

    default: break;
    }

    /* throttle: W/S held (continuous, so handle outside key_repeat guard) */
    if (ev->type == SAPP_EVENTTYPE_KEY_DOWN) {
        if (ev->key_code == SAPP_KEYCODE_W) app.throttle = 1.0f;
        if (ev->key_code == SAPP_KEYCODE_S) app.throttle = 0.15f;
    } else if (ev->type == SAPP_EVENTTYPE_KEY_UP) {
        if (ev->key_code == SAPP_KEYCODE_W || ev->key_code == SAPP_KEYCODE_S) {
            app.throttle = 0.7f;
        }
    }
}

static void cleanup(void) {
    rr_render_shutdown();
    rr_game_shutdown(&app.game);
    simgui_shutdown();
    sg_shutdown();
    rr_jobs_shutdown();   /* LAST: takes memento down with it */
}

sapp_desc sokol_main(int argc, char *argv[]) {
    (void)argc; (void)argv;
    return (sapp_desc){
        .init_cb = init,
        .frame_cb = frame,
        .event_cb = event,
        .cleanup_cb = cleanup,
        .width = 1440,
        .height = 810,
        .sample_count = 4,
        .window_title = "Rimrunner",
        .icon.sokol_default = true,
        .logger.func = slog_func,
    };
}
