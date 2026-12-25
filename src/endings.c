/* The surface. Gate A (UpdateEndings "gatea"): helicopters circle, Nine-Tailed Fox waits; if SCP-106 is
 * free it rises and walks into the H.I.D. turret's beam, then the helicopters turn on the player, who gets
 * out below the walls where the Chaos Insurgency comes through (A1). With SCP-106 contained, Nine-Tailed
 * Fox simply takes the player (A2). Gate B (UpdateEndings "exit1"): SCP-682 attacks, the alpha warheads
 * go off (B2) or fail and Nine-Tailed Fox takes the player (B3). Then DrawEnding's screen. */
#include "endings.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "achv.h"
#include "decals.h"
#include "events.h"
#include "game.h"
#include "items.h"
#include "npcs.h"
#include "particles.h"

void events_music(const char *name);    /* events.c */
int events_refined(void);

/* ---------------------------------------------------------------- helicopters (NPCtypeApache) */

typedef struct {
    int on, state;               /* 0/1 circling (1: attacks once it spots the player), 2 attacks the player, 3 hovers about
                                  * target, 4 crashing (spinning down at target), 5 down */
    vec3 pos, target;
    float yaw, pitch, roll, speed, reload, rotor, look_timer, state2;
    int sees, ch;
} Heli;

static Heli g_heli[4];
static Model *g_m_apache, *g_m_rotor, *g_m_rotor2, *g_m_ci, *g_m_gun, *g_m_gunbase, *g_m_wall[2];
static const char *g_death_where = "A";

static void heli_models(void)
{
    if (g_m_apache) return;
    g_m_apache = model_get("apache");
    g_m_rotor = model_get("apacherotor");
    g_m_rotor2 = model_get("apacherotor2");
}

static void heli_update(Heli *h, float vol)
{
    float d = v3dist(G.pl.pos, h->pos);
    if (!h->on) return;
    if (d < 60.0f) {
        if (!ch_playing(h->ch)) h->ch = snd_play3d(snd_get("Character/Apache/Propeller"), h->pos, 25.0f, vol, 1);
        ch_set_pos(h->ch, h->pos);
        ch_set_vol(h->ch, vol);
    } else if (ch_playing(h->ch)) {
        ch_stop(h->ch);
        h->ch = 0;
    }
    if (h->state == 5) return;                              /* (down: still) */
    h->rotor = fmodf(h->rotor + 20.0f * G.fps_factor, 360.0f);
    if (h->state == 4) {
        /* hit: it spins and falls at the target, faster and faster, and crashes */
        if (h->state2 < 300.0f) {
            vec3 v = v3sub(h->target, h->pos);
            float d = v3len(v), step = G.fps_factor * 0.001f * h->state2;
            h->yaw = wrap_angle(h->yaw - G.fps_factor * 7.0f);
            h->state2 += G.fps_factor * 0.3f;
            if (d > 0.0001f) h->pos = v3mad(h->pos, v3scale(v, 1.0f / d), minf(step, d));
            if (v3dist(h->pos, h->target) < 0.3f) {
                char rel[32];
                G.pl.camera_shake = maxf(G.pl.camera_shake, 3.0f);
                snprintf(rel, sizeof(rel), "Character/Apache/Crash%d", Rand(1, 2));
                snd_play(snd_get(rel), 1.0f, 0, 0);
                h->state = 5;
                plat_log("helicopter down at %.1f %.1f %.1f", h->pos.x, h->pos.y, h->pos.z);
            }
        }
        return;
    }
    if (h->state == 1 && fabsf(G.pl.pos.x - h->pos.x) < 30.0f && fabsf(G.pl.pos.z - h->pos.z) < 30.0f &&
        fabsf(G.pl.pos.y - h->pos.y) < 20.0f && Rand(1, 20) == 1 && world_visible(G.w, G.pl.pos, h->pos)) {
        h->state = 2;
        snd_play3d(snd_get("Alarm/Alarm3"), h->pos, 50.0f, 1.0f, 0);
    }
    if (h->state == 2 || h->state == 3) {
        vec3 t = h->state == 2 ? G.pl.pos : h->target;
        if (fabsf(t.x - h->pos.x) < 55.0f && fabsf(t.z - h->pos.z) < 55.0f && fabsf(t.y - h->pos.y) < 20.0f) {
            float dx = t.x - h->pos.x, dz = t.z - h->pos.z, dist = sqrtf(dx * dx + dz * dz);
            float pitch = atan2f(h->pos.y - t.y, maxf(dist, 0.01f)) * RAD2DEG;
            vec3 f;
            h->pitch = curve_angle(minf(wrap_angle(pitch) > 180.0f ? wrap_angle(pitch) - 360.0f : pitch, 40.0f), h->pitch, 40.0f);
            if (h->pitch > 180.0f) h->pitch -= 360.0f;
            h->yaw = curve_angle(point_yaw(h->pos, t), h->yaw, 20.0f);
            h->pos.y = curve_value(t.y + 8.0f, h->pos.y, 70.0f);
            h->speed = curve_value(minf(dist - 6.5f, 6.5f) * 0.008f, h->speed, 50.0f);
            f = yaw_dir(h->yaw);
            h->pos.x += f.x * h->speed * G.fps_factor;
            h->pos.z += f.z * h->speed * G.fps_factor;
            if (h->look_timer <= 0) {
                h->sees = world_visible(G.w, h->pos, t);
                h->look_timer = (float)Rand(100, 200);
            } else
                h->look_timer -= G.fps_factor;
            if (h->sees) {
                h->roll = curve_value(0.0f, h->roll, 40.0f);
                if (h->reload <= 0 && dist < 20.0f) {
                    snd_play3d(snd_get("General/Gunshot2"), h->pos, 20.0f, 1.0f, 0);
                    if (h->state == 2 && G.pl.kill_timer >= 0) {
                        float dd = maxf(v3dist(G.pl.pos, h->pos), 1.0f);
                        if (Rnd(0, 1) < (10.0f / dd) * (1.0f / dd)) {
                            G.pl.injuries += Rnd(0.4f, 0.9f) * (G.wearing_vest ? 0.4f : 1.0f);
                            G.pl.camera_shake = 1.0f;
                            snd_play(snd_get("General/BulletHit"), 1.0f, 0, 0);
                            if (G.pl.injuries > 4.0f) {
                                snprintf(G.pl.death_msg, sizeof(G.pl.death_msg), "\"CH-2 to control. Shot down a runaway Class D at Gate %s.\"", g_death_where);
                                player_kill(NULL);
                            }
                        }
                    }
                    h->reload = 5.0f;
                }
            } else {
                vec3 r = v3(cosf(h->yaw * DEG2RAD), 0, sinf(h->yaw * DEG2RAD));
                h->roll = curve_value(-20.0f, h->roll, 40.0f);
                h->pos.x -= r.x * h->roll * 0.002f;
                h->pos.z -= r.z * h->roll * 0.002f;
            }
            h->reload -= G.fps_factor;
        }
    }
}

