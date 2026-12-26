#include "hud.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "endings.h"
#include "game.h"
#include "items.h"

static char g_prompt[96];

void hud_prompt(const char *text) { str_copy(g_prompt, text, sizeof(g_prompt)); }

static int g_hand;
static vec3 g_hand_at;

void hud_hand(int kind, vec3 at)
{
    if (g_hand && kind == 2) return;
    g_hand = kind;
    g_hand_at = at;
}

static void draw_hand(void)
{
    static const Tex *h1, *h2;
    vec3 eye, d;
    float pitch, yaw, roll, yv, pv;
    const float sz = 48.0f;
    if (!h1) { h1 = img_get("gfx/handsymbol.png", TEXF_CLAMP | TEXF_NOMIP); h2 = img_get("gfx/handsymbol2.png", TEXF_CLAMP | TEXF_NOMIP); }
    if (g_hand == 3) { ui_image(h1, 480.0f - sz / 2, 272.0f - sz / 2, sz, sz, COL_WHITE); return; }
    player_camera(&eye, &pitch, &yaw, &roll);
    d = v3sub(g_hand_at, eye);
    yv = wrap_angle(yaw - point_yaw(eye, g_hand_at));
    if (yv > 90.0f && yv <= 180.0f) yv = 90.0f;
    if (yv > 180.0f && yv < 270.0f) yv = 270.0f;
    pv = wrap_angle(pitch - atan2f(-d.y, sqrtf(d.x * d.x + d.z * d.z)) * RAD2DEG);
    if (pv > 90.0f && pv <= 180.0f) pv = 90.0f;
    if (pv > 180.0f && pv < 270.0f) pv = 270.0f;
    ui_image(g_hand == 1 ? h1 : h2, 480.0f + sinf(yv * DEG2RAD) * 320.0f - sz / 2, 272.0f - sinf(pv * DEG2RAD) * (544.0f / 3.0f) - sz / 2,
             sz, sz, COL_WHITE);
}

static void meter(float x, float y, float frac, const Tex *icon, const Tex *seg, Col c)
{
    int i, n;
    const float w = 154.0f, h = 16.0f;
    ui_frame(x, y, w, h, 1.0f, COL_WHITE);
    n = (int)(((w - 2.0f) * clampf(frac, 0.0f, 1.0f)) / 7.5f);
    for (i = 0; i < n; i++) ui_image(seg, x + 2.0f + 7.5f * (float)i, y + 2.0f, 6.0f, h - 4.0f, c);
    if (icon) {

        ui_rect(x - 38.0f, y - 6.0f, 28.0f, 28.0f, col4(0, 0, 0, 255));
        ui_frame(x - 39.0f, y - 7.0f, 30.0f, 30.0f, 1.0f, COL_WHITE);
        ui_image(icon, x - 38.0f, y - 6.0f, 28.0f, 28.0f, COL_WHITE);
    }
}

static void hud_view_overlays(void)
{
    Player *p = &G.pl;
    if (p->kill_timer < -360.0f) return;
    if (p->infect > 0) {
        float ms = (float)fmod(G.time * 1000.0, 720000.0);
        float a = p->infect < 93.0f ? minf(((p->infect * 0.2f) * (p->infect * 0.2f)) / 1000.0f, 0.5f) * (sinf(ms / 8.0f * DEG2RAD) + 2.0f)
                                    : 0.5f * (sinf(ms / (p->infect < 94.7f ? 8.0f : 5.0f) * DEG2RAD) + 2.0f);
        ui_blend_add(1);
        ui_image(img_get("gfx/hud/infectoverlay.jpg", TEXF_CLAMP | TEXF_NOMIP), 0, 0, 960, 544, col4(255, 255, 255, (int)(clampf(a, 0, 1) * 255.0f)));
        ui_blend_add(0);
    }
}

int hud_dark_alpha(void)
{
    Player *p = &G.pl;
    float a = p->dark;
    if (p->kill_timer < 0) a = maxf(a, minf(-p->kill_timer / 400.0f, 1.0f));
    return a > 0.0f ? (int)(clampf(a, 0, 1) * 255.0f) : 0;
}

static int g_dark_folded;
int hud_dark_foldable(void)
{
#ifndef __vita__
    if (getenv("SCP_NOCOMPOSITE")) return 0;
#endif
    return !G.wearing_nvg && !(G.pl.infect > 0 && G.pl.kill_timer >= -360.0f);
}
void hud_dark_fold(void) { g_dark_folded = 1; }

