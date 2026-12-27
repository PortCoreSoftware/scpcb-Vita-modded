/* NPCs: shared movement / animation helpers and the behaviour of each kind (UpdateNPCs in NPCs.bb). */
#include "npcs.h"
#include "particles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "decals.h"
#include "events.h"
#include "game.h"
#include "nav.h"
#include "d1499.h"
#include "achv.h"
#include "mtf.h"
#include "scp049.h"
#include "humans.h"
#include "items.h"
#include "scp106.h"

Npc g_npcs[MAX_NPCS];
int g_nnpcs;
int g_n173 = -1, g_n106 = -1;
static int g_next_id = 1;

/* model, scale, pitch, model y below the collider, yaw offset (as the RotateEntity n\obj of UpdateNPCs: checked
 * against each one standing and facing the player) */
typedef struct {
    const char *file;
    int is_static;
    float scale, pitch, obj_y, yaw_off;
    void *mdl;                   /* AnimModel* or Model* */
} NpcModel;

static NpcModel g_mdl[NPC_TYPES] = {
    [NPC_173] = { "173", 1, 1.0f, 0, 0.32f, 180.0f, NULL },
    [NPC_106] = { "106", 0, 0.25f / 2.2f, 0, 0.2f, 0.0f, NULL },
    [NPC_096] = { "096", 0, 0.6f / 3.0f, 0, 0.26f, 0.0f, NULL },
    [NPC_049] = { "049", 0, 1.2f, 0, 0.2f, 0.0f, NULL },
    [NPC_0492] = { "0492", 0, 0.27f / 2.5f, -90.0f, 0.2f, 0.0f, NULL },
    [NPC_939] = { "939", 0, 0.5f / 2.5f, -90.0f, 0.3f, 0.0f, NULL },
    [NPC_966] = { "966", 0, 0.5f / 40.0f, -90.0f, 0.2f, 0.0f, NULL },
    [NPC_860] = { "forestmonster", 0, 0.5f / 20.0f, -90.0f, 0.1f, 0.0f, NULL },
    [NPC_5131] = { "5131", 0, 1.8f / 24.8496f, 0, 0.2f, 0.0f, NULL },
    [NPC_372] = { "372", 0, 0.35f / 4.43868f, 0, 0.0f, 0.0f, NULL },
    [NPC_TENTACLE] = { "035tentacle", 0, 0.065f, -90.0f, 0.0f, 0.0f, NULL },
    [NPC_008] = { "0081", 0, 0.5f / 36.6699f, 0, 0.2f, 180.0f, NULL },
    [NPC_GUARD] = { "guard", 0, 0.29f / 2.5f, 0, 0.2f, 180.0f, NULL },
    [NPC_MTF] = { "mtf", 0, 0.29f / 2.5f, -90.0f, 0.2f, 0.0f, NULL },
    [NPC_CLASSD] = { "classd", 0, 0.5f / 35.6005f, 0, 0.32f, 180.0f, NULL },
    [NPC_CLERK] = { "clerk", 0, 0.5f / 33.5748f, 0, 0.32f, 180.0f, NULL },
    [NPC_066] = { "066", 0, 0.17f / 2.5f, -90.0f, 0.2f, 0.0f, NULL },
    [NPC_1048A] = { "1048a", 0, 0.05f, -90.0f, 0.1f, 180.0f, NULL },
    [NPC_1499] = { "1499-1", 0, 0.08f / 4.0f, 0, 0.2f, 180.0f, NULL },
    [NPC_OFFICER] = { "naziofficer", 0, 0.5f / 33.5956f, 0, 0.32f, 180.0f, NULL },
    [NPC_035] = { "035", 0, 0.5f / 35.6005f, 0, 0.32f, 180.0f, NULL },
};

static Sound *sget(const char *rel) { return snd_get(rel); }

static int g_aij, g_aij_pose;   /* SCP-860-1's forest figure (aij_roll) */
static float g_aij_blink;
static vec3 g_aij_pos;

/* the NPCs' own textures (Class-D "body1", scientists, the janitor...): held from the first draw until the NPCs
 * are reset, as the PC game holds an NPC's texture for its life. Taking and dropping one each frame freed it each
 * frame when nothing else held it: a 35-40 ms reload a frame on the Vita for every body in view. */
#define NPC_TEX_PINS 24
static char g_tex_pin[NPC_TEX_PINS][32];
static int g_ntex_pin;

static const Tex *npc_tex(const char *name, int *held)
{
    int i;
    *held = 1;
    for (i = 0; i < g_ntex_pin; i++)
        if (!strcmp(g_tex_pin[i], name)) return tex_get_cached(name);
    if (g_ntex_pin < NPC_TEX_PINS) {
        str_copy(g_tex_pin[g_ntex_pin++], name, sizeof(g_tex_pin[0]));
        return tex_get(name);                         /* (this reference stays until npcs_reset) */
    }
    *held = 0;                                        /* (no room: taken and dropped by the caller) */
    return tex_get(name);
}

void npcs_reset(void)
{
    int i;
    for (i = 0; i < g_ntex_pin; i++) tex_release(g_tex_pin[i]);
    g_ntex_pin = 0;
    memset(g_npcs, 0, sizeof(g_npcs));
    g_aij = 0;
    g_nnpcs = 0;
    g_n173 = g_n106 = -1;
}

int npc_create(int type, vec3 pos, float yaw)
{
    int i;
    Npc *n;
    NpcModel *m = &g_mdl[type];
    for (i = 0; i < g_nnpcs; i++)
        if (!g_npcs[i].alive) break;
    if (i == g_nnpcs) {
        if (g_nnpcs >= MAX_NPCS) return -1;
        g_nnpcs++;
    }
    n = &g_npcs[i];
    memset(n, 0, sizeof(*n));
    n->type = type;
    n->alive = 1;
    n->id = g_next_id++;
    n->pos = pos;
    n->yaw = yaw;
    n->gravity = 1;
    n->r = 0.2f;
    n->h = 0.2f;
    n->event = -1;
    n->target_door = -1;
    n->room = G.w ? world_room_at(G.w, pos) : -1;
    n->obj_yaw_off = m->yaw_off;
    n->hp = 100;
    switch (type) {
    case NPC_173: n->r = 0.23f; n->h = 0.32f; n->speed = 0.38f; break;
    case NPC_106: n->r = n->h = 0.2f; n->speed = 0.012f; n->gravity = 0; n->state = (float)Rand(22000, 27000); break;
    case NPC_096: n->r = n->h = 0.26f; n->speed = 0.09f; n->frame = 936; break;
    case NPC_049: n->speed = 0.015f; n->frame = 18; break;
    case NPC_0492: n->speed = 0.008f; n->frame = 107; break;
    case NPC_939: n->r = n->h = 0.3f; n->speed = 0.04f; n->frame = 290; break;
    case NPC_966: n->speed = 0.01f; n->frame = 15; n->hidden = 1; break;
    case NPC_860: n->r = n->h = 0.25f; n->speed = 0.08f; n->gravity = 0; n->hidden = 1; break;
    case NPC_GUARD: n->speed = 0.02f; n->frame = 77; break;
    case NPC_MTF: n->speed = 0.015f; n->frame = 78; n->angle = yaw; n->blink = 70.0f * 10.0f; break;
    case NPC_CLASSD: case NPC_CLERK: case NPC_OFFICER: case NPC_035: n->r = n->h = 0.32f; n->speed = 0.02f; n->frame = 210; break;
    case NPC_1499: n->speed = 0.015f; n->frame = 296; break;
    case NPC_008: n->speed = 0.012f; n->frame = 11; break;
    case NPC_066: n->speed = 2.0f / 100.0f; n->frame = 2; break;
    case NPC_5131: n->gravity = 0; break;
    case NPC_372: n->gravity = 0; n->speed = 0.02f; break;
    case NPC_TENTACLE: n->gravity = 0; n->obj_yaw_off = 180.0f; n->frame = 2; break;
    default: break;
    }
#ifndef __vita__
    if (getenv("SCP_MDL_OVR")) {
        /* "type,pitch,yawoff": try another orientation */
        int t = -1;
        float pi = 0, yo = 0;
        if (sscanf(getenv("SCP_MDL_OVR"), "%d,%f,%f", &t, &pi, &yo) == 3 && t == type) { m->pitch = pi; m->yaw_off = yo; n->obj_yaw_off = yo; }
    }
#endif
    /* NPCSpeedChange: the SCPs and Nine-Tailed Fox are faster on Euclid (x1.1) and Keter (x1.2) */
    if (type == NPC_173 || type == NPC_106 || type == NPC_096 || type == NPC_049 || type == NPC_939 || type == NPC_MTF)
        n->speed *= G.set.difficulty >= 2 ? 1.2f : (G.set.difficulty == 1 ? 1.1f : 1.0f);
    if (!m->mdl) {
        if (m->is_static) m->mdl = model_get(m->file);
        else m->mdl = anim_get_async(m->file);      /* (read on a thread; drawn once it is in) */
    }
    if (type == NPC_173 && g_n173 < 0) g_n173 = i;
    if (type == NPC_106 && g_n106 < 0) g_n106 = i;
    return i;
}

void npc_remove(int i)
{
    int k;
    if (i < 0 || i >= g_nnpcs) return;
    for (k = 0; k < 3; k++) ch_stop(g_npcs[i].ch[k]);
    g_npcs[i].alive = 0;
    if (g_n173 == i) g_n173 = -1;
    if (g_n106 == i) g_n106 = -1;
}

void npc_set_texture(Npc *n, const char *tex) { str_copy(n->tex_name, tex ? tex : "", sizeof(n->tex_name)); }

/* AnimateNPC: frames advance with FPSfactor; loop wraps back to start */
void npc_animate(Npc *n, float start, float end, float speed, int loop)
{
    if (speed > 0) {
        if (n->frame < start || n->frame > end + 0.5f) n->frame = start;
        n->frame += speed * G.fps_factor;
        if (n->frame > end) n->frame = loop ? start + fmodf(n->frame - end, maxf(end - start, 1.0f)) : end;
    } else if (speed < 0) {
        if (n->frame > start || n->frame < end - 0.5f) n->frame = start;
        n->frame += speed * G.fps_factor;
        if (n->frame < end) n->frame = loop ? start : end;
    }
}

int npc_anim_done(const Npc *n, float end) { return fabsf(n->frame - end) < 0.5f; }

void npc_point_at(Npc *n, vec3 p, float smooth)
{
    float target = point_yaw(n->pos, p);
    n->yaw = smooth > 1.0f ? curve_angle(target, n->yaw, smooth) : target;
}

void npc_move(Npc *n, float speed)
{
    vec3 d = yaw_dir(n->yaw);
    vec3 v = v3(d.x * speed * G.fps_factor, 0, d.z * speed * G.fps_factor);
    vec3 p1;
    float want, got;
    if (fabsf(v.x) + fabsf(v.z) < 1e-6f) return;
    p1 = world_move(G.w, n->pos, n->r, n->h, v, NULL);
    /* held up by a step (a stair): up over it, across, back down (only when blocked: three more sweeps) */
    want = sqrtf(v.x * v.x + v.z * v.z);
    got = v3dist_xz(p1, n->pos);
    if (got < want * 0.5f && n->gravity) {
        const float step = 0.22f;
        vec3 up = world_move(G.w, n->pos, n->r, n->h, v3(0, step, 0), NULL), p2;
        p2 = world_move(G.w, up, n->r, n->h, v, NULL);
        if (v3dist_xz(p2, n->pos) > got + want * 0.25f) {
            p2 = world_move(G.w, p2, n->r, n->h, v3(0, -(up.y - n->pos.y), 0), NULL);
            n->pos = p2;
            return;
        }
    }
    n->pos = p1;
}

void npc_teleport(Npc *n, vec3 pos)
{
    n->pos = pos;
    n->drop_speed = 0;
    n->room = world_room_at(G.w, pos);
}

static void gravity(Npc *n)
{
    CollResult cr;
    if (!n->gravity) return;
    /* no floor to stand on while its room is not loaded: it waits where it is */
    if (n->type != NPC_1499 && (n->room < 0 || !world_room_ready(G.w, n->room))) { n->drop_speed = 0; return; }
    n->drop_speed = maxf(n->drop_speed - 0.005f * G.fps_factor, -0.2f);
    n->pos = world_move(G.w, n->pos, n->r, n->h, v3(0, n->drop_speed * G.fps_factor, 0), &cr);
    if (cr.ground) n->drop_speed = 0;
    if (n->pos.y < -50.0f) { n->pos.y = 0.5f; n->drop_speed = 0; }
}

static vec3 eye_pos(void)
{
    vec3 e;
    float p, y, r;
    player_camera(&e, &p, &y, &r);
    return e;
}

/* the player can see the NPC: in the view cone and nothing solid in between, eyes open */
int npc_player_sees(Npc *n)
{
    vec3 e = eye_pos(), c = v3add(n->pos, v3(0, 0.3f, 0));
    float blink = G.pl.blink_timer;
    if (!(blink < -16.0f || blink > -6.0f)) return 0;
    if (G.pl.kill_timer < 0) return 0;
    if (!gfx_sphere_visible(c, 0.35f)) return 0;
    return world_visible(G.w, e, c);
}

int npc_sees_player(Npc *n)
{
    vec3 e = eye_pos();
    if (v3dist(n->pos, G.pl.pos) > 15.0f) return 0;
    return world_visible(G.w, v3add(n->pos, v3(0, 0.4f, 0)), e);
}