static void heli_draw(const Heli *h)
{
    ModelLight l;
    mat4 m, xf;
    vec3 lp[2];
    int i;
    if (!h->on || !g_m_apache) return;
    if (!gfx_sphere_visible(h->pos, 6.0f)) return;
    world_model_light(G.w, h->pos, &l);
    model_light_flat(&l, 0.8f);
    m = m4_entity(h->pos, h->pitch, h->yaw, h->roll, 1, 1, 1);
    model_draw(g_m_apache, &m, &l);
    if (g_m_rotor) {
        xf = m4_mul(m, m4_yaw(h->rotor));
        model_draw(g_m_rotor, &xf, &l);
    }
    if (g_m_rotor2) {
        xf = m4_mul(m4_mul(m, m4_translate(0, 2.15f * 0.6f, -5.48f * 0.6f)), m4_pitch(h->rotor * 2.0f));
        model_draw(g_m_rotor2, &xf, &l);
    }
    for (i = 0; i < 2; i++) lp[i] = m4_point(m, v3(1.65f * 0.6f * (i ? 1.0f : -1.0f), 1.17f * 0.6f, -0.25f * 0.6f));
    spr_begin(1);
    spr_nofog();
    for (i = 0; i < 2; i++) spr_billboard(img_get("gfx/lightsprite.png", TEXF_CLAMP), lp[i], 0.26f, 0, COL_WHITE);
    spr_end();
}

static void helis_reset(void)
{
    int i;
    for (i = 0; i < 4; i++) ch_stop(g_heli[i].ch);
    memset(g_heli, 0, sizeof(g_heli));
}

/* ---------------------------------------------------------------- the surface's look */

static int g_sky;                /* draw the sky this frame */
static const char *g_sky_name = "sky";

static void surface_look(float fog_near, float fog_far, int tint)
{
    float a = tint ? maxf(sinf((G.pl.yaw + 90.0f) * DEG2RAD), 0.0f) : 0.0f;
    G.fog_override = 2;
    G.fog_rgb[0] = (200.0f + a * 40.0f) / 255.0f;
    G.fog_rgb[1] = (200.0f + a * 20.0f) / 255.0f;
    G.fog_rgb[2] = 200.0f / 255.0f;
    G.fog_dist[0] = fog_near;
    G.fog_dist[1] = fog_far;
    G.ambient_override = 0.0f;           /* (AmbientLight 140 lights the models; the rooms are lightmapped) */
    g_sky = 1;
    g_sky_name = "sky";
}

