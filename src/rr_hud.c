#include "rr_hud.h"
#include "rr_render.h"

#include <stdio.h>

#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"

rr_hud_state_t g_hud;

void rr_hud_init(void) {
    g_hud = (rr_hud_state_t){
        .show_tuning = false,
        .invert_y = false,
        .mouse_sens = 1.0f,
        .request_quit = false,
    };
}

static ImU32 rr_col(float r, float g, float b, float a) {
    return igGetColorU32_Vec4((ImVec4){ r, g, b, a });
}

/* ------------------------------------------------------------------ menu */

static void rr_hud_menu(rr_game_t *g, int width, int height) {
    ImGuiIO *io = igGetIO_Nil();
    (void)io;
    igSetNextWindowPos((ImVec2){ width * 0.5f, height * 0.42f },
                       ImGuiCond_Always, (ImVec2){ 0.5f, 0.5f });
    igSetNextWindowSize((ImVec2){ 380, 0 }, ImGuiCond_Always);
    igBegin("##menu", NULL,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove);

    igPushFont(NULL, 32.0f);
    igText("R I M R U N N E R");
    igPopFont();
    igTextDisabled("Stay below the rim. The canyon is cover.");
    igSpacing(); igSeparator(); igSpacing();

    ImVec2 bsz = { -1.0f, 44.0f };
    if (igButton("CHASE  —  runner vs seeker", bsz)) {
        rr_game_start_chase(g, true);
        rr_render_reset_camera(g);
    }
    if (igButton("WAVE ASSAULT  —  solo survival", bsz)) {
        rr_game_start_waves(g);
        rr_render_reset_camera(g);
    }
    if (igButton("ATTRACT  —  watch the bots", bsz)) {
        rr_game_start_chase(g, false);
        rr_render_reset_camera(g);
    }
    igSpacing();
    igCheckbox("Invert mouse Y", &g_hud.invert_y);
    igSliderFloat("Sensitivity", &g_hud.mouse_sens, 0.3f, 3.0f, "%.1f", 0);
    igSpacing();
    if (igButton("QUIT", (ImVec2){ -1.0f, 30.0f })) {
        g_hud.request_quit = true;
    }
    igTextDisabled("Mouse steer / W-S throttle / SPACE fire");
    igTextDisabled("SHIFT boost / ESC pause / F1 tuning");
    igEnd();
}

/* ----------------------------------------------------------------- flight */