/* follows a waypoint path towards target (FindPath + the path walking of UpdateNPCs); returns 1 while moving */
static int follow_path(Npc *n, vec3 target, float speed, int open_doors)
{
    vec3 to;
    n->path_timer -= G.fps_factor;
    if (n->path_retry > 0) n->path_retry -= G.fps_factor;
    /* (a path walked to its end, or cleared by the caller, is searched again at once; a search that found no way
     * (the target behind locked doors, off the waypoints) only after half a second: it was every frame, and a search
     * that fails has gone through every waypoint it can reach) */
    if (n->path_timer <= 0 || (n->path_i >= n->npath && n->path_retry <= 0)) {
        n->npath = nav_find(n->pos, target, n->path, 24, open_doors);
        n->path_i = 0;
        n->path_timer = 70.0f * 3.0f;
        n->path_retry = n->npath > 0 ? 0.0f : 35.0f;
        if (n->npath > 1 && v3dist_xz(nav_pos(n->path[0]), n->pos) < 0.5f) n->path_i = 1;
    }
    if (n->path_i >= n->npath) return 0;
    to = nav_pos(n->path[n->path_i]);
    {
        int d = nav_door(n->path[n->path_i]);
        if (d >= 0 && open_doors == 1 && !G.w->doors[d].open && v3dist_xz(G.w->doors[d].pos, n->pos) < 1.2f) world_door_set(G.w, d, 1, 1);
    }
    npc_point_at(n, to, 8.0f);
    npc_move(n, speed);
    if (v3dist_xz(n->pos, to) < 0.4f) n->path_i++;
    return 1;
}

int npc_follow(Npc *n, vec3 target, float speed) { return follow_path(n, target, speed, 1); }

/* ---------------------------------------------------------------- SCP-173 */

static Sound *g_horror[17];

static Sound *horror(int i)
{
    char rel[32];
    if (i < 0 || i > 16) return NULL;
    /* (kept for good: pinned, or a trim of the sound cache would leave this pointing at a freed sound) */
    if (!g_horror[i]) { snprintf(rel, sizeof(rel), "Horror/Horror%d", i); g_horror[i] = sget(rel); snd_pin(g_horror[i]); }
    return g_horror[i];
}

static void update_173(Npc *n, int idx)
{
    float dist = n->dist, soundvol;
    int temp = 0, move = 1;
    if (n->idle == 3) return;
    n->state3 = 1;
    if (n->idle_timer > 0.1f) { n->idle = 1; n->idle_timer = maxf(n->idle_timer - G.fps_factor, 0.1f); }
    else if (n->idle_timer == 0.1f) { n->idle = 0; n->idle_timer = 0; }
    if (n->idle == 2) {
        /* in its box, carried by Nine-Tailed Fox (Target: the leader) */
        Npc *t = n->tgt > 0 && n->tgt <= g_nnpcs && g_npcs[n->tgt - 1].alive ? &g_npcs[n->tgt - 1] : NULL;
        if (t) {
            int far = dist > 15.0f * 0.7f && !world_visible(G.w, v3add(n->pos, v3(0, 0.4f, 0)), eye_pos());
            if (!far) {
                float d = v3dist(n->pos, t->pos);
                n->yaw = curve_angle(point_yaw(n->pos, t->pos), n->yaw, 10.0f);
                npc_move(n, 0.016f * clampf((d * 2.0f - 1.0f) * 0.5f, -0.5f, 1.0f));
                n->gravity = 1;
            } else {
                n->pos = v3add(t->pos, v3(0, 0.3f, 0));
                n->drop_speed = 0;
                n->gravity = 0;
            }
        }
        return;
    }
    if (n->idle >= 2) return;
    /* put away under the map (the start room's scene does that) and no way back found: after 20 s it comes back
     * into an unseen room near the player */
    {
        static float away;
        if (n->idle || n->pos.y > -10.0f || !player_in_reachable_room(1)) away = 0;
        else if ((away += G.fps_factor) > 70.0f * 20.0f) {
            int tries;
            for (tries = 0; tries < 60; tries++) {
                int ri = Rand(0, G.w->nrooms - 1);
                float d = v3dist_xz(G.w->rooms[ri].off, G.pl.pos);
                if (G.w->map->rooms[ri].offgrid || d < 12.0f || d > 28.0f || gfx_sphere_visible(G.w->rooms[ri].off, 1.0f)) continue;
                npc_teleport(n, v3add(G.w->rooms[ri].off, v3(0, 0.3f, 0)));
                away = 0;
                break;
            }
        }
    }
    if (!n->idle) {
        if (dist < 15.0f) {
            if (dist < 10.0f && npc_sees_player(n)) { temp = 1; n->enemy = G.pl.pos; }
            soundvol = clampf(sqrtf((n->pos.x - n->prev_x) * (n->pos.x - n->prev_x) + (n->pos.z - n->prev_z) * (n->pos.z - n->prev_z)) * 2.5f, 0, 1);
            if (!ch_playing(n->ch[0])) n->ch[0] = snd_play3d(sget("SCP/173/StoneDrag"), n->pos, 10.0f, n->state, 1);
            else { ch_set_pos(n->ch[0], n->pos); ch_set_vol(n->ch[0], n->state); }
            n->prev_x = n->pos.x;
            n->prev_z = n->pos.z;
            {
                /* (BlinkTimer < -16 Or BlinkTimer > -6) And Not IsNVGBlinking And EntityInView(obj, Camera): the view
                 * frustum only, a wall in between does not let it move */
                float bl = G.pl.blink_timer;
                if ((bl < -16.0f || bl > -6.0f) && !(G.wearing_nvg && G.nvg_blink) && (gfx_sphere_visible(v3add(n->pos, v3(0, -0.15f, 0)), 0.22f) ||
                        gfx_sphere_visible(v3add(n->pos, v3(0, 0.35f, 0)), 0.22f) ||
                        gfx_sphere_visible(v3add(n->pos, v3(0, 0.85f, 0)), 0.22f))) move = 0;
                /* (feet, body, head: one big sphere counted as seen even behind the player up close) */
            }
            n->in_view = !move;
        } else {
            soundvol = 0;
            if (ch_playing(n->ch[0])) ch_stop(n->ch[0]);
        }
        if (!move) {
            G.pl.blur_timer = maxf(G.pl.blur_timer, 0);
            /* BlurVolume = Max(Max(Min((4.0 - dist) / 6.0, 0.9), 0.1), BlurVolume): the nearer it is, the blurrier
             * the view while it is looked at; the 0.1 floor (from 3.4 away on) is left out, the blur's passes would
             * then run whenever it is in sight at all for a 10% trace of the last frame */
            if (dist < 3.4f) G.pl.blur_near173 = maxf(G.pl.blur_near173, minf((4.0f - dist) / 6.0f, 0.9f));
            G.pl.curr_zoom = maxf(G.pl.curr_zoom, (sinf((float)G.time * 50.0f) + 1.0f) * 15.0f * maxf((3.5f - dist) / 3.5f, 0.0f));
            if (dist < 3.5f && G.time - n->last_seen > 60.0f && temp) {
                snd_play(horror(Rand(3, 4)), 1.0f, 0, 0);
                n->last_seen = (float)G.time;
            }
            if (dist < 1.5f && Rand(1, 700) == 1) {
                char rel[32];
                snprintf(rel, sizeof(rel), "SCP/173/Rattle%d", Rand(1, 3));
                snd_play3d(sget(rel), n->pos, 10.0f, 1.0f, 0);
            }
            if (dist < 1.5f && n->last_dist > 2.0f && temp) {
                static const int hs[5] = { 1, 2, 9, 10, 14 };
                G.pl.curr_zoom = 40.0f;
                G.pl.heartbeat_rate = maxf(G.pl.heartbeat_rate, 140.0f);
                G.pl.heartbeat_volume = 0.5f;
                snd_play(horror(hs[Rand(0, 4)]), 1.0f, 0, 0);
            }
            n->last_dist = dist;
            n->state = maxf(0.0f, n->state - G.fps_factor / 20.0f);
        } else {
            if (dist > 50.0f) {
                /* far away: reappear somewhere 15 .. 25 units from the player, out of sight */
                if (Rand(1, 70) == 1 && G.pl.room >= 0 && strcmp(world_room_name(G.w, G.pl.room), "pocketdimension")) {
                    int tries;
                    for (tries = 0; tries < 30; tries++) {
                        int ri = Rand(0, G.w->nrooms - 1);
                        const WRoom *r = &G.w->rooms[ri];
                        float ax = fabsf(G.pl.pos.x - r->off.x), az = fabsf(G.pl.pos.z - r->off.z);
                        if (G.w->map->rooms[ri].offgrid) continue;
                        if (ax < 25.0f && ax > 15.0f && az < 25.0f && az > 15.0f) {
                            npc_teleport(n, v3add(r->off, v3(0, 0.3f, 0)));
                            break;
                        }
                    }
                }
            } else if (dist > 15.0f * 0.8f) {
                /* 3 .. 6 rooms away: TeleportCloser */
                if (Rand(1, 70) == 1 && G.pl.room >= 0) {
                    int ri, best = -1;
                    float bd = dist;
                    for (ri = 0; ri < G.w->nrooms; ri++) {
                        const WRoom *r = &G.w->rooms[ri];
                        float d;
                        if (G.w->map->rooms[ri].offgrid) continue;
                        d = v3dist_xz(r->off, G.pl.pos);
                        if (d < bd && d > 8.0f && v3dist_xz(r->off, n->pos) < 12.0f) { bd = d; best = ri; }
                    }
                    if (best >= 0 && !gfx_sphere_visible(G.w->rooms[best].off, 1.0f)) npc_teleport(n, v3add(G.w->rooms[best].off, v3(0, 0.3f, 0)));
                }
            } else {
                n->state = curve_value(soundvol, n->state, 3.0f);
                /* opens doors in its way: one 1-in-4 try when it reaches a button, again only 5 s later */
                {
                    static int last_door = -1;
                    static double last_try;
                    int di;
                    for (di = 0; di < G.w->ndoors; di++) {
                        WDoor *d = &G.w->doors[di];
                        int b;
                        if (d->locked || d->open || d->code[0] || d->keycard || d->hidden || d->openstate > 0.0f) continue;
                        for (b = 0; b < 2; b++) {
                            if (!d->has_btn[b]) continue;
                            if (fabsf(n->pos.x - d->btn[b].x) < 0.5f && fabsf(n->pos.z - d->btn[b].z) < 0.5f) break;
                        }
                        if (b == 2) continue;
                        if (di == last_door && G.time >= last_try && G.time - last_try < 5.0) break;
                        last_door = di;
                        last_try = G.time;
                        if (Rand(1, 4) == 1) {
                            snd_play3d(sget("Door/DoorOpen173"), d->pos, 10.0f, 1.0f, 0);
                            world_door_set(G.w, di, 1, 0);
                        }
                        break;
                    }
                }
                if (temp) {
                    if (dist < 0.65f) {
                        if (G.pl.kill_timer >= 0 && !G.pl.godmode) {
                            const char *rn = world_room_name(G.w, G.pl.room);
                            char rel[32];
                            if (!strcmp(rn, "lockroom") || !strcmp(rn, "room2closets") || !strcmp(rn, "coffin"))
                                str_copy(G.pl.death_msg, "Subject D-9341. Cause of death: Fatal cervical fracture. The surveillance tapes confirm that the subject was killed by SCP-173.", sizeof(G.pl.death_msg));
                            else if (!strcmp(rn, "173"))
                                str_copy(G.pl.death_msg, "Subject D-9341. Cause of death: Fatal cervical fracture. According to Security Chief Franklin who was present at SCP-173's containment chamber during the breach, the subject was killed by SCP-173 as soon as the disruptions in the electrical network started.", sizeof(G.pl.death_msg));
                            else if (!strcmp(rn, "room2doors"))
                                str_copy(G.pl.death_msg, "\"If I'm not mistaken, one of the main purposes of these rooms was to stop SCP-173 from moving further in the event of a containment breach. So, who's brilliant idea was it to put A GODDAMN MAN-SIZED VENTILATION DUCT in there?\"", sizeof(G.pl.death_msg));
                            else
                                str_copy(G.pl.death_msg, "Subject D-9341. Cause of death: Fatal cervical fracture. Assumed to be attacked by SCP-173.", sizeof(G.pl.death_msg));
                            n->idle = 1;
                            snprintf(rel, sizeof(rel), "SCP/173/NeckSnap%d", Rand(1, 3));
                            snd_play(sget(rel), 1.0f, 0, 0);
                            G.pl.yaw += Rand(0, 1) ? (float)Rand(80, 100) : (float)Rand(-100, -80);
                            player_kill(NULL);
                        }
                    } else {
                        npc_point_at(n, G.pl.pos, 0);
                        npc_move(n, n->speed);
                    }
                } else if (n->enemy.x != 0.0f || n->enemy.z != 0.0f) {
                    if (v3dist_xz(n->pos, n->enemy) > 0.5f) {
                        npc_point_at(n, n->enemy, 3.0f);
                        npc_move(n, n->speed);
                        if (Rand(1, 500) == 1) n->enemy = v3(0, 0, 0);
                    } else
                        n->enemy = v3(0, 0, 0);
                } else {
                    if (Rand(1, 400) == 1) n->yaw = Rnd(0, 360);
                    npc_move(n, n->speed);
                }
            }
        }
    }
    /* (not while an event holds it still: it stands on the intro's balcony) */
    if (!n->idle && n->pos.y > 0.35f + G.w->rooms[n->room >= 0 ? n->room : 0].off.y && n->room >= 0) n->pos.y = minf(n->pos.y, G.w->rooms[n->room].off.y + 0.35f);
    (void)idx;
}

/* ---------------------------------------------------------------- SCP-106 */

/* ---------------------------------------------------------------- SCP-096 */


/* SCP-096 (NPCtype096). state 0: sitting and crying (now and then it gets up: state3 -1 -> state 5); 1: getting
 * up, 2: screaming, 3: 18 seconds of rage (state2), 4: the chase (and its target: n->tgt, room2servers' guard),
 * 5: up and wandering; 6: an event moves it (room2servers). Seeing its face (in front of it, on screen, eyes
 * open) sets it off. */