void endings_draw_bg(void)
{
    /* sky_CreateSky: a cube around the camera, behind everything */
    static const char *const face[6] = { "back", "left", "front", "right", "up", "down" };
    static const float v[6][4][3] = {
        { { -1, 1, -1 }, { 1, 1, -1 }, { 1, -1, -1 }, { -1, -1, -1 } },
        { { 1, 1, -1 }, { 1, 1, 1 }, { 1, -1, 1 }, { 1, -1, -1 } },
        { { 1, 1, 1 }, { -1, 1, 1 }, { -1, -1, 1 }, { 1, -1, 1 } },
        { { -1, 1, 1 }, { -1, 1, -1 }, { -1, -1, -1 }, { -1, -1, 1 } },
        { { -1, 1, 1 }, { 1, 1, 1 }, { 1, 1, -1 }, { -1, 1, -1 } },
        { { -1, -1, -1 }, { 1, -1, -1 }, { 1, -1, 1 }, { -1, -1, 1 } },
    };
    /* the faces as DXT1 (tex/<name>_<face>.stx, 0.17 MB each; the .jpg kept as RGB was 1 MB a face, for good) */
    static const Tex *faces[2][5];
    static int tried[2];
    int f, k, which = strcmp(g_sky_name, "sky") ? 1 : 0;
    if (!g_sky) return;
    if (!tried[which]) {
        tried[which] = 1;
        for (f = 0; f < 5; f++) {
            char rel[48], path[600];
            FILE *fp;
            snprintf(rel, sizeof(rel), "tex/%s_%s.stx", g_sky_name, face[f]);
            fp = fopen(data_path(path, sizeof(path), rel), "rb");
            if (fp) {
                fclose(fp);
                snprintf(rel, sizeof(rel), "%s_%s", g_sky_name, face[f]);
                faces[which][f] = tex_get(rel);
                glBindTexture(GL_TEXTURE_2D, faces[which][f]->id);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            } else {
                snprintf(rel, sizeof(rel), "gfx/%s_%s.jpg", g_sky_name, face[f]);
                faces[which][f] = img_get(rel, TEXF_CLAMP);
            }
        }
    }
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    for (f = 0; f < 5; f++) {
        const Tex *t = faces[which][f];
        vec3 c[4];
        if (!t) continue;
        for (k = 0; k < 4; k++) c[k] = v3add(g_cam.eye, v3(v[f][k][0] * 10.0f, v[f][k][1] * 10.0f, v[f][k][2] * 10.0f));
        spr_begin(0);
        spr_nofog();
        spr_quad(t, c, COL_WHITE);
        spr_end();
    }
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

/* ---------------------------------------------------------------- Gate A */

static struct {
    int on, room;
    float t;                     /* EventState */
    float s2;                    /* the turret's timer (EventState2) */
    float s3;                    /* the end (EventState3) */
    int phase;                   /* SCP-106: 0 waiting, 1 rising, 2 walking, 3 sinking, 4 gone */
    float sink;
    int guard[2], mtf[4];
    float gun_yaw, gun_pitch;
    float wall_yaw[2];
    int ci_on;
    vec3 ci[4];
    int ch;
    int franklin, turret;
    float decal_t;
} GA;

static vec3 ga_pt(float x, float y, float z) { return world_room_point_rs(G.w, GA.room, x, y, z); }

static void ga_mtf_pose(Npc *n, vec3 look, int aim)
{
    n->yaw = curve_angle(point_yaw(n->pos, look), n->yaw, 10.0f);
    if (aim) npc_animate(n, 346, 351, 0.2f, 0);
    else npc_animate(n, 78, 312, 0.2f, 1);
}

static void ga_start(int room)
{
    int i;
    vec3 o3;
    memset(&GA, 0, sizeof(GA));
    GA.on = 1;
    GA.room = room;
    o3 = ga_pt(1216, 0, 2112);
    /* everyone else stays below */
    for (i = 0; i < g_nnpcs; i++) {
        Npc *n = &g_npcs[i];
        if (!n->alive) continue;
        if (i == g_n173) { n->idle = 3; n->hidden = 1; continue; }
        if (i == g_n106) continue;
        npc_remove(i);
    }
    heli_models();
    helis_reset();
    for (i = 0; i < 3; i++) {
        g_heli[i].on = 1;
        g_heli[i].state = G.contained_106 ? 0 : 1;
        g_heli[i].pos = v3(o3.x, G.w->rooms[room].off.y + 11.0f, o3.z);
    }
    {
        static const float gp[2][3] = { { 1784, 2124, 4512 }, { -5048, 1912, 4656 } };
        for (i = 0; i < 2; i++) {
            GA.guard[i] = npc_create(NPC_GUARD, ga_pt(gp[i][0], gp[i][1], gp[i][2]), 0);
            if (GA.guard[i] >= 0) { g_npcs[GA.guard[i]].yaw = point_yaw(g_npcs[GA.guard[i]].pos, o3); g_npcs[GA.guard[i]].event = 900; }
        }
    }
    {
        static const float mp[4][3] = { { 1824 + 0.8f / RS, 224, 7056 }, { -1824 + 0.8f / RS, 224, 7056 }, { 1824, 224, 7056 }, { -1824, 224, 7056 } };
        for (i = 0; i < 4; i++) {
            GA.mtf[i] = npc_create(NPC_MTF, ga_pt(mp[i][0], mp[i][1], mp[i][2]), 0);
            if (GA.mtf[i] >= 0) { g_npcs[GA.mtf[i]].yaw = point_yaw(g_npcs[GA.mtf[i]].pos, o3); g_npcs[GA.mtf[i]].event = 900; }
        }
    }
    GA.gun_yaw = 48.0f;
    GA.gun_pitch = 40.0f;
    if (!G.contained_106) snd_play(snd_get("Ending/GateA/106Escape"), 1.0f, 0, 0);
    if (!g_m_ci) {
        g_m_ci = model_get("ci");
        g_m_gun = model_get("lightgun");
        g_m_gunbase = model_get("lightgunbase");
        g_m_wall[0] = model_get("gateawall1");
        g_m_wall[1] = model_get("gateawall2");
    }
    g_death_where = "A";
    plat_log("gate A: %s", G.contained_106 ? "SCP-106 contained" : "SCP-106 free");
}

static void ga_106(void)
{
    Npc *n = g_n106 >= 0 ? &g_npcs[g_n106] : NULL;
    vec3 o3 = ga_pt(1216, 0, 2112), o4 = ga_pt(0, 96, 6400), base = ga_pt(2624, 992 + 288, 6157 - 176);
    int i;
    float d;
    if (!n) return;
    if (GA.phase == 0) {
        Decal *dc;
        n->idle = 1;
        n->hidden = 0;
        n->state = -10.0f;
        n->frame = 110;
        n->pos = v3(o3.x, o3.y - 0.6f, o3.z);
        n->yaw = point_yaw(o3, o4);
        dc = decal_create(0, v3(o3.x, o3.y + 0.01f, o3.z), 90, (float)Rand(0, 360), 0, 0.05f, 0.8f);
        dc->size_change = 0.001f;
        snd_play(snd_get("Horror/Horror5"), 1.0f, 0, 0);
        snd_play(snd_get("SCP/106/Decay0"), 1.0f, 0, 0);
        GA.phase = 1;
        plat_log("gate A: SCP-106 rises");
        return;
    }
    if (GA.phase == 1) {
        npc_animate(n, 110, 259, 0.15f, 0);
        n->pos.y = minf(n->pos.y + 0.004f * G.fps_factor, o3.y + 0.2f);
        if (n->frame >= 259.0f) { GA.phase = 2; plat_log("gate A: SCP-106 walks"); }
        return;
    }
    d = v3dist_xz(n->pos, o4);
    if (GA.phase == 2) {
        vec3 f;
        /* walks at the turret; the helicopters and Nine-Tailed Fox open fire */
        n->curr_speed = curve_value(minf(0.012f, d * 0.01f), n->curr_speed, 10.0f);
        n->yaw = curve_angle(point_yaw(n->pos, o4), n->yaw, 10.0f);
        f = yaw_dir(n->yaw);
        n->pos.x += f.x * n->curr_speed * G.fps_factor;
        n->pos.z += f.z * n->curr_speed * G.fps_factor;
        npc_animate(n, 284, 333, n->curr_speed * 43.0f, 1);
        for (i = 0; i < 3; i++) { g_heli[i].state = 3; g_heli[i].target = v3add(n->pos, v3(0, 5.0f, 0)); }
        for (i = 0; i < 4; i++)
            if (GA.mtf[i] >= 0 && Rand(1, 60) == 1) {
                snd_play3d(snd_get("General/Gunshot"), g_npcs[GA.mtf[i]].pos, 20.0f, 1.0f, 0);
                npc_muzzle_flash(&g_npcs[GA.mtf[i]]);
            }
        GA.decal_t += G.fps_factor;
        if (GA.decal_t > 100.0f) {
            Decal *dc = decal_create(0, v3(n->pos.x, o3.y + 0.01f, n->pos.z), 90, (float)Rand(0, 360), 0, 0.2f, 0.8f);
            dc->size_change = 0.004f;
            dc->max_size = 0.6f;
            GA.decal_t = 0;
        }
        /* the turret turns to it */
        GA.gun_yaw = curve_angle(point_yaw(base, n->pos), GA.gun_yaw, 150.0f);
        if (d < 15.0f && !GA.franklin) { snd_play(snd_get("Ending/GateA/Franklin"), 1.0f, 0, 0); GA.franklin = 1; }
        if (d < 8.5f) {
            if (!GA.turret) { snd_play(snd_get("Ending/GateA/HIDTurret"), 1.0f, 0, 0); GA.turret = 1; GA.s2 = 1; }
            GA.s2 += G.fps_factor;
            if (GA.s2 >= 7.5f * 70.0f && GA.s2 < 14.3f * 70.0f) {
                int seen = gfx_sphere_visible(base, 1.0f);
                G.pl.camera_shake = maxf(G.pl.camera_shake, 0.5f);
                G.pl.light_flash = maxf(G.pl.light_flash, 0.3f + (seen ? 0.5f : 0.0f));
            }
        }
        if (d < 0.4f || GA.s2 > 14.3f * 70.0f) {
            n->frame = 259;
            snd_play3d(snd_get("Ending/GateA/106Retreat"), n->pos, 35.0f, 1.0f, 0);
            GA.phase = 3;
            GA.sink = 0;
            plat_log("gate A: SCP-106 retreats");
        }
        return;
    }
    if (GA.phase == 3) {
        /* sinks back into the ground */
        npc_animate(n, 259, 110, -0.1f, 0);
        GA.sink += G.fps_factor;
        n->pos.y = curve_value(o3.y - GA.sink / 4500.0f - 0.4f, n->pos.y, 100.0f);
        GA.decal_t += G.fps_factor;
        if (GA.decal_t > 160.0f) {
            Decal *dc = decal_create(0, v3(n->pos.x, o3.y + 0.01f, n->pos.z), 90, (float)Rand(0, 360), 0, 0.05f, 0.8f);
            dc->size_change = 0.004f;
            dc->max_size = 0.6f;
            GA.decal_t = 0;
        }
        if (GA.sink > 700.0f) {
            n->state = 100000.0f;
            n->hidden = 1;
            GA.phase = 4;
            plat_log("gate A: the helicopters turn on the player");
            /* now they turn on the player */
            for (i = 0; i < 3; i++) g_heli[i].state = 2;
            for (i = 0; i < 4; i++)
                if (GA.mtf[i] >= 0) {
                    Npc *m = &g_npcs[GA.mtf[i]];
                    m->event = -1;
                    m->state = 1;
                    m->enemy = G.pl.pos;
                    m->state2 = 70.0f * 15.0f;
                    m->last_seen = 70.0f * 30.0f;
                    m->angle = m->yaw;
                    m->blink = 70.0f * 10.0f;
                }
        }
    }
}

void endings_gatea(int room)
{
    Player *p = &G.pl;
    vec3 o3, o11;
    int i;
    if (!GA.on || GA.room != room) ga_start(room);
    if (endings_active()) return;
    GA.t += G.fps_factor;
    events_music("GateA");
    surface_look(5.0f, 30.0f, 1);
    o3 = ga_pt(1216, 0, 2112);
    o11 = ga_pt(-4064, -1248, -1696);
    for (i = 0; i < 3; i++) {
        Heli *h = &g_heli[i];
        if (h->on && h->state < 2) {
            float a = (GA.t / 10.0f + 120.0f * (float)i) * DEG2RAD;
            h->pos = v3(o3.x + cosf(a) * 6000.0f * RS, G.w->rooms[room].off.y + 11.0f, o3.z + sinf(a) * 6000.0f * RS);
            h->pitch = 7.0f;
            h->yaw = GA.t / 10.0f + 120.0f * (float)i;
            h->roll = 20.0f;
        }
        heli_update(h, 1.0f);
    }
    /* the guards and Nine-Tailed Fox stand watching (until they are let loose) */
    for (i = 0; i < 2; i++)
        if (GA.guard[i] >= 0 && g_npcs[GA.guard[i]].alive) npc_animate(&g_npcs[GA.guard[i]], 77, 201, 0.2f, 1);
    for (i = 0; i < 4; i++)
        if (GA.mtf[i] >= 0 && g_npcs[GA.mtf[i]].alive && g_npcs[GA.mtf[i]].event == 900)
            ga_mtf_pose(&g_npcs[GA.mtf[i]], (GA.phase == 2 && g_n106 >= 0) ? g_npcs[g_n106].pos : o3, GA.phase == 2);
    if (!G.contained_106) {
        if (GA.t >= 350.0f && GA.phase < 4) ga_106();
        if (GA.s3 == 0) {
            if (fabsf(p->pos.y - o11.y) < 1.0f && v3dist_xz(p->pos, o11) < 12.0f) {
                /* down below the walls: Nine-Tailed Fox comes after the player */
                vec3 o15 = ga_pt(-3568, -1089, 4944);
                int di;
                if (g_n106 >= 0) { g_npcs[g_n106].state = 100000.0f; g_npcs[g_n106].hidden = 1; }
                for (i = 0; i < 4; i++)
                    if (GA.mtf[i] >= 0) {
                        Npc *n = &g_npcs[GA.mtf[i]];
                        npc_teleport(n, v3(o15.x + (float)(i - 1) * 0.3f, o15.y + 0.3f, o15.z));
                        n->event = -1;
                        n->state = 1;
                    }
                if (GA.mtf[0] >= 0) snd_play3d(snd_get("Character/MTF/ThereHeIs1"), g_npcs[GA.mtf[0]].pos, 25.0f, 1.0f, 0);
                di = world_door_near(G.w, ga_pt(-4064, -1280, 3952), 1.0f);
                if (di >= 0) world_door_set(G.w, di, 1, 1);
                helis_reset();
                GA.s3 = 1;
            }
        } else if (GA.s3 == 1) {
            if (fabsf(p->pos.y - o11.y) < 1.0f && v3dist_xz(p->pos, o11) < 7.0f) {
                /* the Chaos Insurgency */
                GA.ci[0] = o11;
                GA.ci[1] = ga_pt(-3968, -1248, -1920);
                GA.ci[2] = ga_pt(-4160, -1248, -1920);
                GA.ci[3] = ga_pt(-4064, -1248, -2112);
                GA.ci_on = 1;
                snd_play(snd_get("Ending/GateA/Bell1"), 1.0f, 0, 0);
                p->camera_shake = 1.0f;
                p->light_flash = 1.0f;
                GA.s3 = 2;
            }
        } else {
            float prev = GA.s3;
            GA.s3 += G.fps_factor;
            p->stamina = -5.0f;
            p->blur_timer = fabsf(sinf(GA.s3 * 0.7f * DEG2RAD)) * 1000.0f;
            if (p->kill_timer >= 0) {
                float d = v3dist(p->pos, o11);
                if (d < 6.5f) {
                    p->pos.x = curve_value(o11.x, p->pos.x, maxf(d * 80.0f, 1.0f));
                    p->pos.z = curve_value(o11.z, p->pos.z, maxf(d * 80.0f, 1.0f));
                }
            }
            if (GA.s3 > 50.0f && GA.s3 < 230.0f) {
                p->camera_shake = sinf((GA.s3 - 50.0f) * DEG2RAD) * 3.0f;
                GA.wall_yaw[0] += sinf((GA.s3 - 50.0f) * DEG2RAD) * -0.85f * G.fps_factor;
                GA.wall_yaw[1] += sinf((GA.s3 - 50.0f) * DEG2RAD) * 0.85f * G.fps_factor;
            }
            if (prev < 230.0f && GA.s3 >= 230.0f) GA.ch = snd_play(snd_get("Ending/GateA/CI"), 1.0f, 0, 0);
            if (GA.s3 >= 230.0f && !ch_playing(GA.ch) && !endings_active()) {
                snd_play(snd_get("Ending/GateA/Bell2"), 1.0f, 0, 0);
                ending_start("A1");
            }
        }
    } else {
        /* SCP-106 is contained: Nine-Tailed Fox closes in */
        int close = 0;
        for (i = 0; i < 4; i++) {
            Npc *n;
            if (GA.mtf[i] < 0 || !g_npcs[GA.mtf[i]].alive) continue;
            n = &g_npcs[GA.mtf[i]];
            if (GA.t > 70.0f * 3.0f && n->dist > 6.0f && GA.s3 == 0) {
                vec3 f;
                n->yaw = curve_angle(point_yaw(n->pos, p->pos), n->yaw, 10.0f);
                f = yaw_dir(n->yaw);
                npc_move(n, 0.02f);
                (void)f;
                npc_animate(n, 488, 522, 0.02f * 26.0f, 1);
            } else
                ga_mtf_pose(n, p->pos, 1);
            if (n->dist < 6.0f) close = 1;
        }
        if (close && GA.s3 == 0) {
            GA.ch = snd_play(snd_get("Ending/GateA/STOPRIGHTTHERE"), 1.0f, 0, 0);
            GA.s3 = 1;
        }
        if (GA.s3 > 0) {
            p->unable_to_move = 1;
            p->curr_speed = 0;
            if (!ch_playing(GA.ch) && !endings_active()) {
                p->blink_timer = -10.0f;
                ending_start("A2");
            }
        }
    }
}

/* ---------------------------------------------------------------- Gate B */

static struct {
    int on, room;
    float t;                     /* EventState: 1 arrived, 2.. the battle's clock */
    float circle;
    int stage;                   /* 0 arrived, 1 the battle, 2 after (MTF) */
    int ch, ch2;
    int mtf[3];
    float detect;
    int arm;                     /* SCP-682's arm (Objects[12]): 0 not yet, 1 swinging, 2 gone */
    vec3 arm_pos;
    float arm_yaw, arm_roll, smoke;
} GB;

static vec3 gb_pt(float x, float y, float z) { return world_room_point_rs(G.w, GB.room, x, y, z); }

static float g_explosion;

static void gb_start(int room)
{
    int i;
    memset(&GB, 0, sizeof(GB));
    GB.on = 1;
    GB.room = room;
    for (i = 0; i < g_nnpcs; i++) {
        Npc *n = &g_npcs[i];
        if (!n->alive) continue;
        if (i == g_n173 || i == g_n106) { n->idle = 3; n->hidden = 1; if (i == g_n106) n->state = 1e9f; continue; }
        npc_remove(i);
    }
    heli_models();
    helis_reset();
    g_heli[0].on = 1;
    g_heli[0].state = 1;
    for (i = 0; i < 3; i++) GB.mtf[i] = -1;
    g_death_where = "B";
    plat_log("gate B: up");
}

void endings_exit1(int room)
{
    Player *p = &G.pl;
    vec3 o10, o11;
    float before;
    int i;
    if (!GB.on || GB.room != room) gb_start(room);
    surface_look(10.0f, 60.0f, 0);
    if (endings_active()) return;
    o10 = gb_pt(4352, 10778, 1344);
    o11 = gb_pt(2816, 11024, -2816);
    before = GB.t;
    if (GB.stage == 0) {
        Heli *h = &g_heli[0];
        events_music(h->state == 2 ? "GateB2" : "GateB1");
        if (h->state < 2) {
            vec3 o = G.w->rooms[room].off;
            GB.circle = fmodf(GB.circle + G.fps_factor, 3600.0f);
            h->pos = v3(o.x + cosf(GB.circle / 10.0f * DEG2RAD) * 6000.0f * RS, o.y + 14000.0f * RS, o.z + sinf(GB.circle / 10.0f * DEG2RAD) * 6000.0f * RS);
            h->pitch = 7.0f;
            h->yaw = GB.circle / 10.0f;
            h->roll = 20.0f;
        }
        if (v3dist(p->pos, o10) < 320.0f * RS) {
            /* SCP-682 breaks loose: the helicopters go after it */
            static const float hp[2][3] = { { -5424, 10784 + 128, -1068 }, { 5192, 12192 - 512, -4352 } };
            for (i = 1; i < 3; i++) {
                g_heli[i].on = 1;
                g_heli[i].pos = gb_pt(hp[i - 1][0], hp[i - 1][1], hp[i - 1][2]);
            }
            for (i = 0; i < 3; i++) g_heli[i].state = 3;
            snd_play(snd_get("Ending/GateB/682Battle"), 1.0f, 0, 0);
            plat_log("gate B: the battle (frame %d)", G.frame);
            GB.stage = 1;
            GB.t = 0;
        }
    } else {
        events_music("GateB2");
        GB.t += G.fps_factor;
        if (GB.t < 40.0f * 70.0f || GB.stage == 2) {
            float ms = (float)(G.time * 1000.0);
            g_heli[0].target = v3(o11.x + sinf(ms / 25.0f * DEG2RAD) * 3.0f, o11.y + cosf(ms / 85.0f * DEG2RAD) + 9.0f, o11.z + cosf(ms / 25.0f * DEG2RAD) * 3.0f);
            g_heli[1].target = v3(o11.x + sinf(ms / 23.0f * DEG2RAD) * 3.0f, o11.y + cosf(ms / 83.0f * DEG2RAD) + 5.0f, o11.z + cosf(ms / 23.0f * DEG2RAD) * 3.0f);
            g_heli[2].target = v3(o11.x + sinf(ms / 20.0f * DEG2RAD) * 3.0f, o11.y + cosf(ms / 80.0f * DEG2RAD) + 3.5f, o11.z + cosf(ms / 20.0f * DEG2RAD) * 3.0f);
        } else {
            vec3 o19 = gb_pt(3808, 12320, -13568);
            g_heli[0].target = v3add(o19, v3(4, 4, 4));
            g_heli[1].target = o19;
        }
        if (GB.stage == 1) {
            /* the ground shakes with the fight */
            static const float sh[][3] = { { 0.6f, 0.7f, 0.5f }, { 3.2f, 3.3f, 0.5f }, { 6.1f, 6.2f, 0.5f }, { 10.8f, 10.9f, 0.5f },
                { 12.1f, 12.3f, 1.0f }, { 13.3f, 13.5f, 1.5f }, { 16.5f, 18.5f, 3.0f }, { 21.5f, 24.0f, 2.0f }, { 25.5f, 27.0f, 2.0f },
                { 31.0f, 31.5f, 0.5f }, { 35.0f, 36.5f, 1.5f }, { 39.5f, 39.8f, 1.0f } };
            for (i = 0; i < (int)(sizeof(sh) / sizeof(sh[0])); i++)
                if (GB.t > sh[i][0] * 70.0f && GB.t < sh[i][1] * 70.0f) p->camera_shake = maxf(p->camera_shake, sh[i][2]);
            if (GB.t > 42.0f * 70.0f && GB.t < 45.0f * 70.0f) p->camera_shake = maxf(p->camera_shake, 0.5f);
            if (GB.t > 26.5f * 70.0f && GB.arm < 2) {
                /* SCP-682's arm comes over the wall and swats the third helicopter out of the air */
                Heli *h3 = &g_heli[2];
                if (GB.arm == 0) {
                    GB.arm = 1;
                    GB.arm_pos = gb_pt(0, 12192, 0);
                    GB.arm_pos.x = h3->pos.x;
                    GB.arm_pos.z = h3->pos.z;
                    GB.arm_yaw = world_room_yaw(G.w, GB.room) + Rnd(-10.0f, 10.0f);
                    GB.arm_roll = 180.0f;
                } else if (GB.arm_roll < 340.0f) {
                    float a = GB.arm_roll;
                    GB.arm_roll += (5.0f + fabsf(sinf(a * DEG2RAD)) * 2.0f) * G.fps_factor;
                    if (a < 270.0f && GB.arm_roll >= 270.0f) {
                        snd_play(snd_get("Character/Apache/Crash1"), 1.0f, 0, 0);
                        h3->state = 4;
                        h3->state2 = 1.0f;
                        plat_log("gate B: SCP-682's arm hits the helicopter at %.1f %.1f %.1f", h3->pos.x, h3->pos.y, h3->pos.z);
                        h3->target = v3sub(gb_pt(5192, 12192, -4352), v3(0, 2.5f, 0));
                        GB.smoke = 400.0f;
                        for (i = 0; i < 6; i++) {
                            Particle *q = particle_create(h3->pos, PT_SMOKE, Rnd(0.5f, 1.0f), -0.1f, 200);
                            if (q) { particle_turn(q, Rnd(0, 360), Rnd(0, 360)); q->speed = 0.01f; q->size_change = 0.01f; q->a_change = -0.005f; }
                        }
                    }
                } else
                    GB.arm = 2;
            }
            if (GB.smoke > 0) {
                /* (the burning helicopter's trail of smoke: its emitter) */
                GB.smoke -= G.fps_factor;
                if (Rand(1, 3) == 1) {
                    Particle *q = particle_create(g_heli[2].pos, PT_SMOKE, Rnd(0.3f, 0.6f), -0.18f, 120);
                    if (q) { particle_turn(q, -80.0f + Rnd(0, 40), Rnd(0, 360)); q->speed = 0.02f; q->size_change = Rnd(0.005f, 0.007f); q->a_change = -0.004f; }
                }
            }
            if (before <= 35.0f * 70.0f && GB.t > 35.0f * 70.0f) GB.ch = snd_play(snd_get("Ending/GateB/DetonatingAlphaWarheads"), 1.0f, 0, 0);
            if (GB.t >= 45.0f * 70.0f && GB.t < 75.0f * 70.0f && !ch_playing(GB.ch2)) GB.ch2 = snd_play(snd_get("Ending/GateB/Siren"), 1.0f, 0, 1);
            if (GB.t >= 75.0f * 70.0f) {
                ch_stop(GB.ch);
                ch_stop(GB.ch2);
                if (events_nuke_on()) {
                    g_explosion = maxf(g_explosion, 0.1f);
                    GB.stage = 3;
                } else {
                    /* the warheads fail: Nine-Tailed Fox comes up for the player */
                    vec3 o18 = gb_pt(3250, 9896, 6623);
                    int di = world_door_near(G.w, gb_pt(3248, 9856, 6400), 1.5f);
                    snd_play(snd_get("Ending/GateB/AlphaWarheadsFail"), 1.0f, 0, 0);
                    for (i = 0; i < 3; i++) {
                        GB.mtf[i] = npc_create(NPC_MTF, v3(o18.x + (float)i * 0.4f, o18.y + 0.29f, o18.z), 0);
                        if (GB.mtf[i] >= 0) g_npcs[GB.mtf[i]].event = 900;
                    }
                    if (di >= 0) { G.w->doors[di].locked = 0; world_door_set(G.w, di, 1, 1); }
                    GB.stage = 2;
                }
            }
        } else if (GB.stage == 2) {
            for (i = 0; i < 3; i++) {
                Npc *n;
                if (GB.mtf[i] < 0 || !g_npcs[GB.mtf[i]].alive) continue;
                n = &g_npcs[GB.mtf[i]];
#ifndef __vita__
                if (getenv("SCP_DEBUG_GB") && G.frame % 30 == 0) plat_log("gate B mtf %d at %.2f %.2f %.2f dist %.2f path %d/%d", i, n->pos.x, n->pos.y, n->pos.z, n->dist, n->path_i, n->npath);
#endif
                if (GB.detect == 0 && n->dist > 3.0f) {
                    n->curr_speed = curve_value(0.02f, n->curr_speed, 10.0f);
                    if (!npc_follow(n, p->pos, n->curr_speed)) { n->yaw = curve_angle(point_yaw(n->pos, p->pos), n->yaw, 10.0f); npc_move(n, n->curr_speed); }
                    npc_animate(n, 488, 522, n->curr_speed * 26.0f, 1);
                } else {
                    n->yaw = curve_angle(point_yaw(n->pos, p->pos), n->yaw, 10.0f);
                    npc_animate(n, 346, 351, 0.2f, 0);
                    if (GB.detect == 0) { snd_play(snd_get("Ending/GateB/PlayerDetect"), 1.0f, 0, 0); GB.detect = 1; }
                }
            }
            /* (if they cannot find the way, they get there anyway: they come out of the dark) */
            if (GB.detect == 0 && GB.t > 75.0f * 70.0f + 25.0f * 70.0f) {
                snd_play(snd_get("Ending/GateB/PlayerDetect"), 1.0f, 0, 0);
                for (i = 0; i < 3; i++)
                    if (GB.mtf[i] >= 0 && g_npcs[GB.mtf[i]].alive) {
                        vec3 f = yaw_dir(p->yaw + 180.0f + (float)(i - 1) * 30.0f);
                        npc_teleport(&g_npcs[GB.mtf[i]], v3(p->pos.x + f.x * 2.5f, p->pos.y, p->pos.z + f.z * 2.5f));
                    }
                GB.detect = 1;
            }
            if (GB.detect > 0) {
                GB.detect += G.fps_factor;
                p->unable_to_move = 1;
                p->curr_speed = 0;
                if (GB.detect > 500.0f && !endings_active()) {
                    /* they shoot */
                    snd_play(snd_get("Ending/GateB/Gunshot"), 1.0f, 0, 0);
                    p->blink_timer = -10.0f;
                    ending_start("B3");
                }
            }
        }
    }
    for (i = 0; i < 3; i++) {
        float vol = 1.0f;
        if (g_heli[i].on) {
            vec3 o3 = gb_pt(-7680, 10992, -27048);
            vol = clampf(v3dist(g_heli[i].pos, o3) / (8000.0f * RS), 0.0f, 1.0f);
        }
        heli_update(&g_heli[i], vol);
    }
}

/* ---------------------------------------------------------------- the ending screen (DrawEnding) */

static char g_ending[4];
static float g_end_t;            /* counts up (the game's EndingTimer counts down from 0) */
static int g_end_voice;
/* the credits (DrawCredits) after the ending's screen: Credits.txt scrolling up over creditsscreen ("*" headings,
 * the lines after "/" stay in the middle, fading in and out), the Credits music; any button ends them */
static int g_credits;
static float g_cr_t, g_cr_fade;
static char *g_cr_buf;
static const char *g_cr_line[400];
static int g_cr_n, g_cr_stay = -1;

static void credits_load(void)
{
    char path[600], *p;
    size_t n;
    g_cr_n = 0;
    g_cr_stay = -1;
    free(g_cr_buf);
    g_cr_buf = (char *)file_read_all(data_path(path, sizeof(path), "Credits.txt"), &n);
    if (!g_cr_buf) return;
    p = g_cr_buf;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
    while (*p && g_cr_n < 400) {
        char *e = strchr(p, '\n'), *q, *w;
        int slash = p[0] == '/';                                  /* (before the tabs go: "\t\t/v/ ..." is a name) */
        if (e) *e = 0;
        /* (tabs: leading ones dropped, the others a space; no \r) */
        for (q = w = p; *q; q++) {
            if (*q == '\r') continue;
            if (*q == '\t') { if (w != p) *w++ = ' '; continue; }
            *w++ = *q;
        }
        *w = 0;
        if (slash) g_cr_stay = g_cr_n;                        /* (the last "/": the lines after it stay) */
        g_cr_line[g_cr_n++] = p;
        if (!e) break;
        p = e + 1;
    }
}

int endings_credits(void) { return g_credits; }

#ifndef __vita__
void endings_debug_credits(float t)
{
    /* (tests: SCP_CREDITS=t: the credits, t ticks in) */
    str_copy(g_ending, "A1", sizeof(g_ending));
    g_end_t = 1001.0f;
    credits_load();
    g_credits = 1;
    g_cr_t = t;
    g_cr_fade = 0;
}
#endif

int endings_menu_breath;

void endings_reset(void)
{
    helis_reset();
    memset(&GA, 0, sizeof(GA));
    memset(&GB, 0, sizeof(GB));
    g_ending[0] = 0;
    g_end_t = 0;
    g_end_voice = 0;
    g_explosion = 0;
    g_sky = 0;
}

int endings_active(void) { return g_ending[0] != 0; }

void ending_start(const char *code)
{
    if (g_ending[0]) return;
    str_copy(g_ending, code, sizeof(g_ending));
    g_end_t = 0;
    g_end_voice = 0;
    G.pl.playable = 0;
    plat_log("ending %s", code);
}

void endings_frame(void) { g_sky = 0; }

void endings_sky(const char *name)
{
    g_sky = 1;
    g_sky_name = name;
}

void endings_update(void)
{
    if (g_explosion > 0) {
        float prev = g_explosion;
        g_explosion += G.fps_factor;
        if (g_explosion < 140.0f) {
            if (prev < 5.0f) {
                snd_play(snd_get("Ending/GateB/Nuke1"), 1.0f, 0, 0);
                G.pl.camera_shake = 10.0f;
                g_explosion = 5.0f;
            }
            G.pl.camera_shake = curve_value(g_explosion / 60.0f, G.pl.camera_shake, 50.0f);
        } else {
            G.pl.camera_shake = minf(g_explosion / 20.0f, 20.0f);
            if (prev < 140.0f) {
                G.pl.blink_timer = 1.0f;
                snd_play(snd_get("Ending/GateB/Nuke2"), 1.0f, 0, 0);
            }
            G.pl.light_flash = minf((g_explosion - 140.0f) / 10.0f, 5.0f);
            if (g_explosion > 160.0f && !endings_active()) ending_start("B2");
            if (g_explosion > 500.0f) g_explosion = 0;
        }
    }
    if (!g_ending[0]) return;
    g_end_t += G.fps_factor;
    G.in_menu = 1;
    if (g_end_t > 450.0f && !g_end_voice) {
        char rel[48];
        snprintf(rel, sizeof(rel), "Ending/Gate%c/Ending%s", g_ending[0], g_ending);
        snd_play(snd_get(rel), 1.0f, 0, 0);
        g_end_voice = 1;
    }
    if (g_end_t > 200.0f) events_music(g_credits ? "Credits" : "Ending");
    if (g_end_t > 700.0f) {
        /* DrawEnding: SCP-055 (it was never there), no console used, Keter */
        achv_give(ACHV_055);
        achv_give(ACHV_CONSOLE);
        if (G.set.difficulty == 2) achv_give(ACHV_KETER);
    }
    if (g_credits) {
        /* the credits: about half a pixel a tick (at 1024 high), the last lines then fade in, stay and fade out */
        g_cr_t += G.fps_factor;
        if (G.in.pressed) g_cr_fade = -1.0f;
        if (g_cr_fade == -1.0f) { g_credits = 0; G.pl.dead = 2; endings_menu_breath = 1; }
        return;
    }
    if (g_end_t > 1000.0f && ((G.in.pressed & (BTN_START | BTN_CROSS)) || G.in.touch_down)) {
        credits_load();
        g_credits = 1;
        g_cr_t = 0;
        g_cr_fade = 0;
        events_music("Credits");
    }
}

static void credits_draw(void)
{
    const float sc = 544.0f / 1024.0f, step = 24.0f * sc * 1.25f;
    float y0 = 544.0f + 10.0f - g_cr_t * 0.5f * sc * 1.25f, last_y;
    int i, nscroll = g_cr_stay >= 0 ? g_cr_stay : g_cr_n;
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 255));
    if (Rand(1, 300) > 1) ui_image(img_get("gfx/creditsscreen.jpg", TEXF_CLAMP | TEXF_NOMIP), 480 - 283, 272 - 283, 566, 566, COL_WHITE);
    for (i = 0; i < nscroll; i++) {
        float y = y0 + step * (float)i;
        const char *l = g_cr_line[i];
        if (y < -30.0f || y > 560.0f || !l[0]) continue;
        if (l[0] == '*') text_draw(FONT_MED, 480, y, l + 1, COL_WHITE, 1);
        else text_draw(FONT_SMALL, 480, y, l, COL_WHITE, 1);
    }
    last_y = y0 + step * (float)(nscroll - 1);
    if (last_y < -20.0f && g_cr_stay >= 0) {
        /* the closing words: in (255), a while, out */
        int c, n = g_cr_n - g_cr_stay - 1;
        g_cr_fade += 0.5f * G.fps_factor;
        if (g_cr_fade >= 500.0f && g_cr_fade < 1000.0f) g_cr_fade = 1000.0f;
        if (g_cr_fade < 255.0f) c = (int)g_cr_fade;
        else if (g_cr_fade < 1000.0f) c = 255;
        else c = (int)maxf(255.0f - (g_cr_fade - 1000.0f), 0.0f);
        if (g_cr_fade >= 1255.0f) g_cr_fade = -1.0f;
        for (i = 0; i < n; i++)
            text_draw(FONT_SMALL, 480, 272.0f - (float)n * step * 0.5f + step * (float)i, g_cr_line[g_cr_stay + 1 + i], col4(c, c, c, 255), 1);
    }
}