void hud_blink_overlay(void)
{
    Player *p = &G.pl;
    int a = hud_dark_alpha();
    if (a > 0 && !g_dark_folded) ui_rect(0, 0, 960, 544, col4(0, 0, 0, a));
    g_dark_folded = 0;
    if (p->light_flash > 0) {
        ui_rect(0, 0, 960, 544, col4(255, 255, 255, (int)(clampf(p->light_flash, 0, 1) * 255.0f)));
        p->light_flash -= G.dt * 0.5f;
    }
}

void hud_view_dark(void)
{
    hud_view_overlays();
    hud_blink_overlay();
}

/* a message centred at y 422, long ones wrapped upwards so they stay on the screen */
static void message(const char *s, int a)
{
    char line[8][128];
    int n = 0, i;
    while (*s && n < 8) {
        int k = 0, sp = 0;
        while (s[k] && k < 127) {
            line[n][k] = s[k];
            line[n][k + 1] = 0;
            if (text_width(FONT_MSG, line[n]) > 560.0f && sp) { k = sp; break; }
            if (s[k] == ' ') sp = k;
            k++;
        }
        line[n][k] = 0;
        s += k;
        while (*s == ' ') s++;
        n++;
    }
    for (i = 0; i < n; i++) {
        float y = 422.0f - (float)(n - 1 - i) * (text_height(FONT_MSG) + 2.0f);
        text_draw(FONT_MSG, 481, y + 1, line[i], col4(0, 0, 0, a), 1);
        text_draw(FONT_MSG, 480, y, line[i], col4(255, 255, 255, a), 1);
    }
}

void hud_draw(float fps)
{
    Player *p = &G.pl;
    static const Tex *blink_icon, *blink_seg, *stam_seg, *sprint_icon, *sneak_icon;
    if (!blink_icon) {
        blink_icon = img_get("gfx/BlinkIcon.png", TEXF_NOMIP | TEXF_CLAMP);
        blink_seg = img_get("gfx/BlinkMeter.png", TEXF_NOMIP | TEXF_CLAMP);
        stam_seg = img_get("gfx/StaminaMeter.png", TEXF_NOMIP | TEXF_CLAMP);
        sprint_icon = img_get("gfx/sprinticon.png", TEXF_NOMIP | TEXF_CLAMP);
        sneak_icon = img_get("gfx/sneakicon.png", TEXF_NOMIP | TEXF_CLAMP);
    }
    ui_begin();
    if (G.set.hud && p->kill_timer >= 0 && !endings_active()) {
        float x = 56.0f, y = 544.0f - 108.0f;
        const Tex *si = p->crouch ? sneak_icon : sprint_icon;

        if (p->eye_irritation > 0) ui_rect(x - 42.0f, y - 10.0f, 36.0f, 36.0f, col4(200, 0, 0, 255));
        ui_transform(1.35f, 0, 544.0f * -0.35f);      /* (anchored bottom left) */
        meter(x, y, p->blink_timer / p->blink_freq, blink_icon, blink_seg, COL_WHITE);
        meter(x, y + 34.0f, p->stamina / 100.0f, si ? si : NULL, stam_seg, COL_WHITE);
        ui_transform(1.0f, 0, 0);
    }
    if (g_hand && p->kill_timer >= 0 && !endings_active() && !inventory_open()) draw_hand();
    g_hand = 0;
    if (g_prompt[0] && p->kill_timer >= 0 && !endings_active()) {
        /* prompts arrive as "X  verb ..."; only the button and "To interact" are shown, under the meters */
        const char *tip = !strncmp(g_prompt, "hold X", 6) ? "Hold " BI_CROSS " to interact" : BI_CROSS " To interact";
        ui_transform(1.35f, 960.0f * -0.35f, 544.0f * -0.35f);
        text_draw(FONT_SMALL, 943, 513, tip, col4(0, 0, 0, 220), 2);
        text_draw(FONT_SMALL, 942, 512, tip, COL_WHITE, 2);
        ui_transform(1.0f, 0, 0);
    }
    g_prompt[0] = 0;
    if (p->msg_timer > 0 && p->msg[0] && !endings_active()) {
        float a = minf(p->msg_timer / 2.0f, 255.0f);
        ui_transform(1.5f, 480.0f * -0.5f, 422.0f * -0.5f);
        message(p->msg, (int)a);
        ui_transform(1.0f, 0, 0);
    }
    if (G.set.show_fps || G.bench) {
        char buf[64];
        int rw, rh;
        main_res_size(&rw, &rh);
        if (rw < 960 || rh < 544) snprintf(buf, sizeof(buf), "%.0f FPS  (%dx%d)  cpu %.0f ms", fps, rw, rh, main_cpu_ms());
        else snprintf(buf, sizeof(buf), "%.0f FPS  cpu %.0f ms", fps, main_cpu_ms());
        text_draw(FONT_SMALL, 950, 6, buf, col4(255, 255, 0, 255), 2);
    }
    ui_end();
}