static void update_096(Npc *n)
{
    float dist = n->dist, f = G.fps_factor;
    Npc *tg = n->tgt > 0 && n->tgt <= g_nnpcs && g_npcs[n->tgt - 1].alive ? &g_npcs[n->tgt - 1] : NULL;
    if (!tg) n->tgt = 0;
    switch ((int)n->state) {
    case 0:
        if (dist >= 8.0f) break;
        achv_give(ACHV_096);
        if (!ch_playing(n->ch[0])) n->ch[0] = snd_play3d(sget("Music/096"), n->pos, 8.0f, 1.0f, 1);
        else ch_set_pos(n->ch[0], n->pos);
        if (n->state3 == -1) {
            npc_animate(n, 936, 1263, 0.1f, 0);
            if (n->frame >= 1262.9f) { n->state = 5; n->state3 = 0; n->frame = 312; ch_stop(n->ch[0]); }
        } else {
            npc_animate(n, 936, 1263, 0.1f, 1);
            if (n->state3 < 70.0f * 6.0f) n->state3 += f;
            else n->state3 = Rand(1, 5) == 1 ? -1.0f : 70.0f * (float)Rand(0, 3);
        }
        {
            float a = wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw);
            if ((a < 90.0f || a > 270.0f) && npc_player_sees(n) && !G.wearing_714) {
                snd_play(sget("SCP/096/Triggered"), 1.0f, 0, 0);
                G.pl.curr_zoom = 10.0f;
                n->frame = 194;
                ch_stop(n->ch[0]);
                n->state = 1;
                n->state3 = 0;
            }
        }
        break;
    case 1: case 2: case 3:
        if (!ch_playing(n->ch[0])) n->ch[0] = snd_play3d(sget("Music/096Angered"), n->pos, 10.0f, 1.0f, 1);
        else ch_set_pos(n->ch[0], n->pos);
        if (n->state == 1) {                     /* getting up */
            if (n->frame < 312.0f) {
                npc_animate(n, 193, 311, 0.3f, 0);
                if (n->frame > 310.9f) { n->state = 2; n->frame = 737; }
            } else if (n->frame <= 422.0f) {
                npc_animate(n, 312, 422, 0.3f, 0);
                if (n->frame > 421.9f) n->frame = 677;
            } else {
                npc_animate(n, 677, 736, 0.3f, 0);
                if (n->frame > 735.9f) { n->state = 2; n->frame = 737; }
            }
        } else if (n->state == 2) {
            npc_animate(n, 737, 822, 0.3f, 0);
            if (n->frame >= 822.0f) { n->state = 3; n->state2 = 0; }
        } else {
            n->state2 += f;
            if (n->state2 > 70.0f * 18.0f) {
                npc_animate(n, 823, 847, n->speed * 8.0f, 0);
                if (n->frame > 846.9f) { n->state = 4; ch_stop(n->ch[0]); n->ch[0] = 0; }
            } else
                npc_animate(n, 737, 822, 0.3f, 1);
        }
        break;
    case 4: {
        G.pl.curr_zoom = curve_value(maxf(G.pl.curr_zoom, (sinf((float)G.time * 1000.0f / 20.0f * DEG2RAD) + 1.0f) * 10.0f), G.pl.curr_zoom, 8.0f);
        if (!tg) {
            if (!ch_playing(n->ch[0])) n->ch[0] = snd_play3d(sget("SCP/096/Scream"), n->pos, 7.5f, 1.0f, 1);
            else ch_set_pos(n->ch[0], n->pos);
            if (!ch_playing(n->ch[1])) n->ch[1] = snd_play(sget("Music/096Chase"), 1.0f, 0, 1);
            ch_set_vol(n->ch[1], minf(maxf(8.0f - dist, 0.6f), 1.0f));
        }
        if (G.pl.kill_timer < 0 && !tg) {
            /* eating */
            npc_animate(n, minf(27.0f, n->frame), 193, 0.5f, 1);
            ch_stop(n->ch[1]);
            break;
        }
        n->timer2 -= f;
        if (n->timer2 <= 0) {
            /* sees its target? every 3 s */
            n->last_seen = tg ? (float)world_visible(G.w, v3add(tg->pos, v3(0, 0.4f, 0)), v3add(n->pos, v3(0, 0.4f, 0)))
                              : (float)world_visible(G.w, v3add(G.pl.pos, v3(0, 0.3f, 0)), v3add(n->pos, v3(0, 0.4f, 0)));
            n->timer2 = 70.0f * 3.0f;
        }
        if (n->last_seen > 0) {
            vec3 at = tg ? tg->pos : G.pl.pos;
            n->npath = 0;
            n->path_timer = maxf(70.0f * 3.0f, n->path_timer);
            if (tg) dist = v3dist(tg->pos, n->pos);
            if (dist < 2.8f || n->frame < 150.0f) {
                /* the leap */
                if (n->frame > 193.0f) n->frame = 2.0f;
                npc_animate(n, 2, 193, 0.7f, 1);
                if (dist > 1.0f)
                    n->curr_speed = curve_value(n->speed * 2.0f, n->curr_speed, 15.0f);
                else {
                    n->curr_speed = 0;
                    if (!tg && G.pl.kill_timer >= 0 && !G.pl.godmode) {
                        int k;
                        snd_play(sget("Character/D9341/Damage5"), 1.0f, 0, 0);
                        G.pl.camera_shake = 30.0f;
                        G.pl.blur_timer = 2000.0f;
                        player_kill("A large amount of blood found in [DATA REDACTED]. DNA indentified as Subject D-9341. Most likely [DATA REDACTED] by SCP-096.");
                        for (k = 0; k <= 6; k++)
                            decal_floor(Rand(15, 16), v3(G.pl.pos.x + Rnd(-0.1f, 0.1f), G.pl.pos.y - 0.05f, G.pl.pos.z + Rnd(-0.1f, 0.1f)), 0.6f, Rnd(0.2f, 0.6f));
                    }
                }
                npc_point_at(n, at, 0);
            } else {
                npc_point_at(n, at, 5.0f);
                if (n->frame > 847.0f) n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
                if (n->frame < 906.0f) npc_animate(n, 737, 906, n->speed * 8.0f, 0);
                else npc_animate(n, 907, 935, n->curr_speed * 8.0f, 1);
            }
            npc_move(n, n->curr_speed);
        } else {
            /* along the waypoints, bursting the doors open */
            if (n->frame > 847.0f) n->curr_speed = curve_value(n->speed * 1.5f, n->curr_speed, 15.0f);
            if (follow_path(n, tg ? tg->pos : G.pl.pos, n->curr_speed, 2)) {
                if (n->frame < 906.0f) npc_animate(n, 737, 906, n->speed * 8.0f, 0);
                else npc_animate(n, 907, 935, n->curr_speed * 8.0f, 1);
            } else
                npc_animate(n, 737, 822, 0.2f, 1);
        }
        {
            int di = world_door_near(G.w, n->pos, 1.2f);
            if (di >= 0 && !G.w->doors[di].open && G.w->doors[di].openstate <= 0 && G.w->doors[di].dir != DOOR_BIG) {
                world_door_set(G.w, di, 1, 0);
                G.w->doors[di].fastopen = 1;
                snd_play3d(sget("Door/DoorOpenFast"), G.w->doors[di].pos, 10.0f, 1.0f, 0);
            }
        }
        if ((dist > 32.0f || n->pos.y < -50.0f) && Rand(1, 50) == 1) npc_teleport_closer(n);
        break;
    }
    case 5:
        if (dist >= 16.0f) break;
        if (dist < 4.0f) achv_give(ACHV_096);
        if (!ch_playing(n->ch[0])) n->ch[0] = snd_play3d(sget("Music/096"), n->pos, 14.0f, 1.0f, 1);
        else ch_set_pos(n->ch[0], n->pos);
        if (n->frame >= 422.0f) {
            n->state2 += f;
            if (n->state2 > 1000.0f) {
                /* walking around */
                if (n->state2 > 1600.0f) n->state2 = (float)Rand(0, 500);
                n->curr_speed = curve_value(n->speed * 0.1f, n->curr_speed, 5.0f);
                if (n->frame < 1382.0f) npc_animate(n, 1369, 1382, n->curr_speed * 45.0f, 0);
                else npc_animate(n, 1383, 1456, n->curr_speed * 45.0f, 1);
                n->timer2 -= f;
                if (n->timer2 <= 0) {
                    n->last_seen = (float)world_visible(G.w, v3add(G.pl.pos, v3(0, 0.3f, 0)), v3add(n->pos, v3(0, 0.4f, 0)));
                    if (n->last_seen == 0) {
                        vec3 a = v3add(n->pos, v3(0, 0.1f, 0));
                        if (world_pick(G.w, a, v3mad(a, yaw_dir(n->yaw), 1.5f), NULL, NULL)) n->angle = n->yaw + Rnd(80, 110);
                    }
                    n->timer2 = 70.0f * 3.0f;
                }
                if (n->last_seen > 0) {
                    npc_point_at(n, G.pl.pos, 130.0f);
                    if (dist < 1.5f) n->state2 = 0;
                } else
                    n->yaw = curve_angle(n->angle, n->yaw, 50.0f);
            } else if (n->frame > 472.0f) {
                /* walk to idle */
                n->curr_speed = curve_value(n->speed * 0.05f, n->curr_speed, 8.0f);
                npc_animate(n, 1383, 1469, n->curr_speed * 45.0f, 0);
                if (n->frame >= 1468.9f) n->frame = 423;
            } else {
                n->curr_speed = curve_value(0.0f, n->curr_speed, 4.0f);
                npc_animate(n, 423, 471, 0.2f, 1);
            }
            npc_move(n, n->curr_speed);
        } else
            npc_animate(n, 312, 422, 0.3f, 0);
        {
            float a = wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw);
            if ((a < 55.0f || a > 305.0f) && npc_player_sees(n) && !G.wearing_714) {
                snd_play(sget("SCP/096/Triggered"), 1.0f, 0, 0);
                G.pl.curr_zoom = 10.0f;
                if (n->frame >= 422.0f) n->frame = 677;
                ch_stop(n->ch[0]);
                n->state = 2;
            }
        }
        break;
    default:                                     /* 6: room2servers moves it */
        break;
    }
}

/* ---------------------------------------------------------------- SCP-049 and SCP-049-2 */

/* ---------------------------------------------------------------- SCP-939 */

/* room3storage's waypoints (Objects[4..16], RoomScale units) the SCP-939 instances patrol */
vec3 npc939_point(int room, int idx)
{
    static const float p[13][2] = { { 2128, 2048 }, { 2128, -1136 }, { 3824, -1168 }, { 3760, 2048 }, { 4848, 112 }, { 592, 6352 },
        { 2928, 6352 }, { 2928, 5200 }, { 592, 5200 }, { 1136, 2944 }, { 1104, 1184 }, { -464, 1216 }, { -432, 2976 } };
    idx = clampi(idx, 4, 16) - 4;
    return world_room_point_rs(G.w, room, p[idx][0], -5550.0f, p[idx][1]);
}

/* SCP-939 (UpdateNPCs NPCtype939): patrols (state 2: towards Objects[state2], cycling back to
 * PrevState - 3 = timer2 - 3), stops to listen (1), hunts what it hears (3) */