void endings_hud(void)
{
    const Tex *scr;
    float t = g_end_t;
    if (g_credits) { credits_draw(); return; }
    if (!g_ending[0]) return;
    if (t < 200.0f) {
        /* the white (A1, B2) or black fade */
        int white = !strcmp(g_ending, "A1") || !strcmp(g_ending, "B2");
        int a = (int)(clampf(t / 91.0f, 0, 1) * 255.0f);
        if (white) {
            int c = (int)maxf(255.0f - t * 2.8f, 0.0f);
            ui_rect(0, 0, 960, 544, col4(c, c, c, a));
        } else
            ui_rect(0, 0, 960, 544, col4(0, 0, 0, a));
        return;
    }
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 255));
    scr = img_get("gfx/endingscreen.jpg", TEXF_CLAMP);
    if (t < 700.0f) {
        if (Rand(1, 150) < (int)minf(t - 200.0f, 155.0f)) ui_image(scr, 480 - 272, 0, 544, 544, COL_WHITE);
        return;
    }
    ui_image(scr, 480 - 272, 0, 544, 544, COL_WHITE);
    if (t > 1000.0f) {
        const Tex *pm = img_get("gfx/menu/pausemenu.jpg", TEXF_CLAMP);
        float w = 520.0f, h = pm && pm->w ? w * (float)pm->h / (float)pm->w : 400.0f, x = 480 - w / 2, y = 272 - h / 2;
        int i, rooms = 0, found = 0, docs = 0, docs_found = 0;
        char buf[96];
        if (pm) ui_image(pm, x, y, w, h, COL_WHITE);
        text_draw(FONT_BIG, 480 + 30, y + 16, "THE END", COL_WHITE, 1);
        for (i = 0; i < G.w->nrooms; i++) {
            if (G.w->map->rooms[i].offgrid && i != G.w->map->pd_room) continue;
            rooms++;
            found += G.w->rooms[i].found;
        }
        for (i = 0; i < g_nitpl; i++)
            if (!strcmp(g_itpl[i].temp, "paper")) { docs++; docs_found += g_itpl[i].found; }
        y += 96;
        x += 110;
        {
            int scps = 1;
            for (i = 0; i <= 24; i++) scps += achv_has(i);
            snprintf(buf, sizeof(buf), "SCPs encountered: %d", scps);
            text_draw(FONT_SMALL, x, y, buf, COL_WHITE, 0);
        }
        snprintf(buf, sizeof(buf), "Achievements unlocked: %d/%d", achv_count(), ACHV_COUNT);
        text_draw(FONT_SMALL, x, y + 22, buf, COL_WHITE, 0);
        snprintf(buf, sizeof(buf), "Rooms found: %d/%d", found, rooms);
        text_draw(FONT_SMALL, x, y + 44, buf, COL_WHITE, 0);
        snprintf(buf, sizeof(buf), "Documents discovered: %d/%d", docs_found, docs);
        text_draw(FONT_SMALL, x, y + 66, buf, COL_WHITE, 0);
        snprintf(buf, sizeof(buf), "Items refined in SCP-914: %d", events_refined());
        text_draw(FONT_SMALL, x, y + 88, buf, COL_WHITE, 0);
        snprintf(buf, sizeof(buf), "Ending: %s", g_ending);
        text_draw(FONT_SMALL, x, y + 110, buf, col4(180, 180, 180, 255), 0);
        text_draw(FONT_SMALL, 480, y + 144, "Press " BI_CROSS " (or tap) to return to the main menu.", col4(200, 200, 200, 255), 1);
    }
}