static void rr_hud_flight(rr_game_t *g, int width, int height) {
    int slot = g->player_slot;
    if (slot < 0 || !g->ships[slot].used) return;
    rr_ship_t *s = &g->ships[slot];
    ImDrawList *dl = igGetForegroundDrawList_Nil();
    float cx = width * 0.5f, cy = height * 0.5f;

    /* crosshair */
    ImU32 ch_col = rr_col(0.9f, 0.95f, 1.0f, 0.7f);
    ImDrawList_AddCircle(dl, (ImVec2){ cx, cy }, 10.0f, ch_col, 24, 1.5f);
    ImDrawList_AddLine(dl, (ImVec2){ cx - 18, cy }, (ImVec2){ cx - 12, cy }, ch_col, 1.5f);
    ImDrawList_AddLine(dl, (ImVec2){ cx + 12, cy }, (ImVec2){ cx + 18, cy }, ch_col, 1.5f);
    ImDrawList_AddLine(dl, (ImVec2){ cx, cy - 18 }, (ImVec2){ cx, cy - 12 }, ch_col, 1.5f);

    lg_vec3_t pos = rr_ship_pos(g->world, s);
    float ground = rr_canyon_height(&g->canyon, pos.x, pos.z);
    float rim = rr_canyon_rim_y(&g->canyon, pos.z);
    float speed = s->speed;

    /* left block: speed + altitude */
    char buf[128];
    igSetNextWindowPos((ImVec2){ 18, height - 116.0f }, ImGuiCond_Always,
                       (ImVec2){ 0, 0 });
    igBegin("##flight", NULL,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_NoBackground);
    igPushFont(NULL, 26.0f);
    snprintf(buf, sizeof buf, "%3.0f m/s", speed);
    igText("%s", buf);
    igPopFont();
    igText("AGL %3.0f m", pos.y - ground);
    if (s->invuln > 0.0f) igTextColored((ImVec4){0.4f,0.9f,1.0f,1}, "SHIELDED");
    igEnd();

    /* rim clearance bar (right edge): how close to the SAM ceiling */
    {
        float margin = rim - g_tune.rim_margin;
        float frac = rr_clampf((margin - pos.y) / 40.0f, 0.0f, 1.0f);
        float bx = width - 34.0f, by0 = height * 0.25f, by1 = height * 0.75f;
        ImDrawList_AddRectFilled(dl, (ImVec2){ bx, by0 },
                                 (ImVec2){ bx + 10, by1 },
                                 rr_col(0, 0, 0, 0.35f), 3.0f, 0);
        float y = by1 - (by1 - by0) * frac;
        ImU32 c = frac > 0.35f ? rr_col(0.3f, 0.9f, 0.4f, 0.9f)
                : frac > 0.12f ? rr_col(0.95f, 0.8f, 0.2f, 0.9f)
                               : rr_col(1.0f, 0.2f, 0.15f, 1.0f);
        ImDrawList_AddRectFilled(dl, (ImVec2){ bx, y },
                                 (ImVec2){ bx + 10, by1 }, c, 3.0f, 0);
        ImDrawList_AddText_Vec2(dl, (ImVec2){ bx - 22, by0 - 18 },
                                rr_col(1, 1, 1, 0.7f), "RIM", NULL);
        if (s->exposure > 0.0f) {
            ImDrawList_AddText_Vec2(dl, (ImVec2){ bx - 68, by0 - 36 },
                                    rr_col(1, 0.25f, 0.2f, 1.0f),
                                    "EXPOSED", NULL);
        }
    }

    /* SAM warning */
    if (s->sam_warn > 0.02f && s->state == RR_SHIP_ALIVE) {
        bool flash = fmodf(g->time * 6.0f, 1.0f) < 0.6f;
        if (flash || s->sam_warn < 0.99f) {
            ImU32 c = s->sam_warn >= 0.99f
                ? rr_col(1.0f, 0.1f, 0.1f, 1.0f)
                : rr_col(1.0f, 0.6f, 0.15f, 0.9f);
            const char *txt = s->sam_warn >= 0.99f ? "!! SAM LOCK !!"
                                                   : "SAM TRACKING";
            igPushFont(NULL, 30.0f);
            ImVec2 ts = igCalcTextSize(txt, NULL, false, 0.0f);
            igPopFont();
            ImDrawList_AddText_Vec2(dl, (ImVec2){ cx - ts.x * 0.5f, cy - 120 },
                                    c, txt, NULL);
            /* draw with default font size via drawlist — acceptable */
        }
        /* lock progress arc */
        ImDrawList_PathArcTo(dl, (ImVec2){ cx, cy }, 26.0f,
                             -1.5708f, -1.5708f + 6.2832f * s->sam_warn, 32);
        ImDrawList_PathStroke(dl, rr_col(1.0f, 0.4f, 0.2f, 0.9f), 3.0f, 0);
    }

    /* opponent marker (chase) / enemy markers (waves) */
    for (int i = 0; i < RR_MAX_SHIPS; i++) {
        if (i == slot) continue;
        const rr_ship_t *o = &g->ships[i];
        if (!o->used || o->state != RR_SHIP_ALIVE) continue;
        float sx, sy;
        lg_vec3_t op = rr_ship_pos(g->world, (rr_ship_t *)o);
        if (rr_render_project(op, (float)width, (float)height, &sx, &sy)) {
            bool is_prey = (g->mode == RR_MODE_CHASE &&
                            g->ships[slot].role == RR_ROLE_SEEKER);
            ImU32 c = is_prey ? rr_col(0.4f, 1.0f, 0.5f, 0.9f)
                              : rr_col(1.0f, 0.35f, 0.3f, 0.9f);
            ImDrawList_AddRect(dl, (ImVec2){ sx - 14, sy - 14 },
                               (ImVec2){ sx + 14, sy + 14 }, c, 2.0f, 1.8f, 0);
            float d = lg_vec3_dist(pos, op);
            snprintf(buf, sizeof buf, "%.0fm", d);
            ImDrawList_AddText_Vec2(dl, (ImVec2){ sx + 18, sy - 7 }, c, buf,
                                    NULL);
        }
    }
}

/* ------------------------------------------------------------ score/mode */

static void rr_hud_score(rr_game_t *g, int width, int height) {
    (void)height;
    igSetNextWindowPos((ImVec2){ width * 0.5f, 14.0f }, ImGuiCond_Always,
                       (ImVec2){ 0.5f, 0 });
    igBegin("##score", NULL,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);

    if (g->mode == RR_MODE_CHASE) {
        const char *role = "";
        if (g->player_slot >= 0) {
            role = g->ships[g->player_slot].role == RR_ROLE_RUNNER
                 ? "RUNNER — survive"
                 : "SEEKER — hunt";
        }
        igText("%s", role);
        igSeparator();
        igText("YOU %d   :   %d BOT",
               g->player_slot >= 0 ? g->score[g->player_slot] : g->score[0],
               g->player_slot >= 0
                   ? g->score[g->player_slot == g->chase_a ? g->chase_b
                                                           : g->chase_a]
                   : g->score[1]);
        igTextDisabled("first to %d", g_tune.score_win);
    } else if (g->mode == RR_MODE_WAVES) {
        igText("WAVE %d    SCORE %d    LIVES %d", g->wave, g->wave_score,
               g->lives);
    }
    igEnd();

    /* message feed */
    igSetNextWindowPos((ImVec2){ width * 0.5f, 110.0f }, ImGuiCond_Always,
                       (ImVec2){ 0.5f, 0 });
    igBegin("##msgs", NULL,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_NoBackground);
    for (int i = 0; i < RR_MSG_MAX; i++) {
        if (g->messages[i].ttl <= 0.0f) continue;
        float a = rr_clampf(g->messages[i].ttl, 0.0f, 1.0f);
        igTextColored((ImVec4){ 1.0f, 0.95f, 0.8f, a }, "%s",
                      g->messages[i].text);
    }
    igEnd();
}