static void update_939(Npc *n)
{
    float dist = n->dist, prev = n->frame;
    int room = n->event >= 0 ? g_events[n->event].room : n->room;
    char rel[48];
    /* (dormant, 66, out of room3storage; its event wakes them when the player comes down) */
    if (G.pl.room < 0 || strcmp(world_room_name(G.w, G.pl.room), "room3storage")) n->state = 66;
    (void)room;
    n->hidden = n->state >= 66;
    if (n->state >= 66) return;
    if (n->timer2 <= 0) n->timer2 = n->state2 <= 7.0f ? 7.0f : (n->state2 <= 12.0f ? 12.0f : 16.0f);
    switch ((int)n->state) {
    case 0:
        npc_animate(n, 290, 405, 0.1f, 1);
        break;
    case 1:                                      /* stops and listens */
        if (n->frame >= 644 && n->frame < 683) {
            n->curr_speed = curve_value(n->speed * 0.05f, n->curr_speed, 10.0f);
            npc_animate(n, 644, 683, 28.0f * n->curr_speed * 4.0f, 0);
            if (n->frame >= 682) n->frame = 175;
        } else {
            n->curr_speed = curve_value(0, n->curr_speed, 5.0f);
            npc_animate(n, 175, 297, 0.22f, 0);
            if (n->frame >= 296) n->state = 2;
        }
        n->last_seen = 0;
        npc_move(n, n->curr_speed);
        break;
    case 2: {                                    /* patrols */
        vec3 to;
        float d;
        n->state2 = maxf(n->state2, n->timer2 - 3.0f);
        to = npc939_point(room, (int)n->state2);
        d = v3dist(n->pos, to);
        n->curr_speed = curve_value(n->speed * 0.3f * minf(d, 1.0f), n->curr_speed, 10.0f);
        npc_move(n, n->curr_speed);
        npc_animate(n, 644, 683, 28.0f * n->curr_speed, 1);
        if ((prev < 664 && n->frame >= 664) || (prev > 673 && n->frame < 654)) {
            snprintf(rel, sizeof(rel), "Step/SCP/StepSCP%d", Rand(1, 4));
            snd_play3d(sget(rel), n->pos, 12.0f, 1.0f, 0);
            if (Rand(1, 10) == 1 && !ch_playing(n->ch[0])) {
                snprintf(rel, sizeof(rel), "SCP/939/%dLure%d", n->id % 3, Rand(1, 10));
                n->ch[0] = snd_play3d(sget(rel), n->pos, 10.0f, 1.0f, 0);
            }
        }
        n->yaw = curve_angle(point_yaw(n->pos, to), n->yaw, 20.0f);
        if (v3dist_xz(n->pos, to) < 0.4f) {
            n->state2 += 1;
            if (n->state2 > n->timer2) n->state2 = n->timer2 - 3.0f;
            n->state = 1;
        }
        break;
    }
    case 3:                                      /* hunts */
        if (G.pl.kill_timer >= 0 && npc_sees_player(n)) { n->enemy = G.pl.pos; n->last_seen = 70.0f; }
        if (n->last_seen > 0) {
            if (n->frame >= 18.0f && n->frame < 68.0f) {
                int hit = 0;
                n->curr_speed = curve_value(0, n->curr_speed, 5.0f);
                npc_animate(n, 18, 68, 0.5f, 1);
                if ((prev < 24 && n->frame >= 24) || (prev < 57 && n->frame >= 57)) hit = 1;
                if (hit) {
                    if (v3dist_xz(n->enemy, n->pos) < 1.5f && dist < 1.8f) {
                        snd_play(sget("General/Slash1"), 1.0f, 0, 0);
                        G.pl.injuries += Rnd(1.5f, 2.5f) - (G.wearing_vest ? 0.5f : 0.0f);
                        G.pl.blur_timer = 500;
                    } else
                        n->frame = 449;
                }
                if (G.pl.injuries > 4.0f && G.pl.kill_timer >= 0) {
                    str_copy(G.pl.death_msg, "\"All four (4) escaped SCP-939 specimens have been captured and recontained successfully. Three (3) of them made quite a mess at Storage Area 6. A cleaning team has been dispatched.\"", sizeof(G.pl.death_msg));
                    player_kill(NULL);
                    if (!G.pl.godmode) n->state = 5;
                }
            } else if (n->last_seen >= 69.0f) {
                n->curr_speed = curve_value(n->speed, n->curr_speed, 20.0f);
                npc_animate(n, 449, 464, 6.0f * n->curr_speed, 1);
                if ((prev < 452 && n->frame >= 452) || (prev < 459 && n->frame >= 459)) {
                    snprintf(rel, sizeof(rel), "Step/Run%d", Rand(1, 8));
                    snd_play3d(sget(rel), n->pos, 12.0f, 1.0f, 0);
                }
                if (v3dist_xz(n->enemy, n->pos) < 1.1f) n->frame = 18;
            } else {
                n->curr_speed = curve_value(0, n->curr_speed, 5.0f);
                npc_animate(n, 175, 297, 5.0f * n->curr_speed, 1);
            }
            n->yaw = curve_angle(point_yaw(n->pos, n->enemy), n->yaw, 15.0f);
            npc_move(n, n->curr_speed);
            n->last_seen -= G.fps_factor;
        } else
            n->state = 2;
        break;
    case 5:
        if (n->frame < 68) npc_animate(n, 18, 68, 0.5f, 0);
        else npc_animate(n, 464, 473, 0.5f, 0);
        break;
    default:
        break;
    }
    if (n->state < 3 && G.pl.kill_timer >= 0 && !n->idle) {      /* (idle: IgnorePlayer, room3storage's trigger boxes) */
        float d = dist;
        if (d < 4.0f) d -= (float)npc_sees_player(n);
        if (G.pl.sound_volume * 1.2f > d || d < 1.5f) {
            if (n->state3 == 0) {
                snprintf(rel, sizeof(rel), "SCP/939/%dAttack%d", n->id % 3, Rand(1, 3));
                n->ch[0] = snd_play3d(sget(rel), n->pos, 10.0f, 1.0f, 0);
                snd_play(sget("SCP/939/attack"), 1.0f, 0, 0);
                n->state3 = 1;
            }
            n->state = 3;
            n->enemy = G.pl.pos;
            n->last_seen = 70.0f;
        } else if (G.pl.sound_volume * 1.6f > d) {
            if (n->state != 1 && n->timer <= 0) {
                snprintf(rel, sizeof(rel), "SCP/939/%dAlert%d", n->id % 3, Rand(1, 3));
                n->ch[0] = snd_play3d(sget(rel), n->pos, 10.0f, 1.0f, 0);
                n->frame = 175;
                n->timer = 70.0f * 3.0f;
            }
            n->state = 1;
        }
        n->timer -= G.fps_factor;
    }
}

/* ---------------------------------------------------------------- MTF (UpdateMTFUnit: mtf.c) */


/* Shoot's muzzle flash: in front of the gun (MoveEntity pvt, 0.8, 10.75, 6.9 model units from the model origin) */
void npc_muzzle_flash(const Npc *n)
{
    float y = n->yaw * DEG2RAD, s = 0.079f;
    vec3 o = v3(n->pos.x, n->pos.y - 0.15f, n->pos.z);
    vec3 p = v3(o.x + cosf(y) * 0.8f * s - sinf(y) * 6.9f * s, o.y + 10.75f * s, o.z + sinf(y) * 0.8f * s + cosf(y) * 6.9f * s);
    Particle *q = particle_create(p, PT_FLASH, Rnd(0.08f, 0.1f), 0.0f, 5.0f);
    q->a_change = -0.15f;
}


/* ---------------------------------------------------------------- SCP-066, Eric's toy: stares (frames 2-450 are
 * its turn in place: angle * 1.2445 + 2), rolls at the player, plays its notes (or Beethoven), rolls away */
static void update_066(Npc *n)
{
    float dist = v3dist_xz(G.pl.pos, n->pos), prev = n->frame;
    switch ((int)n->state) {
    case 0:
        if (dist > 20.0f) {
            npc_animate(n, 451, 612, 0.2f, 1);
            /* every 5 s it is somewhere else: a waypoint (not a door's) within 4 */
            n->timer2 -= G.fps_factor;
            if (n->timer2 <= 0) {
                int k, cnt = nav_count();
                for (k = 0; k < cnt; k++) {
                    vec3 w;
                    if (nav_door(k) >= 0) continue;
                    w = nav_pos(k);
                    if (fabsf(w.x - n->pos.x) < 4.0f && fabsf(w.z - n->pos.z) < 4.0f) { npc_teleport(n, v3(w.x, w.y + 0.3f, w.z)); break; }
                }
                n->timer2 = 70.0f * 5.0f;
            }
        } else if (dist < 8.0f) { n->last_dist = Rnd(1.0f, 2.5f); n->state = 1; }
        break;
    case 1:
        if (n->frame < 451.0f) {
            float d = wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw);
            float a = wrap_angle(curve_angle(d - 180.0f, (n->frame - 2.0f) / 1.2445f, 15.0f));
            n->frame = a * 1.2445f + 2.0f;
        } else {
            npc_animate(n, 636, 646, 0.4f, 0);
            if (n->frame >= 646.0f) n->frame = 2;
        }
        if (Rand(1, 700) == 1) {
            char rel[32];
            snprintf(rel, sizeof(rel), "SCP/066/Eric%d", Rand(1, 3));
            snd_play3d(sget(rel), n->pos, 8.0f, 1.0f, 0);
        }
        if (dist < 1.0f + n->last_dist) n->state = (float)Rand(2, 3);
        break;
    case 2:
        if (n->frame < 647.0f) {
            float a = curve_angle(0, (n->frame - 2.0f) / 1.2445f, 5.0f);
            n->frame = (a < 5.0f || a > 355.0f) ? 647.0f : a * 1.2445f + 2.0f;
        } else if (n->frame >= 682.5f) {
            if (n->state2 == 0) {
                char rel[32];
                int i;
                if (Rand(1, 2) == 1) snprintf(rel, sizeof(rel), "SCP/066/Eric%d", Rand(1, 3));
                else snprintf(rel, sizeof(rel), "SCP/066/Notes%d", Rand(1, 6));
                snd_play3d(sget(rel), n->pos, 8.0f, 1.0f, 0);
                switch (Rand(1, 6)) {
                case 1:
                    n->ch[1] = snd_play3d(sget("SCP/066/Beethoven"), n->pos, 10.0f, 1.0f, 0);
                    G.deaf_timer = 70.0f * (45.0f + 15.0f * (G.set.difficulty >= 2 ? 1.0f : 0.0f));
                    G.pl.camera_shake = 10.0f;
                    break;
                case 2: n->state3 = (float)Rand(700, 1400); break;
                case 3:
                    for (i = 0; i < G.w->ndoors; i++) {
                        WDoor *d = &G.w->doors[i];
                        if (!d->locked && !d->keycard && !d->code[0] && fabsf(d->pos.x - n->pos.x) < 16.0f && fabsf(d->pos.z - n->pos.z) < 16.0f)
                            world_door_set(G.w, i, !d->open, 1);
                    }
                    break;
                case 4: {
                    Decal *dc = decal_floor(1, n->pos, 0.6f, 0.3f);
                    (void)dc;
                    G.pl.camera_shake = 5.0f;
                    snd_play(sget("General/BodyFall"), 1.0f, 0, 0);
                    if (dist < 0.8f) G.pl.injuries += Rnd(0.3f, 0.5f);
                    break;
                }
                }
            }
            n->state2 += G.fps_factor;
            if (n->state2 > 70.0f) { n->state = 3; n->state2 = 0; }
        } else {
            n->curr_speed = curve_value(n->speed * 1.5f, n->curr_speed, 10.0f);
            n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos) - 180.0f, n->yaw, 10.0f);
            npc_animate(n, 647, 683, n->curr_speed * 25.0f, 0);
            npc_move(n, -n->curr_speed);
        }
        break;
    case 3: {
        float ang = curve_angle(point_yaw(n->pos, G.pl.pos) + n->target.x - 180.0f, n->yaw, 10.0f);
        n->yaw = ang;
        n->curr_speed = curve_value(n->speed, n->curr_speed, 10.0f);
        npc_move(n, n->curr_speed);
        if (Rand(1, 100) == 1) n->target.x = Rnd(-20.0f, 20.0f);
        n->state2 += G.fps_factor;
        if (n->state2 > 250.0f) {
            npc_animate(n, 684, 647, -n->curr_speed * 25.0f, 0);
            if (n->frame <= 647.5f) { n->state = 0; n->state2 = 0; }
        } else
            npc_animate(n, 684, 647, -n->curr_speed * 25.0f, 1);
        break;
    }
    }
    (void)prev;
    if (n->state > 1) {
        if (!ch_playing(n->ch[0])) n->ch[0] = snd_play3d(sget("SCP/066/Rolling"), n->pos, 20.0f, 1.0f, 0);
        else ch_set_pos(n->ch[0], n->pos);
    }
    if (n->state3 > 0) {
        /* the lights dim, the heart races */
        n->state3 -= G.fps_factor;
        G.light_vol = minf(G.light_vol, G.temp_light_vol * (1.0f - minf(maxf(n->state3 / 500.0f, 0.01f), 0.6f)));
        G.pl.heartbeat_rate = maxf(G.pl.heartbeat_rate, 130.0f);
        G.pl.heartbeat_volume = maxf(G.pl.heartbeat_volume, minf(n->state3 / 1000.0f, 1.0f));
    }
    if (ch_playing(n->ch[1])) {
        ch_set_pos(n->ch[1], n->pos);
        G.pl.blur_timer = maxf((5.0f - dist) * 300.0f, G.pl.blur_timer);
    }
}

/* ---------------------------------------------------------------- SCP-035's tentacles (state 0 coming up out of
 * the floor when the player gets close, 1 idle, 2 striking) */
static void update_tentacle(Npc *n)
{
    float dist = v3dist(n->pos, G.pl.pos);
    n->drop_speed = 0;
    if (dist >= 15.0f) return;
    switch ((int)n->state) {
    case 0:
        if (n->frame > 283.0f) {
            G.pl.heartbeat_volume = maxf(curve_value(1.0f, G.pl.heartbeat_volume, 50.0f), G.pl.heartbeat_volume);
            G.pl.heartbeat_rate = maxf(curve_value(130.0f, G.pl.heartbeat_rate, 100.0f), G.pl.heartbeat_rate);
            n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 25.0f);
            npc_animate(n, 283, 389, 0.3f, 0);
            if (n->frame > 388.0f) { n->state = 1; ch_stop(n->ch[1]); n->ch[1] = -1; }
        } else if (dist < 2.5f) {
            n->frame = 284;
            n->hidden = 0;
            n->ch[1] = snd_play(sget("Room/035Chamber/TentacleSpawn"), 1.0f, 0, 0);
        } else
            n->hidden = 1;               /* (still below the floor) */
        break;
    case 1:
        if (!ch_playing(n->ch[1])) n->ch[1] = snd_play3d(sget("Room/035Chamber/TentacleIdle"), n->pos, 10.0f, 1.0f, 0);
        if (dist < 1.8f && fabsf(wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw + 180.0f) - 180.0f) < 20.0f) n->state = 2;
        n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 25.0f);
        npc_animate(n, 33, 174, 0.3f, 1);
        break;
    case 2:
        if (n->frame > 33.0f && n->frame < 174.0f) npc_animate(n, 33, 174, 2.0f, 0);
        else {
            n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 10.0f);
            if (n->frame > 33.0f) {
                char rel[48];
                ch_stop(n->ch[1]);
                n->ch[1] = -1;
                n->frame = 2;
                snprintf(rel, sizeof(rel), "Room/035Chamber/TentacleAttack%d", Rand(1, 2));
                snd_play(sget(rel), 1.0f, 0, 0);
            }
            npc_animate(n, 2, 32, 0.3f, 0);
            if (n->frame >= 5.0f && n->frame < 6.0f) {
                if (dist < 1.8f && fabsf(wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw + 180.0f) - 180.0f) < 20.0f && G.pl.kill_timer >= 0) {
                    if (G.wearing_hazmat) {
                        G.pl.injuries += Rnd(0.0f, 0.5f);
                        snd_play(sget("General/BodyFall"), 1.0f, 0, 0);
                    } else {
                        char rel[40];
                        G.pl.blur_timer = 100;
                        G.pl.injuries += Rnd(1.0f, 1.5f);
                        snprintf(rel, sizeof(rel), "Character/D9341/Damage%d", Rand(2, 3));
                        snd_play(sget(rel), 1.0f, 0, 0);
                        if (G.pl.injuries > 3.0f) {
                            const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
                            if (!strcmp(rn, "room2offices"))
                                str_copy(G.pl.death_msg, "\"One large and highly active tentacle-like appendage seems to have grown outside the dead body of a scientist within office area [REDACTED]. Its level of aggression is unlike anything we've seen before - it looks like it has beaten some unfortunate Class D to death at some point during the breach.\"", sizeof(G.pl.death_msg));
                            else
                                str_copy(G.pl.death_msg, "\"We will need more than the regular cleaning team to take care of this. Two large and highly active tentacle-like appendages seem to have formed inside the chamber. Their level of aggression is unlike anything we've seen before - it looks like they have beaten some unfortunate Class D to death at some point during the breach.\"", sizeof(G.pl.death_msg));
                            player_kill(NULL);
                        }
                    }
                }
                n->frame = 6;
            } else if (n->frame >= 31.5f) {
                n->state = 1;
                n->frame = 173;
            }
        }
        break;
    }
}