/* ---------------------------------------------------------------- drawing */

void endings_draw(void)
{
    int i;
    ModelLight l;
    mat4 xf;
    for (i = 0; i < 4; i++) heli_draw(&g_heli[i]);
    if (GB.on && GB.arm == 1 && G.pl.room == GB.room) {
        static Model *arm;
        static int tried;
        if (!tried) { tried = 1; arm = model_get("682arm"); }
        if (arm && gfx_sphere_visible(GB.arm_pos, 30.0f)) {
            model_light_flat(&l, 0.7f);
            xf = m4_entity(GB.arm_pos, 0, GB.arm_yaw, GB.arm_roll, 0.15f, 0.15f, 0.15f);
            model_draw(arm, &xf, &l);
        }
    }
    if (GA.on && G.pl.room == GA.room) {
        vec3 b = ga_pt(2624, 992, 6157);
        model_light_flat(&l, 0.7f);
        if (g_m_gunbase) {
            xf = m4_entity(b, 0, world_room_yaw(G.w, GA.room) + GA.gun_yaw, 0, 1, 1, 1);
            model_draw(g_m_gunbase, &xf, &l);
        }
        if (g_m_gun) {
            xf = m4_entity(ga_pt(2624, 992 + 288, 6157), GA.gun_pitch, world_room_yaw(G.w, GA.room) + GA.gun_yaw, 0, 1, 1, 1);
            xf = m4_mul(xf, m4_translate(0, 0, -176.0f * RS));
            model_draw(g_m_gun, &xf, &l);
        }
        for (i = 0; i < 2; i++)
            if (g_m_wall[i]) {
                vec3 wp = ga_pt(i ? -3820 : -4308, -1045, 544);
                ModelLight dark;
                model_light_flat(&dark, 25.0f / 255.0f * 4.0f);
                xf = m4_entity(wp, 0, world_room_yaw(G.w, GA.room) + GA.wall_yaw[i], 0, 1, 1, 1);
                model_draw(g_m_wall[i], &xf, &dark);
            }
        if (GA.ci_on && g_m_ci) {
            ModelLight black;
            model_light_flat(&black, 0.0f);
            for (i = 0; i < 4; i++) {
                xf = m4_entity(GA.ci[i], 0, point_yaw(GA.ci[i], G.pl.pos), 0, 1, 1, 1);
                model_draw(g_m_ci, &xf, &black);
            }
        }
    }
}