/* -------------------------------------------------------- pause/results */

static void rr_hud_pause(rr_game_t *g, int width, int height) {
    igSetNextWindowPos((ImVec2){ width * 0.5f, height * 0.5f },
                       ImGuiCond_Always, (ImVec2){ 0.5f, 0.5f });
    igBegin("##pause", NULL,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_AlwaysAutoResize);
    igText("PAUSED");
    igSeparator();
    if (igButton("Resume (ESC)", (ImVec2){ 220, 36 })) g->paused = false;
    if (igButton("Back to menu", (ImVec2){ 220, 36 })) rr_game_to_menu(g);
    igEnd();
}

static void rr_hud_results(rr_game_t *g, int width, int height) {
    igSetNextWindowPos((ImVec2){ width * 0.5f, height * 0.45f },
                       ImGuiCond_Always, (ImVec2){ 0.5f, 0.5f });
    igBegin("##results", NULL,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_AlwaysAutoResize);
    igPushFont(NULL, 28.0f);
    if (g->winner >= 0) {
        bool player_won = g->winner == g->player_slot;
        igText(g->player_slot < 0 ? "MATCH OVER"
               : player_won ? "YOU WIN" : "YOU LOSE");
    } else {
        igText("CANYON KEEPS YOU");
    }
    igPopFont();
    igSeparator();
    if (g->mode == RR_MODE_RESULTS && g->wave > 0) {
        igText("Reached wave %d — score %d", g->wave, g->wave_score);
    }
    if (igButton("Back to menu", (ImVec2){ 240, 40 })) rr_game_to_menu(g);
    igEnd();
}

/* ------------------------------------------------------------- tuning --- */

static void rr_hud_tuning(void) {
    igSetNextWindowSize((ImVec2){ 360, 520 }, ImGuiCond_Once);
    igBegin("Tuning (F1)", &g_hud.show_tuning, 0);
    if (igButton("Reset defaults", (ImVec2){ -1, 0 })) rr_tune_reset();

    if (igCollapsingHeader_TreeNodeFlags("Flight", ImGuiTreeNodeFlags_DefaultOpen)) {
        igSliderFloat("speed max", &g_tune.speed_max, 60, 220, "%.0f", 0);
        igSliderFloat("speed min", &g_tune.speed_min, 15, 60, "%.0f", 0);
        igSliderFloat("boost x", &g_tune.boost_mult, 1.0f, 2.2f, "%.2f", 0);
        igSliderFloat("accel", &g_tune.accel, 10, 140, "%.0f", 0);
        igSliderFloat("pitch rate", &g_tune.pitch_rate, 0.5f, 4.0f, "%.2f", 0);
        igSliderFloat("roll rate", &g_tune.roll_rate, 0.5f, 6.0f, "%.2f", 0);
        igSliderFloat("gravity sag", &g_tune.gravity_sag, 0, 20, "%.1f", 0);
    }
    if (igCollapsingHeader_TreeNodeFlags("SAMs", 0)) {
        igSliderFloat("range", &g_tune.sam_range, 200, 2000, "%.0f", 0);
        igSliderFloat("lock time", &g_tune.sam_lock_time, 0.3f, 5.0f, "%.1f", 0);
        igSliderFloat("cooldown", &g_tune.sam_cooldown, 1.0f, 12.0f, "%.1f", 0);
        igSliderFloat("missile speed", &g_tune.sam_missile_speed, 60, 400, "%.0f", 0);
        igSliderFloat("missile turn", &g_tune.sam_missile_turn, 0.5f, 10.0f, "%.1f", 0);
        igSliderFloat("fuse radius", &g_tune.sam_fuse_radius, 2, 20, "%.1f", 0);
        igSliderFloat("rim margin", &g_tune.rim_margin, 0, 20, "%.1f", 0);
    }
    if (igCollapsingHeader_TreeNodeFlags("Guns", 0)) {
        igSliderFloat("muzzle speed", &g_tune.gun_speed, 150, 800, "%.0f", 0);
        igSliderFloat("fire rate", &g_tune.gun_rate, 2, 20, "%.1f", 0);
        igSliderFloat("hit radius", &g_tune.gun_hit_radius, 1, 8, "%.1f", 0);
    }
    igEnd();
}

/* ------------------------------------------------------------------ main */

void rr_hud_frame(rr_game_t *g, int width, int height) {
    switch (g->mode) {
    case RR_MODE_MENU:
        rr_hud_menu(g, width, height);
        break;
    case RR_MODE_CHASE:
    case RR_MODE_WAVES:
        rr_hud_flight(g, width, height);
        rr_hud_score(g, width, height);
        if (g->paused) rr_hud_pause(g, width, height);
        break;
    case RR_MODE_RESULTS:
        rr_hud_results(g, width, height);
        break;
    }
    if (g_hud.show_tuning) rr_hud_tuning();
}