/* ---------------------------------------------------------------- SCP-513-1: rung, the bell's ghost appears a few
 * waypoints away, watches, then drifts along the waypoints away from the player (path[0]: its waypoint,
 * state 0 watching / 1 moving / 2 still; state2: how long it stays; timer2: which pose; target: its drift) */
static void bell_snd(void)
{
    char rel[32];
    snprintf(rel, sizeof(rel), "SCP/513/Bell%d", Rand(2, 3));
    snd_play(sget(rel), 1.0f, 0, 0);
}

static void update_5131(Npc *n)
{
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    float dist, ms = (float)fmod(G.time * 1000.0, 720000.0);
    n->drop_speed = 0;
    if (!strcmp(rn, "pocketdimension")) return;
    if (n->idle) {
        n->hidden = 1;
        if (Rand(1, 200) == 1) {
            int i, nn = nav_count();
            for (i = 0; i < nn; i++) {
                vec3 w = nav_pos(i);
                float x = fabsf(G.pl.pos.x - w.x), z = fabsf(G.pl.pos.z - w.z);
                if (nav_room(i) == G.pl.room || x <= 3 || x >= 9 || z <= 3 || z >= 9) continue;
                npc_teleport(n, w);
                n->hidden = 0;
                n->last_seen = 0;
                n->path[0] = i;
                n->idle = 0;
                n->state2 = (float)Rand(15, 20) * 70.0f;
                n->state = maxf((float)Rand(-1, 2), 0.0f);
                n->timer2 = (float)Rand(0, 1);
                break;
            }
        }
        return;
    }
    dist = v3dist(G.pl.pos, n->pos);
    /* obj2, the second image: drifts off it now and then (PrevX / PrevZ) */
    n->prev_x = curve_value(0.0f, n->prev_x, 10.0f);
    n->prev_z = curve_value(0.0f, n->prev_z, 10.0f);
    if (Rand(1, 100) == 1) {
        if (Rand(1, 5) == 1) { n->prev_x = (G.pl.pos.x - n->pos.x) * 0.9f; n->prev_z = (G.pl.pos.z - n->pos.z) * 0.9f; }
        else { n->prev_x = Rnd(0.1f, 0.5f); n->prev_z = Rnd(0.1f, 0.5f); }
    }
    if (n->state == 0) {
        if (n->timer2 == 0) npc_animate(n, 2, 74, 0.2f, 1);
        else npc_animate(n, 75, 124, 0.2f, 1);
        if (n->last_seen != 0) {
            n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 40.0f);
            if (dist < 4.0f) n->state = (float)Rand(1, 2);
        } else if (dist < 6.0f && Rand(1, 5) == 1 && npc_player_sees(n)) {
            n->last_seen = 1;
            bell_snd();
        }
    } else {
        if (n->path[0] < 0) {
            int i, nn = nav_count();
            for (i = 0; i < nn; i++) {
                vec3 w = nav_pos(i);
                float x = fabsf(n->pos.x - w.x), z = fabsf(n->pos.z - w.z);
                if (x < 8.0f && x > 1.0f && z < 8.0f && z > 1.0f && v3dist(G.pl.pos, w) > dist) { n->path[0] = i; break; }
            }
            if (n->path[0] < 0) { n->idle = 1; n->state2 = 0; }
        } else {
            vec3 w = nav_pos(n->path[0]);
            if (v3dist(n->pos, w) > 1.0f) {
                vec3 d = v3sub(w, n->pos);
                float len = v3len(d);
                n->yaw = curve_angle(point_yaw(n->pos, w), n->yaw, 15.0f);
                n->curr_speed = curve_value(0.05f * maxf((7.0f - dist) / 7.0f, 0.0f), n->curr_speed, 15.0f);
                if (len > 0.001f) n->pos = v3add(n->pos, v3scale(d, minf(n->curr_speed * G.fps_factor + (Rand(1, 200) == 1 ? 0.5f : 0.0f), len) / len));
            } else {
                int links[8], k, nl = nav_links(n->path[0], links, 8), next = -1;
                for (k = 0; k < nl; k++)
                    if (v3dist(G.pl.pos, nav_pos(links[k])) > dist) {
                        if (n->last_seen == 0 && npc_player_sees(n)) { n->last_seen = 1; bell_snd(); }
                        next = links[k];
                        break;
                    }
                n->path[0] = next;
                if (next < 0) n->state2 = 0;
            }
        }
        if (n->state == 1) {
            if (n->timer2 == 0) npc_animate(n, 125, 194, n->curr_speed * 20.0f, 1);
            else npc_animate(n, 195, 264, n->curr_speed * 20.0f, 1);
        } else {
            if (n->timer2 == 0) npc_animate(n, 2, 74, 0.2f, 1);
            else npc_animate(n, 75, 124, 0.2f, 1);
        }
    }
    (void)ms;
    if (n->state2 > 0) {
        if (dist < 4.0f) n->state2 -= G.fps_factor * 4.0f;
        n->state2 -= G.fps_factor;
    } else {
        n->path[0] = -1;
        n->idle = 1;
        n->state2 = 0;
    }
}

/* ---------------------------------------------------------------- SCP-372: darts about at the edge of the view */

static void rustle(Npc *n, float vol)
{
    char rel[40];
    snprintf(rel, sizeof(rel), "SCP/372/Rustle%d", Rand(0, 2));
    n->ch[0] = snd_play3d(sget(rel), n->pos, 8.0f, vol, 0);
}

static void update_372(Npc *n)
{
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    n->drop_speed = 0;
    if (!strcmp(rn, "pocketdimension") || !strcmp(rn, "dimension1499")) return;
    if (n->idle) {
        n->hidden = 1;
        if (Rand(1, 50) == 1 && G.pl.blink_timer < -5.0f && G.pl.blink_timer > -15.0f) {
            float a = G.pl.yaw + Rnd(-90.0f, 90.0f), d = Rnd(1.5f, 2.0f);
            n->hidden = 0;
            npc_teleport(n, v3(G.pl.pos.x + sinf(a * DEG2RAD) * d, G.pl.pos.y + 0.2f, G.pl.pos.z + cosf(a * DEG2RAD) * d));
            n->idle = 0;
            n->state = (float)Rand(20, 60);
            if (Rand(1, 300) == 1) rustle(n, Rnd(0.0f, 0.2f));
        }
        return;
    }
    n->hidden = 0;
    npc_animate(n, 32, 113, 0.4f, 1);
    if (gfx_sphere_visible(v3add(n->pos, v3(0, 0.3f, 0)), 0.2f)) {
        achv_give(ACHV_372);
        float angle;
        if (Rand(1, 30) == 1 && !ch_playing(n->ch[0]) && world_visible(G.w, eye_pos(), v3add(n->pos, v3(0, 0.3f, 0)))) rustle(n, 0.3f);
        angle = wrap_angle(G.pl.yaw - point_yaw(G.pl.pos, n->pos));
        n->yaw = angle < 180.0f ? G.pl.yaw - 80.0f : G.pl.yaw + 80.0f;
        {
            vec3 d = yaw_dir(n->yaw);
            n->pos = v3add(n->pos, v3scale(d, 0.03f * G.fps_factor));     /* (a pivot: no collision) */
        }
        n->state -= G.fps_factor;
    }
    n->state -= G.fps_factor / 80.0f;
    if (n->state <= 0) n->idle = 1;
}

/* ---------------------------------------------------------------- SCP-008-1 (the medical bay's zombie) */

/* (NPCtype008) state 0: lying by the wall, 1: getting up, 2: active (sees -> at the player, State2: 2 s of memory;
 * lost -> a path every 5 s (PathTimer), opening the plain doors on it, giving up at a locked one; far (> 15) for
 * 15 s (25 on Keter) -> 4), 3: the attack (two hits: injuries, infection), 4: away (hidden; now and then it comes
 * back at a waypoint 4..12 from where it was, in a room the player is not in; hidden where it was meanwhile).
 * timer: PathTimer, state3: the time far away. */
static void update_008(Npc *n)
{
    float prev = n->frame, dist = n->dist, f = G.fps_factor, ag = G.set.difficulty >= 2 ? 1.0f : 0.0f;
    if (n->is_dead) {
        ch_stop(n->ch[1]);
        npc_animate(n, 344, 363, 0.5f, 0);
        return;
    }
    n->blink = 1;
    switch ((int)n->state) {
    case 0:                                      /* lying next to the wall */
        n->frame = 11;
        break;
    case 1:                                      /* getting up */
        npc_animate(n, 11, 32, 0.1f, 0);
        if (n->frame >= 29.0f) n->state = 2;
        break;
    case 2: {
        int sees = mtf_sees_player(n, 0) == 1;
        if (sees || n->state2 > 0) {
            n->state2 = sees ? 70.0f * 2.0f : maxf(n->state2 - f, 0.0f);
            n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 20.0f);
            npc_animate(n, 64, 93, n->curr_speed * 30.0f, 1);
            n->curr_speed = curve_value(n->speed * 0.7f, n->curr_speed, 20.0f);
            npc_move(n, n->curr_speed);
            if (dist < 1.0f && fabsf(wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw + 180.0f) - 180.0f) <= 60.0f) n->state = 3;
            n->timer = 0;
            n->path_status = 0;
            n->path_i = 0;
            n->state3 = 0;
        } else {
            if (n->path_status == 1) {
                if (n->path_i >= n->npath) {
                    n->path_i = 0;
                    n->path_status = 0;
                } else {
                    vec3 w = nav_pos(n->path[n->path_i]);
                    float d2;
                    n->yaw = curve_angle(point_yaw(n->pos, w), n->yaw, 20.0f);
                    npc_animate(n, 64, 93, n->curr_speed * 30.0f, 1);
                    n->curr_speed = curve_value(n->speed * 0.7f, n->curr_speed, 20.0f);
                    npc_move(n, n->curr_speed);
                    d2 = v3dist(n->pos, w);
                    if (d2 < 0.6f) {
                        int ok = 1, di = nav_door(n->path[n->path_i]);
                        if (di >= 0 && !G.w->doors[di].is_elevator) {
                            WDoor *dr = &G.w->doors[di];
                            if (dr->locked || dr->keycard > 0 || dr->code[0]) ok = 0;
                            else if (!dr->open) world_door_set(G.w, di, 1, 1);
                        }
                        if (d2 < 0.2f && ok) n->path_i++;
                        else if (d2 < 0.5f && !ok) { n->path_status = 0; n->timer = 0; }
                    }
                }
            } else {
                npc_animate(n, 323, 344, 0.2f, 1);
                n->curr_speed = 0;
                if (n->timer < 70.0f * 5.0f)
                    n->timer += Rnd(1.0f, 2.0f + 2.0f * ag) * f;
                else {
                    n->npath = nav_find(n->pos, G.pl.pos, n->path, 20, 0);
                    n->path_i = 0;
                    n->path_status = n->npath > 0 ? 1 : 2;
                    n->timer = 0;
                }
            }
            if (dist > 15.0f) {
                if (n->state3 < 70.0f * (15.0f + 10.0f * ag))
                    n->state3 += f;
                else {
                    n->state3 = 70.0f * 6.0f * 60.0f;
                    n->state = 4;
                }
            }
        }
        if (n->curr_speed > 0.005f && ((prev < 80 && n->frame >= 80) || (prev > 92 && n->frame < 65))) {
            char rel[32];
            snprintf(rel, sizeof(rel), "Step/Step%d", Rand(1, 8));
            snd_play3d(sget(rel), n->pos, 8.0f, Rnd(0.3f, 0.5f), 0);
        }
        if (!ch_playing(n->ch[1])) n->ch[1] = snd_play3d(sget("SCP/049/0492Breath"), n->pos, 10.0f, 1.0f, 0);
        ch_set_pos(n->ch[1], n->pos);
        break;
    }
    case 3:                                      /* attacking */
        npc_animate(n, 126, 165, 0.4f, 0);
        if (n->frame >= 146 && prev < 146) {
            if (dist < 1.1f && fabsf(wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw + 180.0f) - 180.0f) <= 60.0f && G.pl.kill_timer >= 0) {
                char rel[40];
                snprintf(rel, sizeof(rel), "Character/D9341/Damage%d", Rand(5, 8));
                snd_play(sget(rel), 1.0f, 0, 0);
                G.pl.injuries += Rnd(0.4f, 1.0f);
                G.pl.infect += 1.0f + ag;
                str_copy(G.pl.death_msg, "Subject D-9341. Cause of death: multiple lacerations and severe blunt force trauma caused by [DATA EXPUNGED], who was infected with SCP-008. Said subject was located by Nine-Tailed Fox and terminated.", sizeof(G.pl.death_msg));
            }
        } else if (n->frame >= 164) {
            if (dist < 1.1f && fabsf(wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw + 180.0f) - 180.0f) <= 60.0f) n->frame = 126;
            else n->state = 2;
        }
        break;
    case 4:                                      /* away */
        n->hidden = 1;
        n->drop_speed = 0;
        n->gravity = 0;
        ch_stop(n->ch[1]);
        if (n->idle > 0)
            n->idle = (int)maxf((float)n->idle - (1.0f + ag) * f, 0.0f);
        else if (player_in_reachable_room(0) && Rand(1, 50 - (int)(20.0f * ag)) == 1) {
            /* (the game looks from where the collider is parked, 0,500,0; it means from where it went away, and
             * without a waypoint it comes back where it was) */
            int k, cnt = nav_count(), placed = 0;
            for (k = 0; k < cnt && !placed; k++) {
                int r = nav_room(k);
                vec3 w;
                float x, z;
                if (nav_door(k) >= 0 || r < 0 || G.w->rooms[r].dist >= 15.0f || Rand(1, 3) != 1) continue;
                if (v3dist(G.w->rooms[r].off, n->pos) >= v3dist(G.pl.pos, n->pos)) continue;
                w = nav_pos(k);
                x = fabsf(n->pos.x - w.x);
                z = fabsf(n->pos.z - w.z);
                if (x < 12.0f && x > 4.0f && z < 12.0f && z > 4.0f && G.w->rooms[r].dist > 4.0f) {
                    npc_teleport(n, v3(w.x, w.y + 0.25f, w.z));
                    n->path_status = 0;
                    n->timer = 0;
                    n->path_i = 0;
                    placed = 1;
                }
            }
            n->hidden = 0;
            n->gravity = 1;
            n->state = 2;
            n->state3 = 0;
        }
        break;
    }
}

/* ---------------------------------------------------------------- humans (scripted by events) */

static void update_human(Npc *n)
{
    /* default: idle; events move them (state 1: walk along yaw) */
    if (n->state == 1) {
        npc_animate(n, n->type == NPC_GUARD ? 1 : 236, n->type == NPC_GUARD ? 38 : 260, n->speed * 30.0f, 1);
        npc_move(n, n->speed);
    } else if (n->type == NPC_GUARD)
        npc_animate(n, 77, 201, 0.2f, 1);
    else if (n->type == NPC_MTF)
        npc_animate(n, 1, 9, 0.05f, 1);
    else if (!n->is_dead)
        npc_animate(n, 210, 235, 0.1f, 1);
}

/* ---------------------------------------------------------------- TeleportCloser */

/* to the waypoint near it (1..10 units away on both axes) that is closest to the player but still far
 * enough away (16 units, 8 on keter) */
void npc_teleport_closer(Npc *n)
{
    int i, best = -1, nn = nav_count();
    float bd = 1e9f, lim = 16.0f - 8.0f * (G.set.difficulty >= 2 ? 1.0f : 0.0f);
    for (i = 0; i < nn; i++) {
        vec3 w;
        float dx, dz, d;
        if (nav_door(i) >= 0) continue;
        w = nav_pos(i);
        dx = fabsf(w.x - n->pos.x);
        dz = fabsf(w.z - n->pos.z);
        if (dx >= 10.0f || dx <= 1.0f || dz >= 10.0f || dz <= 1.0f) continue;
        d = v3dist(G.pl.pos, w);
        if (d > lim && d < bd) { bd = d; best = i; }
    }
    if (best >= 0) {
        vec3 w = nav_pos(best);
        if (w.y > 7.0f || w.y < -10.0f) return;
        npc_teleport(n, v3(w.x, w.y + 0.15f, w.z));
        n->npath = n->path_i = 0;
        n->path_timer = 0;
    }
}

/* ---------------------------------------------------------------- SCP-966: seen only through night vision.
 * state 0 idle, 1/2 echo (drains the player), 3/4 stare, 5/6 wander, 8 hunt (the player worn out), 10 attack;
 * state3: how long the player has been out of stamina */

static void s966_sound(Npc *n, const char *what, int hi, float range)
{
    char rel[32];
    snprintf(rel, sizeof(rel), "SCP/966/%s%d", what, Rand(1, hi));
    snd_play3d(sget(rel), n->pos, range, 1.0f, 0);
}

static void update_966(Npc *n)
{
    float dist = n->dist, prev = n->frame, ang;
    Player *p = &G.pl;
    int i;
    if (dist >= 15.0f) {
        n->hidden = 1;
        if (Rand(1, 600) == 1) npc_teleport_closer(n);
        return;
    }
    n->hidden = !G.wearing_nvg;
    if (!G.wearing_nvg) {
        if (dist < 1.0f && n->timer2 <= 0 && p->msg_timer <= 0) {
            static const char *const m[6] = {
                "You feel something breathing right next to you.",
                "\"It feels like something's in this room with me.\"",
                "You feel like something is here with you, but you do not see anything.",
                "\"Is my mind playing tricks on me or is there someone else here?\"",
                "You feel like something is following you.",
                "You can feel something near you, but you are unable to see it. Perhaps its time is now.",
            };
            player_msg(m[Rand(0, 5)], 8);
            n->timer2 = 20.0f * 70.0f;
        }
        n->timer2 -= G.fps_factor;
    }
    if (n->state3 > 5.0f * 70.0f) {
        if (n->state3 < 1000.0f)
            for (i = 0; i < g_nnpcs; i++)
                if (g_npcs[i].alive && g_npcs[i].type == NPC_966) g_npcs[i].state3 = 1000.0f;
        n->state = maxf(n->state, 8.0f);
        n->state3 = 1000.0f;
    }
    if (p->stamina < 10.0f) n->state3 += G.fps_factor;
    else if (n->state3 < 900.0f) n->state3 = maxf(n->state3 - G.fps_factor * 0.2f, 0.0f);
    if (n->state != 10.0f) n->last_seen = 0;
    ang = point_yaw(n->pos, p->pos);
    switch ((int)n->state) {
    case 0:                                      /* idle, standing */
        if (n->frame > 556.0f) {
            npc_animate(n, 628, 652, 0.25f, 0);
            if (n->frame > 651.0f) n->frame = 2;
        } else {
            npc_animate(n, 2, 214, 0.25f, 0);
            if (n->frame > 213.0f) n->state = (Rand(1, 3) == 1 && dist < 4.0f) ? (float)Rand(1, 4) : (float)Rand(5, 6);
            if (dist < 2.0f) n->state = (float)Rand(1, 4);
        }
        n->curr_speed = curve_value(0.0f, n->curr_speed, 10.0f);
        break;
    case 1: case 2:                              /* echo: the player grows tired */
        npc_animate(n, 214, 257, 0.25f, 0);
        if (n->frame > 256.0f) n->state = 0;
        if (n->frame > 228.0f && prev <= 228.0f) s966_sound(n, "Echo", 3, 10.0f);
        n->yaw = curve_angle(ang, n->yaw, 20.0f);
        if (n->state3 < 900.0f) {
            if (G.wearing_nvg) achv_give(ACHV_966);
            p->blur_timer = ((sinf((float)G.time * 20.0f) + 1.0f) * 200.0f) / maxf(dist, 0.1f);
            if (!G.wearing_714 && G.wearing_gasmask < 3 && G.wearing_hazmat < 3 && dist < 16.0f) {
                p->blink_effect = maxf(p->blink_effect, 1.5f);
                p->blink_effect_timer = 1000.0f;
                p->stamina_effect = 2.0f;
                p->stamina_effect_timer = 1000.0f;
                if (p->msg_timer <= 0 && Rand(1, 200) == 1) {
                    static const char *const m[4] = { "You feel exhausted.", "\"Could really go for a nap now...\"",
                        "\"If I wasn't in this situation I would take a nap somewhere.\"", "You feel restless." };
                    player_msg(m[Rand(0, 3)], 7);
                }
            }
        }
        break;
    case 3: case 4:                              /* stares at the player */
        if (n->state == 3.0f) { npc_animate(n, 257, 332, 0.25f, 0); if (n->frame > 331.0f) n->state = 0; }
        else { npc_animate(n, 332, 457, 0.25f, 0); if (n->frame > 456.0f) n->state = 0; }
        if ((n->frame > 271.0f && prev <= 271.0f) || (n->frame > 354.0f && prev <= 354.0f) || (n->frame > 314.0f && prev <= 314.0f) ||
            (n->frame > 301.0f && prev <= 301.0f))
            s966_sound(n, "Idle", 3, 10.0f);
        n->yaw = curve_angle(ang, n->yaw, 20.0f);
        break;
    case 5: case 6: case 8:                      /* wanders, or hunts the worn-out player */
        if (n->frame < 580.0f && n->frame > 214.0f) {
            npc_animate(n, 556, 580, 0.25f, 0);
            break;
        }
        if (n->curr_speed >= 0.005f) npc_animate(n, 580, 628, n->curr_speed * 25.0f, 1);
        else npc_animate(n, 2, 214, 0.25f, 1);
        if (n->state == 8.0f && dist < 32.0f) {
            if (!npc_sees_player(n)) {
                n->curr_speed = curve_value(n->speed, n->curr_speed, 10.0f);
                if (!follow_path(n, p->pos, n->curr_speed, 1)) { n->curr_speed = 0; n->frame = 2; }
            } else {
                n->target.y = ang;
                n->curr_speed = curve_value(n->speed, n->curr_speed, 10.0f);
                n->yaw = curve_angle(ang, n->yaw, 10.0f);
                npc_move(n, n->curr_speed);
                if (dist < 1.0f) n->state = 10;
            }
        } else {
            float now = (float)(G.time * 1000.0);
            if (now > n->state2 && dist < 16.0f) {
                vec3 f = yaw_dir(n->yaw), a = v3add(n->pos, v3(0, 0.1f, 0));
                if (world_pick(G.w, a, v3add(a, v3scale(f, 1.5f)), NULL, NULL)) n->target.x = wrap_angle(n->yaw + Rnd(80.0f, 110.0f));
                else n->target.x = n->yaw;
                n->state2 = now + 1000.0f;
                if (Rand(1, 5) == 1) n->state = 0;
            }
            n->curr_speed = curve_value(n->speed * 0.5f, n->curr_speed, 20.0f);
            n->yaw = curve_angle(n->target.x, n->yaw, 10.0f);
            npc_move(n, n->curr_speed);
        }
        if ((prev < 604.0f && n->frame >= 604.0f) || (prev < 627.0f && n->frame >= 627.0f)) {
            char rel[32];
            snprintf(rel, sizeof(rel), "Step/SCP/StepSCP%d", Rand(1, 4));
            snd_play3d(sget(rel), n->pos, 7.0f, Rnd(0.5f, 0.7f), 0);
        }
        break;
    case 10:                                     /* attack */
        if (n->last_seen == 0) { s966_sound(n, "Echo", 3, 10.0f); n->last_seen = 1; }
        if (n->frame > 557.0f) {
            npc_animate(n, 628, 652, 0.25f, 0);
            if (n->frame > 651.0f) { int k = Rand(1, 3); n->frame = k == 1 ? 458.0f : (k == 2 ? 488.0f : 518.0f); }
        } else if (n->frame <= 487.0f) {
            npc_animate(n, 458, 487, 0.3f, 0);
            if (n->frame > 486.0f) n->state = 8;
        } else if (n->frame <= 517.0f) {
            npc_animate(n, 488, 517, 0.3f, 0);
            if (n->frame > 516.0f) n->state = 8;
        } else {
            npc_animate(n, 518, 557, 0.3f, 0);
            if (n->frame > 556.0f) n->state = 8;
        }
        if (dist < 1.0f && ((n->frame > 470.0f && prev <= 470.0f) || (n->frame > 500.0f && prev <= 500.0f) || (n->frame > 527.0f && prev <= 527.0f))) {
            char rel[32];
            snprintf(rel, sizeof(rel), "General/Slash%d", Rand(1, 2));
            snd_play3d(sget(rel), n->pos, 10.0f, 1.0f, 0);
            p->injuries += Rnd(0.5f, 1.0f);
        }
        n->yaw = curve_angle(ang, n->yaw, 30.0f);
        break;
    default:
        n->state = 0;
        break;
    }
}

/* ---------------------------------------------------------------- SCP-860-2 (the forest's monster)
 *   state 0  hidden
 *   state 1  shows itself among the trees off the path (walks closer once seen), gone past 15 units
 *   state 2  comes along the path from the next tile; the player running draws it on (state3)
 *   state 3  runs at the player and tears them apart */

static int fr_cell(float v, float o) { return (int)floorf((v - o + FOREST_TILE / 2.0f) / FOREST_TILE); }
static int fr_grid(const MapForest *F, int x, int z)
{
    int i = z * FOREST_GRID + x;
    return x >= 0 && i >= 0 && i < FOREST_GRID * FOREST_GRID + 11 ? F->grid[i] : 0;
}
static vec3 fr_tile(const MapForest *F, int x, int z, float y) { return v3(F->ox + (float)x * FOREST_TILE, F->oy + y, F->oz + (float)z * FOREST_TILE); }

static void s860_step(Npc *n, float range, float vol)
{
    char rel[32];
    snprintf(rel, sizeof(rel), "Step/StepForest%d", Rand(1, 3));
    snd_play3d(sget(rel), n->pos, range, vol, 0);
}

static int s860_cancer(Npc *n, int lo, int hi, float range)
{
    char rel[32];
    snprintf(rel, sizeof(rel), "SCP/860/Cancer%d", Rand(lo, hi));
    return snd_play3d(sget(rel), n->pos, range, 1.0f, 0);
}

static int s860_on_screen(vec3 p) { return gfx_sphere_visible(v3add(p, v3(0, 0.5f, 0)), 0.8f); }

/* Find860Angle: towards the next path tile closer to the player's, or the player on the same tile */
static float s860_yaw(Npc *n, const MapForest *F)
{
    int px = fr_cell(G.pl.pos.x, F->ox), pz = fr_cell(G.pl.pos.z, F->oz);
    int xt = fr_cell(n->pos.x, F->ox), zt = fr_cell(n->pos.z, F->oz), x2, z2;
    if (xt != px || zt != pz) {
        for (x2 = maxi(xt - 1, 0); x2 <= mini(xt + 1, FOREST_GRID - 1); x2++)
            for (z2 = maxi(zt - 1, 0); z2 <= mini(zt + 1, FOREST_GRID - 1); z2++)
                if (fr_grid(F, x2, z2) > 0 && (x2 != xt || z2 != zt) && (x2 == xt || z2 == zt) &&
                    abs(px - x2) + abs(pz - z2) < abs(px - xt) + abs(pz - zt))
                    return point_yaw(n->pos, fr_tile(F, x2, z2, 0.0f));
        return n->yaw;
    }
    return point_yaw(n->pos, G.pl.pos);
}

/* ForestNPC: now and then, the first time SCP-860-2 shows itself (1 in 860; each Log held makes it likelier:
 * 10, 30, 60), a pale figure stands next to it (gfx/agentij.png: two poses, each with its eyes shut for 5 ticks
 * now and then); gone once it is out of view or the player blinks, while the monster is not peeking.
 * g_aij: ForestNPCData[2] (0 roll, 1 shown, 2 the roll failed: never again), [0] the pose, [1] the eye blink. */
static void aij_frame(const Npc *n)
{
    if (g_aij == 1 && n->state != 1) {
        float bl = G.pl.blink_timer;
        if ((bl < -8.0f && bl > -12.0f) || !gfx_sphere_visible(v3add(g_aij_pos, v3(0, 0.75f, 0)), 0.8f)) g_aij = 0;
    }
}

static void aij_roll(const Npc *n)
{
    if (g_aij == 0) {
        int k, logs = 0, chance = 0;
        for (k = 0; k < 10; k++) {
            int idx = g_inv[k];
            const char *nm;
            if (idx < 0) continue;
            nm = g_itpl[g_items[idx].tmpl].name;
            if (!strcmp(nm, "Log #1") || !strcmp(nm, "Log #2") || !strcmp(nm, "Log #3")) { logs++; chance += 10 * logs; }
        }
#ifndef __vita__
        if (getenv("SCP_AIJ")) chance = 859;
#endif
        if (Rand(1, 860 - chance) == 1) {
            vec3 r = yaw_dir(n->yaw - 90.0f);
            g_aij = 1;
            g_aij_pose = Rand(1, 2) == 1 ? 0 : 2;
            g_aij_blink = 0;
            g_aij_pos = v3(n->pos.x + r.x * 0.75f, n->pos.y + 0.5f, n->pos.z + r.z * 0.75f);
        } else
            g_aij = 2;
    } else if (g_aij == 1) {
        if (g_aij_blink == 0.0f) {
            if (Rand(1, 200) == 1) g_aij_blink = G.fps_factor;
        } else if (g_aij_blink > 0.0f && g_aij_blink < 5.0f)
            g_aij_blink = minf(g_aij_blink + G.fps_factor, 5.0f);
        else
            g_aij_blink = 0;
    }
}

static void draw_aij(void)
{
    static const Tex *t;
    vec3 k[4], rt;
    float u0, hw = 0.75f * (140.0f / 410.0f), hh = 0.75f;
    int fr;
    if (g_aij != 1) return;
    if (!t) t = img_get("gfx/agentij.png", TEXF_CLAMP);
    if (!t) return;
    /* SpriteViewMode 4: upright, turned to the camera about y only */
    rt = v3(g_cam.eye.z - g_aij_pos.z, 0, -(g_cam.eye.x - g_aij_pos.x));
    {
        float l = sqrtf(rt.x * rt.x + rt.z * rt.z);
        if (l < 1e-4f) return;
        rt = v3scale(rt, hw / l);
    }
    k[0] = v3(g_aij_pos.x - rt.x, g_aij_pos.y + hh, g_aij_pos.z - rt.z);
    k[1] = v3(g_aij_pos.x + rt.x, g_aij_pos.y + hh, g_aij_pos.z + rt.z);
    k[2] = v3(g_aij_pos.x + rt.x, g_aij_pos.y - hh, g_aij_pos.z + rt.z);
    k[3] = v3(g_aij_pos.x - rt.x, g_aij_pos.y - hh, g_aij_pos.z - rt.z);
    fr = g_aij_pose + (g_aij_blink > 0.0f ? 1 : 0);
    u0 = (float)fr * 0.25f;
    spr_begin(0);
    spr_nofog();
    spr_quad_uv(t, k, u0, 0, u0 + 0.25f, 1, COL_WHITE);
    spr_end();
}

static void s860_hide(Npc *n)
{
    n->state = 0;
    n->state2 = 0;
    n->hidden = 1;
    n->gravity = 0;
    n->pos = v3(0, -110.0f, 0);
    n->drop_speed = 0;
}

static void update_860(Npc *n)
{
    const MapForest *F = &G.w->map->fr;
    float dist = n->dist, prev = n->frame;
    if (!F->on || G.pl.room < F->first_room || G.pl.room >= F->first_room + F->nrooms) {
        if (n->state != 0) s860_hide(n);
        n->hidden = 1;
        return;
    }
    aij_frame(n);
#ifndef __vita__
    if (getenv("SCP_AIJ") && !strcmp(getenv("SCP_AIJ"), "2")) {
        /* (PC: the figure 2 ahead of the player) */
        vec3 f = yaw_dir(G.pl.yaw);
        g_aij = 1;
        g_aij_pose = 2;
        g_aij_pos = v3(G.pl.pos.x + f.x * 2.0f, G.pl.pos.y + 0.3f, G.pl.pos.z + f.z * 2.0f);
    }
    if (getenv("SCP_DEBUG860") && G.frame % 10 == 0)
        plat_log("860: state %.0f/%.0f frame %.0f pos %.2f %.2f %.2f dist %.2f yaw %.0f", n->state, n->state2, n->frame, n->pos.x, n->pos.y, n->pos.z, dist, n->yaw);
#endif
    switch ((int)n->state) {
    case 0:
        s860_hide(n);
        break;
    case 1:                                      /* appears briefly behind the trees */
        n->drop_speed = 0;
        n->gravity = 0;
        if (n->pos.y <= -100.0f) {
            int x = fr_cell(G.pl.pos.x, F->ox), z = fr_cell(G.pl.pos.z, F->oz), x2, z2, placed = 0;
            for (x2 = maxi(x - 1, 1); x2 <= mini(x + 1, FOREST_GRID) && !placed; x2 += 2)
                for (z2 = maxi(z - 1, 1); z2 <= mini(z + 1, FOREST_GRID); z2 += 2)
                    if (fr_grid(F, x2, z2) == 0) {
                        /* between the empty tile and the player's; not where the player is looking */
                        vec3 p = fr_tile(F, (x2 + x) / 2, (z2 + z) / 2, 2.3f);
                        if (s860_on_screen(p)) continue;
                        n->pos = p;
                        placed = 1;
                        break;
                    }
            if (placed) {
                s860_step(n, 15.0f, 0.5f);
                n->yaw = point_yaw(n->pos, G.pl.pos);
                switch (Rand(1, 3)) {
                case 1: n->frame = 2.0f; break;
                case 2: n->frame = 201.0f; break;
                default: n->yaw = wrap_angle(n->yaw + 90.0f); n->frame = 299.0f; break;
                }
                n->state2 = 0;
            }
        } else {
            n->hidden = 0;
            n->pos.y = F->oy + 2.3f;
            aij_roll(n);
            if (n->state2 == 0) {                /* it waits until the player looks */
                if (s860_on_screen(n->pos)) {
                    n->state2 = 1;
                    if (Rand(1, 8) == 1) s860_cancer(n, 0, 2, 20.0f);
                }
            } else if (n->frame <= 199.0f) {
                npc_animate(n, 2.0f, 199.0f, 0.5f, 0);
                if (n->frame >= 199.0f) { n->frame = 298.0f; s860_step(n, 15.0f, 1.0f); }
            } else if (n->frame <= 297.0f) {
                n->yaw = point_yaw(n->pos, G.pl.pos);
                npc_animate(n, 200.0f, 297.0f, 0.5f, 0);
                if (n->frame >= 297.0f) { n->frame = 298.0f; s860_step(n, 15.0f, 1.0f); }
            } else {
                n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 20.0f);
                npc_animate(n, 298.0f, 316.0f, n->curr_speed * 10.0f, 1);
                n->curr_speed = curve_value(n->speed, n->curr_speed, 10.0f);
                npc_move(n, n->curr_speed);
                if (dist > 15.0f) s860_hide(n);
            }
        }
        break;
    case 2:                                      /* comes along the path and walks at the player */
        n->hidden = 0;
        n->gravity = 1;
        if (n->pos.y <= -100.0f) {
            int x = fr_cell(G.pl.pos.x, F->ox), z = fr_cell(G.pl.pos.z, F->oz), x2, z2, done = 0;
            for (x2 = maxi(x - 1, 1); x2 <= mini(x + 1, FOREST_GRID) && !done; x2++)
                for (z2 = maxi(z - 1, 1); z2 <= mini(z + 1, FOREST_GRID); z2++)
                    if (fr_grid(F, x2, z2) > 0 && (x2 != x || z2 != z) && (x2 == x || z2 == z)) {
                        /* in view: the player blinks while it steps out (it stays there unless a tile out of view turns up) */
                        n->pos = fr_tile(F, x2, z2, 1.0f);
                        n->drop_speed = 0;
                        if (s860_on_screen(n->pos)) { G.pl.blink_timer = -10.0f; continue; }
                        done = 1;
                        break;
                    }
            if (n->pos.y <= -100.0f) s860_hide(n);
            else n->yaw = point_yaw(n->pos, G.pl.pos);
        } else {
            n->yaw = curve_angle(s860_yaw(n, F), n->yaw, 80.0f);
            n->curr_speed = curve_value(n->speed * 0.3f, n->curr_speed, 50.0f);
            npc_move(n, n->curr_speed);
            npc_animate(n, 494.0f, 569.0f, n->curr_speed * 25.0f, 1);
            if (n->state2 == 0 && dist < 8.0f && s860_on_screen(n->pos)) {
                char rel[24];
                snprintf(rel, sizeof(rel), "SCP/860/Chase%d", Rand(1, 2));
                snd_play(sget(rel), 1.0f, 0, 0);
                s860_cancer(n, 0, 2, 10.0f);
                n->state2 = 1;
            }
            if (G.pl.curr_speed > 0.03f) {       /* the player is running */
                n->state3 += G.fps_factor;
                if (Rnd(0.0f, 5000.0f) < n->state3 && !ch_playing(n->ch[0])) n->ch[0] = s860_cancer(n, 0, 2, 10.0f);
            } else
                n->state3 = maxf(n->state3 - G.fps_factor, 0.0f);
            if (dist < 4.5f || n->state3 > Rnd(200.0f, 250.0f)) {
                n->ch[0] = s860_cancer(n, 3, 5, 10.0f);
                n->state = 3;
            }
            if (dist > 20.0f) s860_hide(n);
        }
        if ((prev < 533.0f && n->frame >= 533.0f) || (prev > 568.0f && n->frame < 500.0f)) s860_step(n, 15.0f, 0.6f);
        break;
    case 3:                                      /* runs at the player and attacks */
        n->hidden = 0;
        n->gravity = 1;
        n->yaw = curve_angle(s860_yaw(n, F), n->yaw, 40.0f);
        if (dist < 1.1f || (n->frame > 451.0f && n->frame < 493.0f) || G.pl.kill_timer < 0) {
            n->curr_speed = curve_value(0.0f, n->curr_speed, 5.0f);
            npc_animate(n, 451.0f, 493.0f, 0.5f, 0);
            if (prev < 461.0f && n->frame >= 461.0f) {
                player_kill("");
                snd_play(sget("General/Slash1"), 1.0f, 0, 0);
            }
            if ((prev < 476.0f && n->frame >= 476.0f) || (prev < 486.0f && n->frame >= 486.0f)) snd_play(sget("General/Slash2"), 1.0f, 0, 0);
        } else {
            n->curr_speed = curve_value(n->speed * 0.8f, n->curr_speed, 10.0f);
            npc_animate(n, 298.0f, 316.0f, n->curr_speed * 10.0f, 1);
            if (prev < 307.0f && n->frame >= 307.0f) s860_step(n, 10.0f, 1.0f);
        }
        npc_move(n, n->curr_speed);
        break;
    default:
        break;
    }
}

/* the eyes: further than the forest's 8.5 units of sight they are drawn at 8 units, unfogged */
static void draw_860_eyes(const Npc *n)
{
    static const Tex *t;
    vec3 f = yaw_dir(n->yaw), e, d;
    float len;
    if (n->state == 0 || n->hidden || n->dist <= 8.0f) return;
    if (!t) t = img_get("gfx/860_eyes.png", TEXF_CLAMP);
    e = v3(n->pos.x + f.x * 33.0f * 0.025f, n->pos.y - 0.1f + 30.0f * 0.025f, n->pos.z + f.z * 33.0f * 0.025f);
    d = v3sub(e, g_cam.eye);
    len = v3len(d);
    if (len < 1e-3f) return;
    e = v3add(g_cam.eye, v3scale(d, 8.0f / len));
    spr_begin(1);
    spr_nofog();
    spr_billboard(t, e, 0.2f, 0, col4(255, 255, 255, (int)(minf(n->dist - 8.0f, 1.0f) * 255.0f)));
    spr_end();
}

/* ---------------------------------------------------------------- dispatch, drawing */

void npcs_update(void)
{
    int i;
    for (i = 0; i < g_nnpcs; i++) {
        Npc *n = &g_npcs[i];
        if (!n->alive) continue;
        double t_npc = plat_time();
        n->dist = v3dist(n->pos, G.pl.pos);
        if (n->event < 0 || n->type == NPC_173 || n->type == NPC_106 || n->type == NPC_860 || n->type == NPC_939) {
            switch (n->type) {
            case NPC_173: update_173(n, i); break;
            case NPC_106: update_106(n); break;
            case NPC_096: update_096(n); break;
            case NPC_049: update_049(n); break;
            case NPC_0492: update_zombie(n); break;
            case NPC_008: update_008(n); break;
            case NPC_372: update_372(n); break;
            case NPC_066: update_066(n); break;
            case NPC_TENTACLE: update_tentacle(n); break;
            case NPC_5131: update_5131(n); break;
            case NPC_939: update_939(n); break;
            case NPC_860: update_860(n); break;
            case NPC_966: update_966(n); break;
            case NPC_MTF: mtf_update(n, i); break;
            case NPC_GUARD: update_guard(n); break;
            case NPC_CLASSD: case NPC_CLERK: update_classd(n); break;
            case NPC_OFFICER: case NPC_035: update_human(n); break;
            case NPC_1499: d1499_npc(n, i); break;
            default: break;
            }
        }
        if (G.bench && (plat_time() - t_npc) * 1000.0 >= g_slow_ms) {
            char nm[24];
            snprintf(nm, sizeof(nm), "type %d", n->type);
            slow_op("npc update", nm, t_npc);
        }
        /* (SCP-1499-1 out on the flat ground stays on it without the sweep: d1499_npc keeps its height) */
        if (n->type != NPC_106 && !(n->type == NPC_1499 && (n->hidden || n->room < 0))) gravity(n);
        {
            /* (its room again only once it has moved a little: a search through all the rooms per NPC per frame) */
            static vec3 at[MAX_NPCS];
            static int known[MAX_NPCS];
            if (!known[i] || n->room < 0 || fabsf(n->pos.x - at[i].x) + fabsf(n->pos.z - at[i].z) > 0.1f || fabsf(n->pos.y - at[i].y) > 0.3f) {
                n->room = world_room_at(G.w, n->pos);
                at[i] = n->pos;
                known[i] = 1;
            }
        }
    }
}

static void axis_rot(vec3 a, float ang, float *m)
{
    float c = cosf(ang), s = sinf(ang), t = 1.0f - c;
    m[0] = t * a.x * a.x + c;       m[1] = t * a.x * a.y - s * a.z; m[2] = t * a.x * a.z + s * a.y;
    m[3] = t * a.x * a.y + s * a.z; m[4] = t * a.y * a.y + c;       m[5] = t * a.y * a.z - s * a.x;
    m[6] = t * a.x * a.z - s * a.y; m[7] = t * a.y * a.z + s * a.x; m[8] = t * a.z * a.z + c;
}

static vec3 to_model(const mat4 *xf, vec3 d)
{
    vec3 r = v3(xf->m[0] * d.x + xf->m[1] * d.y + xf->m[2] * d.z,
                xf->m[4] * d.x + xf->m[5] * d.y + xf->m[6] * d.z,
                xf->m[8] * d.x + xf->m[9] * d.y + xf->m[10] * d.z);
    float len = v3len(r);
    return len > 0.0001f ? v3scale(r, 1.0f / len) : v3(0, 0, 1);
}

static void guard_neck(const Npc *n, int idx, const AnimModel *am, const mat4 *xf)
{
    static float turn[MAX_NPCS], tilt[MAX_NPCS], rot[9], lx[MAX_NPCS], lz[MAX_NPCS];
    static int still[MAX_NPCS];
    const vec3 bind = v3(0.0f, 7.89082f, -0.15289f);
    float yaw_goal = 0, pitch_goal = 0, k = minf(G.fps_factor / 10.0f, 1.0f), y[9], p[9], c, s;
    vec3 at = anim_bone_point(am, n->frame, 30, bind), to, f, t, axis;
    int i, j;
    at = v3(xf->m[0] * at.x + xf->m[4] * at.y + xf->m[8] * at.z + xf->m[12],
            xf->m[1] * at.x + xf->m[5] * at.y + xf->m[9] * at.z + xf->m[13],
            xf->m[2] * at.x + xf->m[6] * at.y + xf->m[10] * at.z + xf->m[14]);
    to = v3sub(g_cam.eye, at);
    f = to_model(xf, v3(-sinf(n->yaw * DEG2RAD), 0, cosf(n->yaw * DEG2RAD)));
    if (fabsf(n->pos.x - lx[idx]) + fabsf(n->pos.z - lz[idx]) > 0.001f) still[idx] = 0;
    else if (still[idx] < 100) still[idx]++;
    lx[idx] = n->pos.x;
    lz[idx] = n->pos.z;
    if (still[idx] > 15 && v3len(to) < 4.0f) {
        t = to_model(xf, to);
        yaw_goal = atan2f(f.z * t.x - f.x * t.z, f.x * t.x + f.z * t.z);
        pitch_goal = asinf(clampf(t.y, -1.0f, 1.0f));
        yaw_goal = clampf(yaw_goal, -60.0f * DEG2RAD, 60.0f * DEG2RAD);
        pitch_goal = clampf(pitch_goal, -60.0f * DEG2RAD, 60.0f * DEG2RAD);
    }
    turn[idx] += (yaw_goal - turn[idx]) * k;
    tilt[idx] += (pitch_goal - tilt[idx]) * k;
    c = cosf(turn[idx]);
    s = sinf(turn[idx]);
    axis = v3(-(f.z * c - f.x * s), 0, f.x * c + f.z * s);
    axis_rot(v3(0, 1, 0), turn[idx], y);
    axis_rot(axis, tilt[idx], p);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            rot[i * 3 + j] = p[i * 3] * y[j] + p[i * 3 + 1] * y[3 + j] + p[i * 3 + 2] * y[6 + j];
    anim_set_neck(rot, bind);
}

void npcs_draw(void)
{
    int i, full1499 = 0;
    for (i = 0; i < g_nnpcs; i++) {
        Npc *n = &g_npcs[i];
        NpcModel *m = &g_mdl[n->type];
        ModelLight l;
        mat4 xf;
        vec3 o;
        if (!n->alive || n->hidden) continue;
        if (!m->mdl) {
            if (m->is_static || !(m->mdl = anim_get_async(m->file))) continue;   /* (still being read) */
        }
        if (v3dist(n->pos, g_cam.eye) > g_cam.fog_far + 2.0f) continue;
        if (!gfx_sphere_visible(n->pos, 1.5f)) continue;
        o = v3sub(n->pos, v3(0, m->obj_y, 0));
        if (n->type == NPC_372) {
            /* PositionEntity obj, collider + jitter, +0.3 + 0.1 Sin(ms / 2); rolled (ms / 5) Mod 360 */
            float ms = (float)fmod(G.time * 1000.0, 720000.0);
            o = v3add(n->pos, v3(Rnd(-0.005f, 0.005f), 0.3f + 0.1f * sinf(ms / 2.0f * DEG2RAD), Rnd(-0.005f, 0.005f)));
            xf = m4_entity(o, m->pitch, n->yaw + n->obj_yaw_off, fmodf(ms / 5.0f, 360.0f), m->scale, m->scale, m->scale);
        } else {
            float s = m->scale * (n->scale > 0 ? n->scale : 1.0f);
            if (n->type == NPC_5131) o.y += sinf((float)fmod(G.time * 1000.0 / 8.0, 360.0) * DEG2RAD) * 0.1f;    /* floating */
            float yaw = (n->type == NPC_MTF && n->event < 0) ? n->angle : n->yaw;     /* (MTF: RotateEntity obj, -90, n\Angle) */
            xf = m4_entity(o, m->pitch, yaw + n->obj_yaw_off, 0, s, s, s);
        }
        world_model_light(G.w, v3add(n->pos, v3(0, 0.5f, 0)), &l);
        if (n->type == NPC_966 || n->type == NPC_860) { model_light_flat(&l, 1.0f); }
        if (n->type == NPC_173 && n->idle == 2) {
            /* in the box: both bob a little */
            static Model *box;
            static int tried;
            float b = sinf((float)fmod(G.time * 1000.0 * 0.08, 360.0) * DEG2RAD) * 0.02f;
            mat4 bx;
            if (!tried) { tried = 1; box = model_get("173box"); }
            xf = m4_entity(v3(n->pos.x, n->pos.y + 0.05f + b, n->pos.z), m->pitch, n->yaw + n->obj_yaw_off, 0, m->scale, m->scale, m->scale);
            if (box) {
                bx = m4_entity(v3(n->pos.x, n->pos.y - 0.05f + b, n->pos.z), 0, n->yaw + n->obj_yaw_off, 0, 1, 1, 1);
                model_draw(box, &bx, &l);
            }
        }
        if (m->is_static) model_draw((Model *)m->mdl, &xf, &l);
        else {
            int held = 1;
            const Tex *t = n->tex_name[0] ? npc_tex(n->tex_name, &held) : NULL;
            const AnimModel *am = (const AnimModel *)m->mdl;
            if (n->type == NPC_1499) {
                /* SCP-1499-1 (4000 triangles): two at most within 2.5 units, else 700, farther than 10: 300 */
                static AnimModel *lod[2];
                static int tried;
                float d = v3dist(n->pos, g_cam.eye);
                if (!tried) { tried = 1; lod[0] = anim_get("1499-1_lod"); lod[1] = anim_get("1499-1_lod2"); }
                if (d > 10.0f && lod[1]) am = lod[1];
                else if ((d > 2.5f || full1499 >= 2) && lod[0]) am = lod[0];
                else full1499++;
            }
            if (n->type == NPC_GUARD && !n->is_dead) guard_neck(n, i, am, &xf);
            anim_draw_tex(am, n->frame, &xf, &l, t);
            anim_set_neck(NULL, v3(0, 0, 0));
            if (n->type == NPC_5131) {
                /* obj2 (EntityAlpha 0.6): jittering about by PrevX / PrevZ, its own bob */
                float k = Rnd(-1.0f, 1.0f), ms = (float)fmod(G.time * 1000.0, 2880.0);
                vec3 o2 = v3(n->pos.x + n->prev_x * k, n->pos.y - 0.2f + sinf(fmodf(ms / 8.0f - 45.0f, 360.0f) * DEG2RAD) * 0.05f, n->pos.z + n->prev_z * k);
                mat4 xf2 = m4_entity(v3sub(o2, v3(0, m->obj_y - 0.2f, 0)), m->pitch, n->yaw + n->obj_yaw_off, 0, m->scale, m->scale, m->scale);
                l.tint[3] = 0.6f;
                anim_draw_tex(am, n->frame, &xf2, &l, t);
            }
            if (t && !held) tex_release(n->tex_name);
        }
    }
    draw_aij();
    for (i = 0; i < g_nnpcs; i++)
        if (g_npcs[i].alive && g_npcs[i].type == NPC_860) draw_860_eyes(&g_npcs[i]);
        else if (g_npcs[i].alive && g_npcs[i].type == NPC_106) draw_106_eyes(&g_npcs[i]);
}

void npcs_save(Buf *b)
{
    int i;
    buf_i32(b, g_nnpcs);
    for (i = 0; i < g_nnpcs; i++) {
        const Npc *n = &g_npcs[i];
        buf_i32(b, n->alive);
        if (!n->alive) continue;
        buf_i32(b, n->type);
        buf_v3(b, n->pos);
        buf_f32(b, n->yaw);
        buf_f32(b, n->frame);
        buf_f32(b, n->state);
        buf_f32(b, n->state2);
        buf_f32(b, n->state3);
        buf_f32(b, n->timer);
        buf_i32(b, n->idle);
        buf_i32(b, n->hidden);
        buf_i32(b, n->event);
        buf_i32(b, n->is_dead);
        buf_str(b, n->tex_name);
    }
    buf_i32(b, g_n173);
    buf_i32(b, g_n106);
}

void npcs_load(Buf *b)
{
    int i, n = rd_i32(b);
    npcs_reset();
    for (i = 0; i < n && i < MAX_NPCS && !b->bad; i++) {
        int alive = rd_i32(b), k;
        Npc *p;
        g_nnpcs = i + 1;
        if (!alive) { g_npcs[i].alive = 0; continue; }
        k = rd_i32(b);
        if (k < 0 || k >= NPC_TYPES) { b->bad = 1; return; }
        {
            vec3 pos = rd_v3(b);
            float yaw = rd_f32(b);
            int j;
            /* npc_create picks the first free slot: fill the slots in order */
            g_nnpcs = i;
            j = npc_create(k, pos, yaw);
            if (j != i) { b->bad = 1; return; }
        }
        p = &g_npcs[i];
        p->frame = rd_f32(b);
        p->state = rd_f32(b);
        p->state2 = rd_f32(b);
        p->state3 = rd_f32(b);
        p->timer = rd_f32(b);
        p->idle = rd_i32(b);
        p->hidden = rd_i32(b);
        p->event = rd_i32(b);
        p->is_dead = rd_i32(b);
        rd_str(b, p->tex_name, sizeof(p->tex_name));
    }
    g_n173 = rd_i32(b);
    g_n106 = rd_i32(b);
}

float npc_frame_of(int type, int anim) { (void)type; (void)anim; return 0; }
