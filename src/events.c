/* Events: the start room, SCP spawns in their rooms, the pocket dimension, ambience, the exits. */
#include "events.h"
#include "particles.h"
#include "scp294.h"
#include "d1499.h"
#include "achv.h"
#include "mtf.h"
#include "scp049.h"
#include "intro.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math.h>

#include "decals.h"
#include "endings.h"
#include "game.h"
#include "hud.h"
#include "items.h"
#include "npcs.h"
#include "room.h"

Event g_events[MAX_EVENTS];
int g_nevents;

static float g_amb_timer;
static int g_zone_music = -1;
static float g_light_blink;
static float g_205f[4];          /* frames: demon1, demon2, demon3, the woman (Objects[3..6]) */
static int g_205v, g_205_init;   /* visible: bits 0-3 the four, bit 4 the screen */
static const Tex *g_feed_tex;
static int g_feed_drawing;
static int g_inf_npc = -1;          /* SCP-008's ending: the scientist */
static int g_pd_return_room = -1;
static int g_pd_img;              /* the pocket dimension's blink image: 1 SCP-106's face, 2 the kneeling one */
static int g_refined;             /* items refined in SCP-914 */

static int g_cp_on[2];           /* the checkpoints' lockdown monitors (see cp_monitors_time) */
static int g_fall_049;           /* the player is falling over in room049 (not SCP-106's grab) */
static float g_cp_timer[2];

static float g_room106_cell;      /* room106: room1062's height (Objects[6]); 0 = not set up yet */
static struct { int used, room, door[2]; } g_cp_cache[4];     /* the checkpoints' doors (cp_door) */

void events_reset(void)
{
    g_room106_cell = 0;
    g_pd_img = 0;
    g_room_parts.on = 0;
    memset(g_cp_cache, 0, sizeof(g_cp_cache));
    memset(g_events, 0, sizeof(g_events));
    memset(g_cp_on, 0, sizeof(g_cp_on));
    G.is_zombie = 0;
    G.cam_ovr = 0;
    G.deaf_timer = 0;
    G.light_vol = G.temp_light_vol = 1.0f;
    G.secondary_light = G.prev_secondary_light = 1.0f;
    audio_deaf(0);
    g_fall_049 = 0;
    memset(g_cp_timer, 0, sizeof(g_cp_timer));
    g_nevents = 0;
    g_amb_timer = 0;
    g_zone_music = -1;
    g_light_blink = 0;
    g_inf_npc = -1;
    scp294_reset();
    d1499_reset();
    achv_reset();
    memset(G.scp1025, 0, sizeof(G.scp1025));
    G.i427_timer = 0;
    G.no_save = 0;
    g_205_init = 0;
    g_205v = 0;
    g_refined = 0;
    endings_reset();
}

int event_find(const char *name)
{
    int i;
    for (i = 0; i < g_nevents; i++)
        if (!strcmp(g_events[i].name, name)) return i;
    return -1;
}

static int add_event(const char *name, int room)
{
    Event *e;
    int k;
    if (g_nevents >= MAX_EVENTS) return -1;
    e = &g_events[g_nevents];
    memset(e, 0, sizeof(*e));
    str_copy(e->name, name, sizeof(e->name));
    e->room = room;
    e->active = 1;
    for (k = 0; k < 6; k++) e->npc[k] = -1;
    return g_nevents++;
}

static void rlifts_create(void);

static void props_create(void);
static vec3 rp(const Event *e, float x, float y, float z) { return world_room_point_rs(G.w, e->room, x, y, z); }

static int room_has_event(int ri)
{
    int i;
    for (i = 0; i < g_nevents; i++)
        if (g_events[i].room == ri) return 1;
    return 0;
}

/* CreateEvent: prob 0 -> the id-th room of that name without an event (counting from 1); otherwise each
 * room of that name without an event gets one with that chance */
static int create_event(const char *ev, const char *room, int id, float prob)
{
    World *w = G.w;
    int ri, i = 0, made = -1;
    for (ri = 0; ri < w->nrooms; ri++) {
        if (strcmp(world_room_name(w, ri), room)) continue;
        if (prob == 0.0f) {
            i++;
            if (i >= id && !room_has_event(ri)) return add_event(ev, ri);
        } else {
            float r = Rnd(0.0f, 1.0f);
            if (r < prob && !room_has_event(ri)) made = add_event(ev, ri);
        }
    }
    return made;
}

/* InitEvents (the events not ported yet still take their rooms, as they do in the game) */
static void cams_create(void);
static void room_sounds_create(void);

void events_create(int intro)
{
    World *w = G.w;
    float ag = G.set.difficulty >= 2 ? 1.0f : 0.0f;
    int k;
    events_reset();
    cams_create();
    room_sounds_create();
    props_create();
    if (intro && w->map->intro_room >= 0) {
        add_event("173intro", w->map->intro_room);
        intro_create(w->map->intro_room);
    }
    create_event("alarm", "start", 0, 0);
    create_event("pocketdimension", "pocketdimension", 0, 0);
    create_event("tunnel106", "tunnel", 0, 0.07f + 0.1f * ag);
    if (Rand(1, 3) < 3) create_event("lockroom173", "lockroom", 0, 0);
    create_event("lockroom173", "lockroom", 0, 0.3f + 0.5f * ag);
    create_event("room2trick", "room2", 0, 0.15f);
    create_event("1048a", "room2", 0, 1.0f);
    create_event("room2storage", "room2storage", 0, 0);
    create_event("lockroom096", "lockroom2", 0, 0);
    create_event("endroom106", "endroom", Rand(0, 1), 0);
    create_event("room2poffices2", "room2poffices2", 0, 0);
    create_event("room2fan", "room2_2", 0, 1.0f);
    create_event("room2elevator2", "room2elevator", 0, 0);
    create_event("room2elevator", "room2elevator", Rand(1, 2), 0);
    create_event("room3storage", "room3storage", 0, 0);
    create_event("tunnel2smoke", "tunnel2", 0, 0.2f);
    create_event("tunnel2", "tunnel2", Rand(0, 2), 0);
    if (ag > 0) create_event("tunnel2", "tunnel2", 0, 0.2f * ag);
    create_event("room2doors173", "room2doors", 0, 0.5f + 0.4f * ag);
    create_event("room2offices2", "room2offices2", 0, 0.7f);
    create_event("room2closets", "room2closets", 0, 0);
    create_event("room2cafeteria", "room2cafeteria", 0, 0);
    create_event("room3pitduck", "room3pit", 0, 0);
    create_event("room3pit1048", "room3pit", 1, 0);
    create_event("room2offices3", "room2offices3", 0, 1.0f);
    create_event("room2servers", "room2servers", 0, 0);
    create_event("room3servers", "room3servers", 0, 0);
    create_event("room3servers", "room3servers2", 0, 0);
    create_event("room3tunnel", "room3tunnel", 0, 0.08f);
    create_event("room4", "room4", 0, 0);
    if (Rand(1, 5) < 5) {
        switch (Rand(1, 3)) {
        case 1: create_event("682roar", "tunnel", Rand(0, 2), 0); break;
        case 2: create_event("682roar", "room3pit", Rand(0, 2), 0); break;
        default: create_event("682roar", "room2z3", 0, 0); break;
        }
    }
    create_event("testroom173", "room2testroom2", 0, 1.0f);
    create_event("room2tesla", "room2tesla", 0, 0.9f);
    create_event("room2nuke", "room2nuke", 0, 0);
    if (Rand(1, 5) < 5) create_event("coffin", "coffin", 0, 0);
    else {
        k = create_event("coffin", "coffin", 0, 0);
        if (k >= 0) g_events[k].state2 = 1;             /* ("coffin": SCP-895 without SCP-106) */
    }
    create_event("checkpoint", "checkpoint1", 0, 1.0f);
    create_event("checkpoint", "checkpoint2", 0, 1.0f);
    create_event("room3door", "room3", 0, 0.1f);
    create_event("room3door", "room3tunnel", 0, 0.1f);
    if (Rand(1, 2) == 1) {
        create_event("106victim", "room3", Rand(1, 2), 0);
        create_event("106sinkhole", "room3_2", Rand(2, 3), 0);
    } else {
        create_event("106victim", "room3_2", Rand(1, 2), 0);
        create_event("106sinkhole", "room3", Rand(2, 3), 0);
    }
    create_event("106sinkhole", "room4", Rand(1, 2), 0);
    create_event("room079", "room079", 0, 0);
    create_event("room049", "room049", 0, 0);
    create_event("room012", "room012", 0, 0);
    create_event("room035", "room035", 0, 0);
    create_event("008", "008", 0, 0);
    create_event("room106", "room106", 0, 0);
    create_event("pj", "roompj", 0, 0);
    create_event("914", "914", 0, 0);
    create_event("buttghost", "room2toilets", 0, 0);
    create_event("toiletguard", "room2toilets", 1, 0);
    create_event("room2pipes106", "room2pipes", Rand(0, 3), 0);
    create_event("room2pit", "room2pit", 0, 0.4f + 0.4f * ag);
    create_event("testroom", "testroom", 0, 0);
    create_event("room2tunnel", "room2tunnel", 0, 0);
    create_event("room2ccont", "room2ccont", 0, 0);
    create_event("gateaentrance", "gateaentrance", 0, 0);
    create_event("gatea", "gatea", 0, 0);
    create_event("exit1", "exit1", 0, 0);
    create_event("room205", "room205", 0, 0);
    create_event("room860", "room860", 0, 0);
    create_event("room966", "room966", 0, 0);
    create_event("room1123", "room1123", 0, 0);
    create_event("room2tesla", "room2tesla_lcz", 0, 0.9f);
    create_event("room2tesla", "room2tesla_hcz", 0, 0.9f);
    create_event("room4tunnels", "room4tunnels", 0, 0);
    create_event("room_gw", "room2gw", 0, 1.0f);
    create_event("dimension1499", "dimension1499", 0, 0);
    create_event("room1162", "room1162", 0, 0);
    create_event("room2scps2", "room2scps2", 0, 0);
    create_event("room_gw", "room3gw", 0, 1.0f);
    create_event("room2sl", "room2sl", 0, 0);
    create_event("medibay", "medibay", 0, 0);
    create_event("room2shaft", "room2shaft", 0, 0);
    create_event("room1lifts", "room1lifts", 0, 0);
    create_event("room2gw_b", "room2gw_b", Rand(0, 1), 0);
    create_event("096spawn", "room4pit", 0, 0.6f + 0.2f * ag);
    create_event("096spawn", "room3pit", 0, 0.6f + 0.2f * ag);
    create_event("096spawn", "room2pipes", 0, 0.4f + 0.2f * ag);
    create_event("096spawn", "room2pit", 0, 0.5f + 0.2f * ag);
    create_event("096spawn", "room3tunnel", 0, 0.6f + 0.2f * ag);
    create_event("096spawn", "room4tunnels", 0, 0.7f + 0.2f * ag);
    create_event("096spawn", "tunnel", 0, 0.6f + 0.2f * ag);
    create_event("096spawn", "tunnel2", 0, 0.4f + 0.2f * ag);
    create_event("096spawn", "room3z2", 0, 0.7f + 0.2f * ag);
    create_event("room2pit", "room2_4", 0, 0.4f + 0.4f * ag);
    create_event("room2offices035", "room2offices", 0, 0);
    create_event("room2pit106", "room2pit", 0, 0.07f + 0.1f * ag);
    create_event("room1archive", "room1archive", 0, 1.0f);
    if (world_find_room(w, "room2ccont") < 0 || world_find_room(w, "room079") < 0) {
        /* (without the electrical centre or SCP-079 there is no way to lift the lockdown: the gates stay open) */
        for (k = 0; k < g_nevents; k++)
            if (!strcmp(g_events[k].name, "exit1") || !strcmp(g_events[k].name, "gateaentrance")) g_events[k].state3 = 1;
        plat_log("events: no %s, the gates are not locked down", world_find_room(w, "room2ccont") < 0 ? "room2ccont" : "room079");
    }
    rlifts_create();
    /* Curr173 and Curr106 always exist */
    if (g_n173 < 0) {
        int s = w->map->start_room;
        g_n173 = npc_create(NPC_173, world_room_point_rs(w, s, 32, 0, 1072), 190.0f);
        if (g_n173 >= 0) g_npcs[g_n173].idle = 1;
    }
    if (g_n106 < 0) g_n106 = npc_create(NPC_106, v3(0, -30, 0), 0);
    plat_log("events: %d", g_nevents);
}

int events_start_spot(float *x, float *y, float *z, float *yaw)
{
    int s = G.w->map->start_room;
    int ie = event_find("173intro");
    if (ie >= 0 && g_events[ie].state < 3) {
        int ir = g_events[ie].room;
        vec3 p = world_room_point_rs(G.w, ir, -4096, 0, 192);
        *x = p.x;
        *y = 0.302f + G.w->rooms[ir].off.y;
        *z = p.z;
        *yaw = 0.0f;
        return ir;
    }
    /* (InitNewGame without the intro: up in the chamber, 3584, 704, 1024) */
    vec3 p = world_room_point_rs(G.w, s, 3584, 704, 1024);
    *x = p.x;
    *y = p.y;
    *z = p.z;
    *yaw = world_room_yaw(G.w, s);
    return s;
}

/* ---------------------------------------------------------------- the events */

/* the start room's trigger boxes (173_opt.rmesh, room units, not turned with the room as CheckTriggers) */
/* CheckTriggers: the room mesh's trigger boxes (their bounds, room units; tools: the rmesh's
 * "RoomMesh.HasTriggerBox" section) the player is in ("" none) */
typedef struct { const char *name; float mn[3], mx[3]; } TrigBox;

static const char *room_trigger(int ri, const TrigBox *tb, int n)
{
    vec3 d = v3sub(G.pl.pos, G.w->rooms[ri].off);
    float lx, lz;
    int i;
    rot_xz(-G.w->rooms[ri].yaw, d.x, d.z, &lx, &lz);
    lx /= RS; lz /= RS;
    d.y /= RS;
    for (i = 0; i < n; i++)
        if (lx > tb[i].mn[0] && lx < tb[i].mx[0] && d.y > tb[i].mn[1] && d.y < tb[i].mx[1] && lz > tb[i].mn[2] && lz < tb[i].mx[2])
            return tb[i].name;
    return "";
}

static const char *start_trigger(int ri)
{
    static const TrigBox k_tb[3] = {
        { "173scene_timer", { 1408, 376, -448 }, { 2720, 768, 928 } },
        { "173scene_activated", { 1216, 376, -192 }, { 1408, 768, 320 } },
        { "173scene_end", { -640, -8, -512 }, { 1408, 320, -288 } },
    };
    return room_trigger(ri, k_tb, 3);
}

static Npc *ev_npc(Event *e, int k) { return e->npc[k] >= 0 && e->npc[k] < g_nnpcs && g_npcs[e->npc[k]].alive ? &g_npcs[e->npc[k]] : NULL; }

/* ---- alarm: the start room, SCP-173's chamber after the breach (or the game's start without the intro): a
 * scientist and Agent Ulgrin below; SCP-173 appears, the lights go, the scientist is killed, Ulgrin backs out
 * through the door (and shoots the player who follows him to the exit); the alarm and the announcements, the
 * commotion over the PA, the desk and the drawer corroding into the floor (state: 0, 1.. the scene's timer;
 * state2: 1 the scene is over; state3: the announcement playing; npc0: the dead balcony guard, 1 the scientist,
 * 2 Ulgrin, 3-5 the dead of the breach without the intro; ch0 the alarm, ch1 the announcements) ---- */
static int g_commotion[27];

static void ev_alarm(Event *e)
{
    Npc *n173 = g_n173 >= 0 ? &g_npcs[g_n173] : NULL, *sc, *g;
    vec3 o = G.w->rooms[e->room].off;
    int d5, d1 = world_door_near(G.w, rp(e, 4000, 384, 1696), 0.6f), d2 = world_door_near(G.w, rp(e, 2704, 384, 624), 0.6f), k;
    const char *trig;
    float f = G.fps_factor;
    if (!n173) return;
    {
        const MapRoom *mr = &G.w->map->rooms[e->room];
        d5 = -1;
        for (k = 0; k < 4; k++)
            if (mr->adj_door[k] >= 0) { d5 = mr->adj_door[k]; break; }
        if (d5 >= 0 && e->timer == 0) { world_door_set(G.w, d5, 1, 0); e->timer = 1; }
    }
    if (e->state == 0) {
        if (G.pl.room != e->room) return;
        if (d2 >= 0) world_door_set(G.w, d2, 1, 0);
        if (G.set.difficulty == 0) player_msg("Press SELECT to save.", 4);
        else player_msg("Saving is only permitted on clickable monitors scattered throughout the facility.", 8);
        n173->idle = 0;
        if (d1 >= 0) { world_door_set(G.w, d1, 1, 0); G.w->doors[d1].openstate = 180.0f; }
        if (ev_npc(e, 0)) { ev_npc(e, 0)->frame = 74; ev_npc(e, 0)->state = 8; }
        if (!ev_npc(e, 1)) {
            e->npc[1] = npc_create(NPC_CLASSD, v3(o.x, o.y + 0.5f, o.z - 1.0f), 0);
            if (ev_npc(e, 1)) npc_set_texture(ev_npc(e, 1), "scientist2");
        }
        if ((sc = ev_npc(e, 1))) {
            npc_teleport(sc, v3(o.x, o.y + 0.5f, o.z - 1.0f));
            sc->frame = 210;
            sc->state = 0;
            sc->event = -1;
            sc->is_dead = 0;
        }
        if (!ev_npc(e, 2)) e->npc[2] = npc_create(NPC_GUARD, v3(o.x, o.y + 0.5f, o.z + 528.0f * RS), 0);
        if ((g = ev_npc(e, 2))) {
            npc_teleport(g, v3(o.x, o.y + 0.5f, o.z + 528.0f * RS));
            g->state = 7;
            g->event = -1;
            if (sc) g->yaw = point_yaw(g->pos, sc->pos);
        }
        if (!ev_npc(e, 0)) {
            /* (no intro: the breach's dead, in the chamber up there) */
            vec3 c = rp(e, 3712, 384, 1312), p;
            Npc *n;
            p = rp(e, 40, 460, 1072);
            e->npc[3] = npc_create(NPC_GUARD, v3(p.x + 1.0f, p.y, p.z), world_room_yaw(G.w, e->room) + 90.0f);
            if ((n = ev_npc(e, 3))) { n->frame = 286; n->state = 8; n->is_dead = 1; }
            p = rp(e, -80.0f + 2.65f / RS, 100, 526);                    /* (turned 270, moved 2.65 ahead) */
            e->npc[4] = npc_create(NPC_CLASSD, v3(p.x, o.y + 0.5f, p.z), world_room_yaw(G.w, e->room) + 270.0f);
            if ((n = ev_npc(e, 4))) { n->frame = 19; n->state = 3; n->is_dead = 1; }
            p = rp(e, -128.0f + 3.0f / RS, 100, 320.0f - 0.25f / RS);
            e->npc[5] = npc_create(NPC_CLASSD, v3(p.x, o.y + 0.5f, p.z), world_room_yaw(G.w, e->room));
            if ((n = ev_npc(e, 5))) { n->frame = 19; n->state = 3; n->is_dead = 1; npc_set_texture(n, "classd2"); }
            for (k = 3; k <= 5; k++)
                if ((n = ev_npc(e, k))) npc_teleport(n, v3(c.x + (n->pos.x - o.x), c.y + (n->pos.y - o.y) + 0.4f, c.z + (n->pos.z - o.z)));
        }
        /* FillRoom's stains under the desk and the drawer */
        decal_create(0, v3(rp(e, 272, 0, 262).x, o.y + 0.005f, rp(e, 272, 0, 262).z), 90, (float)Rand(0, 360), 0, 0.25f, 1.0f);
        decal_create(0, v3(rp(e, 456, 0, 135).x, o.y + 0.005f, rp(e, 456, 0, 135).z), 90, (float)Rand(0, 360), 0, 0.25f, 1.0f);
        memset(g_commotion, 0, sizeof(g_commotion));
        e->state = 1;
        return;
    }
    sc = ev_npc(e, 1);
    g = ev_npc(e, 2);
    if (ev_npc(e, 0)) npc_animate_b(ev_npc(e, 0), 249, 286, 0.4f, 0);
    trig = G.pl.room == e->room ? start_trigger(e->room) : "";
    if (!strcmp(trig, "173scene_timer")) e->state += f;
    else if (!strcmp(trig, "173scene_activated")) e->state = maxf(e->state, 500.0f);
    if (e->state < 850.0f) {
        npc_teleport(n173, v3(rp(e, 32, 0, 1072).x, o.y + 0.31f, rp(e, 32, 0, 1072).z));
        n173->hidden = 1;
    }
    if (e->state >= 500.0f) {
        e->state += f;
        if (e->state2 == 0) {
            n173->hidden = 0;
            if (e->state > 900.0f && d5 >= 0 && G.w->doors[d5].open) {
                if (sc) {
                    if (e->state - f <= 900.0f) snd_play3d(snd_get("Room/Intro/WhatThe"), sc->pos, 10.0f, 1.0f, 0);
                    sc->state = 3;
                    sc->curr_speed = curve_value(-0.008f, sc->curr_speed, 5.0f);
                    npc_animate_b(sc, 260, 236, sc->curr_speed * 18.0f, 1);
                    sc->yaw = world_room_yaw(G.w, e->room);
                }
                if (e->state > 900.0f + 2.5f * 70.0f && g && g->state != 1) {
                    /* Ulgrin backs off to the door */
                    g->curr_speed = curve_value(-0.012f, g->curr_speed, 5.0f);
                    npc_animate_b(g, 39, 76, g->curr_speed * 40.0f, 1);
                    npc_move(g, g->curr_speed);
                    g->state = 8;
                    if (g->pos.z < o.z && sc) g->yaw = curve_angle(point_yaw(g->pos, sc->pos) - 180.0f, g->yaw, 15.0f);
                    else g->yaw = world_room_yaw(G.w, e->room);
                }
                if (e->state < 900.0f + 4.0f * 70.0f) {
                    npc_teleport(n173, v3(rp(e, 32, 0, 1072).x, o.y + 0.31f, rp(e, 32, 0, 1072).z));
                    n173->yaw = 190.0f + world_room_yaw(G.w, e->room);
                    if (e->state > 900.0f + 70.0f && e->state < 900.0f + 2.5f * 70.0f && g) {
                        npc_animate_b(g, 302, 344, 0.2f, 1);
                        g->yaw = curve_angle(point_yaw(g->pos, n173->pos), g->yaw, 15.0f);
                    }
                } else {
                    if (e->state - f < 900.0f + 4.0f * 70.0f) {
                        snd_play(snd_get("Room/Intro/Light2"), 1.0f, 0, 0);
                        g_light_blink = 3.0f;
                        snd_play3d(snd_get("SCP/173/StoneDrag"), n173->pos, 10.0f, 1.0f, 0);
                        if (g) n173->yaw = point_yaw(n173->pos, g->pos);
                        if (G.pl.pos.y - o.y < 320.0f * RS) G.pl.blink_timer = -10;
                    }
                    npc_teleport(n173, v3(rp(e, -96, 0, 592).x, o.y + 0.31f, rp(e, -96, 0, 592).z));
                    n173->yaw = 190.0f + world_room_yaw(G.w, e->room);
                    if (g && g->state != 1 && G.pl.kill_timer >= 0 && g->pos.z < o.z - 1150.0f * RS) {
                        if (d5 >= 0) world_door_set(G.w, d5, 0, 1);
                        g_light_blink = 3.0f;
                        snd_play(snd_get("Room/Intro/Light2"), 1.0f, 0, 0);
                        G.pl.blink_timer = -10;
                        snd_play3d(snd_get("SCP/173/StoneDrag"), n173->pos, 10.0f, 1.0f, 0);
                        if (v3dist(n173->pos, G.pl.pos) < 2.5f && fabsf(G.pl.pos.y - n173->pos.y) < 1.0f) npc_teleport(n173, G.pl.pos);
                        else npc_teleport(n173, v3(o.x, o.y - 30.0f, o.z));
                        player_msg("Hold " BI_R " to run.", 8);
                    }
                }
                /* Ulgrin shoots the player who follows him to the exit */
                if (g) {
                    int vis = world_visible(G.w, v3add(g->pos, v3(0, 0.3f, 0)), v3add(G.pl.pos, v3(0, 0.3f, 0)));
                    if (!strcmp(trig, "173scene_end") && vis) { g->state = 1; g->state3 = 1; }
                    else if (g->state == 1 && !vis) { g->state = 0; g->state3 = 0; }
                    if (g->state == 1 && d5 >= 0 && !G.w->doors[d5].open) world_door_set(G.w, d5, 1, 1);
                }
            } else {
                G.no_save = 0;
                if (!g || g->state != 1) {
                    if (G.pl.pos.x - o.x < 1384.0f * RS) e->state = maxf(e->state, 900.0f);
                    if (d5 >= 0 && G.w->doors[d5].openstate <= 0) {
                        if (e->npc[1] >= 0) { npc_remove(e->npc[1]); e->npc[1] = -1; }
                        if (e->npc[2] >= 0) { npc_remove(e->npc[2]); e->npc[2] = -1; }
                        e->state2 = 1;
                    }
                }
            }
        }
        /* the desk and the drawer sink into the floor (drawn in draw_start_props) */
        if (v3dist(rp(e, 272, 0, 400), G.pl.pos) < 2.5f && Rand(1, 300) == 2) {
            char rel[32];
            snprintf(rel, sizeof(rel), "SCP/106/Decay%d", Rand(1, 3));
            snd_play3d(snd_get(rel), rp(e, 272, 0, 400), 3.0f, 1.0f, 0);
        }
    }
    if (e->state < 2000.0f && !ch_playing(e->ch[0])) e->ch[0] = snd_play(snd_get("Alarm/Alarm"), 1.0f, 0, 0);
    if (e->state3 < 11) {
        if (!ch_playing(e->ch[1])) {
            char rel[32];
            e->state3 += 1;
            snprintf(rel, sizeof(rel), "Alarm/Alarm2_%d", (int)e->state3);
            e->ch[1] = snd_play(snd_get(rel), 1.0f, 0, 0);
            if (!e->ch[1]) e->ch[1] = -1;
        } else if ((int)e->state3 == 8)
            G.pl.camera_shake = 1.0f;
    }
    if (fmodf(e->state, 600.0f) > 300.0f && fmodf(e->state + f, 600.0f) < 300.0f) {
        int i = (int)floorf((e->state - 5000.0f) / 600.0f) + 1;
        if (i == 0) snd_play(snd_get("Room/Intro/PA/scripted/scripted6"), 1.0f, 0, 0);
        if (i > 0 && i < 26 && !g_commotion[i]) {
            char rel[48];
            snprintf(rel, sizeof(rel), "Room/Intro/Commotion/Commotion%d", i);
            snd_play(snd_get(rel), 1.0f, 0, 0);
            g_commotion[i] = 1;
        }
        if (i > 26) {
            if (e->npc[0] >= 0) { npc_remove(e->npc[0]); e->npc[0] = -1; }
            e->state = -1;                       /* (RemoveEvent: the props are gone) */
            e->active = 0;
        }
    }
}


static void ev_spawn_room(Event *e, int type, int count, float lx, float lz, float spread)
{
    int k;
    if (e->state != 0) return;
    if (!world_room_ready(G.w, e->room) || G.w->rooms[e->room].dist > 10.0f) return;
    for (k = 0; k < count && k < 6; k++) {
        vec3 p = rp(e, lx + Rnd(-spread, spread), 120, lz + Rnd(-spread, spread));
        e->npc[k] = npc_create(type, p, Rnd(0, 360));
    }
    e->state = 1;
}

/* ---- SCP-106's pocket dimension (UpdateEvents.bb "pocketdimension"). The baked room holds the first room
 * (with the eight tunnels around it), the throne room (z + 32: Objects[8]), the pillar room (z + 64:
 * Objects[11]) and the trenches (y + 2944 RS above the throne room).
 * state: timer; state2: 0 the first room, 1 the throne room, 12..15 the pillar room (SCP-106's pillar);
 * state3: 1/2 the "trick room" (the doors at y 8); timer: EventStr (the old man's eyes) ---- */

static const char *g_music_want;     /* an event's music this frame (overrides the zone's); "" for none */
static float g_pd_plane_x = -1e9f, g_pd_plane_y, g_pd_plane_z;
static int g_pd_plane_eye, g_pd_ch[4];
static vec3 g_pd_pillar[2];
static float g_pd_pillar_yaw;
static int g_pd_draw;                /* 1 the pillars, 2 the trench plane, 4 the eyes */
static vec3 g_pd_eyes;

static Sound *horror_snd(int i)
{
    char rel[24];
    snprintf(rel, sizeof(rel), "Horror/Horror%d", i);
    return snd_get(rel);
}

static vec3 pd8(const Event *e, float x, float y, float z) { return world_room_point(G.w, e->room, x * RS, y * RS, 32.0f + z * RS); }
static vec3 pd11(const Event *e, float x, float y, float z) { return world_room_point(G.w, e->room, x * RS, y * RS, 64.0f + z * RS); }

static int loop3d(int ch, const char *rel, vec3 pos, float range, float vol)
{
    if (!ch_playing(ch)) return snd_play3d(snd_get(rel), pos, range, vol, 0);
    ch_set_pos(ch, pos);
    ch_set_vol(ch, vol);
    return ch;
}

/* turns the view towards p (the pivot PointEntity + CurveAngle of the game) */
static void pull_view_ofs(vec3 p, float smooth, float pitch_add)
{
    vec3 eye;
    float pp, yy, rr, dx, dz;
    player_camera(&eye, &pp, &yy, &rr);
    dx = p.x - eye.x;
    dz = p.z - eye.z;
    G.pl.yaw = curve_angle(point_yaw(eye, p), G.pl.yaw, smooth);
    G.pl.pitch = curve_value(clampf(atan2f(eye.y - p.y, sqrtf(dx * dx + dz * dz)) * RAD2DEG + pitch_add, -70.0f, 70.0f), G.pl.pitch, smooth);
}

static void pull_view(vec3 p, float smooth) { pull_view_ofs(p, smooth, 0.0f); }

static void pd_out(Event *e, int room, vec3 to, float n106_state)
{
    Npc *n106 = g_n106 >= 0 ? &g_npcs[g_n106] : NULL;
    int k;
    achv_give(ACHV_PD);
    e->state = e->state2 = e->state3 = 0;
    e->timer = 0;
    G.secondary_light = G.prev_secondary_light;
    G.prev_secondary_light = 0;
    G.pl.curr_step_sfx = 0;
    G.pl.blink_timer = -10.0f;
    G.pl.blur_timer = 1500.0f;
    world_stream(G.w, to, 1, NULL);
    player_teleport(to);
    G.pl.drop_speed = 0;
    snd_play(snd_get("Room/PocketDimension/Exit"), 1.0f, 0, 0);
    if (n106) { n106->state = n106_state; n106->idle = 0; n106->hidden = 1; }
    for (k = 0; k < 4; k++) ch_stop(g_pd_ch[k]);
    ch_stop(e->ch[0]);
    ch_stop(e->ch[1]);
    plat_log("pocket dimension: out to %s", world_room_name(G.w, room));
}

static void pd_fall_kill(void)
{
    if (G.pl.kill_timer >= 0) {
        snd_play(horror_snd(8), 1.0f, 0, 0);
        player_kill("In addition to the decomposed appearance typical of the victims of SCP-106, the subject seems to have suffered multiple heavy fractures to both of his legs.");
    }
    G.pl.blur_timer = 3000.0f;
}

/* the pocket dimension's blinks (DrawGUI): once there for a while SCP-106's face now and then behind the closed
 * eyes (with a drip of blood); after the old man's stare the kneeling figure, and his screech, heard only with
 * the eyes closed */
static void pd_blink(Event *e)
{
    float b = G.pl.blink_timer;
    int win = b < -3.0f && b > -10.0f;
#ifndef __vita__
    static int last;
    if (getenv("SCP_PD_IMG")) { g_pd_img = atoi(getenv("SCP_PD_IMG")); return; }
    if (g_pd_img != last) { plat_log("pd blink image %d (timer %.1f state %.0f blink %.1f)", g_pd_img, e->timer, e->state, b); last = g_pd_img; }
#endif
    if (e->timer < 1000.0f) {
        if (e->state <= 600.0f) return;
        if (!win) g_pd_img = 0;
        else if (!g_pd_img && b > -5.0f && Rnd(0.0f, 30.0f) < G.fps_factor * (60.0f / 70.0f)) {   /* (Rand(30) a frame at 60) */
            snd_play(snd_get("Character/D9341/BloodDrip0"), 1.0f, 0, 0);
            g_pd_img = 1;
        }
    } else if (win) {
        if (!g_pd_img && b > -5.0f) {
            g_pd_img = 2;
            ch_stop(e->ch[0]);
            e->ch[0] = snd_play(snd_get("Room/PocketDimension/Screech"), 1.0f, 0, 0);
        }
    } else {
        g_pd_img = 0;
        if (b < -3.0f) {
            if (!ch_playing(e->ch[0])) e->ch[0] = snd_play(snd_get("Room/PocketDimension/Screech"), 1.0f, 0, 0);
        } else
            ch_stop(e->ch[0]);
    }
}

/* the first room breathes (its height: ScaleEntity e\room\obj 1 + Sin(EventState / 14) * 0.2) and its eight
 * tunnels with it, each its own way (Objects[i], at i * 45 degrees: wider by Abs(Sin(EventState / 21 + i * 45))
 * * 0.1 across, taller by Sin(EventState / 14 + i * 20) * 0.1); the flying pillar too (Objects[9], with the i
 * left at 8 after that loop) */
static float g_pd_pillar_sx = 1.5f, g_pd_pillar_sy = 1.0f;

static void pd_breathe(const Event *e)
{
    const float st = e->state;
    int i;
    g_room_parts.on = 1;
    g_room_parts.xf[9] = m4_scale(1.0f, 1.0f + sinf(st / 14.0f * DEG2RAD) * 0.2f, 1.0f);
    for (i = 0; i < 8; i++) {
        /* across the tunnel: its local x, (sin a, 0, -cos a), through the room's centre */
        float a = (float)i * 45.0f * DEG2RAD, ux = sinf(a), uz = -cosf(a);
        float k = fabsf(sinf((st / 21.0f + (float)i * 45.0f) * DEG2RAD) * 0.1f);
        mat4 m = m4_identity();
        m.m[0] = 1.0f + k * ux * ux;
        m.m[2] = m.m[8] = k * ux * uz;
        m.m[10] = 1.0f + k * uz * uz;
        m.m[5] = 1.0f + sinf((st / 14.0f + (float)i * 20.0f) * DEG2RAD) * 0.1f;
        g_room_parts.xf[i + 1] = m;
    }
    g_pd_pillar_sx = 1.5f + fabsf(sinf((st / 21.0f + 360.0f) * DEG2RAD) * 0.1f);
    g_pd_pillar_sy = 1.0f + sinf((st / 14.0f + 160.0f) * DEG2RAD) * 0.1f;
}

static void ev_pocket(Event *e)
{
    Player *p = &G.pl;
    Npc *n106 = g_n106 >= 0 ? &g_npcs[g_n106] : NULL;
    vec3 o = G.w->rooms[e->room].off, o8 = pd8(e, 0, 0, 0);
    float y = p->pos.y - o.y;
    int i;
    g_pd_draw = 0;
    if (G.pl.room != e->room) {
        if (e->state != 0 || e->state2 != 0) { e->state = e->state2 = e->state3 = 0; e->timer = 0; }
        g_pd_img = 0;
        g_room_parts.on = 0;
        return;
    }
    p->injuries += G.fps_factor * 0.00005f;
    G.fall_pick_off = 1;                  /* (PlayerFallingPickDistance 0: falling off into the dark) */
    pd_blink(e);
    G.prev_secondary_light = G.secondary_light;              /* (every frame there, as the game) */
    G.secondary_light = 1.0f;
    if (y < 2000.0f * RS || y > 2608.0f * RS) p->curr_step_sfx = 1;
    if (e->state == 0) e->state = 0.1f;
    g_music_want = (y < 2000.0f * RS || e->state3 == 0 || y > 2608.0f * RS) ? "PD" : "";
    pd_breathe(e);
    e->state += G.fps_factor;

    if (e->state2 == 0) {
        for (i = 0; i < G.w->ndoors; i++)
            if (G.w->doors[i].room == e->room) G.w->doors[i].open = 0;
        if (n106 && n106->state > 0) {
            /* SCP-106 circles around the first room */
            float ang = fmodf(e->state / 10.0f, 360.0f), rad = 6.0f - sinf(e->state / 10.0f * DEG2RAD);
            vec3 f = yaw_dir(ang);
            n106->pos = v3(o.x + f.x * rad, o.y + 0.2f + 0.35f + sinf((e->state / 14.0f + 160.0f) * DEG2RAD) * 0.4f, o.z + f.z * rad);
            n106->yaw = wrap_angle(ang + 90.0f);
            n106->idle = 1;
            n106->hidden = 0;
            n106->drop_speed = 0;
            npc_animate(n106, 55, 104, 0.5f, 1);
            if (e->state > 65.0f * 70.0f && Rand(1, 800) == 1) {
                snd_play(horror_snd(8), 1.0f, 0, 0);
                n106->state = -0.1f;
                n106->idle = 0;
                n106->idle_timer = 0;
                e->state = 601;
            }
        }
    }
    if (n106 && !n106->hidden && v3dist(p->pos, n106->pos) < 0.3f) { n106->idle = 0; n106->state = -10.0f; }

    if (e->state2 == 1) {
        /* the second room: two pillars fly around it */
        vec3 c9 = pd8(e, 3384, 0, 0), c10 = pd8(e, 0, 0, 3384);
        float t = e->state;
        g_pd_pillar[0] = v3(c9.x + cosf(t * 0.8f * DEG2RAD) * 5.0f, o.y, c9.z + sinf(t * 1.6f * DEG2RAD) * 4.0f);
        g_pd_pillar[1] = v3(c10.x + sinf(t * 1.6f * DEG2RAD) * 4.0f, o.y, c10.z + cosf(t * 0.8f * DEG2RAD) * 5.0f);
        g_pd_pillar_yaw = fmodf(t * 2.0f, 360.0f);
        g_pd_draw |= 1;
        if (e->state3 == 1 || e->state3 == 2) {
            /* the "trick room": the doors open onto nothing */
            if (e->state3 == 1) {
                for (i = 0; i < G.w->ndoors; i++)
                    if (G.w->doors[i].room == e->room && G.w->doors[i].openstate > 150.0f) {
                        snd_play(snd_get("Horror/Horror16"), 1.0f, 0, 0);
                        p->blur_timer = 800;
                        e->state3 = 2;
                        break;
                    }
            }
            if (y < 5.0f) e->state3 = 0;
        } else if (y > 6.0f) {
            /* the trenches: a plane with an eye flies over; hide in the three safe spots */
            int safe = 0;
            float dist, dx;
            static const float spots[3][2] = { { -1452, -37 }, { -121, 188 }, { 1223, -196 } };
            g_music_want = "PDTrench";
            G.fog_override = 1;
            G.fog_rgb[0] = 38.0f / 255.0f; G.fog_rgb[1] = 55.0f / 255.0f; G.fog_rgb[2] = 47.0f / 255.0f;
            if (g_pd_plane_x < o8.x - 4000.0f * RS) {
                g_pd_ch[1] = snd_play(snd_get("Room/PocketDimension/TrenchPlane"), 0.9f, 0, 0);
                g_pd_plane_x = p->pos.x + 4000.0f * RS;
                g_pd_plane_y = o.y + 12.0f;
                g_pd_plane_z = p->pos.z;
            }
            if (p->pos.y > o.y + 12.0f) p->pos.y = o.y + 12.0f;
            dx = p->pos.x - g_pd_plane_x;
            g_pd_plane_x -= G.fps_factor * RS * 4.0f;
            g_pd_plane_y = o.y + 17.0f - fabsf(dx) * 0.5f;
            g_pd_plane_z = p->pos.z;
            for (i = 0; i < 3; i++) {
                vec3 sp = pd8(e, spots[i][0], 0, spots[i][1]);
                if (v3dist_xz(p->pos, sp) < 200.0f * RS) { safe = 1; break; }
            }
            dist = v3dist(p->pos, v3(g_pd_plane_x, g_pd_plane_y, g_pd_plane_z));
            if (ch_playing(g_pd_ch[1])) ch_set_vol(g_pd_ch[1], 0.3f + (safe ? 0.0f : 0.6f));
            g_pd_plane_eye = 0;
            if (!safe && dist < 8.0f) {
                g_pd_ch[0] = loop3d(g_pd_ch[0], "Room/PocketDimension/Explosion", v3(g_pd_plane_x, g_pd_plane_y, g_pd_plane_z), 8.0f, 1.0f);
                g_pd_plane_eye = 1;
                p->injuries += (8.0f - dist) * G.fps_factor * 0.0003f;
                if (dist < 7.0f) pull_view(v3(g_pd_plane_x, g_pd_plane_y, g_pd_plane_z), 10.0f);
            }
            g_pd_draw |= 2;
            p->camera_shake = maxf(4.0f + (safe ? 0.0f : 4.0f) - dist, 0.0f);
            if (y < 8.5f) {
                /* fell off the trench: the exit room */
                p->blur_timer = 1500;
                p->blink_timer = -10;
                player_teleport(pd8(e, -400, -304, 0));
                p->drop_speed = 0;
                ch_stop(g_pd_ch[1]);
            }
        } else {
            e->state3 = 0;
            /* the pillars crush */
            for (i = 0; i < 2; i++) {
                float d = v3dist_xz(p->pos, g_pd_pillar[i]);
                if (d < 6.0f) {
                    if (d < 100.0f * RS) {
                        float a = point_yaw(g_pd_pillar[i], p->pos);
                        vec3 f;
                        a = floorf(a / 90.0f) * 90.0f;
                        f = yaw_dir(a);
                        p->pos.x = g_pd_pillar[i].x + f.x * 100.0f * RS;
                        p->pos.z = g_pd_pillar[i].z + f.z * 100.0f * RS;
                        if (p->kill_timer >= 0) {
                            snd_play(snd_get("Room/PocketDimension/Impact"), 1.0f, 0, 0);
                            player_kill("In addition to the decomposed appearance typical of SCP-106's victims, the body exhibits injuries that have not been observed before: massive skull fracture, three broken ribs, fractured shoulder and multiple heavy lacerations.");
                        }
                    }
                    if (e->timer < 1000.0f) g_pd_ch[2 + i] = loop3d(g_pd_ch[2 + i], "Room/PocketDimension/Rumble", g_pd_pillar[i], 6.0f, 1.0f);
                }
            }
            {
                vec3 pv = pd8(e, -1536, 500, 608);
                if (v3dist(pv, p->pos) < 5.0f) e->ch[1] = loop3d(e->ch[1], "Room/PocketDimension/PrisonVoices", pv, 3.0f, 1.0f);
            }
            /* the old man's eyes in the dark of the throne room */
            g_pd_eyes = pd8(e, 0, 1376, -2848);
            g_pd_draw |= 4;
            {
                float temp = v3dist(p->pos, g_pd_eyes);
                if (temp < 2000.0f * RS) {
                    float sm;
                    p->injuries += G.fps_factor / 4000.0f;
                    e->timer += G.fps_factor / 1000.0f;
                    if (e->timer > 1.0f && e->timer < 1000.0f) {
                        snd_play(snd_get("Room/PocketDimension/Kneel"), 1.0f, 0, 0);
                        e->timer = 1000.0f;
                    }
                    p->sanity = maxf(p->sanity - G.fps_factor / temp / 8.0f, -1000.0f);
                    p->curr_zoom = maxf(p->curr_zoom, (sinf((float)G.time * 50.0f) + 1.0f) * 15.0f * maxf((6.0f - temp) / 6.0f, 0.0f));
                    sm = minf(maxf(15000.0f / maxf(-p->sanity, 1.0f), 15.0f), 500.0f);
                    pull_view(g_pd_eyes, sm);
                    if (p->crouch) {
                        /* kneeling before it: into the trenches */
                        p->blink_timer = -10;
                        player_teleport(pd8(e, -1344, 2944, -1184));
                        p->drop_speed = 0;
                        p->crouch = 0;
                        snd_play(snd_get("Room/PocketDimension/Explosion"), 1.0f, 0, 0);
                        g_pd_plane_x = o8.x - 1000.0f;
                        e->timer = 0;
                        ch_stop(e->ch[0]);
                    }
                } else if (y < -180.0f * RS) {
                    /* the "exit room": the way out is in the middle of it */
                    float t2 = v3dist_xz(p->pos, pd8(e, 1024, 0, 0));
                    if (t2 < 640.0f * RS) {
                        char rel[32];
                        p->blur_timer = (640.0f * RS - t2) * 3000.0f;
                        snprintf(rel, sizeof(rel), "SCP/106/Decay%d", Rand(1, 3));
                        if (!ch_playing(g_pd_ch[0])) g_pd_ch[0] = snd_play(snd_get(rel), clampf((640.0f * RS - t2) * fabsf(p->curr_speed) * 100.0f, 0, 1), 0, 0);
                        p->curr_speed = curve_value(0.0f, p->curr_speed, maxf(t2 * 10.0f, 1.0f));
                        if (t2 < 130.0f * RS) {
                            int r2 = world_find_room(G.w, "room2shaft");
                            if (r2 < 0) r2 = world_find_room(G.w, "tunnel");
                            if (r2 >= 0) {
                                vec3 to = r2 == world_find_room(G.w, "room2shaft") ? world_room_point_rs(G.w, r2, 1560, 0, 250) : G.w->rooms[r2].off;
                                to.y = G.w->rooms[r2].off.y + 0.4f;
                                pd_out(e, r2, to, 10000.0f);
                                g_light_blink = 5.0f;
                                return;
                            }
                        }
                    }
                }
            }
        }
        if (y < -1600.0f * RS) {
            if (v3dist(p->pos, o8) > 4750.0f * RS) {
                int r2 = world_find_room(G.w, "room106");
                if (r2 >= 0) {
                    vec3 to = world_room_point_rs(G.w, r2, 0, 0, -720);
                    to.y = G.w->rooms[r2].off.y + 0.4f;
                    pd_out(e, r2, to, 10000.0f);
                    return;
                }
                player_teleport(v3(o.x, o.y + 0.4f, o.z));
                e->state2 = 0;
            } else
                pd_fall_kill();
        }
    } else if (e->state2 == 0) {
        float dist = v3dist(p->pos, o);
        if (dist > 1700.0f * RS) {
            int k = Rand(1, 25);
            p->blink_timer = -10;
            if (k <= 4) {
                /* through the middle to the other side */
                vec3 f = yaw_dir(point_yaw(p->pos, o));
                snd_play(snd_get("SCP/106/Laugh"), 1.0f, 0, 0);
                player_teleport(v3(p->pos.x + f.x * dist * 1.9f, p->pos.y, p->pos.z + f.z * dist * 1.9f));
            } else if (k <= 10) {
                e->state2 = 1;
                snd_play(snd_get("SCP/106/Laugh"), 1.0f, 0, 0);
                player_teleport(v3(o8.x, o.y + 0.5f, o8.z));
            } else if (k <= 12) {
                p->blur_timer = 500;
                player_teleport(v3(o.x, o.y + 0.5f, o.z));
            } else if (k <= 15) {
                p->blur_timer = 1500;
                e->state2 = 1;
                player_teleport(pd8(e, -400, -304, 0));
            } else if (k <= 19) {
                int r2 = world_find_room(G.w, "tunnel");
                if (r2 < 0) r2 = world_find_room(G.w, "room2");
                if (r2 >= 0) {
                    vec3 to = G.w->rooms[r2].off;
                    to.y += 0.4f;
                    pd_out(e, r2, to, 250.0f);
                    return;
                }
            } else if (k <= 22) {
                vec3 to = pd11(e, 0, 0, 0);
                player_teleport(v3(to.x, o.y + 0.6f, to.z));
                e->state2 = 15;
            } else {
                p->blur_timer = 1500;
                e->state2 = 1;
                e->state3 = 1;
                snd_play(snd_get("SCP/106/Laugh"), 1.0f, 0, 0);
                player_teleport(pd8(e, 0, 2288, 0));
            }
            p->drop_speed = 0;
            plat_log("pocket dimension: way out %d", k);
        }
    } else {
        /* the pillar room: SCP-106 stands on a pillar, closer every time the player blinks */
        static const float piv[4][2] = { { 0, 0 }, { 390, 272 }, { 838, -551 }, { -139, 1201 } };
        G.fog_override = 1;
        G.fog_rgb[0] = 19.0f / 255.0f; G.fog_rgb[1] = 27.5f / 255.0f; G.fog_rgb[2] = 23.5f / 255.0f;
        if (n106) {
            if (e->state2 > 12) {
                int k = clampi((int)e->state2 - 12, 0, 3);
                vec3 at = pd11(e, piv[k][0], 0, piv[k][1]);
                n106->idle = 1;
                n106->hidden = 0;
                n106->pos = v3(at.x, o.y + 0.27f, at.z);
                n106->yaw = wrap_angle(point_yaw(n106->pos, p->pos) + sinf((float)G.time * 50.0f) * 6.0f);
                if (Rand(1, 750) == 1) {
                    p->blink_timer = -10;
                    e->state2 -= 1;
                    snd_play(horror_snd(8), 1.0f, 0, 0);
                }
                if (e->state2 == 12) {
                    vec3 a0 = pd11(e, piv[0][0], 0, piv[0][1]);
                    p->camera_shake = 1.0f;
                    n106->pos = v3(a0.x, o.y - 1.0f, a0.z);
                    n106->state = -10.0f;
                    n106->idle = 0;
                }
            } else {
                n106->state = -10.0f;
                n106->idle = 0;
            }
        }
        if (y < -1600.0f * RS) {
            if (v3dist_xz(pd11(e, -1238, -1664, 381), p->pos) < 144.0f * RS) {
                p->blur_timer = 500;
                player_teleport(v3(o.x, o.y + 0.5f, o.z));
                p->drop_speed = 0;
                e->state2 = 0;
            } else
                pd_fall_kill();
        }
    }
}

static void draw_pocket(void)
{
    static Model *pillar;
    ModelLight l;
    mat4 xf;
    int i;
    if (!g_pd_draw) return;
    if ((g_pd_draw & 1)) {
        if (!pillar) pillar = model_get("pdpillar");
        if (pillar) {
            model_light_flat(&l, 1.0f);
            for (i = 0; i < 2; i++) {
                xf = i ? m4_entity(g_pd_pillar[i], 0, g_pd_pillar_yaw, 0, 1.5f, 2.0f, 1.5f)
                       : m4_entity(g_pd_pillar[i], 0, g_pd_pillar_yaw, 0, g_pd_pillar_sx, g_pd_pillar_sy, 1.0f);
                model_draw(pillar, &xf, &l);
            }
        }
    }
    if (g_pd_draw & 4) {
        spr_begin(1);
        spr_nofog();
        spr_billboard(img_get("gfx/oldmaneyes.png", TEXF_CLAMP), g_pd_eyes, 0.06f, 0, COL_WHITE);
        spr_end();
    }
}

/* things drawn before the world (EntityOrder > 0: behind everything) */
void events_draw_bg(void)
{
    endings_draw_bg();
    if (g_pd_draw & 2) {
        /* the trench plane: a 16 x 16 sprite, unfogged, behind the geometry */
        vec3 c = v3(g_pd_plane_x, g_pd_plane_y, g_pd_plane_z), k[4];
        float pitch = -90.0f - (G.pl.pos.x - g_pd_plane_x) * 1.5f;
        mat4 m = m4_entity(c, pitch, -90.0f, 0, 1, 1, 1);
        k[0] = m4_point(m, v3(-8, 8, 0));
        k[1] = m4_point(m, v3(8, 8, 0));
        k[2] = m4_point(m, v3(8, -8, 0));
        k[3] = m4_point(m, v3(-8, -8, 0));
        glDisable(GL_DEPTH_TEST);
        spr_begin(0);
        spr_nofog();
        spr_quad(img_get(g_pd_plane_eye ? "gfx/pdplaneeye.png" : "gfx/pdplane.png", TEXF_CLAMP), k, COL_WHITE);
        spr_end();
        glEnable(GL_DEPTH_TEST);
    }
}

void pocket_enter(void)
{
    int pd = G.w->map->pd_room;
    vec3 o;
    if (pd < 0) { player_kill("Subject D-9341 was dragged into the floor by SCP-106."); return; }
    g_pd_return_room = G.pl.room;
    o = G.w->rooms[pd].off;
    world_pin_room(G.w, pd, 1);
    world_stream(G.w, o, 1, NULL);
    player_teleport(v3(o.x, o.y + 0.8f, o.z));
    world_pin_room(G.w, pd, 0);
    G.pl.fall_timer = 0;
    G.pl.drop_speed = 0;
    G.pl.blink_timer = -10.0f;
    G.pl.injuries += 0.5f;
    snd_play(snd_get("SCP/914/PlayerUse"), 1.0f, 0, 0);
    snd_play(snd_get("Room/PocketDimension/Enter"), 1.0f, 0, 0);
    if (g_n106 >= 0) g_npcs[g_n106].state = 250.0f;       /* (n\State = 250: 106 idles for a while) */
    G.pl.room = pd;
}

/* the Strange Bottle (very fine first aid kit), 1 in 5: into the pocket dimension, unhurt (the game also sets
 * Curr106\State = -2500; here SCP-106 idles a while as after its own grab) */
void pocket_enter_bottle(void)
{
    float inj = G.pl.injuries;
    int pd = G.w->map->pd_room;
    if (pd < 0) return;
    pocket_enter();
    G.pl.injuries = inj;
}

/* ---- the intro (room "173"), shortened: the cell, the walk, the breach, then the start room ---- */

/* the intro is over (intro.c): the start room's scene picks up its dead balcony guard and Dr. Franklin
 * (r\NPC[0], r\NPC[1] of "start") */
void intro_after(int guard, int scientist)
{
    int ai = event_find("alarm");
    Event *alarm = ai >= 0 ? &g_events[ai] : NULL;
    if (!alarm) return;
    alarm->active = 1;
    alarm->npc[0] = guard;
    alarm->npc[1] = scientist;
    if (guard >= 0) g_npcs[guard].event = -1;
    if (scientist >= 0) g_npcs[scientist].event = -1;
}

/* the desk and the drawer of the start room, corroding into the floor after the breach */
static void draw_start_props(void)
{
    static Model *desk, *drawer;
    static int tried;
    int ai = event_find("alarm");
    Event *e;
    ModelLight l;
    mat4 xf;
    float s, yaw;
    vec3 p;
    if (ai < 0) return;
    e = &g_events[ai];
    if (e->state < 0 || G.w->rooms[e->room].dist > 12.0f || !world_room_ready(G.w, e->room)) return;
    if (!tried) { tried = 1; desk = model_get("introdesk"); drawer = model_get("introdrawer"); }
    s = e->state;
    yaw = world_room_yaw(G.w, e->room);
    p = rp(e, 272, 0, 400);
    p.y = G.w->rooms[e->room].off.y - maxf(s - 1300.0f, 0.0f) / 4500.0f;
    if (desk && gfx_sphere_visible(p, 0.6f)) {
        world_model_light(G.w, v3add(p, v3(0, 0.4f, 0)), &l);
        xf = m4_entity(p, -maxf(s - 1320.0f, 0.0f) / 130.0f, yaw, -maxf(s - 1300.0f, 0.0f) / 40.0f, 1, 1, 1);
        model_draw(desk, &xf, &l);
    }
    p = rp(e, 448, 0, 192);
    p.y = G.w->rooms[e->room].off.y - maxf(s - 1800.0f, 0.0f) / 5000.0f;
    if (drawer && gfx_sphere_visible(p, 0.5f)) {
        world_model_light(G.w, v3add(p, v3(0, 0.3f, 0)), &l);
        xf = m4_entity(p, -maxf(s - 2040.0f, 0.0f) / 135.0f, yaw, -maxf(s - 2040.0f, 0.0f) / 43.0f, 1, 1, 1);
        model_draw(drawer, &xf, &l);
    }
}

void events_light_blink(float v) { g_light_blink = maxf(g_light_blink, v); }
/* (NPCs update before the events: theirs is kept here and taken on when the events start the frame) */
static const char *g_music_npc;
void events_music_want(const char *name) { g_music_want = name; g_music_npc = name; }

/* ---- levers and buttons (look at it, press X) ---- */

static Model *g_lever_base, *g_lever_handle, *g_button;

static int look_at(vec3 p, float maxd)
{
    vec3 eye, fwd;
    float pp, y, r;
    player_camera(&eye, &pp, &y, &r);
    fwd = m4_dir(m4_entity(v3(0, 0, 0), pp, y, 0, 1, 1, 1), v3(0, 0, 1));
    return v3dist(eye, p) < maxd && v3dot(v3norm(v3sub(p, eye)), fwd) > 0.93f && !G.in_menu && G.pl.kill_timer >= 0;
}

/* a lever at local p: toggles *state with X; returns 1 when it changed */
static int lever(Event *e, float x, float y, float z, float *state, const char *what)
{
    vec3 p = rp(e, x, y, z);
    if (look_at(p, 1.0f)) {
        char buf[64];
        extern void hud_prompt(const char *);
        snprintf(buf, sizeof(buf), "X  pull the lever (%s)", what);
        hud_prompt(buf);
        hud_hand(3, p);
        if (G.in.pressed & BTN_CROSS) {
            *state = *state > 0 ? 0.0f : 1.0f;
            snd_play3d(snd_get("Interact/LeverFlip"), p, 5.0f, 1.0f, 0);
            return 1;
        }
    }
    return 0;
}

static void draw_lever_yaw(Event *e, float x, float y, float z, float on, float yaw_off);

static void draw_lever(Event *e, float x, float y, float z, float on) { draw_lever_yaw(e, x, y, z, on, 0.0f); }

static void draw_lever_yaw(Event *e, float x, float y, float z, float on, float yaw_off)
{
    ModelLight l;
    mat4 xf;
    vec3 p = rp(e, x, y, z);
    float yaw = world_room_yaw(G.w, e->room) + yaw_off;
    if (!g_lever_base) { g_lever_base = model_get("leverbase"); g_lever_handle = model_get("leverhandle"); g_button = model_get("button"); }
    world_model_light(G.w, p, &l);
    xf = m4_entity(p, 0, yaw, 0, 1, 1, 1);
    model_draw(g_lever_base, &xf, &l);
    /* (the handle is turned 180 from its base: RotateEntity handle, 10, base - 180, 0) */
    xf = m4_entity(p, on > 0 ? 80.0f : -80.0f, yaw + 180.0f, 0, 1, 1, 1);
    model_draw(g_lever_handle, &xf, &l);
}

static void draw_button(Event *e, float x, float y, float z, float yaw_off)
{
    ModelLight l;
    mat4 xf;
    vec3 p = rp(e, x, y, z);
    if (!g_button) { g_lever_base = model_get("leverbase"); g_lever_handle = model_get("leverhandle"); g_button = model_get("button"); }
    world_model_light(G.w, p, &l);
    xf = m4_entity(p, 0, world_room_yaw(G.w, e->room) + yaw_off, 0, 1, 1, 1);
    model_draw(g_button, &xf, &l);
}

/* ---- room106: the femur breaker (state: 0 / 1 the bone broke / 2 SCP-106 out, state2: the electromagnets, state3: time since the bone broke, timer: the sound transmission) ---- */

static void ev_room106(Event *e)
{
    Npc *n106 = g_n106 >= 0 ? &g_npcs[g_n106] : NULL, *lure;
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    vec3 o5 = rp(e, 1088, 1104, 1888), o6;
    float f = G.fps_factor, ry = world_room_yaw(G.w, e->room);
    int trans = e->timer > 0;
    /* e->state2: the electromagnets, e->timer: SoundTransmission, e->state3: the time since the bone broke */
    if (trans) {
        if (e->state == 1) e->state3 = minf(e->state3 + f, 4000.0f);
        if (!ch_playing(e->ch[0])) e->ch[0] = snd_play(snd_get("Radio/static"), 1.0f, 0, 0);
    }
    /* the lure subject */
    if (e->npc[0] < 0 || !g_npcs[e->npc[0]].alive) {
        e->npc[0] = npc_create(NPC_CLASSD, rp(e, 1088, 1096, 1728), ry + 90.0f);
        if (e->npc[0] >= 0) g_npcs[e->npc[0]].event = (int)(e - g_events);
    }
    lure = e->npc[0] >= 0 ? &g_npcs[e->npc[0]] : NULL;
    if (G.pl.room != e->room || !lure) {
        if (!strcmp(rn, "pocketdimension") || !strcmp(rn, "dimension1499") || G.forest > 0.0f) { ch_stop(e->ch[0]); ch_stop(e->ch[1]); }
        return;
    }
    /* the cell (room1062, its collision in prop slot 5) */
    if (g_room106_cell == 0.0f) {
        world_set_prop_coll(G.w, 5, "room1062", rp(e, 784, -1280, 720), ry);
        g_room106_cell = -1280.0f * RS;
    }
    o6 = rp(e, 784, 0, 720);
    o6.y = G.w->rooms[e->room].off.y + g_room106_cell;
    g_music_want = "";
    lure->state = 6;
    if (!lure->idle) { npc_animate_b(lure, 17, 19, 0.01f, 0); if (lure->frame >= 19.0f) lure->idle = 1; }
    else { npc_animate_b(lure, 19, 17, -0.01f, 0); if (lure->frame <= 17.0f) lure->idle = 0; }
    lure->pos = v3(o5.x, o5.y + 0.1f, o5.z);
    lure->yaw = wrap_angle(ry + 180.0f);
    lure->drop_speed = 0;
    /* the levers: the electromagnets (not while the cell is moving), the sound transmission */
    {
        float prev = e->state2, y = g_room106_cell;
        if (!(y < -990.0f * RS && y > -1275.0f * RS)) lever(e, -555, -576, 3040, &e->state2, "electromagnets");
        if (e->state2 != prev) snd_play(snd_get(e->state2 > 0 ? "Room/106Chamber/MagnetUp" : "Room/106Chamber/MagnetDown"), 1.0f, 0, 0);
    }
    if (e->state3 > 3200 || e->state3 < 2500 || e->state != 1) {
        lever(e, -474, -576, 3040, &e->timer, "sound transmission");
        trans = e->timer > 0;
    }
    if (!trans) { ch_stop(e->ch[0]); ch_stop(e->ch[1]); }
    if (e->state == 0) {
        vec3 btn = rp(e, -146, -576, 3045);
        if (trans && Rand(1, 100) == 1 && !ch_playing(e->ch[1])) {
            char rel[48];
            snprintf(rel, sizeof(rel), "Character/LureSubject/Idle%d", Rand(1, 6));
            e->ch[1] = snd_play(snd_get(rel), 1.0f, 0, 0);
        }
        if (trans && look_at(btn, 1.0f)) {
            extern void hud_prompt(const char *);
            hud_prompt("X  press the button");
            hud_hand(1, btn);
            if (G.in.pressed & BTN_CROSS) {
                snd_play(snd_get("Interact/Button"), 1.0f, 0, 0);
                e->state = 1;                       /* the femur breaker */
                ch_stop(e->ch[1]);
                e->ch[1] = snd_play(snd_get("Room/106Chamber/FemurBreaker"), 1.0f, 0, 0);
            }
        }
    } else if (e->state == 1 && n106) {
        float s = e->state3;
        if (trans && s < 2000 && !ch_playing(e->ch[1])) e->ch[1] = snd_play(snd_get("Character/LureSubject/Sniffling"), 1.0f, 0, 0);
        if (s >= 2500) {
            if (e->state2 > 0 && s - f < 2500) {
                /* the magnets were already on: it comes up in the cell instead, and out at the player */
                npc_teleport(n106, o6);
                G.contained_106 = 0;
                n106->hidden = 0;
                n106->idle = 0;
                n106->state = -11;
                e->state = 2;
            } else {
                events_music_want("106");
                /* SCP-106 rises out of the floor of the lure subject's cage */
                n106->pos = v3(o5.x, (700.0f + 108.0f * (minf(s - 2500.0f, 800.0f) / 320.0f)) * RS, o5.z);
                n106->yaw = wrap_angle(ry);
                n106->state = -11;
                npc_animate_b(n106, 206, 250, 0.1f, 1);
                n106->idle = 1;
                n106->hidden = G.contained_106;
                if (s - f < 2500) {
                    Decal *d = decal_create(0, v3(o5.x, 936.0f * RS, o5.z), 90, 0, Rnd(0, 360), 0.1f, 0.01f);
                    if (d) { d->lifetime = 90000; d->alpha_change = 0.005f; d->size_change = 0.003f; }
                    ch_stop(e->ch[1]);
                    e->ch[1] = snd_play(snd_get("Character/LureSubject/106Bait"), 1.0f, 0, 0);
                } else if (s > 3200) {
                    if (e->state2 > 0)
                        G.contained_106 = 1;        /* the magnets pull it into the cell: contained */
                    else {
                        /* no magnets: it comes out of the cell, and for the player */
                        npc_teleport(n106, o6);
                        G.contained_106 = 0;
                        n106->hidden = 0;
                        n106->idle = 0;
                        n106->state = -11;
                        e->state = 2;
                    }
                }
            }
        }
    }
    /* the cell rides up on the magnets, swaying; down without them */
    {
        float target = e->state2 > 0 ? -980.0f * RS + sinf((float)fmod(G.time * 1000.0 * 0.04, 360.0) * DEG2RAD) * 0.07f : -1280.0f * RS;
        float prev = g_room106_cell;
        g_room106_cell = curve_value(target, g_room106_cell, 200.0f);
        world_move_prop_coll(G.w, 5, g_room106_cell - prev);
    }
}

static void draw_room106(void)
{
    static Model *cell;
    static int tried;
    int i = event_find("room106");
    Event *e;
    if (i < 0) return;
    e = &g_events[i];
    if (G.w->rooms[e->room].dist < 14.0f && world_room_ready(G.w, e->room)) {
        /* the cell (room1062): moves with the magnets */
        ModelLight l;
        mat4 xf;
        vec3 p = rp(e, 784, 0, 720);
        if (!tried) { tried = 1; cell = model_get("room1062"); }
        p.y = G.w->rooms[e->room].off.y + (g_room106_cell != 0.0f ? g_room106_cell : -1280.0f * RS);
        if (cell && gfx_sphere_visible(v3add(p, v3(0, 1.7f, 0)), 3.5f)) {
            float ms = (float)fmod(G.time * 1000.0, 720000.0);
            world_model_light(G.w, v3add(p, v3(0, 1.7f, 0)), &l);
            xf = m4_entity(p, e->state2 > 0 ? sinf(ms * 0.03f * DEG2RAD) : 0.0f, world_room_yaw(G.w, e->room), e->state2 > 0 ? -sinf(ms * 0.025f * DEG2RAD) : 0.0f, 1, 1, 1);
            model_draw(cell, &xf, &l);
        }
    }
    if (G.w->rooms[e->room].dist > 4.0f) return;
    draw_lever(e, -555, -576, 3040, e->state2);
    draw_lever(e, -474, -576, 3040, e->timer);
    draw_button(e, -146, -576, 3045, 0);
}

/* ---- two-way elevators (UpdateElevators): door 1 and door 2 at the two cars (c1, c2; 280 RU each way). The car
 * is where its door is open; pressing the other door's button calls it (the open door closes); with both doors
 * shut it travels (state counting to -500 / 500, ~7 s; inside: the motor and a little shake), then everything in
 * the car (the player, NPCs, items) is moved to the other car and that door opens. The doors say what is going
 * on (WDoor.is_elevator: 1 call / inside, 2 moving, 3 already here; main.c's messages). ignore_rot = 0 (the
 * maintenance tunnels): the cars face different ways, what rides turns with them. ---- */

typedef struct { float state; int ch; } Elev;

#define CAR_HALF (280.0f * RS)

static int in_car(vec3 p, vec3 c)
{
    float m = CAR_HALF + 0.12f;          /* (a little slack: standing at the inside button) */
    return fabsf(p.x - c.x) < m && fabsf(p.z - c.z) < m && fabsf(p.y - c.y) < m;
}

static vec3 car_move(vec3 p, vec3 from, vec3 to, float turn, int ignore_rot)
{
    float dx = p.x - from.x, dz = p.z - from.z, lim = CAR_HALF - 0.22f;
    if (!ignore_rot) { float rx, rz; rot_xz(turn, dx, dz, &rx, &rz); dx = rx; dz = rz; }
    return v3(to.x + clampf(dx, -lim, lim), to.y + (p.y - from.y) + 0.1f * G.fps_factor, to.z + clampf(dz, -lim, lim));
}

/* (the doors of an elevator: the elevator-type door nearest the car) */
static int car_door(vec3 c)
{
    int i, best = -1;
    float bd = 2.5f;
    for (i = 0; i < G.w->ndoors; i++) {
        float d;
        if (G.w->doors[i].dir != DOOR_ELEVATOR) continue;
        d = v3dist(G.w->doors[i].pos, c);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static void elev_arrive(int from_d, int to_d, vec3 from, vec3 to, float turn, int ignore_rot, int inside)
{
    int i;
    if (inside) {
        vec3 np = car_move(G.pl.pos, from, to, turn, ignore_rot);
        world_stream(G.w, np, 1, NULL);
        player_teleport(np);
        if (!ignore_rot) G.pl.yaw = wrap_angle(G.pl.yaw + turn);
        G.pl.drop_speed = 0;
    }
    for (i = 0; i < g_nnpcs; i++) {
        Npc *n = &g_npcs[i];
        if (!n->alive || !in_car(n->pos, from)) continue;
        npc_teleport(n, car_move(n->pos, from, to, turn, ignore_rot));
        if (!ignore_rot) n->yaw = wrap_angle(n->yaw + turn);
        if (n->type == NPC_173) n->idle_timer = 10;              /* (Curr173\IdleTimer = 10) */
    }
    for (i = 0; i < g_nitems; i++) {
        Item *it = &g_items[i];
        if (!it->alive || it->picked || !in_car(it->pos, from)) continue;
        it->pos = car_move(it->pos, from, to, turn, ignore_rot);
        if (!ignore_rot) it->yaw = wrap_angle(it->yaw + turn);
        it->room = world_room_at(G.w, it->pos);
    }
    world_door_set(G.w, to_d, 1, 1);
    G.w->doors[from_d].open = 0;
    snd_play3d(snd_get("General/Elevator/Beep"), from, 4.0f, 1.0f, 0);
}

static void elev_update(Elev *E, int d1i, int d2i, vec3 c1, vec3 c2, float yaw1, float yaw2, int ignore_rot)
{
    WDoor *d1, *d2;
    int inside = 0;
    if (d1i < 0 || d2i < 0) return;
    d1 = &G.w->doors[d1i];
    d2 = &G.w->doors[d2i];
    d1->is_elevator = d2->is_elevator = 1;
    if (d1->open && !d2->open && d1->openstate >= 179.9f) {
        E->state = -1;
        d1->locked = 0;
        if (G.door_hit == d2i) world_door_set(G.w, d1i, 0, 1);    /* called from 2 */
    } else if (d2->open && !d1->open && d2->openstate >= 179.9f) {
        E->state = 1;
        d2->locked = 0;
        if (G.door_hit == d1i) world_door_set(G.w, d2i, 0, 1);
    } else if (fabsf(d1->openstate - d2->openstate) < 0.2f)
        d1->is_elevator = d2->is_elevator = 2;
    d1->locked = d2->locked = 1;
    if (d1->open) {
        d1->is_elevator = 3;
        if (in_car(G.pl.pos, c1)) { d1->locked = 0; d1->is_elevator = 1; }
    }
    if (d2->open) {
        d2->is_elevator = 3;
        if (in_car(G.pl.pos, c2)) { d2->locked = 0; d2->is_elevator = 1; }
    }
    if (d1->open || d2->open || d1->openstate > 0.01f || d2->openstate > 0.01f) return;
    {
        const int to2 = E->state < 0;
        const vec3 from = to2 ? c1 : c2;
        E->state += to2 ? -G.fps_factor : G.fps_factor;
        if (in_car(G.pl.pos, from)) {
            inside = 1;
            if (!ch_playing(E->ch)) E->ch = snd_play(snd_get("General/Elevator/Moving"), 1.0f, 0, 0);
            G.pl.camera_shake = sinf(fabsf(E->state) / 3.0f * DEG2RAD) * 0.3f;
            world_pin_room(G.w, world_room_at(G.w, to2 ? c2 : c1), 1);
        }
        if (fabsf(E->state) > 500.0f) {
            d1->locked = to2;
            d2->locked = !to2;
            E->state = 0;
            if (to2) elev_arrive(d1i, d2i, c1, c2, yaw2 - yaw1, ignore_rot, inside);
            else elev_arrive(d2i, d1i, c2, c1, yaw1 - yaw2, ignore_rot, inside);
            world_pin_room(G.w, world_room_at(G.w, c1), 0);
            world_pin_room(G.w, world_room_at(G.w, c2), 0);
        }
    }
}

/* ---- elevators inside rooms (UpdateElevators): room3storage and room049 go down to their lower levels,
 * room2nuke up to the warhead controls ---- */

typedef struct { const char *room; float a[3], b[3]; } LiftDef;
static const LiftDef k_lifts[] = {
    { "room3storage", { 0, 240, 752 }, { 5840, -5392, 1360 } },
    { "room3storage", { 608, 240, -624 }, { -456, -5392, -1136 } },
    { "room049", { 640, 240, 656 }, { 3211, -3280, 1824 } },
    { "room049", { -672, 240, -93 }, { -2766, -3280, -1277 } },
    { "room2nuke", { 1496, 240, 0 }, { 984, 1744, 0 } },
};
#define MAX_RLIFTS 24
static struct { int room, def, no_up, d1, d2; Elev E; } g_rlift[MAX_RLIFTS];
static int g_nrlift;

static void rlifts_create(void)
{
    int ri, k;
    g_nrlift = 0;
    memset(g_rlift, 0, sizeof(g_rlift));
    for (ri = 0; ri < G.w->nrooms; ri++)
        for (k = 0; k < (int)(sizeof(k_lifts) / sizeof(k_lifts[0])); k++)
            if (!strcmp(world_room_name(G.w, ri), k_lifts[k].room) && g_nrlift < MAX_RLIFTS) {
                const LiftDef *d = &k_lifts[k];
                g_rlift[g_nrlift].room = ri;
                g_rlift[g_nrlift].def = k;
                g_rlift[g_nrlift].d1 = car_door(world_room_point(G.w, ri, d->a[0] * RS, d->a[1] * RS, d->a[2] * RS));
                g_rlift[g_nrlift].d2 = car_door(world_room_point(G.w, ri, d->b[0] * RS, d->b[1] * RS, d->b[2] * RS));
                g_nrlift++;
            }
    plat_log("events: %d elevators in rooms", g_nrlift);
}

static void rlifts_update(void)
{
    int i;
    for (i = 0; i < g_nrlift; i++) {
        const LiftDef *d = &k_lifts[g_rlift[i].def];
        int r = g_rlift[i].room;
        vec3 a = world_room_point(G.w, r, d->a[0] * RS, d->a[1] * RS, d->a[2] * RS), b = world_room_point(G.w, r, d->b[0] * RS, d->b[1] * RS, d->b[2] * RS);
        if (g_rlift[i].d1 < 0 || g_rlift[i].d2 < 0) continue;
        /* (the lower cars lie outside the room's box: also run it while the player is at either car) */
        if (G.pl.room != r && !(v3dist(G.pl.pos, a) < 4.0f) && !(v3dist(G.pl.pos, b) < 4.0f)) continue;
#ifndef __vita__
        if (getenv("SCP_DEBUG_LIFT") && G.frame % 20 == 0)
            plat_log("lift %d: player %.2f %.2f %.2f doors %d (%d %.0f) %d (%d %.0f) state %.0f", i, G.pl.pos.x, G.pl.pos.y, G.pl.pos.z, g_rlift[i].d1,
                     G.w->doors[g_rlift[i].d1].open, G.w->doors[g_rlift[i].d1].openstate, g_rlift[i].d2, G.w->doors[g_rlift[i].d2].open,
                     G.w->doors[g_rlift[i].d2].openstate, g_rlift[i].E.state);
#endif
        if (g_rlift[i].no_up && G.pl.pos.y < G.w->rooms[r].off.y - 2848.0f * RS) {
            /* (room049's lower level without power: its doors are plain locked doors) */
            G.w->doors[g_rlift[i].d2].locked = 1;
            G.w->doors[g_rlift[i].d2].is_elevator = 0;
            continue;
        }
        elev_update(&g_rlift[i].E, g_rlift[i].d1, g_rlift[i].d2, a, b, 0, 0, 1);
    }
}

static void rlift_lock_up(int room, int def_first, int lock)
{
    int i;
    for (i = 0; i < g_nrlift; i++)
        if (g_rlift[i].room == room && g_rlift[i].def >= def_first && g_rlift[i].def < def_first + 2) g_rlift[i].no_up = lock;
}

/* ---- room3storage: three SCP-939 instances in the storage area below (patrols between Objects[4..16]). Down
 * there (below -4600 RU): they are put back on their rounds (state 0 -> 1), otherwise dormant (66); the two
 * levers open the far door (RoomDoors[4]) and lock once it is open; the trigger boxes "939-1_fix" / "939-3_fix"
 * keep instances 1 / 3 from noticing the player (n->idle: IgnorePlayer); falling in the shaft kills.
 * state2 / state3: the levers ---- */

static void ev_storage(Event *e)
{
    static const TrigBox k_tb[4] = {
        { "939-3_fix", { 1488, -5648, 1120 }, { 3496, -5360, 3120 } },
        { "939-3_fix", { 1408, -5648, 3072 }, { 2112, -5360, 4088 } },
        { "939-3_fix", { 1728, -5648, 128 }, { 2432, -5360, 1144 } },
        { "939-1_fix", { 808, -5648, 652 }, { 1396, -5360, 3136 } },
    };
    static const int start[3] = { 4, 9, 13 }, last[3] = { 7, 12, 16 };
    vec3 o = G.w->rooms[e->room].off;
    float y = G.pl.pos.y - o.y;
    int k, below = G.pl.room == e->room && y < -4600.0f * RS;
    if (!below) {
        if (G.pl.room == e->room) e->state = 0;
        for (k = 0; k < 3; k++)
            if (e->npc[k] >= 0 && g_npcs[e->npc[k]].alive) g_npcs[e->npc[k]].state = 66;
        return;
    }
    achv_give(ACHV_939);
    G.fall_pick_off = 1;                  /* (PlayerFallingPickDistance 0 down there: the pit) */
    g_music_want = "Room3Storage";
    if (e->state == 0) {
        for (k = 0; k < 3; k++) {
            Npc *n;
            vec3 at = v3add(npc939_point(e->room, start[k]), v3(0, 0.2f, 0));
            if (e->npc[k] < 0 || !g_npcs[e->npc[k]].alive) {
                e->npc[k] = npc_create(NPC_939, at, 0);
                if (e->npc[k] < 0) continue;
                g_npcs[e->npc[k]].event = (int)(e - g_events);
            }
            n = &g_npcs[e->npc[k]];
            npc_teleport(n, at);
            n->state = 2;
            n->state2 = (float)(start[k] + 1);
            n->timer2 = (float)last[k];      /* (PrevState) */
        }
        e->state = 1;
    }
    {
        int d4 = world_door_near(G.w, rp(e, 56, -5632, 6344), 0.6f);
        if (d4 >= 0 && !G.w->doors[d4].open) {
            int pulled = 0;
            if (lever(e, 3101, -5461, 6568, &e->state2, "door")) pulled |= e->state2 > 0;
            if (lever(e, 1209, -5461, 3164, &e->state3, "door")) pulled |= e->state3 > 0;
            if (pulled) {
                world_door_set(G.w, d4, 1, 0);
                ch_stop(e->ch[1]);
                e->ch[1] = snd_play3d(snd_get("Door/Door2Open1_dist"), G.w->doors[d4].pos, 400.0f, 1.0f, 0);
            }
        }
    }
    {
        const char *t = room_trigger(e->room, k_tb, 4);
        if (e->npc[0] >= 0) g_npcs[e->npc[0]].idle = !strcmp(t, "939-1_fix");
        if (e->npc[2] >= 0) g_npcs[e->npc[2]].idle = !strcmp(t, "939-3_fix");
    }
    if (y < -6400.0f * RS && G.pl.kill_timer >= 0 && G.pl.fall_timer >= 0) {
        snd_play(snd_get("Room/PocketDimension/Impact"), 1.0f, 0, 0);
        player_kill("");
    }
}

static void draw_storage(void)
{
    int i = event_find("room3storage");
    Event *e;
    if (i < 0) return;
    e = &g_events[i];
    if (G.pl.room != e->room || G.pl.pos.y - G.w->rooms[e->room].off.y > -4600.0f * RS) return;
    draw_lever(e, 3101, -5461, 6568, e->state2);
    draw_lever(e, 1209, -5461, 3164, e->state3);
}

/* ---- room049: the lower level is dark until the generator and the power feed are switched on; the
 * zombies wake, and SCP-049 comes down in the elevator the player waits at ---- */


/* room049's ending (EventState < 0): caught by SCP-049 down here, the player falls, wakes up as SCP-049-2 in the
 * tunnel and Nine-Tailed Fox shoot him */
static void room049_zombie_end(Event *e)
{
    Player *p = &G.pl;
    vec3 o = G.w->rooms[e->room].off;
    int k;
    if (e->state > -70.0f * 4.0f) {
        p->infect = 0;
        g_fall_049 = 1;
        if (p->fall_timer >= 0)
            p->fall_timer = minf(-1.0f, p->fall_timer);
        else if (p->fall_timer < -230.0f) {
            p->fall_timer = -231.0f;
            p->blink_timer = -10.0f;
            e->state -= G.fps_factor;
            if (e->state <= -70.0f * 4.0f) {
                vec3 o5 = rp(e, 64, -3440, -1000), m;
                Npc *n;
                g_fall_049 = 0;
                p->fall_timer = 0;
                p->drop_speed = 0;
                p->pitch = 0;
                p->roll = 0;
                p->crouch = 0;
                p->crouch_state = 0;
                player_teleport(v3(o.x, o5.y + 0.2f + 0.3f, o.z));
                if (e->npc[0] >= 0 && g_npcs[e->npc[0]].alive) {
                    vec3 o0 = rp(e, 640, 240, 656);
                    npc_teleport(&g_npcs[e->npc[0]], v3(o0.x, o0.y + 0.3f, o0.z));
                    g_npcs[e->npc[0]].state = 2;
                }
                for (k = 0; k < g_nnpcs; k++)
                    if (g_npcs[k].alive && g_npcs[k].type == NPC_0492) {
                        npc_teleport(&g_npcs[k], rp(e, 528, -3440 + 77, 96));
                        g_npcs[k].state = 4;
                        g_npcs[k].idle = 0;
                    }
                /* three of them at Objects[5], side by side, facing the player */
                m = v3(o5.x, o5.y + 0.2f + 0.3f, o5.z);
                for (k = 0; k < 3; k++) {
                    float side = k == 0 ? 0.0f : (k == 1 ? 0.5f : -0.65f), yaw = point_yaw(m, G.pl.pos);
                    vec3 r = yaw_dir(yaw - 90.0f), at = v3add(m, v3(r.x * side, 0, r.z * side));
                    int i = npc_create(NPC_MTF, at, yaw);
                    if (i < 0) continue;
                    n = &g_npcs[i];
                    n->state = 6;
                    n->reload = 6.0f * 70.0f + (k ? Rnd(15, 30) : 0.0f);
                    n->yaw = n->angle = point_yaw(at, G.pl.pos);
                    if (k == 0) e->npc[3] = i;
                }
                if (e->npc[3] >= 0) {
                    n = &g_npcs[e->npc[3]];
                    n->pos = v3add(n->pos, v3scale(yaw_dir(n->yaw), 0.1f));
                }
                snd_play(snd_get("Character/MTF/049/Player0492_1"), 1.0f, 0, 0);
                G.is_zombie = 1;
            }
        }
    } else {
        Npc *m = e->npc[3] >= 0 && g_npcs[e->npc[3]].alive ? &g_npcs[e->npc[3]] : NULL;
        p->blur_timer = 800.0f;
        p->force_move = 0.5f;
        p->force_angle = 0;
        p->injuries = maxf(2.0f, p->injuries);
        p->bloodloss = 0;
        p->infect = 0;
        if (m) {
            vec3 eye = v3add(p->pos, v3(0, player_eye_height(), 0)), t = v3add(m->pos, v3(0, 0.2f, 0));
            float dxz = sqrtf((t.x - eye.x) * (t.x - eye.x) + (t.z - eye.z) * (t.z - eye.z));
            p->yaw = point_yaw(p->pos, m->pos);
            p->pitch = -atan2f(t.y - eye.y, maxf(dxz, 0.01f)) * RAD2DEG;
        }
        if (p->kill_timer < 0) {
            snd_play(snd_get("Character/MTF/049/Player0492_2"), 1.0f, 0, 0);
            e->state = -10000.0f;
            e->active = 0;
        } else if (!ch_playing(e->ch[0]))
            e->ch[0] = snd_play(snd_get("SCP/049/0492Breath"), 1.0f, 0, 0);
    }
}

/* ---- room049: the lower level is dark until the generator and the power feed are switched on; the
 * zombies wake, and SCP-049 comes down in the elevator the player waits at (state: 0, 1..70 the power coming
 * on, 70*180.. the zombies' timer; < 0 the player was caught; state2: power feed lever; state3: generator;
 * npc0: SCP-049, npc1/2: SCP-049-2, npc3: the MTF the player faces at the end) ---- */

static void ev_room049(Event *e)
{
    vec3 o = G.w->rooms[e->room].off;
    float y;
    int k;
    if (e->state < 0) { if (e->state > -9999.0f) room049_zombie_end(e); return; }
    if (G.pl.room != e->room) { if (e->state == 0) rlift_lock_up(e->room, 2, 1); return; }
    y = G.pl.pos.y - o.y;
    if (y > -2848.0f * RS) return;
    g_music_want = e->state3 > 0 && e->state >= 70.0f ? "Room049" : "SaveMeFrom";
    if (e->state == 0) {
        vec3 p11 = rp(e, 2642, -3516, 1822), p12 = rp(e, -2666, -3516, -1792);
        snd_play(snd_get("Room/Blackout"), 1.0f, 0, 0);
        /* the map of the sector, at the nearer of its two places */
        {
            int it = item_create("Research Sector-02 Scheme", "paper", v3dist(p11, G.pl.pos) < v3dist(p12, G.pl.pos) ? p11 : p12);
            (void)it;
        }
        e->npc[1] = npc_create(NPC_0492, rp(e, 528, -3440 + 40, 96), 0);
        e->npc[2] = npc_create(NPC_0492, rp(e, 64, -3440 + 40, -1000), 0);
        for (k = 1; k <= 2; k++)
            if (e->npc[k] >= 0) {
                Npc *z = &g_npcs[e->npc[k]];
                z->yaw = wrap_angle(point_yaw(z->pos, o) + (k == 1 ? 190.0f : 20.0f));
                z->state = 0;
                z->idle = 1;                      /* asleep until the power comes back */
            }
        /* SCP-049 (the one from room2sl if it is out): away, up the elevator shaft, until it comes down */
        e->npc[0] = -1;
        for (k = 0; k < g_nnpcs; k++)
            if (g_npcs[k].alive && g_npcs[k].type == NPC_049) { e->npc[0] = k; break; }
        if (e->npc[0] < 0) e->npc[0] = npc_create(NPC_049, rp(e, 528, -3440 + 768, 96), 0);
        if (e->npc[0] >= 0) {
            Npc *n = &g_npcs[e->npc[0]];
            npc_teleport(n, rp(e, 528, -3440 + 768, 96));
            n->state = 2;
            n->idle = 1;
            n->idle_timer = 1.0f;
            n->hidden = 1;
        }
        e->npc[3] = -1;
        e->state = 1;
        e->state2 = 0;                            /* power feed */
        e->state3 = 0;                            /* generator */
    }
    lever(e, 852, -3374, -854, &e->state2, "power feed");
    if (lever(e, -834, -3400, 1093, &e->state3, "generator"))
        snd_play(snd_get(e->state3 > 0 ? "General/Tesla/PowerUp" : "General/LightSwitch"), 1.0f, 0, 0);
    if (e->state >= 70.0f) {
        int di;
        if (e->state3 > 0) {
            e->state = maxf(e->state, 70.0f * 180.0f);
            e->ch[1] = loop3d(e->ch[1], "Ambient/Room ambience/fuelpump", rp(e, -832, -3484, 1572), 6.0f, 1.0f);
        }
        G.secondary_light = curve_value(e->state3 > 0 ? 1.0f : 0.0f, G.secondary_light, 10.0f);
        /* the doors down here open with the generator */
        for (di = 0; di < G.w->ndoors; di++) {
            WDoor *d = &G.w->doors[di];
            if (d->room == e->room && d->pos.y < o.y - 3400.0f * RS && !d->is_elevator && d->keycard == 0 && !d->code[0])
                d->locked = e->state3 > 0 ? 0 : 1;
        }
    } else
        e->state = minf(e->state + G.fps_factor, 70.0f);
    rlift_lock_up(e->room, 2, !(e->state2 > 0 && e->state3 > 0));
    if (e->state2 > 0 && e->state3 > 0 && e->npc[0] >= 0 && g_npcs[e->npc[0]].alive && g_npcs[e->npc[0]].idle) {
        /* SCP-049 comes down in the elevator the player is waiting at */
        static const float car[2][3] = { { 3211, -3280, 1824 }, { -2766, -3280, -1277 } };
        for (k = 0; k < 2; k++) {
            vec3 c = rp(e, car[k][0], car[k][1], car[k][2]);
            if (v3dist(G.pl.pos, c) < 3.0f) {
                Npc *n = &g_npcs[e->npc[0]];
                int di = world_door_near(G.w, c, 2.0f);
                npc_teleport(n, c);
                n->idle = 0;
                n->idle_timer = 0;
                n->hidden = 0;
                n->gravity = 1;
                n->event = -1;
                n->state = 2;
                n->prev_state = 2;
                snd_play3d(snd_get("General/Elevator/Beep"), c, 4.0f, 1.0f, 0);
                ch_stop(n->ch[1]);
                n->ch[1] = snd_play3d(snd_get("SCP/049/DetectedInChamber"), c, 10.0f, 1.0f, 0);
                if (di >= 0) { G.w->doors[di].locked = 0; world_door_set(G.w, di, 1, 1); }
                npc049_find_path(n, G.pl.pos);
                break;
            }
        }
    }
    if (e->state >= 70.0f * 190.0f && e->state < 70.0f * 241.0f) {
        for (k = 1; k <= 2; k++)
            if (e->npc[k] >= 0 && g_npcs[e->npc[k]].alive && g_npcs[e->npc[k]].state == 0) {
                g_npcs[e->npc[k]].idle = 0;
                g_npcs[e->npc[k]].state = 1;
                g_npcs[e->npc[k]].frame = 155;
            }
        e->state = 70.0f * 241.0f;
    } else if (e->state >= 70.0f * 180.0f && e->state < 70.0f * 190.0f)
        e->state = 70.0f * 190.0f;
}

static void draw_room049(void)
{
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        if (strcmp(e->name, "room049") || G.pl.room != e->room || G.pl.pos.y > G.w->rooms[e->room].off.y - 2000.0f * RS) continue;
        draw_lever_yaw(e, 852, -3374, -854, e->state2 > 0 ? 0.0f : 1.0f, 270.0f);   /* (on at the start: it has to be pulled down) */
        draw_lever_yaw(e, -834, -3400, 1093, e->state3, 180.0f);
    }
}

/* ---- room2nuke: the alpha warheads' remote detonation lever (on at the start: Gate B ends in the blast) ---- */

static void ev_room2nuke(Event *e)
{
    if (e->timer == 0) { e->state = 1; e->state2 = 1; e->timer = 1; }
    if (e->state3 == 0) {
        /* a dead Class D up at the controls (Objects[6]) */
        int k = npc_create(NPC_CLASSD, v3add(rp(e, 1110, 0, -208), v3(0, 0.5f, 0)), world_room_yaw(G.w, e->room) + 90.0f);
        if (k >= 0) {
            Npc *n = &g_npcs[k];
            vec3 at = rp(e, 1110, 36, -208);
            n->pos = v3(at.x, G.w->rooms[e->room].off.y + 0.5f, at.z);
            n->state = 3;
            n->frame = 40;
            n->is_dead = 1;
            npc_set_texture(n, "body2");
        }
        e->state3 = 1;
    }
    if (G.pl.room != e->room) return;
    lever(e, -975, 1712, -502, &e->state, "remote detonation");
    lever(e, -975, 1712, -370, &e->state2, "warheads");
}

static void draw_room2nuke(void)
{
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        if (strcmp(e->name, "room2nuke") || G.w->rooms[e->room].dist > 4.0f) continue;
        draw_lever_yaw(e, -975, 1712, -502, e->state, 90.0f);
        draw_lever_yaw(e, -975, 1712, -370, e->state2, 90.0f);
    }
}

int events_nuke_on(void)
{
    int i = event_find("room2nuke");
    return i >= 0 ? g_events[i].state > 0 : 1;
}


/* ---- the smaller scares (UpdateEvents): SCP-173 and SCP-106 turning up, SCP-096 moving on ---- */

/* r\dist: the larger of the x and z distances from the room's centre */
static float room_cdist(int ri)
{
    vec3 o = G.w->rooms[ri].off;
    return maxf(fabsf(o.x - G.pl.pos.x), fabsf(o.z - G.pl.pos.z));
}

static int npc_in_view(const Npc *n) { return gfx_sphere_visible(v3add(n->pos, v3(0, 0.3f, 0)), 0.4f); }

/* tunnel106: SCP-106 hangs from the tunnel's ceiling, then drops into the floor and comes up after the player */
static void ev_tunnel106(Event *e)
{
    Npc *n = g_n106 >= 0 ? &g_npcs[g_n106] : NULL;
    vec3 o = G.w->rooms[e->room].off;
    float d = room_cdist(e->room);
    if (!n) return;
    if (e->state == 0) {
        if (d < 5.0f && d > 0.0f) {
            if (n->state >= 0) e->state = 1;
            else if (n->state <= -10.0f && n->dist > 5.0f && !npc_in_view(n)) { e->state = 1; e->state2 = 1; }
        } else if (G.contained_106)
            e->active = 0;
    } else if (e->state == 1) {
        if (d < 3.0f || Rand(1, 7000) == 1) {
            Decal *dc;
            e->state = 2;
            dc = decal_create(0, v3(o.x, o.y + 445.0f * RS, o.z), -90, (float)Rand(0, 360), 0, Rnd(0.5f, 0.7f), Rnd(0.7f, 0.85f));
            dc->id = 1;
            snd_play(horror_snd(10), 1.0f, 0, 0);
        } else if (d > 8.0f) {
            n->idle = 0;
            if (Rand(1, 5) != 1) n->state = -10000.0f;
            e->active = 0;
        }
    } else {
        if (e->state2 == 1) g_music_want = "106";
        e->state += G.fps_factor;
        if (e->state <= 180.0f) {
            n->pos = v3(o.x, G.pl.pos.y + 1.0f - minf(sinf(e->state * DEG2RAD) * 1.5f, 1.1f), o.z);
            n->yaw = point_yaw(n->pos, G.pl.pos);
            npc_animate(n, 55, 104, 0.1f, 1);
            n->idle = 1;
            n->hidden = 0;
            n->state = 1;
            n->drop_speed = 0;
        } else if (e->state < 300.0f) {
            Decal *dc;
            n->idle = 0;
            n->state = -10.0f;
            n->idle_timer = 1;
            n->pos = v3(o.x, o.y - 3.0f, o.z);
            dc = decal_create(0, v3(o.x, o.y + 0.01f, o.z), 90, (float)Rand(0, 360), 0, 0.05f, 0.8f);
            dc->size_change = 0.01f;
            e->state = 300.0f;
        } else if (e->state < 800.0f) {
            if (n->pos.y >= G.pl.pos.y - 0.05f) e->active = 0;
        } else
            e->active = 0;
    }
}

/* lockroom173: SCP-173 waits in the corner of the next lockroom */
static void ev_lockroom173(Event *e)
{
    Npc *n = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    float d = room_cdist(e->room);
    if (!n || !(d < 6.0f && d > 0.0f)) return;
    if (n->idle > 1) { e->active = 0; return; }
    if (!npc_in_view(n) || n->dist > 15.0f) {
        vec3 o = G.w->rooms[e->room].off;
        float a = (225.0f - 90.0f + world_room_yaw(G.w, e->room)) * DEG2RAD;
        npc_teleport(n, v3(o.x + cosf(a) * 2.0f, o.y + 0.6f, o.z + sinf(a) * 2.0f));
        e->active = 0;
    }
}

/* room2doors173: SCP-173 behind the second door */
static void ev_room2doors173(Event *e)
{
    Npc *n = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    if (!n || G.pl.room != e->room || e->state != 0 || n->idle != 0) return;
    if (!npc_in_view(n)) {
        vec3 p = rp(e, -832, 0, 0);
        npc_teleport(n, v3(p.x, G.w->rooms[e->room].off.y + 0.5f, p.z));
        e->state = 1;
        e->active = 0;
    }
}

/* lockroom096: SCP-096 sits in the first lockroom2 */
static void ev_lockroom096(Event *e)
{
    int i;
    if (G.pl.room != e->room) return;
    for (i = 0; i < g_nnpcs; i++)
        if (g_npcs[i].alive && g_npcs[i].type == NPC_096) { e->active = 0; return; }
    {
        vec3 o = G.w->rooms[e->room].off;
        npc_create(NPC_096, v3(o.x, o.y + 0.3f, o.z), wrap_angle(world_room_yaw(G.w, e->room) + 45.0f));
    }
    e->active = 0;
}

/* room2trick: walking through the middle of the corridor turns the player around */
static void ev_room2trick(Event *e)
{
    vec3 o = G.w->rooms[e->room].off;
    float d;
    if (G.pl.room != e->room) return;
    d = v3dist(o, G.pl.pos);
    if (d >= 2.0f) return;
    if ((g_n173 >= 0 && g_npcs[g_n173].dist < 6.0f) || (g_n106 >= 0 && !g_npcs[g_n106].hidden && g_npcs[g_n106].dist < 6.0f)) { e->active = 0; return; }
    {
        vec3 f = yaw_dir(point_yaw(G.pl.pos, o));
        float dd = v3dist_xz(G.pl.pos, o) * 2.0f;
        G.pl.blink_timer = -10.0f;
        snd_play(horror_snd(11), 1.0f, 0, 0);
        player_teleport(v3(G.pl.pos.x + f.x * dd, G.pl.pos.y + 0.05f, G.pl.pos.z + f.z * dd));
        G.pl.yaw = wrap_angle(G.pl.yaw + 180.0f);
    }
    e->active = 0;
}

/* 106victim: corrosion spreads on the ceiling, then a body falls through it */
static void ev_106victim(Event *e)
{
    vec3 o = G.w->rooms[e->room].off;
    Npc *v;
    if (G.contained_106) return;
    if (G.pl.room == e->room && e->state == 0) {
        Decal *dc = decal_create(0, v3(o.x, o.y + 799.0f * RS, o.z), -90, (float)Rand(0, 360), 0, 0.05f, 0.8f);
        dc->size_change = 0.0015f;
        snd_play3d(snd_get("SCP/106/Decay3"), dc->pos, 15.0f, 1.0f, 0);
        e->state = 1;
    }
    if (e->state <= 0) return;
    if (e->npc[0] < 0) e->state += G.fps_factor;
    if (e->state <= 200.0f) return;
    if (e->npc[0] < 0) {
        e->npc[0] = npc_create(NPC_CLASSD, v3(o.x, o.y + 900.0f * RS, o.z), Rnd(0, 360));
        if (e->npc[0] < 0) { e->active = 0; return; }
        g_npcs[e->npc[0]].event = (int)(e - g_events);
        g_npcs[e->npc[0]].frame = 1;
        g_npcs[e->npc[0]].is_dead = 1;
        snd_play(horror_snd(0), 1.0f, 0, 0);
        snd_play3d(snd_get("SCP/106/Decay2"), g_npcs[e->npc[0]].pos, 15.0f, 1.0f, 0);
    }
    v = &g_npcs[e->npc[0]];
    if (v->pos.y - o.y > 0.35f) {
        npc_animate(v, 1, 10, 0.12f, 0);
        if (v->dist < 0.8f) {
            /* out of the way */
            vec3 d = v3sub(G.pl.pos, v->pos);
            float l = sqrtf(d.x * d.x + d.z * d.z);
            if (l > 0.01f) { G.pl.pos.x = v->pos.x + d.x / l * 0.8f; G.pl.pos.z = v->pos.z + d.z / l * 0.8f; }
        }
    } else {
        e->state += G.fps_factor;
        npc_animate(v, 11, 19, 0.25f, 0);
        if (e->timer == 0) {
            Decal *dc;
            snd_play3d(snd_get("General/BodyFall"), v->pos, 10.0f, 1.0f, 0);
            dc = decal_create(0, v3(o.x, o.y + 0.001f, o.z), 90, (float)Rand(0, 360), 0, 0.4f, 0.8f);
            (void)dc;
            e->timer = 1;
        }
        if (e->state > 400.0f) e->active = 0;
    }
}

/* 106sinkhole: a pit of corrosion in the floor that drags the player into the pocket dimension */
static void ev_106sinkhole(Event *e)
{
    vec3 o = G.w->rooms[e->room].off;
    if (e->state == 0) {
        Decal *dc = decal_create(0, v3(o.x + Rnd(-0.5f, 0.5f), o.y + 0.01f, o.z + Rnd(-0.5f, 0.5f)), 90, (float)Rand(0, 360), 0, 2.5f, 1.0f);
        dc->id = 1;
        e->state = 1;
        return;
    }
    if (G.pl.room != e->room) { e->state2 = 0; return; }
    {
        float d = v3dist_xz(G.pl.pos, o);
        e->ch[0] = loop3d(e->ch[0], "Room/Sinkhole", o, 4.5f, 1.5f);
        if (d < 2.0f) {
            G.pl.curr_step_sfx = 1;
            G.pl.curr_speed = curve_value(0.0f, G.pl.curr_speed, maxf(d * 50.0f, 1.0f));
            G.pl.crouch_state = maxf(G.pl.crouch_state, (2.0f - d) / 2.0f);
            if (d < 0.5f) {
                if (e->state2 == 0) snd_play(snd_get("Room/SinkholeFall"), 1.0f, 0, 0);
                G.pl.pos.x = curve_value(o.x, G.pl.pos.x, 10.0f);
                G.pl.pos.y = curve_value(o.y - e->state2, G.pl.pos.y, 25.0f);
                G.pl.pos.z = curve_value(o.z, G.pl.pos.z, 10.0f);
                G.pl.drop_speed = 0;
                e->state2 = minf(e->state2 + G.fps_factor / 200.0f, 2.0f);
                g_light_blink = minf(e->state2 * 5.0f, 10.0f);
                G.pl.blur_timer = e->state2 * 500.0f;
                if (e->state2 >= 2.0f) { e->state2 = 0; pocket_enter(); }
            }
        } else if (G.pl.curr_step_sfx == 1 && G.pl.room == e->room)
            G.pl.curr_step_sfx = 0;
    }
}

/* 096spawn: SCP-096, up and wandering (5) after room2servers, is put in a tunnel or a pit ahead of the player
 * (facing away), when it is far and the room nearer the player than it */
static void ev_096spawn(Event *e)
{
    Npc *n = NULL;
    int i;
    for (i = 0; i < g_nnpcs; i++)
        if (g_npcs[i].alive && g_npcs[i].type == NPC_096) { n = &g_npcs[i]; break; }
    if (room_cdist(e->room) < 15.0f) {
        if (e->state != 2) {
            int sv = event_find("room2servers");
            if (n) {
                /* (too close, not wandering (5), room2servers still going, the room farther from it than the player) */
                if (n->dist < 40.0f || n->state != 5) e->state = 2;
                if (sv >= 0 && g_events[sv].state > 0 && ev_npc(&g_events[sv], 0)) e->state = 2;
                if (v3dist(n->pos, G.w->rooms[e->room].off) > n->dist) e->state = 2;
            }
            if (sv < 0 || g_events[sv].state == 0) e->state = 2;
            if (G.pl.room == e->room) e->state = 2;
            {
                int cp = world_find_room(G.w, "checkpoint1");
                if (cp >= 0 && room_cdist(cp) < 10.0f) e->state = 2;
            }
        }
        if (e->state == 0) {
            const char *nm = world_room_name(G.w, e->room);
            float x = Rnd(-100, 100), z = Rnd(-100, 100);
            vec3 p;
            if (!strcmp(nm, "room4pit") || !strcmp(nm, "room3pit") || !strcmp(nm, "room3z2") || !strcmp(nm, "room4tunnels") || !strcmp(nm, "room3tunnel")) {
                int place = (!strcmp(nm, "room4pit") || !strcmp(nm, "room4tunnels")) ? Rand(0, 3) : Rand(0, 2);
                static const float sp[4][2] = { { -608, 0 }, { 0, -608 }, { 608, 0 }, { 0, 608 } };
                x = sp[place][0];
                z = sp[place][1];
            }
            p = rp(e, x, 0, z);
            p.y = G.w->rooms[e->room].off.y + 0.5f;
            if (!n) {
                int k = npc_create(NPC_096, p, 0);
                n = k >= 0 ? &g_npcs[k] : NULL;
            } else
                npc_teleport(n, p);
            if (n) {
                n->yaw = wrap_angle(point_yaw(n->pos, G.pl.pos) + 180.0f);
                n->state = 5;
                plat_log("096spawn: SCP-096 in %s", nm);
            }
            e->state = 1;
        } else if (e->state == 1 && n) {
            n->yaw = wrap_angle(point_yaw(n->pos, G.pl.pos) + 180.0f);
            if (n->dist < 15.0f * 0.5f && world_visible(G.w, v3add(n->pos, v3(0, 0.4f, 0)), G.pl.pos)) {
                n->yaw = wrap_angle(point_yaw(n->pos, G.pl.pos) + Rnd(170, 190));
                e->state = 2;
            }
        } else if (e->state == 3)
            e->state = 2;
    } else if (e->state == 2) {
        float ag = G.set.difficulty >= 2 ? 1.0f : 0.0f;
        e->state = Rand(-1, 1 + (int)(2 * ag)) > 0 ? 0 : 3;
    }
}


/* 682roar: somewhere deep in the facility SCP-682 roars, minutes after the player passed this room */
static void ev_682roar(Event *e)
{
    const char *pr;
    if (e->state == 0) {
        if (G.pl.room == e->room) e->state = 70.0f * (float)Rand(300, 1000);
        return;
    }
    pr = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    if (!strcmp(pr, "pocketdimension") || !strcmp(pr, "room860") || G.w->map->rooms[G.pl.room].offgrid) return;
    {
        float before = e->state;
        e->state -= G.fps_factor;
        if (e->state < 17.0f * 70.0f) {
            if (before >= 17.0f * 70.0f) snd_play(snd_get("SCP/682/Roar"), 1.0f, 0, 0);
            if (e->state > 17.0f * 70.0f - 3.0f * 70.0f) G.pl.camera_shake = maxf(G.pl.camera_shake, 0.5f);
            if (e->state < 17.0f * 70.0f - 7.5f * 70.0f && e->state > 17.0f * 70.0f - 11.0f * 70.0f) G.pl.camera_shake = maxf(G.pl.camera_shake, 2.0f);
            if (e->state < 70.0f) e->active = 0;
        }
    }
}

/* room3door: the door behind the player shuts while they are not looking */
static void ev_room3door(Event *e)
{
    int i;
    if (G.pl.room != e->room || v3dist(G.w->rooms[e->room].off, G.pl.pos) >= 2.5f) return;
    for (i = 0; i < G.w->ndoors; i++) {
        WDoor *d = &G.w->doors[i];
        if (fabsf(d->pos.x - G.pl.pos.x) < 2.0f && fabsf(d->pos.z - G.pl.pos.z) < 2.0f) {
            if (!gfx_sphere_visible(v3add(d->pos, v3(0, 1.0f, 0)), 0.6f) && d->open) {
                d->open = 0;
                d->openstate = 0;
                G.pl.blur_timer = 100;
                G.pl.camera_shake = 3.0f;
            }
            break;
        }
    }
    e->active = 0;
}

/* buttghost: SCP-789-J in the toilets */
static void ev_buttghost(Event *e)
{
    vec3 p = rp(e, 1040, 192, 0);
    if (G.pl.room != e->room || v3dist(G.pl.pos, p) >= 1.8f) return;
    if (e->state == 0) { achv_give(ACHV_789); e->ch[0] = snd_play3d(snd_get("SCP/Joke/789J"), p, 10.0f, 1.0f, 0); e->state = 1; }
    else if (!ch_playing(e->ch[0])) e->active = 0;
}

/* a dead body posed in a room (State 8) */
static int corpse(Event *e, int type, vec3 p, float yaw, float frame)
{
    int k = npc_create(type, p, yaw);
    if (k < 0) return -1;
    g_npcs[k].event = (int)(e - g_events);
    g_npcs[k].frame = frame;
    g_npcs[k].is_dead = 1;
    g_npcs[k].state = 8;
    return k;
}

/* toiletguard: a guard who shot himself in a stall; his last words play on a loop */
static void ev_toiletguard(Event *e)
{
    float d = room_cdist(e->room);
    if (e->state == 0) {
        if (d < 8.0f && d > 0.0f) e->state = 1;
    } else if (e->state == 1) {
        vec3 p = rp(e, 1530, 0, 512);
        p.y = G.w->rooms[e->room].off.y + 0.5f;
        e->npc[0] = corpse(e, NPC_GUARD, p, wrap_angle(point_yaw(p, G.w->rooms[e->room].off) - 20.0f), 287);
        e->state = 2;
    } else if (e->npc[0] >= 0) {
        Npc *n = &g_npcs[e->npc[0]];
        if (d < 15.0f && d >= 4.0f && e->state2 == 0) e->ch[0] = loop3d(e->ch[0], "Character/Guard/SuicideGuard1", n->pos, 15.0f, 1.0f);
        else if (d < 4.0f && G.pl.sound_volume > 1.0f) {
            if (e->state2 == 0) {
                Decal *dc = decal_create(3, rp(e, 1535, 150, 512), 0, world_room_yaw(G.w, e->room) + 270.0f, 0, 0.3f, 1.0f);
                (void)dc;
                ch_stop(e->ch[0]);
                e->ch[1] = snd_play3d(snd_get("Character/Guard/SuicideGuard2"), n->pos, 15.0f, 1.0f, 0);
                e->state2 = 1;
            } else if (!ch_playing(e->ch[1]))
                e->active = 0;
        }
    }
}

/* room2elevator: a guard steps into the elevator; it goes, and he does not come back */
static void ev_room2elevator(Event *e)
{
    float d = room_cdist(e->room);
    vec3 o1 = rp(e, 1024.0f - 0.01f / RS, 120, 0);
    if (e->state == 0) {
        if (d < 8.0f && d > 0.0f) {
            vec3 o = G.w->rooms[e->room].off;
            e->npc[0] = npc_create(NPC_GUARD, v3(o.x, o.y + 0.5f, o.z), 0);
            if (e->npc[0] >= 0) { g_npcs[e->npc[0]].yaw = point_yaw(g_npcs[e->npc[0]].pos, G.pl.pos); g_npcs[e->npc[0]].event = (int)(e - g_events); }
            e->state = 1;
        }
        return;
    }
    if (e->npc[0] < 0) { e->active = 0; return; }
    if (e->state == 1) {
        Npc *n = &g_npcs[e->npc[0]];
        npc_animate(n, 77, 201, 0.2f, 1);
        if (d < 5.0f || Rand(1, 700) == 1) e->state = 2;
    } else if (e->state == 2) {
        Npc *n = &g_npcs[e->npc[0]];
        n->yaw = curve_angle(point_yaw(n->pos, o1), n->yaw, 10.0f);
        npc_move(n, 0.015f);
        npc_animate(n, 236, 260, 0.015f * 20.0f, 1);
        if (v3dist(n->pos, o1) < 2.0f) {
            int di = world_door_near(G.w, rp(e, 448, 0, 0), 1.5f);
            if (di >= 0) { world_door_set(G.w, di, 0, 1); G.w->doors[di].locked = 1; }
            snd_play(snd_get("Room/Room2ElevatorDeath"), 1.0f, 0, 0);
            e->state = 2.05f;
        }
    } else if (e->state < 13.0f * 70.0f) {
        float before = e->state;
        e->state += G.fps_factor;
        if (e->state > 6.7f * 70.0f && e->state < 7.4f * 70.0f) G.pl.camera_shake = 7.4f - e->state / 70.0f;
        else if (e->state > 8.6f * 70.0f && e->state < 10.6f * 70.0f) G.pl.camera_shake = 10.6f - e->state / 70.0f;
        else if (e->state > 12.6f * 70.0f) {
            if (before <= 12.6f * 70.0f) {
                vec3 o0 = rp(e, 888, 0, 0);
                Decal *dc;
                npc_remove(e->npc[0]);
                decal_create(3, v3(o0.x, G.w->rooms[e->room].off.y + 0.0005f, o0.z), 90, Rnd(0, 360), 0, 1.0f, 1.0f);
                dc = decal_create(17, v3(o0.x, G.w->rooms[e->room].off.y + 0.002f, o0.z), 90, Rnd(0, 360), 0, 0.5f, 1.0f);
                (void)dc;
                decal_create(3, o1, 0, world_room_yaw(G.w, e->room) + 270.0f, 0, 0.9f, 1.0f);
            }
            {
                int di = world_door_near(G.w, rp(e, 448, 0, 0), 1.5f);
                if (di >= 0) G.w->doors[di].locked = 0;
            }
        }
    } else {
        int di = world_door_near(G.w, rp(e, 448, 0, 0), 1.5f);
        if (di >= 0 && G.w->doors[di].open) { G.w->doors[di].locked = 1; e->active = 0; }
    }
}

/* room2elevator2: what is left of a Class D by the elevator */
static void ev_room2elevator2(Event *e)
{
    float d = room_cdist(e->room);
    if (d < 8.0f && d > 0.0f) {
        vec3 p = rp(e, 888, 0, 0);
        decal_create(3, v3(p.x, G.w->rooms[e->room].off.y + 0.0005f, p.z), 90, Rnd(0, 360), 0, 1.0f, 1.0f);
        p.y = G.w->rooms[e->room].off.y + 0.5f;
        corpse(e, NPC_CLASSD, p, wrap_angle(world_room_yaw(G.w, e->room) - 80.0f), 19);
        e->active = 0;
    }
}

/* room3tunnel: a dead guard */
static void ev_room3tunnel(Event *e)
{
    vec3 p = rp(e, -190, 4, 190);
    if (!world_room_ready(G.w, e->room)) return;
    p.y += 0.5f;
    corpse(e, NPC_GUARD, p, wrap_angle(point_yaw(p, G.w->rooms[e->room].off) + Rnd(-20, 20)), 288);
    e->active = 0;
}

/* ---- room2servers: the doors shut behind the player; a guard watches SCP-096 in the server room, it gets up,
 * he shoots, it kills him; after that the doors open again -- and once the player steps off the corridor the
 * room locks until the generator runs: mains off, fuel pump on, generator on.
 * state: the timer (0 not yet, up to 43 s; 50 s: the generator part); state2 the pump, state3 the generator;
 * timer: the levers (1 mains off, 2 pump on, 4 generator on); npc0 the guard, npc1 SCP-096 ---- */
static void ev_room2servers(Event *e)
{
    int d0 = world_door_near(G.w, rp(e, -208, 0, -736), 0.6f), d1 = world_door_near(G.w, rp(e, -208, 0, 736), 0.6f);
    int d2 = world_door_near(G.w, rp(e, -672, 0, -1024), 0.6f);
    Npc *g = e->npc[0] >= 0 && g_npcs[e->npc[0]].alive && g_npcs[e->npc[0]].type == NPC_GUARD ? &g_npcs[e->npc[0]] : NULL;
    Npc *n = NULL;
    float f = G.fps_factor;
    int i, in = G.pl.room == e->room;
    for (i = 0; i < g_nnpcs; i++)
        if (g_npcs[i].alive && g_npcs[i].type == NPC_096) { n = &g_npcs[i]; break; }
    if (e->state == 0) {
        float fy = G.w->rooms[e->room].off.y;
        if (!in) return;
        if (d0 >= 0) { world_door_set(G.w, d0, 0, 1); G.w->doors[d0].locked = 1; }
        if (d1 >= 0) { world_door_set(G.w, d1, 0, 1); G.w->doors[d1].locked = 1; }
        {
            vec3 p = rp(e, -320, 0, 0);
            p.y = fy + 0.5f + 0.1f;
            if (!n) { int k = npc_create(NPC_096, p, 0); n = k >= 0 ? &g_npcs[k] : NULL; }
            else npc_teleport(n, p);
        }
        if (n) {
            n->yaw = world_room_yaw(G.w, e->room) + 270.0f;
            n->state = 6;
            n->state2 = 70.0f * 10.0f;
            ch_stop(n->ch[0]);
        }
        e->ch[0] = snd_play(snd_get("Character/Guard/096ServerRoom1"), 1.0f, 0, 0);
        {
            vec3 p = rp(e, -1328, 0, 528);
            p.y = fy + 0.5f;
            e->npc[0] = npc_create(NPC_GUARD, p, 0);
            if (e->npc[0] >= 0) { g_npcs[e->npc[0]].event = (int)(e - g_events); g_npcs[e->npc[0]].state = 13; }
        }
        achv_give(ACHV_096);
        e->state = 1;
        return;
    }
    if (e->state < 70.0f * 45.0f) {
        if (Rand(1, 200) < 5 && in) {
            g_light_blink = Rnd(1.0f, 2.0f);
            if (Rand(1, 5) == 1) {
                char rel[32];
                snprintf(rel, sizeof(rel), "Room/Intro/Light%d", Rand(1, 3));
                snd_play3d(snd_get(rel), G.w->rooms[e->room].off, 8.0f, Rnd(0.1f, 0.3f), 0);
            }
        }
        e->state = minf(e->state + f, 70.0f * 43.0f);
        if (g && n) {
            float prev = e->state - f;
            n->tgt = (int)(g - g_npcs) + 1;
            /* the guard */
            if (g->state == 13) npc_animate(g, 202, 244, 0.35f, 1);
            else if (g->state == 14) {
                if (!npc_follow(g, g->target, g->speed * 0.7f * (e->state > 70.0f * 20.0f ? 1.8f : 1.0f))) g->state = 13;
                else npc_animate(g, 39, 76, g->speed * 0.7f * 40.0f, 1);
            } else if (g->state == 2) {
                npc_animate(g, 245, 248, 0.35f, 1);
                g->timer -= f;
                if (g->timer <= 0) {
                    snd_play3d(snd_get("General/Gunshot"), g->pos, 20.0f, 1.0f, 0);
                    npc_muzzle_flash(g);
                    g->timer = 7.0f;
                }
            }
            if (e->state < 70.0f * 8.0f) {
                npc_animate(n, 472, 520, 0.25f, 1);
                npc_point_at(g, n->pos, 0);
            } else if (e->state < 70.0f * 10.0f) {
                /* it turns to the door the player is nearer */
                int near0 = d0 >= 0 && d1 >= 0 && v3dist(G.pl.pos, G.w->doors[d0].pos) < v3dist(G.pl.pos, G.w->doors[d1].pos);
                float a = near0 ? 521.0f : 556.0f, b = near0 ? 555.0f : 590.0f;
                npc_animate(n, a, b, 0.25f, 0);
                if (n->frame >= b - 0.5f) {
                    e->state = 70.0f * 10.0f;
                    n->frame = 677;
                    n->state = 1;
                    n->yaw += 180.0f;
                    npc_move(n, 0.3f / maxf(G.fps_factor, 0.01f));
                }
                npc_point_at(g, n->pos, 0);
            } else if (e->state < 70.0f * 20.0f) {
                n->state = clampf(n->state, 1, 3);
                n->state2 = maxf(n->state2, 70.0f * 12.0f);
                if (prev <= 70.0f * 15.0f) {
                    if (e->state > 70.0f * 15.0f) { g->state = 14; g->target = n->pos; g->path_timer = 0; }   /* to the doorway */
                    else npc_point_at(g, n->pos, 0);
                }
                if (world_visible(G.w, v3add(g->pos, v3(0, 0.4f, 0)), v3add(n->pos, v3(0, 0.4f, 0)))) {
                    if (d2 >= 0 && G.w->doors[d2].open) world_door_set(G.w, d2, 0, 1);
                    g->state = 13;
                    npc_point_at(g, n->pos, 30.0f);
                }
            } else if (n->state == 4) {
                /* it comes: he shoots */
                n->last_seen = 1;
                g->state = 2;
                npc_point_at(g, n->pos, 30.0f);
                if (in) g_light_blink = Rnd(0.5f, 2.0f);
            } else {
                if (e->state > 70.0f * 22.0f) n->state = 4;
                if (g->state == 13) {
                    g->state = 14;
                    g->target = G.w->rooms[e->room].off;
                    g->path_timer = 0;
                }
            }
            if (n->frame > 25.0f && n->frame < 150.0f) {
                /* it got him */
                ch_stop(e->ch[0]);
                e->ch[0] = snd_play(snd_get("Character/Guard/096ServerRoom2"), 1.0f, 0, 0);
                n->curr_speed = 0;
                for (i = 0; i <= 6; i++) {
                    vec3 w = rp(e, -Rnd(197, 199), 0, 140.0f * (float)(i - 3));
                    float ry = world_room_yaw(G.w, e->room);
                    Decal *dc;
                    w.y = G.w->rooms[e->room].off.y + 1.0f;
                    dc = decal_create(Rand(2, 3), w, 0, ry + 90.0f, Rnd(0, 360), Rnd(0.8f, 0.85f), 1.0f);
                    if (dc) dc->size_change = 0.001f;
                    dc = decal_create(Rand(2, 3), w, 0, ry - 90.0f, Rnd(0, 360), Rnd(0.8f, 0.85f), 1.0f);
                    if (dc) dc->size_change = 0.001f;
                    decal_floor(Rand(2, 3), v3(g->pos.x + Rnd(-2, 2), G.w->rooms[e->room].off.y + Rnd(0.001f, 0.003f), g->pos.z + Rnd(-2, 2)), 1.0f,
                                i == 6 ? Rnd(0.5f, 0.7f) : 0.3f);
                }
                n->state = 5;
                n->tgt = 0;
                ch_stop(n->ch[0]);
                ch_stop(n->ch[1]);
                npc_remove(e->npc[0]);
                e->npc[0] = -1;
            }
        } else {
            if (e->state >= 70.0f * 40.0f && e->state - f < 70.0f * 40.0f) {
                /* the doors open again to let the player in */
                if (d0 >= 0) { G.w->doors[d0].locked = 0; world_door_set(G.w, d0, !G.w->doors[d0].open, 1); G.w->doors[d0].locked = 1; }
                if (d1 >= 0) { G.w->doors[d1].locked = 0; world_door_set(G.w, d1, !G.w->doors[d1].open, 1); G.w->doors[d1].locked = 1; }
            }
            if (in) {
                float lx, lz, dx = G.pl.pos.x - G.w->rooms[e->room].off.x, dz = G.pl.pos.z - G.w->rooms[e->room].off.z;
                if (ch_playing(e->ch[0])) {
                    g_light_blink = Rnd(0.5f, 6.0f);
                    if (Rand(1, 50) == 1) {
                        char rel[32];
                        snprintf(rel, sizeof(rel), "Room/Intro/Light%d", Rand(1, 3));
                        snd_play3d(snd_get(rel), G.w->rooms[e->room].off, 8.0f, Rnd(0.1f, 0.3f), 0);
                    }
                }
                /* past the corridor: locked in until the generator runs */
                rot_xz(-world_room_yaw(G.w, e->room), dx, dz, &lx, &lz);
                if (fabsf(lx) > 1.3f) e->state = 70.0f * 50.0f;
            }
        }
        return;
    }
    if (!in) return;
    {
        float mains_off = (float)(((int)e->timer & 1) != 0), pump = (float)(((int)e->timer & 2) != 0), gen = (float)(((int)e->timer & 4) != 0);
        float on = 1.0f - mains_off;
        if (lever(e, -1260, 234, 750, &on, "power switch")) mains_off = 1.0f - on;
        if (lever(e, -920, 164, 898, &pump, "fuel pump")) {}
        if (lever(e, -837, 152, 886, &gen, "generator")) {}
        e->timer = (float)((mains_off > 0 ? 1 : 0) | (pump > 0 ? 2 : 0) | (gen > 0 ? 4 : 0));
        if (pump > 0) {
            e->state2 = minf(1.0f, e->state2 + f / 350.0f);
            if (gen > 0) e->state3 = minf(1.0f, e->state3 + f / 450.0f);
            else e->state3 = 0;
        } else {
            e->state2 = maxf(0.0f, e->state2 - f / 350.0f);
            e->state3 = maxf(0.0f, e->state3 - f / 450.0f);
        }
        if (e->state2 > 0) e->ch[0] = loop3d(e->ch[0], "Ambient/Room ambience/fuelpump", rp(e, -920, 164, 898), 5.0f, e->state2 * 0.8f);
        if (e->state3 > 0) e->ch[1] = loop3d(e->ch[1], "General/GeneratorOn", rp(e, -837, 152, 886), 6.0f, e->state3);
        if (mains_off > 0 && pump > 0 && gen > 0) {
            if (d0 >= 0) G.w->doors[d0].locked = 0;
            if (d1 >= 0) G.w->doors[d1].locked = 0;
        } else {
            if (Rand(1, 200) < 5) g_light_blink = Rnd(0.5f, 1.0f);
            if (d0 >= 0 && G.w->doors[d0].open) { G.w->doors[d0].locked = 0; world_door_set(G.w, d0, 0, 1); }
            if (d1 >= 0 && G.w->doors[d1].open) { G.w->doors[d1].locked = 0; world_door_set(G.w, d1, 0, 1); }
            if (d0 >= 0) G.w->doors[d0].locked = 1;
            if (d1 >= 0) G.w->doors[d1].locked = 1;
        }
    }
}

static void draw_room2servers(void)
{
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        int t;
        if (strcmp(e->name, "room2servers") || G.w->rooms[e->room].dist > 6.0f || !world_room_ready(G.w, e->room)) continue;
        t = (int)e->timer;
        draw_lever(e, -1260, 234, 750, (t & 1) ? 0.0f : 1.0f);
        draw_lever(e, -920, 164, 898, (t & 2) ? 1.0f : 0.0f);
        draw_lever(e, -837, 152, 886, (t & 4) ? 1.0f : 0.0f);
    }
}

/* checkpoint: the announcement on the way into the next zone; and half the time SCP-1048 peeks around the
 * corner (EventState3: 1 waiting to be seen, 2 waving, 3 back down, 4 until the player looks away, 5 gone; timer:
 * its frame, 0 none) */
/* the lockdown monitors (UpdateCheckpointMonitors / TimeCheckpointMonitors): [0] checkpoint1 (the light
 * containment zone's, locked from room2sl), [1] checkpoint2 (locked until SCP-008 is contained); the screens
 * alternate between two pictures every 50 ticks while on */
static void cp_monitors_time(void)
{
    int k;
    for (k = 0; k < 2; k++) {
        if (!g_cp_on[k]) continue;
        g_cp_timer[k] = g_cp_timer[k] < 100.0f ? minf(g_cp_timer[k] + G.fps_factor, 100.0f) : 0.0f;
    }
}

static void cp_monitors_set(int k, int on)
{
    g_cp_on[k] = on;
    if (!on) g_cp_timer[k] = 0;
}

/* RoomDoors[0] and [1] of a checkpoint room (local positions, room units) */
static int cp_door(Event *e, int k)
{
    int i, two;
    float x = k == 0 ? 48.0f : -352.0f, z = -128.0f;
    /* (the doors never move: looked up once per game, not twice a frame) */
    for (i = 0; i < 4; i++)
        if (g_cp_cache[i].used && g_cp_cache[i].room == e->room) break;
    if (i == 4)
        for (i = 0; i < 4; i++)
            if (!g_cp_cache[i].used) {
                g_cp_cache[i].used = 1;
                g_cp_cache[i].room = e->room;
                g_cp_cache[i].door[0] = g_cp_cache[i].door[1] = -2;
                break;
            }
    if (i < 4 && g_cp_cache[i].door[k] != -2) return g_cp_cache[i].door[k];
    two = !strcmp(world_room_name(G.w, e->room), "checkpoint2");
    if (two) { x = -x; z = -z; }
    if (i < 4) return g_cp_cache[i].door[k] = world_door_near(G.w, rp(e, x, 0, z), 0.6f);
    return world_door_near(G.w, rp(e, x, 0, z), 0.6f);
}

static void ev_checkpoint_locks(Event *e)
{
    int two = !strcmp(world_room_name(G.w, e->room), "checkpoint2"), k, lock = -1, d[2];
    float dist = G.w->rooms[e->room].dist;
    d[0] = cp_door(e, 0);
    d[1] = cp_door(e, 1);
    if (two) {
        int i8 = event_find("008");
        if (i8 >= 0) {
            if (g_events[i8].state >= 2) {
                if (d[0] >= 0 && G.w->doors[d[0]].locked) { cp_monitors_set(1, 0); lock = 0; }
            } else if (dist < 12.0f) {
                cp_monitors_set(1, 1);
                lock = 1;
            }
        }
    } else {
        int isl = event_find("room2sl");
        if (isl >= 0) {
            if (g_events[isl].state3 != 1) {
                if (dist < 12.0f) { cp_monitors_set(0, 0); lock = 0; }
            } else if (dist < 12.0f) {
                cp_monitors_set(0, 1);
                lock = 1;
            }
        }
    }
    if (lock >= 0)
        for (k = 0; k < 2; k++)
            if (d[k] >= 0) G.w->doors[d[k]].locked = lock;
#ifndef __vita__
    if (getenv("SCP_DEBUG_CP") && dist < 12.0f) {
        static int once[2];
        if (!once[two]++) plat_log("checkpoint%d: doors %d %d lock %d", two + 1, d[0], d[1], lock);
    }
#endif
    /* the checkpoint's own sound when the doors open or close (state: RoomDoors[0]\open) */
    if (d[0] >= 0 && G.w->doors[d[0]].open != (int)e->state) {
        if (dist < 12.0f)
            for (k = 0; k < 2; k++)
                if (d[k] >= 0) snd_play3d(snd_get("Door/DoorCheckpoint"), G.w->doors[d[k]].pos, 10.0f, 1.0f, 0);
        e->state = (float)G.w->doors[d[0]].open;
    }
}

static void ev_checkpoint(Event *e)
{
    ev_checkpoint_locks(e);
    if (G.pl.room != e->room) return;
    if (e->state3 == 0) {
        if (Rand(1, 2) == 1) {
            achv_give(ACHV_1048);
            e->timer = 267;
        }
        e->state3 = 1;
    } else if (e->timer > 0) {
        vec3 b = rp(e, 720, 120, 333);
        float angle = wrap_angle(point_yaw(G.pl.pos, b) - G.pl.yaw);
        if (e->state3 == 1) {
            if (angle < 40.0f || angle > 320.0f) e->state3 = 2;
        } else if (e->state3 == 2) {
            e->timer = minf(e->timer + 0.3f * G.fps_factor, 283.0f);
            if (e->timer >= 283.0f) e->state3 = 3;
        } else if (e->state3 == 3) {
            e->timer = maxf(e->timer - 0.2f * G.fps_factor, 267.0f);
            if (e->timer <= 267.0f) e->state3 = 4;
        } else if (e->state3 == 4 && angle > 90.0f && angle < 270.0f) {
            e->timer = 0;
            e->state3 = 5;
        }
    }
    if (e->state2 != 0) return;
    {
        /* (EntityZ(Collider) < r\z: past the middle, on the far side) */
        vec3 o = G.w->rooms[e->room].off;
        if (G.pl.pos.z < o.z) {
            int z = G.w->map->rooms[e->room].zone;
            snd_play(snd_get(z <= 1 ? "Ambient/ToZone2" : "Ambient/ToZone3"), 1.0f, 0, 0);
            e->state2 = 1;
        }
    }
}

/* room2fan: the big fan turns on and off */
static void ev_room2fan(Event *e)
{
    vec3 fp = rp(e, -248, 528, 0);
    if (G.pl.room == e->room) {
        e->timer = fmodf(e->timer + e->state3 * G.fps_factor, 360.0f);
        if (e->state3 > 0.01f) e->ch[0] = loop3d(e->ch[0], "Ambient/Room ambience/Fan", fp, 5.0f, e->state3 / 4.0f);
        e->state3 = curve_value(e->state2 * 5.0f, e->state3, 150.0f);
    }
    if (room_cdist(e->room) < 16.0f) {
        if (e->state < 0) {
            float prev = e->state2;
            e->state = (float)Rand(15, 30) * 70.0f;
            e->state2 = (float)Rand(0, 1);
            if (G.pl.room != e->room) e->state3 = e->state2 * 5.0f;
            else if (prev == 0 && e->state2 == 1) snd_play3d(snd_get("Ambient/Room ambience/FanOn"), fp, 8.0f, 1.0f, 0);
            else if (prev == 1 && e->state2 == 0) snd_play3d(snd_get("Ambient/Room ambience/FanOff"), fp, 8.0f, 1.0f, 0);
        } else
            e->state -= G.fps_factor;
    }
}

static void draw_checkpoint_1048(void)
{
    static AnimModel *bear;
    static int tried;
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        ModelLight l;
        mat4 xf;
        vec3 b;
        if (strcmp(e->name, "checkpoint") || e->timer <= 0 || e->state3 < 1 || e->state3 > 4 || G.w->rooms[e->room].dist > 8.0f) continue;
        if (!tried) { tried = 1; bear = anim_get("1048"); }
        if (!bear) return;
        b = rp(e, 720, 120, 333);
        if (!gfx_sphere_visible(b, 0.5f)) continue;
        world_model_light(G.w, v3add(b, v3(0, 0.2f, 0)), &l);
        xf = m4_entity(b, -90.0f, point_yaw(b, G.pl.pos), 0, 0.05f, 0.05f, 0.05f);
        anim_draw(bear, e->timer, &xf, &l);
    }
}

/* the two lockdown monitors of each checkpoint (monitor_checkpoint, fullbright): black when off */
static void draw_checkpoint_monitors(void)
{
    static const char *const k_tex[3] = { "lockdownscreen2", "lockdownscreen3", "lockdownscreen" };
    int i, k;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        Model *body, *scr;
        int two;
        if (strcmp(e->name, "checkpoint") || G.w->rooms[e->room].dist > 10.0f || !world_room_ready(G.w, e->room)) continue;
        body = model_get("monitor_checkpoint");
        scr = model_get("monitor_checkpoint_scr");
        if (!body || !scr) return;
        two = !strcmp(world_room_name(G.w, e->room), "checkpoint2");
        for (k = 0; k < 2; k++) {
            ModelLight l;
            mat4 xf;
            float x = two ? 152.0f : -152.0f, z = two ? (k ? -124.0f : 380.0f) : (k ? -380.0f : 124.0f);
            vec3 p = rp(e, x, 384, z);
            if (!gfx_sphere_visible(p, 0.4f)) continue;
            model_light_flat(&l, 1.0f);
            xf = m4_entity(p, 0, world_room_yaw(G.w, e->room) + (k ? 0.0f : 180.0f), 0, 1, 1, 1);
            model_draw(body, &xf, &l);
            if (g_cp_on[two]) {
                const Tex *t = tex_get(g_cp_timer[two] < 50.0f ? k_tex[0] : k_tex[1 + two]);
                model_draw_tex(scr, &xf, &l, t);
            } else {
                l.tint[0] = l.tint[1] = l.tint[2] = 0.0f;
                model_draw(scr, &xf, &l);
            }
        }
    }
}

static void draw_fans(void)
{
    static Model *fan;
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        ModelLight l;
        mat4 xf;
        if (strcmp(e->name, "room2fan") || G.w->rooms[e->room].dist > 6.0f || !world_room_ready(G.w, e->room)) continue;
        if (!fan) fan = model_get("fan");
        if (!fan) return;
        world_model_light(G.w, rp(e, -248, 528, 0), &l);
        xf = m4_entity(rp(e, -248, 528, 0), e->timer, world_room_yaw(G.w, e->room), 0, 1, 1, 1);
        model_draw(fan, &xf, &l);
    }
}


/* ---- room012: "On Mount Golgotha". The pit's door opens by itself; whoever sees the composition walks to it
 * and writes the missing lines in their own blood (state: the door/platform, state2: the light's blink,
 * state3: how far along the player is) ---- */

static void ev_room012(Event *e)
{
    vec3 door = rp(e, -512, -768, -336), comp, light = rp(e, -43.5f, -574, -362);
    Player *p = &G.pl;
    if (G.pl.room != e->room) return;
    if (e->state == 0) {
        if (v3dist(p->pos, door) < 2.5f && G.remote_door_on) {
            int di = world_door_near(G.w, door, 1.0f);
            achv_give(ACHV_012);
            snd_play(horror_snd(7), 1.0f, 0, 0);
            snd_play3d(snd_get("Interact/LeverFlip"), door, 5.0f, 1.0f, 0);
            e->state = 1;
            if (di >= 0) { G.w->doors[di].locked = 0; world_door_set(G.w, di, 1, 1); G.w->doors[di].locked = 1; }
        }
        return;
    }
    e->ch[0] = loop3d(e->ch[0], "Music/012Golgotha", light, 5.0f, 1.0f);
    if (e->state < 90.0f) e->state = curve_value(90.0f, e->state, 500.0f);
    e->state2 += G.fps_factor;
    if (e->state2 > 300.0f) e->state2 = 200.0f;
    comp = rp(e, -360, -130 - 448.0f * sinf(e->state * DEG2RAD), 456);
    if (!G.wearing_714 && G.wearing_gasmask < 3 && G.wearing_hazmat < 3 && p->kill_timer >= 0 &&
        world_visible(G.w, v3add(comp, v3(0, 0.1f, 0)), v3add(p->pos, v3(0, 0.5f, 0)))) {
        float d = v3dist_xz(p->pos, comp), sm = 80.0f - e->state3 / 200.0f, ang;
        vec3 look = v3(comp.x, comp.y - 0.05f, comp.z);
        e->ch[1] = loop3d(e->ch[1], "Music/012", light, 10.0f, e->state3 / (86.0f * 70.0f));
        pull_view_ofs(look, maxf(sm, 2.0f), 25.0f);
        p->heartbeat_rate = 150.0f;
        p->heartbeat_volume = maxf(3.0f - d, 0.0f) / 3.0f;
        p->blur_timer = maxf((2.0f - d) * (e->state3 / 800.0f) * (sinf((float)G.time * 50.0f) + 1.0f) * 100.0f, p->blur_timer);
        p->curr_zoom = maxf(p->curr_zoom, (sinf((float)G.time * 50.0f) + 1.0f) * 8.0f * maxf(3.0f - d, 0.0f));
        if (d < 0.6f) {
            float before = e->state3;
            e->state3 = minf(e->state3 + G.fps_factor, 86.0f * 70.0f);
#define PASSED(t) (before <= (t) * 70.0f && e->state3 > (t) * 70.0f)
            if (PASSED(1)) snd_play(snd_get("SCP/012/Speech1"), 1.0f, 0, 0);
            else if (PASSED(13)) {
                player_msg("You start pushing your nails into your wrist, drawing blood.", 7);
                p->injuries += 0.5f;
                snd_play(snd_get("SCP/012/Speech2"), 1.0f, 0, 0);
            } else if (PASSED(31)) {
                char rel[24];
                player_msg("You tear open your left wrist and start writing on the composition with your blood.", 7);
                p->injuries = maxf(p->injuries, 1.5f);
                snprintf(rel, sizeof(rel), "SCP/012/Speech%d", Rand(3, 4));
                snd_play(snd_get(rel), 1.0f, 0, 0);
            } else if (PASSED(49)) {
                player_msg("You push your fingers deeper into the wound.", 8);
                p->injuries += 0.3f;
                snd_play(snd_get("SCP/012/Speech5"), 1.0f, 0, 0);
            } else if (PASSED(63)) {
                p->injuries += 0.5f;
                snd_play(snd_get("SCP/012/Speech6"), 1.0f, 0, 0);
            } else if (PASSED(74)) {
                Decal *dc;
                player_msg("You rip the wound wide open. Grabbing scoops of blood pouring out.", 7);
                p->injuries += 0.8f;
                snd_play(snd_get("SCP/012/Speech7"), 1.0f, 0, 0);
                p->crouch = 1;
                dc = decal_create(17, v3(p->pos.x, G.w->rooms[e->room].off.y - 768.0f * RS + 0.01f, p->pos.z), 90, Rnd(0, 360), 0, 0.1f, 1.0f);
                dc->max_size = 0.45f;
                dc->size_change = 0.0002f;
            } else if (PASSED(85)) {
                player_kill("Subject D-9341 found in a pool of blood next to SCP-012. Subject seems to have ripped open his wrists and written three extra lines to the composition before dying of blood loss.");
            }
#undef PASSED
            p->yaw = curve_angle(p->yaw + sinf(e->state3 * (e->state3 / 2000.0f) * DEG2RAD) * (e->state3 / 300.0f), p->yaw, 80.0f);
        } else {
            /* the legs carry the player on (ForceMove: the straighter he faces it, the faster) */
            ang = wrap_angle(point_yaw(p->pos, comp) - p->yaw);
            if (ang < 40.0f) p->force_move = (40.0f - ang) * 0.02f;
            else if (ang > 310.0f) p->force_move = (40.0f - fabsf(360.0f - ang)) * 0.02f;
            p->force_angle = 0;
        }
    } else if (p->kill_timer >= 0 && !G.wearing_714 && G.wearing_gasmask < 3 && G.wearing_hazmat < 3 &&
               v3dist_xz(p->pos, door) < 4.5f && p->pos.y - G.w->rooms[e->room].off.y < -2.5f) {
        /* down in the pit, out of its sight: turned to the doorway and walked back up to it */
        float ang;
        p->pitch = curve_value(0.0f, p->pitch, 100.0f);
        p->yaw = curve_angle(point_yaw(p->pos, door), p->yaw, 150.0f);
        ang = wrap_angle(point_yaw(p->pos, door) - p->yaw);
        if (ang < 40.0f) p->force_move = (40.0f - ang) * 0.008f;
        else if (ang > 310.0f) p->force_move = (40.0f - fabsf(360.0f - ang)) * 0.008f;
        p->force_angle = 0;
    }
}

static void draw_room012(void)
{
    static Model *plat, *comp[4];
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        ModelLight l;
        mat4 xf;
        vec3 pos;
        int k;
        float yaw;
        if (strcmp(e->name, "room012") || G.w->rooms[e->room].dist > 6.0f || !world_room_ready(G.w, e->room)) continue;
        if (!plat) {
            plat = model_get("room012_2");
            comp[0] = model_get("room012_3a");
            comp[1] = model_get("room012_3b");
            comp[2] = model_get("room012_3c");
            comp[3] = model_get("room012_3d");
        }
        yaw = world_room_yaw(G.w, e->room);
        pos = rp(e, -360, -130 - 448.0f * sinf(e->state * DEG2RAD), 456);
        world_model_light(G.w, pos, &l);
        xf = m4_entity(pos, 0, yaw, 0, 1, 1, 1);
        if (plat) model_draw(plat, &xf, &l);
        k = e->state3 > 74.0f * 70.0f ? 3 : (e->state3 > 63.0f * 70.0f ? 2 : (e->state3 > 31.0f * 70.0f ? 1 : 0));
        if (comp[k]) model_draw(comp[k], &xf, &l);
        draw_lever_yaw(e, 240, -512, -364, e->state > 0 ? 1.0f : 0.0f, 0.0f);
        if (e->state > 0 && e->state2 < 250.0f && e->state2 > 0) {
            spr_begin(1);
            spr_billboard(img_get("gfx/light2.jpg", TEXF_CLAMP), rp(e, -43.5f, -574, -362), 0.03f, 0, COL_WHITE);
            spr_end();
        }
    }
}


/* ---- room2closets: two staff hide in the storeroom's lower level; the lights go out and SCP-173 gets them ---- */

static void ev_room2closets(Event *e)
{
    Npc *a, *b;
    float before;
    if (e->state == 0) {
        vec3 p0, p1;
        if (G.pl.room != e->room || g_n173 < 0 || g_npcs[g_n173].idle >= 2 || !world_room_ready(G.w, e->room)) return;
        p0 = rp(e, -1120, -256, 896);
        p1 = rp(e, -1232, -256, -160);
        e->npc[0] = npc_create(NPC_CLASSD, v3add(p0, v3(0, 0.3f, 0)), 0);
        e->npc[1] = npc_create(NPC_CLASSD, v3add(p1, v3(0, 0.3f, 0)), 0);
        if (e->npc[0] < 0 || e->npc[1] < 0) { e->active = 0; return; }
        a = &g_npcs[e->npc[0]];
        b = &g_npcs[e->npc[1]];
        npc_set_texture(a, "janitor");
        npc_set_texture(b, "scientist");
        a->event = b->event = (int)(e - g_events);
        a->yaw = point_yaw(a->pos, b->pos);
        b->yaw = point_yaw(b->pos, a->pos);
        a->ch[0] = snd_play3d(snd_get("Room/Storeroom/Escape1"), a->pos, 12.0f, 1.0f, 0);
        e->state = 1;
        return;
    }
    if (e->npc[0] < 0 || e->npc[1] < 0) { e->active = 0; return; }
    a = &g_npcs[e->npc[0]];
    b = &g_npcs[e->npc[1]];
    before = e->state;
    e->state += G.fps_factor;
    if (e->state < 70.0f * 3.5f) {
        b->yaw = curve_angle(world_room_yaw(G.w, e->room) + 90.0f, b->yaw, 100.0f);
        a->curr_speed = curve_value(0.015f, a->curr_speed, 5.0f);
        npc_animate(a, 236, 260, a->curr_speed * 18.0f, 1);
        npc_move(a, a->curr_speed);
        npc_animate(b, 210, 235, 0.1f, 1);
        if (before <= 70.0f * 3.2f && e->state > 70.0f * 3.2f) snd_play3d(snd_get("Room/Intro/173Vent"), G.w->rooms[e->room].off, 15.0f, 1.0f, 0);
    } else if (e->state < 70.0f * 6.5f) {
        vec3 o = G.w->rooms[e->room].off;
        if (before < 70.0f * 3.5f) b->ch[0] = snd_play3d(snd_get("Room/Storeroom/Escape2"), b->pos, 12.0f, 1.0f, 0);
        npc_animate(a, 210, 235, 0.1f, 1);
        npc_animate(b, 210, 235, 0.1f, 1);
        if (e->state > 70.0f * 4.5f) a->yaw = curve_angle(point_yaw(a->pos, o), a->yaw, 30.0f);
        b->yaw = curve_angle(point_yaw(b->pos, o) + sinf(e->state * DEG2RAD) * 25.0f, b->yaw, 30.0f);
    } else {
        if (before < 70.0f * 6.5f) {
            snd_play(horror_snd(0), 1.0f, 0, 0);
            snd_play(snd_get("General/LightSwitch"), 1.0f, 0, 0);
        }
        G.pl.blink_timer = maxf((70.0f * 6.5f - e->state) / 5.0f - Rnd(0.0f, 2.0f), -10.0f);
        if (G.pl.blink_timer <= -10.0f) {
            if (before <= 70.0f * 7.5f && e->state > 70.0f * 7.5f) {
                vec3 f = yaw_dir(point_yaw(a->pos, b->pos));
                snd_play3d(snd_get("SCP/173/NeckSnap1"), a->pos, 8.0f, 1.0f, 0);
                int wl = item_create("Wallet", "wallet", v3(a->pos.x - f.x * 0.2f + f.z * 0.4f, a->pos.y, a->pos.z - f.z * 0.2f - f.x * 0.4f)), q;
                /* (with two quarters in it) */
                for (q = 0; q < 2 && wl >= 0; q++) {
                    int c = item_create("Quarter", "25ct", g_items[wl].pos);
                    if (c >= 0) item_put_inside(wl, c);
                }
            }
            if (before <= 70.0f * 8.0f && e->state > 70.0f * 8.0f) snd_play3d(snd_get("SCP/173/NeckSnap2"), b->pos, 8.0f, 1.0f, 0);
            a->frame = 60;
            a->is_dead = 1;
            b->frame = 19;
            b->is_dead = 1;
        }
        if (e->state > 70.0f * 8.5f && g_n173 >= 0) {
            vec3 m = v3scale(v3add(rp(e, -1120, -256, 896), rp(e, -1232, -256, -160)), 0.5f);
            npc_teleport(&g_npcs[g_n173], v3add(m, v3(0, 0.3f, 0)));
            g_npcs[g_n173].yaw = point_yaw(m, G.pl.pos);
            e->active = 0;
        }
    }
}

/* ---- testroom173: SCP-173 behind the test chamber's glass; it comes through when the player blinks ---- */

static void ev_testroom173(Event *e)
{
    Npc *n = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    if (G.pl.room != e->room || !n || n->idle != 0) return;
    if (e->state == 0) {
        int di = world_door_near(G.w, rp(e, -240, 0, 640), 1.0f);
        if (di >= 0 && G.w->doors[di].open) {
            vec3 p = rp(e, -640, 0, -912);
            npc_teleport(n, v3(p.x, G.w->rooms[e->room].off.y + 0.5f, p.z));
            e->state = 1;
        }
        return;
    }
    e->state2 = 1;                                  /* the glass shows */
    e->state += 1.0f;
    {
        vec3 p1 = rp(e, -669, 0, -16);
        float d;
        p1.y = G.w->rooms[e->room].off.y + 0.5f;
        d = v3dist(G.pl.pos, p1);
        if (d < 1.0f) e->state = maxf(e->state, 70.0f * 12.0f);
        else if (d > 1.4f && e->state > 70.0f * 12.0f && G.pl.blink_timer <= -10.0f) {
            if (v3dist(n->pos, rp(e, -640, 0, -912)) > 5.0f) e->active = 0;
            else {
                snd_play3d(snd_get("General/GlassBreak"), n->pos, 10.0f, 1.0f, 0);
                npc_teleport(n, p1);
                e->state2 = 0;
                e->active = 0;
            }
        }
    }
}

static void draw_testroom173(void)
{
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        mat4 m;
        vec3 k[4];
        float hw = 182.0f * RS * 0.5f, hh = 192.0f * RS * 0.5f;
        if (strcmp(e->name, "testroom173") || !e->active || e->state2 == 0 || G.pl.room != e->room) continue;
        m = m4_entity(rp(e, -632, 224, -208), 0, world_room_yaw(G.w, e->room) + 180.0f, 0, 1, 1, 1);
        k[0] = m4_point(m, v3(-hw, hh, 0));
        k[1] = m4_point(m, v3(hw, hh, 0));
        k[2] = m4_point(m, v3(hw, -hh, 0));
        k[3] = m4_point(m, v3(-hw, -hh, 0));
        spr_begin(0);
        spr_quad(img_get("gfx/glass.png", TEXF_CLAMP), k, col4(255, 255, 255, 255));
        spr_end();
    }
}


/* ---- the gates' lockdown: SCP-079 keeps Gate A and Gate B shut while remote door control is on, until the
 * player has been to it (with remote control off) and switches remote control back on ---- */

/* a door 079 will not let open: shut again with an error (openstate held at 50) */
static void slam_shut(int di)
{
    WDoor *d;
    if (di < 0) return;
    d = &G.w->doors[di];
    if (d->open && (d->openstate > 50.0f || v3dist_xz(G.pl.pos, d->pos) < 0.5f)) {
        d->openstate = minf(d->openstate, 50.0f);
        d->open = 0;
        snd_play3d(snd_get("Door/DoorError"), d->pos, 10.0f, 1.0f, 0);
    }
}

static void gate_door(Event *e, float x, float z)
{
    int di = world_door_near(G.w, rp(e, x, 0, z), 1.2f);
    if (di < 0) {
        static int warned;
        if (!warned) { warned = 1; plat_log("gate door of %s not found", e->name); }
        return;
    }
    if (!G.remote_door_on) G.w->doors[di].locked = 1;
    else if (e->state3 == 0) { G.w->doors[di].locked = 0; slam_shut(di); }
    else G.w->doors[di].locked = 0;
}

/* room2ccont: the electrical centre's three levers (the second turns the lights, the third remote door control) */
static void ev_room2ccont(Event *e)
{
    if (e->timer == 0) { e->timer = 1; e->state2 = 1; e->state3 = 1; }
    G.remote_door_on = e->state3 > 0;
    if (G.pl.room != e->room) return;
    if (e->state == 0 && look_at(rp(e, -240, 1104, 568), 1.5f)) {
        e->state = 1;
        snd_play(horror_snd(7), 1.0f, 0, 0);
        snd_play(snd_get("Interact/LeverFlip"), 1.0f, 0, 0);
    }
    if (e->state > 0 && e->state < 200.0f) {
        e->state += G.fps_factor;
        if (e->state2 > 0) { e->state2 = 0; snd_play(snd_get("General/LightSwitch"), 1.0f, 0, 0); }
    } else {
        float on = e->timer > 1 ? 0.0f : 1.0f;
        if (lever(e, -240, 1104, 632, &on, "unmarked")) e->timer = on > 0 ? 1 : 2;
        if (lever(e, -240, 1104, 568, &e->state2, "lights")) snd_play(snd_get("General/LightSwitch"), 1.0f, 0, 0);
    }
    lever(e, -240, 1104, 504, &e->state3, "remote door control");
    G.remote_door_on = e->state3 > 0;
    /* the secondary lighting: off, the whole facility goes dark (until it is switched back on here) */
    G.secondary_light = curve_value(e->state2 > 0 ? 1.0f : 0.0f, G.secondary_light, 10.0f);
}

static void draw_room2ccont(void)
{
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        if (strcmp(e->name, "room2ccont") || G.w->rooms[e->room].dist > 4.0f || !world_room_ready(G.w, e->room)) continue;
        draw_lever_yaw(e, -240, 1104, 632, e->timer > 1 ? 0.0f : 1.0f, 270.0f);
        draw_lever_yaw(e, -240, 1104, 568, e->state2, 270.0f);
        draw_lever_yaw(e, -240, 1104, 504, e->state3, 270.0f);
    }
}

/* room079: SCP-079 talks once remote door control is off; switching it back on afterwards opens the gates
 * (state: 1 waiting, 2 door free, 3.. talking, 10001 refused; state2: 1 spoken to, 2 gates open) */
static int g_079_face = -1;      /* the face on its monitor: -1 none, 0, 1 */

static void ev_room079(Event *e)
{
    vec3 c = rp(e, 1856, -560, -672);
    int door = world_door_near(G.w, rp(e, 1456, -448, 976), 1.2f);
    if (door < 0 && e->state == 0) plat_log("079: its door not found");
    if (G.pl.room == e->room) {
        if (e->state == 0) {
            vec3 p = rp(e, 1184, -448, 1792);
            p.y += 0.5f;
            corpse(e, NPC_GUARD, p, point_yaw(p, G.w->rooms[e->room].off), 288);
            decal_create(3, v3(p.x, p.y - 0.5f + 0.01f, p.z), 90, Rnd(0, 360), 0, 1.0f, 1.0f);
            e->state = 1;
        }
        g_music_want = "079";
        if (G.remote_door_on) {
            slam_shut(door);
        } else if (e->state < 10000.0f) {
            if (e->state == 1) e->state = 2;
            else if (e->state == 2) {
                if (v3dist(c, G.pl.pos) < 3.0f) {
                    achv_give(ACHV_079);
                    e->state = 3;
                    e->state2 = 1;
                    e->ch[0] = snd_play(snd_get("SCP/079/Speech"), 1.0f, 0, 0);
                }
            } else if (e->state < 2000.0f) {
                if (ch_playing(e->ch[0])) {
                    if (Rand(1, 3) == 1) g_079_face = 0;
                    else if (Rand(1, 10) == 1) g_079_face = -1;
                } else {
                    g_079_face = 1;
                    e->state += G.fps_factor;
                }
            } else if (v3dist(c, G.pl.pos) < 2.5f) {
                e->state = 10001;
                ch_stop(e->ch[0]);
                e->ch[0] = snd_play(snd_get("SCP/079/Refuse"), 1.0f, 0, 0);
            }
        } else if (ch_playing(e->ch[0])) {
            if (Rand(1, 3) == 1) g_079_face = 0;
            else if (Rand(1, 10) == 1) g_079_face = -1;
        } else
            g_079_face = 1;
    }
    if (e->state2 == 1 && G.remote_door_on) {
        int k;
        ch_stop(e->ch[0]);
        e->ch[0] = snd_play(snd_get("SCP/079/GateB"), 1.0f, 0, 0);
        e->state2 = 2;
        for (k = 0; k < g_nevents; k++)
            if (!strcmp(g_events[k].name, "exit1") || !strcmp(g_events[k].name, "gateaentrance")) g_events[k].state3 = 1;
        plat_log("079: the gates are open");
    }
}

static void draw_room079(void)
{
    static Model *m079;
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        ModelLight l;
        mat4 m, f;
        vec3 k[4];
        if (strcmp(e->name, "room079") || G.pl.room != e->room || !world_room_ready(G.w, e->room)) continue;
        if (!m079) m079 = model_get("079");
        m = m4_entity(rp(e, 1856, -560, -672), 0, world_room_yaw(G.w, e->room) + 180.0f, 0, 1.3f, 1.3f, 1.3f);
        if (m079) {
            world_model_light(G.w, rp(e, 1856, -400, -672), &l);
            model_draw(m079, &m, &l);
        }
        if (g_079_face >= 0) {
            f = m4_mul(m4_mul(m4_mul(m, m4_translate(0.082f, 0.119f, 0.010f)), m4_yaw(13.0f)), m4_translate(0, 0, -0.022f));
            k[0] = m4_point(f, v3(-0.09f, 0.0725f, 0));
            k[1] = m4_point(f, v3(0.09f, 0.0725f, 0));
            k[2] = m4_point(f, v3(0.09f, -0.0725f, 0));
            k[3] = m4_point(f, v3(-0.09f, -0.0725f, 0));
            spr_begin(0);
            spr_nofog();
            spr_quad(img_get(g_079_face ? "gfx/aiface2.jpg" : "gfx/aiface.jpg", TEXF_CLAMP), k, COL_WHITE);
            spr_end();
        }
    }
}

/* ---- the maintenance tunnels (room2tunnel) ---- */

static Elev g_mt_lift[2];

static void ev_room2tunnel(Event *e)
{
    const MapTunnels *T = &G.w->map->mt;
    int r = e->room, in_maze, tfirst, tlast;
    if (!T->on || T->room != r || T->first < 0 || T->last < 0) return;
    in_maze = G.pl.room >= T->first_room && G.pl.room < T->first_room + T->nrooms;
    if (!in_maze && G.pl.room != r) return;
    tfirst = T->tile[T->first];
    tlast = T->tile[T->last];
    if (tfirst < 0 || tlast < 0) return;
    if (e->state3 == 0) {
        memset(g_mt_lift, 0, sizeof(g_mt_lift));
        if (T->gen >= 0 && T->tile[T->gen] >= 0) {
            int g = T->tile[T->gen];
            item_create("SCP-500-01", "scp500", world_room_point_rs(G.w, g, -208, 80, 1226));
            item_create("Night Vision Goggles", "nvgoggles", world_room_point_rs(G.w, g, 16, 80, 504));
        }
        e->state3 = 1;
    }
    if (in_maze && e->state == 0) {
        vec3 o0 = G.w->rooms[tfirst].off, o1 = G.w->rooms[tlast].off;
        vec3 at = v3dist(G.pl.pos, o0) < v3dist(G.pl.pos, o1) ? o0 : o1;
        int i, x;
        e->state = 2;
        music_play("Room3Storage", 0.5f);
        if (!G.contained_106 && g_n106 >= 0) {
            Npc *n = &g_npcs[g_n106];
            n->state = -10.0f;                    /* (already up, at the entrance) */
            n->idle = 0;
            n->hidden = 0;
            n->pos = v3(at.x, at.y + 0.3f, at.z);
            n->frame = 284;
        }
        for (i = 0; i < 2; i++)
            for (x = (int)((float)i * (MT_GRID * MT_GRID / 5.0f)); x < MT_GRID * MT_GRID; x++)
                if (Rand(1, 2) == 1 && T->tile[x] >= 0) {
                    e->npc[i] = npc_create(NPC_966, world_room_point(G.w, T->tile[x], 0, 0.2f, 0), 0);
                    break;
                }
    }
    {
        /* the two elevators down to the tunnels (ignorerotation off: the cars face different ways) */
        vec3 a0 = world_room_point(G.w, r, 552.0f * RS, 240.0f * RS, 656.0f * RS), b0 = world_room_point(G.w, tlast, 552.0f * RS, 240.0f * RS, 0);
        vec3 a1 = world_room_point(G.w, r, -552.0f * RS, 240.0f * RS, -656.0f * RS), b1 = world_room_point(G.w, tfirst, 552.0f * RS, 240.0f * RS, 0);
#ifndef __vita__
        if (getenv("SCP_DEBUG_LIFT") && G.frame % 20 == 0)
            plat_log("mt lifts: %d %d %d %d state %.0f %.0f", car_door(a0), car_door(b0), car_door(a1), car_door(b1), g_mt_lift[0].state, g_mt_lift[1].state);
#endif
        elev_update(&g_mt_lift[0], car_door(a0), car_door(b0), a0, b0, world_room_yaw(G.w, r), world_room_yaw(G.w, tlast), 0);
        elev_update(&g_mt_lift[1], car_door(a1), car_door(b1), a1, b1, world_room_yaw(G.w, r), world_room_yaw(G.w, tfirst), 0);
    }
}

/* ---- room860: SCP-860-1's forest behind the wooden door (state: the player is in the forest, state2: the
 * side they went in from (Door[state2] leads out), state3: SCP-860-2's timer, timer: the logs are out) ---- */

static Model *g_fdoor, *g_fframe;

static int in_forest(void)
{
    const MapForest *F = &G.w->map->fr;
    return F->on && G.pl.room >= F->first_room && G.pl.room < F->first_room + F->nrooms;
}

static vec3 forest_door(int wall) { return world_room_point_rs(G.w, wall, 72.0f, 32.0f, 0.0f); }

static void wooden(const char *what)
{
    char rel[40];
    snprintf(rel, sizeof(rel), "Door/WoodenDoor%s", what);
    snd_play(snd_get(rel), 1.0f, 0, 0);
}

static void ev_room860(Event *e)
{
    World *w = G.w;
    const MapForest *F = &w->map->fr;
    int r = e->room, inf, i, ag = G.set.difficulty >= 2;
    Npc *mon;
    float ry;
    if (!F->on || F->room != r) return;
    ry = world_room_yaw(w, r);
    /* the two wooden doors in the frame are solid */
    {
        vec3 c = rp(e, 184.0f, 0.0f, 0.0f);
        world_set_box(w, 0, w->rooms[r].dist < 12.0f, v3(c.x, c.y + 0.64f, c.z), v3(0.29f, 0.64f, 0.1f), ry);
    }
    inf = in_forest();
    if (G.pl.room != r && !inf) return;
    if (e->timer == 0.0f) {
        /* PlaceForest: a log on each path tile of rows 2, 5 and 8 */
        int tx, ty;
        for (tx = 1; tx < FOREST_GRID; tx++)
            for (ty = 1; ty < FOREST_GRID; ty++) {
                int t = F->tile[ty * FOREST_GRID + tx];
                char nm[16];
                if (t < 0 || ty % 3 != 2) continue;
                snprintf(nm, sizeof(nm), "Log #%d", ty / 3 + 1);
                item_create(nm, "paper", world_room_point(w, t, 0.0f, 0.5f * FOREST_TILE / 29.0f + 0.1f, 0.0f));
            }
        e->timer = 1.0f;
    }
    if (e->npc[0] < 0 || !g_npcs[e->npc[0]].alive || g_npcs[e->npc[0]].type != NPC_860) {
        e->npc[0] = npc_create(NPC_860, v3(0.0f, -110.0f, 0.0f), 0.0f);
        if (e->npc[0] >= 0) g_npcs[e->npc[0]].event = (int)(e - g_events);
    }
    mon = e->npc[0] >= 0 ? &g_npcs[e->npc[0]] : NULL;
    if (e->state == 1.0f && inf) {
        G.pl.curr_step_sfx = 2;
        if (g_n106 >= 0) g_npcs[g_n106].idle = 1;
        g_music_want = mon && ((mon->state2 == 1.0f && mon->state > 1.0f) || mon->state > 2.0f) ? "8601Cancer" : "8601";
        /* the player fell, or climbs the slopes */
        if (!G.pl.noclip) {
            if (G.pl.pos.y <= F->oy - 1.5f) {
                if (G.pl.kill_timer >= 0) { player_kill(""); G.pl.blink_timer = -2.0f; }
            } else if (G.pl.pos.y > F->oy + 0.5f)
                G.pl.pos.y = F->oy + 0.5f;
        }
        /* SCP-860-2: every 500 ticks (sooner when running) it shows itself; later it comes along the path */
        if (mon && (mon->state == 0.0f || v3dist(G.pl.pos, mon->pos) > 20.0f)) {
            float before = e->state3;
            e->state3 += (1.0f + G.pl.curr_speed) * G.fps_factor;
            if (floorf(before / 500.0f) != floorf(e->state3 / 500.0f)) {
                if (e->state3 > 3000.0f - 500.0f * (float)ag && Rnd(0.0f, 10000.0f + 500.0f * (float)ag) < e->state3) {
                    mon->state = 2.0f;
                    e->state3 -= Rnd(1000.0f, 2000.0f - 500.0f * (float)ag);
                } else
                    mon->state = 1.0f;
                npc_teleport(mon, v3(0.0f, -110.0f, 0.0f));
                plat_log("forest: SCP-860-2 state %.0f (timer %.0f)", mon->state, e->state3);
            }
        }
        /* the doors in the walls: only the far one opens */
        for (i = 0; i < 2; i++) {
            int wall = F->wall[i];
            vec3 dp;
            if (wall < 0) continue;
            dp = forest_door(wall);
            if (v3dist_xz(dp, G.pl.pos) > 0.75f || fabsf(dp.y - G.pl.pos.y) > 1.5f || G.in_menu) continue;
            if (!gfx_sphere_visible(v3add(dp, v3(0.0f, 0.6f, 0.0f)), 0.4f)) continue;
            hud_prompt("X  open the door"); hud_hand(3, v3(0, 0, 0));
            if (!(G.in.pressed & BTN_CROSS)) continue;
            if (i == (int)e->state2) {
                float yaw = ry + e->state2 * 180.0f;
                vec3 fr = rp(e, 184.0f, 0.0f, 0.0f), f = yaw_dir(yaw);
                G.pl.blink_timer = -10.0f;
                wooden("Open");
                world_stream(w, fr, 1, NULL);
                player_teleport(v3(fr.x + f.x * 1.5f, w->rooms[r].off.y + 0.5f, fr.z + f.z * 1.5f));
                G.pl.yaw = wrap_angle(yaw);
                G.pl.curr_step_sfx = 0;
                G.secondary_light = G.prev_secondary_light;
                e->state = 0.0f;
                e->state3 = 0.0f;
                if (mon) { mon->state = 0.0f; npc_teleport(mon, v3(0.0f, -110.0f, 0.0f)); }
                return;
            }
            wooden("Budge");
            player_msg("The door will not budge.", 5);
        }
        /* the fog darkens as SCP-860-2 closes in */
        G.forest = mon ? maxf(1.0f - mon->state3 / 300.0f, 0.1f) : 1.0f;
        return;
    }
    if (e->state == 1.0f && !inf && G.pl.room == r) { e->state = 0.0f; G.pl.curr_step_sfx = 0; }
    if (!G.contained_106 && g_n106 >= 0) g_npcs[g_n106].idle = 0;
    {
        vec3 o3 = rp(e, 112.0f, 0.0f, 0.05f / RS);
        if (v3dist_xz(o3, G.pl.pos) < 1.0f && fabsf(o3.y - G.pl.pos.y) < 1.5f && !G.in_menu && G.pl.kill_timer >= 0) {
            hud_prompt("X  open the door"); hud_hand(3, v3(0, 0, 0));
            if (G.in.pressed & BTN_CROSS) {
                int sel = G.selected_item;
                if (sel < 0 || strcmp(g_itpl[g_items[sel].tmpl].temp, "scp860")) {
                    wooden("Budge");
                    player_msg("The door will not budge.", 5);
                } else {
                    /* in: at the end of the forest on this side of the door */
                    float ang = wrap_angle(point_yaw(G.pl.pos, w->rooms[r].off) - ry), yaw, cs, sn;
                    int side = ang > 90.0f && ang < 270.0f, wall = F->wall[side ? 0 : 1];
                    vec3 dp, f;
                    wooden("Open");
                    G.selected_item = -1;
                    G.pl.blink_timer = -10.0f;
                    G.prev_secondary_light = G.secondary_light;
                    G.secondary_light = 1.0f;
                    e->state = 1.0f;
                    e->state2 = side ? 1.0f : 0.0f;
                    e->state3 = 0.0f;
                    if (mon) { mon->state = 0.0f; mon->state3 = 0.0f; }
                    if (wall >= 0) {
                        dp = forest_door(wall);
                        yaw = world_room_yaw(w, wall);
                        f = yaw_dir(yaw);
                        cs = cosf(yaw * DEG2RAD);
                        sn = sinf(yaw * DEG2RAD);
                        /* MoveEntity Collider, -0.5, 0, 0.5 */
                        world_stream(w, dp, 1, NULL);
                        player_teleport(v3(dp.x - cs * 0.5f + f.x * 0.5f, dp.y + 0.8f, dp.z - sn * 0.5f + f.z * 0.5f));
                        G.pl.yaw = wrap_angle(yaw);
                        G.pl.curr_step_sfx = 2;
                    }
                }
            }
        }
    }
}

static void draw_room860(void)
{
    int i = event_find("room860"), k;
    Event *e;
    ModelLight l;
    mat4 xf;
    float ry;
    if (i < 0) return;
    e = &g_events[i];
    if (G.w->rooms[e->room].dist > 8.0f || !world_room_ready(G.w, e->room)) return;
    if (!g_fdoor) { g_fdoor = model_get("forestdoor"); g_fframe = model_get("forestdoorframe"); }
    ry = world_room_yaw(G.w, e->room);
    world_model_light(G.w, rp(e, 184.0f, 100.0f, 0.0f), &l);
    xf = m4_entity(rp(e, 184.0f, 0.0f, 0.0f), 0, ry, 0, 1, 1, 1);
    if (g_fframe) model_draw(g_fframe, &xf, &l);
    for (k = 0; k < 2 && g_fdoor; k++) {
        xf = m4_entity(rp(e, k ? 256.0f : 112.0f, 0.0f, (k ? -0.05f : 0.05f) / RS), 0, ry + (k ? 180.0f : 0.0f), 0, 1, 1, 1);
        model_draw(g_fdoor, &xf, &l);
    }
}


void events_debug_warp(const char *what)
{
    World *w = G.w;
    int r;
    if (getenv("SCP_GATES_OPEN")) {
        int k;
        for (k = 0; k < g_nevents; k++)
            if (!strcmp(g_events[k].name, "exit1") || !strcmp(g_events[k].name, "gateaentrance")) g_events[k].state3 = 1;
    }
    if (!strncmp(what, "forest", 6)) {
        const MapForest *F = &w->map->fr;
        int ie = event_find("room860");
        vec3 dp, f;
        float yaw;
        if (ie < 0 || !F->on) { plat_log("warp: no forest"); return; }
        g_events[ie].state = 1.0f;
        g_events[ie].state2 = 1.0f;
        if (!strcmp(what, "forest-mon")) g_events[ie].state3 = 2990.0f;
        if (!strcmp(what, "forest-peek")) g_events[ie].state3 = 490.0f;
        if (!strcmp(what, "forest-chase")) {
            Event *e = &g_events[ie];
            e->npc[0] = npc_create(NPC_860, v3(0.0f, -110.0f, 0.0f), 0.0f);
            g_npcs[e->npc[0]].event = ie;
            g_npcs[e->npc[0]].state = 2.0f;
            e->state3 = -100000.0f;
        }
        dp = forest_door(F->wall[0]);
        yaw = world_room_yaw(w, F->wall[0]);
        f = yaw_dir(yaw);
        world_stream(w, dp, 1, NULL);
        player_teleport(v3(dp.x + f.x * 1.0f, dp.y + 0.8f, dp.z + f.z * 1.0f));
        G.pl.yaw = yaw;
        if (getenv("SCP_WARP_YAW")) G.pl.yaw = wrap_angle(yaw + (float)atof(getenv("SCP_WARP_YAW")));
        plat_log("warp: forest at %.1f %.1f %.1f", G.pl.pos.x, G.pl.pos.y, G.pl.pos.z);
        return;
    }
    if (!strcmp(what, "gatea") || !strcmp(what, "gateb")) {
        int r2 = !strcmp(what, "gatea") ? w->map->gatea_room : world_find_room(w, "exit1");
        vec3 to;
        if (r2 < 0) return;
        to = !strcmp(what, "gatea") ? world_room_point(w, r2, 7.25f, 0.6f, -0.25f) : world_room_point_rs(w, r2, -5424, 10784 + 100, -1068);
        if (getenv("SCP_WARP_AT")) {
            float lx = 0, lz = 0, yaw = 0, ly = 0.5f;
            sscanf(getenv("SCP_WARP_AT"), "%f,%f,%f,%f", &lx, &lz, &yaw, &ly);
            to = world_room_point(w, r2, lx, ly, lz);
            G.pl.yaw = wrap_angle(world_room_yaw(w, r2) + yaw);
        }
        if (getenv("SCP_CONTAINED")) G.contained_106 = 1;
        if (getenv("SCP_NUKE_OFF") && event_find("room2nuke") >= 0) { g_events[event_find("room2nuke")].state = 0; g_events[event_find("room2nuke")].timer = 1; }
        world_stream(w, to, 1, NULL);
        player_teleport(to);
        {
            float t = -1;
            int hit = world_pick(w, to, v3sub(to, v3(0, 5, 0)), &t, NULL);
            plat_log("warp: %s at %.1f %.1f %.1f (room %d ready %d; floor %s at %.2f)", what, to.x, to.y, to.z, r2, world_room_ready(w, r2),
                     hit ? "hit" : "none", hit ? to.y - 5.0f * t : 0.0f);
        }
        return;
    }
    if (!strncmp(what, "pd", 2)) {
        int ie = event_find("pocketdimension");
        Event *e;
        if (ie < 0) return;
        e = &g_events[ie];
        pocket_enter();
        e->state = 1;
        if (!strcmp(what, "pd-throne")) { e->state2 = 1; player_teleport(v3add(pd8(e, 0, 0, 0), v3(0, 0.5f, 0))); }
        if (!strcmp(what, "pd-eyes")) { e->state2 = 1; player_teleport(pd8(e, 0, 40, -1600)); }
        if (!strcmp(what, "pd-trench")) { e->state2 = 1; player_teleport(pd8(e, -1344, 2944, -1184)); }
        if (!strcmp(what, "pd-exit")) { e->state2 = 1; player_teleport(pd8(e, -400, -304, 0)); }
        if (!strcmp(what, "pd-trick")) { e->state2 = 1; e->state3 = 1; player_teleport(pd8(e, 0, 2288, 0)); }
        if (!strcmp(what, "pd-pillar")) { vec3 t = pd11(e, 0, 0, 0); e->state2 = 15; player_teleport(v3(t.x, G.w->rooms[e->room].off.y + 0.6f, t.z)); }
        if (getenv("SCP_WARP_AT")) {
            /* (local to Objects[8], the throne room's part: world units) */
            float lx = 0, lz = 0, yaw = 0, ly = 0.5f;
            sscanf(getenv("SCP_WARP_AT"), "%f,%f,%f,%f", &lx, &lz, &yaw, &ly);
            if (strcmp(what, "pd")) e->state2 = 1;
            player_teleport(world_room_point(w, e->room, lx, ly, 32.0f + lz));
            G.pl.yaw = yaw;
            if (getenv("SCP_WARP_PITCH")) G.pl.pitch = (float)atof(getenv("SCP_WARP_PITCH"));
        }
        if (getenv("SCP_WARP_YAW")) G.pl.yaw = (float)atof(getenv("SCP_WARP_YAW"));
        world_stream(w, G.pl.pos, 1, NULL);
        plat_log("warp: %s at %.1f %.1f %.1f", what, G.pl.pos.x, G.pl.pos.y, G.pl.pos.z);
        return;
    }
    if (!strncmp(what, "ev:", 3)) {
        /* the room of an event */
        int ie = event_find(what + 3);
        if (ie < 0) { plat_log("warp: no event %s", what + 3); return; }
        r = g_events[ie].room;
    } else
        r = world_find_room(w, what);
    if (r < 0) { plat_log("warp: no room %s", what); return; }
    world_stream(w, w->rooms[r].off, 1, NULL);
    player_teleport(v3add(w->rooms[r].off, v3(0, 0.5f, 0)));
    if (getenv("SCP_WARP_AT")) {
        float lx = 0, lz = 0, yaw = 0, ly = 0.5f;
        sscanf(getenv("SCP_WARP_AT"), "%f,%f,%f,%f", &lx, &lz, &yaw, &ly);
        world_stream(w, world_room_point(w, r, lx, ly, lz), 1, NULL);
        player_teleport(world_room_point(w, r, lx, ly, lz));
        G.pl.yaw = wrap_angle(world_room_yaw(w, r) + yaw);
    }
    if (getenv("SCP_WARP_PITCH")) G.pl.pitch = (float)atof(getenv("SCP_WARP_PITCH"));
    plat_log("warp: %s", what);
}

/* ---- coffin: SCP-895's chamber. A guard stands at the edge of the shaft; walking away, he screams and falls
 * (his radio keeps going down there). Through night vision goggles (with battery) SCP-895 pulls the view in, the
 * sanity drains, its pictures flash, then the vomiting and death; SCP-714 protects. "coffin106" (state2 0): SCP-106
 * climbs out of it. The lever: SCP-079 broadcasting the camera (state3: the lever, 0 up, -1 down; npc0: the
 * guard; timer: his fall) ---- */

static float g_895_flash;
static int g_895_pic, g_895_horror;

static float g_coffin_dist = 100.0f;
float events_coffin_dist(void) { return g_coffin_dist; }    /* CoffinDistance (the radio hisses near it) */

static void ev_coffin(Event *e)
{
    Player *p = &G.pl;
    vec3 c = rp(e, 96, -1532, 2016), o = G.w->rooms[e->room].off;
    float d, f = G.fps_factor;
    Npc *g;
    if (G.pl.room != e->room) { g_coffin_dist = G.w->rooms[e->room].dist; return; }
    d = v3dist(G.pl.pos, c);
    g_coffin_dist = d;
    {
        float on = e->state3 >= 0 ? 1.0f : 0.0f;
        lever(e, -800, 180, -336, &on, "camera feed");
        e->state3 = on > 0 ? 0.0f : -1.0f;
    }
    if (d < 1.5f) {
        achv_give(ACHV_895);
        if (e->state2 == 0 && !G.contained_106 && g_n106 >= 0 && g_npcs[g_n106].state > 0) {
            /* SCP-106 comes out of the coffin */
            Decal *dc = decal_create(0, v3(c.x, o.y - 1531.0f * RS, c.z), 90, (float)Rand(0, 360), 0, 0.05f, 0.8f);
            if (dc) dc->size_change = 0.001f;
            npc_teleport(&g_npcs[g_n106], v3(c.x, o.y - 10240.0f * RS, c.z));
            g_npcs[g_n106].state = -0.1f;
            e->state2 = 1;
        }
    } else if (d < 3.0f) {
        if (e->npc[0] < 0) {
            /* the guard at the edge (frame 270: standing, about to fall) */
            int k = npc_create(NPC_GUARD, v3(o.x, o.y + 0.3f, o.z), world_room_yaw(G.w, e->room) + 90.0f);
            if (k >= 0) {
                char rel[48];
                g_npcs[k].state = 8;
                g_npcs[k].frame = 270;
                g_npcs[k].gravity = 0;
                g_npcs[k].is_dead = 1;
                g_npcs[k].event = (int)(e - g_events);
                g_npcs[k].prev_state = 0;
                snprintf(rel, sizeof(rel), "Room/895Chamber/GuardIdle%d", Rand(1, 3));
                g_npcs[k].ch[0] = snd_play3d(snd_get(rel), g_npcs[k].pos, 10.0f, 1.0f, 0);
            }
            e->npc[0] = k;
        }
    } else if (d > 5.0f && e->npc[0] >= 0 && g_npcs[e->npc[0]].alive && g_npcs[e->npc[0]].prev_state == 0) {
        char rel[48];
        g = &g_npcs[e->npc[0]];
        ch_stop(g->ch[0]);
        snprintf(rel, sizeof(rel), "Room/895Chamber/GuardScream%d", Rand(1, 3));
        g->ch[0] = snd_play3d(snd_get(rel), g->pos, 100.0f, 1.0f, 0);
        g->prev_state = 1;
        g->state2 = 0;
    }
    g = e->npc[0] >= 0 && g_npcs[e->npc[0]].alive ? &g_npcs[e->npc[0]] : NULL;
    if (g) {
        ch_set_pos(g->ch[0], g->pos);
        if (g->prev_state == 1) {
            if (g->state2 < 70.0f) { g->state2 += f; g->gravity = 0; }
            else g->gravity = 1;
            if (g->pos.y > o.y - 1531.0f * RS + 0.35f) {
                float pd = v3dist_xz(p->pos, g->pos);
                if (pd < 0.8f && pd > 0.001f) {
                    /* (out of his way) */
                    vec3 away = v3norm(v3sub(v3(p->pos.x, 0, p->pos.z), v3(g->pos.x, 0, g->pos.z)));
                    p->pos = v3mad(p->pos, away, (0.8f - pd) * (0.8f - pd));
                }
            } else {
                e->timer += f;
                npc_animate_b(g, 270, 286, 0.4f, 0);
                if (!e->ch[0]) {
                    Decal *dc;
                    e->ch[0] = snd_play(snd_get("General/BodyFall"), 1.0f, 0, 0);
                    if (!e->ch[0]) e->ch[0] = -1;
                    dc = decal_create(3, v3(o.x, o.y - 1531.0f * RS, o.z), 90, (float)Rand(0, 360), 0, 0.4f, 1.0f);
                    (void)dc;
                }
                if (g->frame >= 286.0f) g->prev_state = 2;
            }
            if (!ch_playing(g->ch[1])) g->ch[1] = snd_play3d(snd_get("Room/895Chamber/GuardRadio"), g->pos, 5.0f, 1.0f, 1);
            else ch_set_pos(g->ch[1], g->pos);
        } else if (g->prev_state == 2) {
            if (!ch_playing(g->ch[1])) g->ch[1] = snd_play3d(snd_get("Room/895Chamber/GuardRadio"), g->pos, 5.0f, 1.0f, 1);
            else ch_set_pos(g->ch[1], g->pos);
        }
    }
    if (G.wearing_nvg > 0) {
        int k = inv_find(G.wearing_nvg == 1 ? "nvgoggles" : (G.wearing_nvg == 2 ? "supernv" : "finenvgoggles"));
        int battery = k >= 0 && (g_items[g_inv[k]].state > 0.0f || G.wearing_nvg == 3);
        if (d < 4.0f && battery && !G.wearing_714 && p->kill_timer >= 0) {
            float target = point_yaw(p->pos, c);
            float h = v3dist_xz(p->pos, c);
            p->yaw = curve_angle(target, p->yaw, 4.0f);
            p->pitch = p->pitch * 0.8f + 60.0f * clampf((2.0f - h) / 2.0f, 0, 1) * 0.2f;
            p->sanity -= f * 1.1f / (float)G.wearing_nvg;
            G.sanity_hold = 1;
            p->blur_timer = sinf((float)fmod(G.time * 1000.0 / 10.0, 360.0) * DEG2RAD) * fabsf(p->sanity);
            if (p->vomit_timer < 0) p->sanity = -1010.0f;
            if (p->sanity < -1000.0f) {
                if (G.wearing_nvg > 1)
                    str_copy(p->death_msg, "\"Class D viewed SCP-895 through a pair of digital night vision goggles, presumably enhanced by SCP-914. It might be possible that the subject was able to resist the memetic effects partially through these goggles. The goggles have been stored for further study.\"", sizeof(p->death_msg));
                else
                    str_copy(p->death_msg, "\"Class D viewed SCP-895 through a pair of digital night vision goggles, killing him.\"", sizeof(p->death_msg));
                if (p->vomit_timer < -10.0f) player_kill(NULL);
            } else if (p->sanity < -800.0f) {
                if (Rand(1, 6) < 5) {
                    g_895_flash = 0.1f;
                    g_895_pic = Rand(1, 6);
                    if (g_895_horror < 2) snd_play(snd_get("Horror/Horror1"), 1.0f, 0, 0);
                    g_895_horror = 2;
                }
                p->blur_timer = 1000.0f;
                if (p->vomit_timer == 0) p->vomit_timer = 1;
            } else if (p->sanity < -500.0f) {
                if (Rand(1, 50) == 1) {
                    g_895_flash = 0.25f;
                    g_895_pic = Rand(1, 6);
                    if (g_895_horror < 1) snd_play(snd_get("Horror/Horror0"), 1.0f, 0, 0);
                    g_895_horror = 1;
                }
            } else
                g_895_horror = 0;
        }
    }
    if (p->sanity < 0 && !(G.wearing_nvg && d < 4.0f))
        p->sanity = minf(0, p->sanity + f * 0.5f);
    g_music_want = "";                       /* (ShouldPlay = 66: silence) */
}

static void draw_coffin(void)
{
    int i = event_find("coffin");
    if (i < 0 || G.pl.room != g_events[i].room) return;
    draw_lever_yaw(&g_events[i], -800, 180, -336, g_events[i].state3 >= 0 ? 1.0f : 0.0f, 180.0f);
}

/* ---- room2tesla: the tesla gates. Idle humming, the red light blinking; the player (or SCP-106) close ->
 * wind-up (40), the shock (40..70: kills within 250 RU; SCP-106 caught in it is sent down: -20000, 50 under),
 * power-up, ready again at 150. SCP-106 coming at a gate makes it fire and leave for 10..13 minutes. MTF units at
 * a gate have it switched off for 100 s (Tesla0; the announcement at 92 s). The first gate room the player
 * enters: a clerk runs into the gate (npc[5]: the step, -1 / 1 step1 / 2 step2 / 3 smoking (timer) / 4 done). ---- */

static int tesla_near(vec3 p, const vec3 *piv, float r)
{
    int i;
    for (i = 0; i < 3; i++)
        if (v3dist_xz(p, piv[i]) < r * RS) return 1;
    return 0;
}

static void announce(const char *rel);

static void ev_tesla(Event *e)
{
    vec3 piv[3] = { rp(e, -114, 0, 0), rp(e, 114, 0, 0), rp(e, 0, 0, 0) }, c = rp(e, 0, 0, 0), o3 = c;
    int i;
    Npc *n106 = g_n106 >= 0 && !G.contained_106 ? &g_npcs[g_n106] : NULL, *clerk = e->npc[0] >= 0 ? &g_npcs[e->npc[0]] : NULL;
    float rd = G.w->rooms[e->room].dist, f = G.fps_factor, ry = G.w->rooms[e->room].off.y;
    const char *prn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    int on = !(e->state2 > 70.0f * 3.5f && e->state2 < 70.0f * 90.0f);
    o3.y += 0.8f;
    if (e->npc[5] == 0) e->npc[5] = -1;
    if (on && G.pl.pos.y > ry && G.pl.pos.y < 4.0f) {
        if (e->state == 0) {
            if (rd < 8.0f) {
                if (!ch_playing(e->ch[0])) e->ch[0] = snd_play3d(snd_get("Room/Tesla/Idle"), o3, 4.0f, 0.5f, 0);
                else ch_set_pos(e->ch[0], o3);
                if (tesla_near(G.pl.pos, piv, 300.0f) && G.pl.kill_timer >= 0) {
                    G.pl.sound_volume = maxf(8.0f, G.pl.sound_volume);
                    ch_stop(e->ch[0]);
                    e->ch[0] = snd_play3d(snd_get("Room/Tesla/WindUp"), o3, 4.0f, 0.5f, 0);
                    e->state = 1;
                }
                /* the clerk: once, in the first gate room the player walks into */
                if (e->npc[5] == -1) {
                    int k, other = 0;
                    for (k = 0; k < g_nevents; k++)
                        if (&g_events[k] != e && !strcmp(g_events[k].name, e->name) && g_events[k].npc[5] > 0) { other = 1; e->npc[5] = 4; break; }
                    if (!other && G.pl.room == e->room) {
                        vec3 o5 = rp(e, 0, 0, -800), o6 = rp(e, 0, 0, 800), at;
                        at = v3dist(o5, G.pl.pos) < v3dist(o6, G.pl.pos) ? o6 : o5;
                        e->npc[0] = npc_create(NPC_CLERK, v3(at.x, 0.5f, at.z), point_yaw(at, piv[2]));
                        if (e->npc[0] >= 0) {
                            clerk = &g_npcs[e->npc[0]];
                            clerk->state = 2;
                        }
                        e->npc[5] = 1;
                        e->state = e->state2 = e->state3 = 0;
                    }
                }
            }
            if (n106 && n106->state < -10.0f && e->state == 0 && tesla_near(n106->pos, piv, 300.0f) && G.pl.kill_timer >= 0) {
                ch_stop(e->ch[0]);
                e->ch[0] = snd_play3d(snd_get("Room/Tesla/WindUp"), o3, 4.0f, 0.5f, 0);
                e->state = 1;
                n106->state = 70.0f * 60.0f * (float)Rand(10, 13);
                achv_give(ACHV_TESLA);
            }
        } else {
            e->state += f;
            if (e->state > 40.0f) {
                if (e->state - f <= 40.0f) {
                    if (rd < 2.0f) snd_play(snd_get("Room/Tesla/Shock"), 1.0f, 0, 0);
                    else snd_play3d(snd_get("Room/Tesla/Shock"), c, 10.0f, 1.0f, 0);
                }
                if (e->state < 70.0f) {
                    if (G.pl.kill_timer >= 0 && tesla_near(G.pl.pos, piv, 250.0f)) {
                        G.pl.light_flash = 0.4f;
                        G.pl.camera_shake = 1.0f;
                        player_kill("Subject D-9341 killed by the Tesla gate at [REDACTED].");
                    }
                    if (e->npc[5] == 1 && clerk) clerk->state = 3;
                    if (n106 && n106->state < -10.0f && tesla_near(n106->pos, piv, 250.0f)) {
                        G.pl.light_flash = 0.3f;
                        for (i = 0; i < 6; i++) {
                            Particle *pt = particle_create(n106->pos, PT_SMOKE, 0.015f, -0.2f, 250);
                            if (!pt) break;
                            pt->size = 0.03f;
                            pt->gravity = -0.2f;
                            pt->life = 200;
                            pt->size_change = 0.005f;
                            pt->speed = 0.001f;
                            particle_turn(pt, Rnd(0, 360), Rnd(0, 360));
                        }
                        n106->state = -20000;
                        n106->pos.y -= 50.0f;
                    }
                } else {
                    if (e->state - f < 70.0f) {
                        ch_stop(e->ch[0]);
                        e->ch[0] = snd_play3d(snd_get("Room/Tesla/PowerUp"), o3, 4.0f, 0.5f, 0);
                    }
                    if (e->state > 150.0f) e->state = 0;
                }
            }
        }
    } else if (rd > 8.0f && ch_playing(e->ch[0]))
        ch_stop(e->ch[0]);
    /* the clerk: runs at the gate (it fires within 400 RU of him), falls (41-60), twitches (57-60), smokes */
    if (clerk) {
        if (e->npc[5] == 1 && clerk->state != 3) {
            if (e->state == 0 && tesla_near(clerk->pos, piv, 400.0f)) {
                ch_stop(e->ch[0]);
                e->ch[0] = snd_play3d(snd_get("Room/Tesla/WindUp"), o3, 4.0f, 0.5f, 0);
                e->state = 1;
            }
        } else if (e->npc[5] == 1) {
            clerk->curr_speed = 0;
            npc_animate_b(clerk, 41, 60, 0.5f, 0);
            if (clerk->frame >= 60.0f) {
                clerk->is_dead = 1;
                e->npc[5] = 2;
                clerk->frame = 57;
            }
        } else if (e->npc[5] == 2) {
            npc_animate_b(clerk, 57, 60, 0.5f, 0);
            if (clerk->frame >= 60.0f) { e->npc[5] = 3; e->timer = 0; }
        } else if (e->npc[5] == 3) {
            if (e->timer < 70.0f * 10.0f) {
                if (Rand(1, 20) == 1 && rd < 8.0f) {
                    vec3 d = yaw_dir(clerk->yaw), r = yaw_dir(clerk->yaw - 90.0f);
                    float side = Rnd(-0.1f, 0.1f), fwd = 0.1f + Rnd(0.0f, 0.5f);
                    Particle *pt = particle_create(v3(clerk->pos.x + r.x * side + d.x * fwd, clerk->pos.y - clerk->h + 0.05f, clerk->pos.z + r.z * side + d.z * fwd), PT_SMOKE, 0.05f, 0, 60);
                    if (pt) {
                        pt->speed = 0.002f;
                        particle_turn(pt, -90.0f, clerk->yaw);
                        pt->a_change = -0.02f;
                    }
                }
                e->timer += f;
            } else
                e->npc[5] = 4;
        }
    }
    /* the MTF switch the gate off */
    if (strcmp(prn, "pocketdimension") && strcmp(prn, "room860")) {
        if (e->state2 == 0) {
            if (e->state3 <= 0) {
                vec3 o = G.w->rooms[e->room].off;
                int found = 0;
                for (i = 0; i < g_nnpcs; i++) {
                    Npc *n = &g_npcs[i];
                    if (!n->alive || n->type != NPC_MTF || fabsf(n->pos.x - o.x) >= 4.0f || fabsf(n->pos.z - o.z) >= 4.0f) continue;
                    found = 1;
                    if (e->state2 == 0) {
                        ch_stop(n->ch[1]);
                        n->ch[1] = snd_play3d(snd_get("Character/MTF/Tesla0"), n->pos, 15.0f, 1.0f, 0);
                        n->idle = 70 * 10;
                        e->state2 = 70.0f * 100.0f;
                    }
                }
                if (!found) e->state2 = 70.0f * 3.5f;
                e->state3 += 140.0f;
            } else
                e->state3 -= f;
        } else {
            if (e->state2 >= 70.0f * 92.0f && e->state2 - f < 70.0f * 92.0f) {
                char rel[40];
                snprintf(rel, sizeof(rel), "Character/MTF/Tesla%d", Rand(1, 3));
                announce(rel);
            }
            e->state2 = maxf(e->state2 - f, 0.0f);
        }
    }
}

static void draw_tesla(void)
{
    static const Tex *tex, *red;
    int i;
    if (!tex) { tex = img_get("gfx/tesla.jpg", 0); red = img_get("gfx/light2.jpg", TEXF_CLAMP); }
    spr_begin(1);
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        int on;
        if (strcmp(e->name, "room2tesla") || G.w->rooms[e->room].dist > 6.0f) continue;
        on = !(e->state2 > 70.0f * 3.5f && e->state2 < 70.0f * 90.0f) && G.pl.pos.y > G.w->rooms[e->room].off.y && G.pl.pos.y < 4.0f;
        if (!on) continue;
        /* Objects[4]: the red light (blinking; fast while winding up) */
        if ((e->state > 0 && e->state <= 40.0f && fmod(G.time * 1000.0, 100.0) < 50.0) ||
            (e->state == 0 && G.w->rooms[e->room].dist < 8.0f && fmod(G.time * 1000.0, 1500.0) < 800.0))
            spr_billboard(red, rp(e, -32, 568, 0), 0.06f, 0, col4(255, 255, 255, 255));
        /* Objects[3]: the arc (a 2 x 2 sprite at 0.8 up, its texture shifted at random), 4 frames of 5 */
        if (e->state > 40.0f && e->state < 70.0f && Rand(1, 5) < 5) {
            float yaw = world_room_yaw(G.w, e->room), wx, wz, v = Rnd(0.0f, 1.0f);
            vec3 k[4], a, b;
            rot_xz(yaw, 1.0f, 0, &wx, &wz);
            a = rp(e, 0, 0, 0);
            b = v3(wx, 0, wz);
            k[0] = v3add(v3sub(a, b), v3(0, 1.8f, 0));
            k[1] = v3add(v3add(a, b), v3(0, 1.8f, 0));
            k[2] = v3add(v3add(a, b), v3(0, -0.2f, 0));
            k[3] = v3add(v3sub(a, b), v3(0, -0.2f, 0));
            spr_quad_uv(tex, k, 0, v, 1, v + 1.0f, col4(255, 255, 255, 255));
        }
    }
    spr_end();
}

/* ---- SCP-914 ---- */

static const char *const k914[5] = { "rough", "coarse", "1:1", "fine", "very fine" };
static const float k914_angle[5] = { 90.0f, 40.0f, 0.0f, -40.0f, -90.0f };
static Model *g_914key, *g_914knob;

/* ---- Use914: what SCP-914 makes of an item (setting 0 rough .. 4 very fine); it comes out at op ---- */

static int out914(const char *name, const char *temp, vec3 op)
{
    int i = item_create(name, temp, op);
    if (i >= 0) g_items[i].drop_speed = -0.001f;
    return i;
}

/* what is left of it: a stain on the output booth's floor (CreateDecal at 8 * RoomScale) */
static void junk914(int id, float size, float alpha, vec3 op)
{
    Decal *d = decal_floor(id, op, 3.0f, size);
    if (d) d->alpha = alpha;
}

/* (PositionEntity: it comes out as it went in) */
static void move914(Item *it, vec3 op)
{
    it->pos = op;
    it->drop_speed = -0.001f;
}

/* the chance of the Key Card Omni (more achievements, better odds; Rand(0, n) = 0) */
static int omni914(void)
{
    int f = clampi(G.set.difficulty, 0, 2) + 3, n = (ACHV_COUNT - 1) * f - (achv_count() - 1) * 3;
    return Rand(0, maxi(n, 0)) == 0;
}

static void use914(int k, int setting, vec3 op)
{
    Item *it = &g_items[k];
    const char *n = g_itpl[it->tmpl].name, *t = g_itpl[it->tmpl].temp;
    const int rough = setting <= 1, one = setting == 2, fine = setting == 3, vfine = setting == 4, diff = clampi(G.set.difficulty, 0, 2);
#define NAME(s) (!strcmp(n, s))
    g_refined++;
    plat_log("914: %s on %s", n, k914[setting]);
    if (NAME("Gas Mask") || NAME("Heavy Gas Mask")) {
        if (rough) junk914(0, 0.12f, 1.0f, op);
        else if (one) { move914(it, op); return; }
        else out914("Gas Mask", "supergasmask", op);
    } else if (NAME("SCP-1499")) {
        if (rough) junk914(0, 0.12f, 1.0f, op);
        else if (one) out914("Gas Mask", "gasmask", op);
        else if (fine) out914("SCP-1499", "super1499", op);
        else {
            /* an SCP-1499-1, angry at the player */
            int i = npc_create(NPC_1499, op, 0);
            if (i >= 0) {
                g_npcs[i].state = 1;
                g_npcs[i].state3 = 1;
                g_npcs[i].ch[0] = snd_play3d(snd_get("SCP/1499/Triggered"), op, 20.0f, 1.0f, 0);
            }
        }
    } else if (NAME("Ballistic Vest")) {
        if (rough) junk914(0, 0.12f, 1.0f, op);
        else if (one) { move914(it, op); return; }
        else if (fine) out914("Heavy Ballistic Vest", "finevest", op);
        else out914("Bulky Ballistic Vest", "veryfinevest", op);
    } else if (NAME("Clipboard")) {
        if (rough) {
            int s;
            junk914(7, 0.12f, 1.0f, op);
            for (s = 0; s < 20; s++)
                if (it->sub[s]) { int c = it->sub[s] - 1; it->sub[s] = 0; g_items[c].in = 0; item_remove(c); }
        } else {
            /* the finer, the more it holds (invSlots 15 / 20) */
            if (fine) it->slots = maxi((int)it->state2, 15);
            if (vfine) it->slots = maxi((int)it->state2, 20);
            it->slots = mini(it->slots, 20);
            move914(it, op);
            return;
        }
    } else if (NAME("Night Vision Goggles")) {
        if (rough) junk914(0, 0.12f, 1.0f, op);
        else if (one) { move914(it, op); return; }
        else if (fine) out914("Night Vision Goggles", "finenvgoggles", op);
        else { int i = out914("Night Vision Goggles", "supernv", op); if (i >= 0) g_items[i].state = 1000; }
    } else if (NAME("Metal Panel") || NAME("SCP-148 Ingot")) {
        if (rough) out914("SCP-148 Ingot", "scp148ingot", op);
        else {
            /* SCP-148 with something next to it (in the intake, or already out) makes it heavier */
            int i, other = -1;
            for (i = 0; i < g_nitems; i++) {
                const Item *o = &g_items[i];
                if (i == k || !o->alive || o->picked) continue;
                if (v3dist_xz(o->pos, it->pos) < 180.0f * RS || v3dist_xz(o->pos, op) < 180.0f * RS) { other = i; break; }
            }
            if (other >= 0) {
                const char *u = g_itpl[g_items[other].tmpl].temp;
                const char *nn = NULL, *nt = NULL;
                if (!strcmp(u, "gasmask") || !strcmp(u, "supergasmask")) { nn = "Heavy Gas Mask"; nt = "gasmask3"; }
                else if (!strcmp(u, "vest")) { nn = "Heavy Ballistic Vest"; nt = "finevest"; }
                else if (!strcmp(u, "hazmatsuit") || !strcmp(u, "hazmatsuit2")) { nn = "Heavy Hazmat Suit"; nt = "hazmatsuit3"; }
                if (!nn) return;                                 /* (neither moves) */
                item_remove(other);
                item_remove(k);
                out914(nn, nt, op);
                return;
            }
            if (NAME("SCP-148 Ingot")) out914("Metal Panel", "scp148", op);
            else { move914(it, op); return; }
        }
    } else if (NAME("Severed Hand") || NAME("Black Severed Hand")) {
        if (rough) junk914(3, 0.12f, 1.0f, op);
        else if (NAME("Severed Hand")) out914("Black Severed Hand", "hand2", op);
        else out914("Severed Hand", "hand", op);
    } else if (NAME("First Aid Kit") || NAME("Blue First Aid Kit")) {
        if (rough) junk914(0, 0.12f, 1.0f, op);
        else if (one) { if (Rand(1, 2) == 1) out914("Blue First Aid Kit", "firstaid2", op); else out914("First Aid Kit", "firstaid", op); }
        else if (fine) out914("Small First Aid Kit", "finefirstaid", op);
        else out914("Strange Bottle", "veryfinefirstaid", op);
    } else if (!strncmp(t, "key", 3) && t[3] >= '1' && t[3] <= '5' && !t[4]) {
        int lvl = t[3] - '0';
        if (rough) junk914(0, 0.07f, 1.0f, op);
        else if (one) out914("Playing Card", "misc", op);
        else if (fine) {
            /* one level up, or a Mastercard (1 in 5 / 4 on Euclid, 4 / 3 on Keter; never on Safe) */
            static const int mc[2][3] = { { 0, 5, 4 }, { 0, 4, 3 } };
            if (lvl == 3) {
                if (Rand(1, diff == 0 ? 10 : (diff == 1 ? 15 : 20)) == 1) out914("Level 4 Key Card", "key4", op);
                else out914("Playing Card", "misc", op);
            } else if (lvl == 5) {
                if (omni914()) out914("Key Card Omni", "key6", op);
                else out914("Mastercard", "misc", op);
            } else {
                int m = mc[lvl == 1 ? 0 : 1][diff];
                if (m && Rand(1, m) == 1) out914("Mastercard", "misc", op);
                else {
                    char nm[24], tn[8];
                    snprintf(nm, sizeof(nm), "Level %d Key Card", lvl + 1);
                    snprintf(tn, sizeof(tn), "key%d", lvl + 1);
                    out914(nm, tn, op);
                }
            }
        } else {
            if (omni914()) out914("Key Card Omni", "key6", op);
            else out914("Mastercard", "misc", op);
        }
    } else if (NAME("Key Card Omni")) {
        if (rough) junk914(0, 0.07f, 1.0f, op);
        else if (one) { if (Rand(1, 2) == 1) out914("Mastercard", "misc", op); else out914("Playing Card", "misc", op); }
        else out914("Key Card Omni", "key6", op);
    } else if (NAME("Playing Card") || NAME("Coin") || NAME("Quarter")) {
        if (rough) junk914(0, 0.07f, 1.0f, op);
        else if (one) out914("Level 1 Key Card", "key1", op);
        else out914("Level 2 Key Card", "key2", op);
    } else if (NAME("Mastercard")) {
        if (setting == 0) junk914(0, 0.07f, 1.0f, op);
        else if (setting == 1) { int q; for (q = 0; q < 4; q++) out914("Quarter", "25ct", v3add(op, v3(Rnd(-0.05f, 0.05f), 0, Rnd(-0.05f, 0.05f)))); }
        else if (one) out914("Level 1 Key Card", "key1", op);
        else out914("Level 2 Key Card", "key2", op);
    } else if (!strcmp(t, "nav")) {
        int i;
        if (rough) out914("Electronical components", "misc", op);
        else if (one) { i = out914("S-NAV Navigator", "nav", op); if (i >= 0) g_items[i].state = 100; }
        else if (fine) { i = out914("S-NAV 310 Navigator", "nav", op); if (i >= 0) g_items[i].state = 100; }
        else { i = out914("S-NAV Navigator Ultimate", "nav", op); if (i >= 0) g_items[i].state = 101; }
    } else if (NAME("Radio Transceiver")) {
        int i;
        if (rough) out914("Electronical components", "misc", op);
        else if (one) { i = out914("Radio Transceiver", "18vradio", op); if (i >= 0) g_items[i].state = 100; }
        else if (fine) { i = out914("Radio Transceiver", "fineradio", op); if (i >= 0) g_items[i].state = 101; }
        else { i = out914("Radio Transceiver", "veryfineradio", op); if (i >= 0) g_items[i].state = 101; }
    } else if (NAME("SCP-513")) {
        if (rough) {
            /* the bell is gone, and SCP-513-1 with it */
            int i;
            snd_play(snd_get("SCP/513/914Refine"), 1.0f, 0, 0);
            for (i = 0; i < g_nnpcs; i++)
                if (g_npcs[i].alive && g_npcs[i].type == NPC_5131) npc_remove(i);
            junk914(0, 0.2f, 0.8f, op);
        } else
            out914("SCP-513", "scp513", op);
    } else if (NAME("Some SCP-420-J") || NAME("Cigarette")) {
        /* (it comes out beside the booth: x + 1.5, y + 0.5, z + 1) */
        vec3 o2 = v3add(op, v3(1.5f, 0.5f, 1.0f));
        if (rough) junk914(0, 0.2f, 0.8f, op);
        else if (one) out914("Cigarette", "cigarette", o2);
        else if (fine) out914("Joint", "420s", o2);
        else out914("Smelly Joint", "420s", o2);
    } else if (NAME("9V Battery") || NAME("18V Battery") || NAME("Strange Battery")) {
        if (rough) junk914(0, 0.2f, 0.8f, op);
        else if (one) out914("18V Battery", "18vbat", op);
        else out914("Strange Battery", "killbat", op);
    } else if (NAME("ReVision Eyedrops") || NAME("RedVision Eyedrops") || NAME("Eyedrops")) {
        if (rough) junk914(0, 0.2f, 0.8f, op);
        else if (one) out914("RedVision Eyedrops", "eyedrops", op);
        else if (fine) out914("Eyedrops", "fineeyedrops", op);
        else out914("Eyedrops", "supereyedrops", op);
    } else if (NAME("Hazmat Suit")) {
        if (rough) junk914(0, 0.2f, 0.8f, op);
        else if (one) out914("Hazmat Suit", "hazmatsuit", op);
        else out914("Hazmat Suit", "hazmatsuit2", op);
    } else if (NAME("Syringe")) {
        if (!strcmp(t, "syringe")) {
            if (rough) junk914(0, 0.07f, 1.0f, op);
            else if (one) out914("Small First Aid Kit", "finefirstaid", op);
            else if (fine) out914("Syringe", "finesyringe", op);
            else out914("Syringe", "veryfinesyringe", op);
        } else if (!strcmp(t, "finesyringe")) {
            if (setting == 0) junk914(0, 0.07f, 1.0f, op);
            else if (setting == 1) out914("First Aid Kit", "firstaid", op);
            else if (one) out914("Blue First Aid Kit", "firstaid2", op);
            else out914("Syringe", "veryfinesyringe", op);
        } else {
            if (!vfine) out914("Electronical components", "misc", op);
            else {
                /* SCP-008: an infected one climbs out */
                int i = npc_create(NPC_008, op, 0);
                if (i >= 0) g_npcs[i].state = 2;
            }
        }
    } else if (NAME("SCP-500-01") || NAME("Upgraded pill") || NAME("Pill")) {
        if (rough) { junk914(0, 0.2f, 0.8f, op); return; }     /* (the pill stays in the intake) */
        if (one) out914("Pill", "pill", op);
        else if (fine) {
            int i, have427 = 0;
            for (i = 0; i < g_nitems; i++)
                if (g_items[i].alive && !strcmp(g_itpl[g_items[i].tmpl].temp, "scp427")) have427 = 1;
            if (!have427) out914("SCP-427", "scp427", op);
            else out914("Upgraded pill", "scp500death", op);
        } else
            out914("Upgraded pill", "scp500death", op);
    } else if (!strcmp(t, "cup")) {
        /* the same drink: 1:1 the colour inverted, fine stronger (state 1), very fine twice as strong (state 2)
         * and 1 in 5 explodes */
        int i, c;
        if (rough) junk914(0, 0.2f, 0.8f, op);
        else if ((i = out914("cup", "cup", op)) >= 0) {
            Item *c2 = &g_items[i];
            it = &g_items[k];
            c2->state2 = it->state2;
            c2->alpha = it->alpha;
            for (c = 0; c < 3; c++) {
                float v = (float)it->rgb[c];
                if (one) v = 255.0f - v;
                else if (fine) v *= Rnd(0.9f, 1.1f);
                else v *= Rnd(0.5f, 1.5f);
                c2->rgb[c] = (unsigned char)clampi((int)v, 0, 255);
            }
            if (fine) c2->state = 1.0f;
            if (vfine) {
                c2->state = maxf(c2->state * 2.0f, 2.0f);
                if (Rand(1, 5) == 1) scp294_explode();
            }
        }
    } else if (!strcmp(t, "paper")) {
        if (rough) junk914(7, 0.12f, 1.0f, op);
        else if (one) {
            static const char *const d[6] = { "Document SCP-106", "Document SCP-079", "Document SCP-173", "Document SCP-895", "Document SCP-682", "Document SCP-860" };
            out914(d[Rand(0, 5)], "paper", op);
        } else
            out914("Origami", "misc", op);
    } else {
        move914(it, op);
        return;
    }
#undef NAME
    item_remove(k);
}

static void ev_914(Event *e)
{
    WDoor *in = NULL, *out = NULL;
    int di, setting = (int)e->state2, look = 0;
    vec3 intake = rp(e, -712, 128, 640), output = rp(e, 728, 128, 640);
    vec3 keyp = rp(e, 0, 190, 374), knobp = rp(e, 0, 230, 374);
    float yaw = world_room_yaw(G.w, e->room);
    if (G.pl.room != e->room && e->state == 0) return;
    if (!g_914key) { g_914key = model_get("914key"); g_914knob = model_get("914knob"); }
    for (di = 0; di < G.w->ndoors; di++) {
        WDoor *d = &G.w->doors[di];
        if (d->room == e->room && d->dir != DOOR_914 && d->open && G.pl.room == e->room) { achv_give(ACHV_914); e->npc[5] = 1; }   /* (RoomDoors[2]) */
        if (d->room != e->room || d->dir != DOOR_914) continue;
        if (v3dist_xz(d->pos, intake) < v3dist_xz(d->pos, output)) in = d;
        else out = d;
    }
    if (e->npc[5] == 1 && G.pl.room == e->room) g_music_want = "914";   /* (ShouldPlay = 22; npc[5]: opened) */
    if (e->state3 == 0) { e->state2 = 2; setting = 2; e->state3 = 1; }
#ifndef __vita__
    {
        /* PC tests: SCP_914="setting;name,temp;name,temp" puts those into the intake and winds the key */
        static int done;
        const char *dbg = getenv("SCP_914");
        if (dbg && !done && G.pl.room == e->room) {
            char one[100], name[64], temp[32];
            const char *p = strchr(dbg, ';');
            done = 1;
            e->state2 = (float)clampi(atoi(dbg), 0, 4);
            setting = (int)e->state2;
            while (p && *p) {
                size_t n;
                p++;
                n = strcspn(p, ";");
                if (n >= sizeof(one)) n = sizeof(one) - 1;
                memcpy(one, p, n);
                one[n] = 0;
                p += n;
                if (sscanf(one, "%63[^,],%31s", name, temp) == 2) item_create(name, temp, v3add(intake, v3(Rnd(-0.3f, 0.3f), 0, Rnd(-0.3f, 0.3f))));
            }
            e->state = 1;
        }
    }
#endif
    /* the key and the knob: look at them and press X */
    if (e->state == 0 && G.pl.room == e->room && !G.in_menu) {
        vec3 eye, fwd;
        float p, y, r;
        player_camera(&eye, &p, &y, &r);
        fwd = m4_dir(m4_entity(v3(0, 0, 0), p, y, 0, 1, 1, 1), v3(0, 0, 1));
        if (v3dist(eye, knobp) < 1.0f && v3dot(v3norm(v3sub(knobp, eye)), fwd) > 0.92f) look = 2;
        else if (v3dist(eye, keyp) < 1.0f && v3dot(v3norm(v3sub(keyp, eye)), fwd) > 0.92f) look = 1;
        if (look) {
            char buf[64];
            snprintf(buf, sizeof(buf), look == 2 ? "X  turn the knob  (%s)" : "X  wind the key  (%s)", k914[setting]);
            extern void hud_prompt(const char *);
            hud_prompt(buf);
            hud_hand(3, knobp);
            if (G.in.pressed & BTN_CROSS) {
                if (look == 2) { e->state2 = (float)((setting + 1) % 5); snd_play(snd_get("Interact/LeverFlip"), 0.6f, 0, 0); }
                else {
                    int k, any = 0;
                    for (k = 0; k < g_nitems; k++)
                        if (g_items[k].alive && !g_items[k].picked && v3dist_xz(g_items[k].pos, intake) < 200.0f * RS) any = 1;
                    if (v3dist_xz(G.pl.pos, intake) < 170.0f * RS) any = 1;
                    if (any) {
                        e->state = 1;
                        e->ch[0] = snd_play3d(snd_get("SCP/914/Refining"), knobp, 10.0f, 1.0f, 0);
                        snd_play3d(snd_get("SCP/914/DoorClose"), output, 10.0f, 1.0f, 0);
                    }
                }
            }
        }
    }
    if (e->state > 0) {
        e->state += G.fps_factor;
        if (out) out->open = 0;
        if (e->state > 70.0f * 2.0f && in && in->open) { in->open = 0; snd_play3d(snd_get("SCP/914/DoorClose"), intake, 10.0f, 1.0f, 0); }
        if (v3dist_xz(G.pl.pos, intake) < 170.0f * RS) {
            if (setting <= 1 && e->state > 70.0f * 2.6f && e->state - G.fps_factor < 70.0f * 2.6f) snd_play(snd_get("SCP/914/PlayerDeath"), 1, 0, 0);
            if (e->state > 70.0f * 3.0f) G.pl.blink_timer = -10.0f;
        }
        if (e->state > 70.0f * 12.0f) {
            int k, n = g_nitems;
            for (k = 0; k < n; k++) {
                Item *it = &g_items[k];
                if (!it->alive || it->picked || v3dist_xz(it->pos, intake) >= 180.0f * RS) continue;
                use914(k, setting, v3add(output, v3(Rnd(-0.1f, 0.1f), 0, Rnd(-0.1f, 0.1f))));
            }
            for (k = 0; k < g_nitems; k++)
                if (g_items[k].alive && !g_items[k].picked && v3dist_xz(g_items[k].pos, output) < 1.0f)
                    plat_log("914: out comes %s (%s)", item_name(&g_items[k]), g_itpl[g_items[k].tmpl].temp);
            if (v3dist_xz(G.pl.pos, intake) < 160.0f * RS) {
                switch (setting) {
                case 0:
                    player_kill("\"A heavily mutilated corpse found inside the output booth of SCP-914. DNA testing identified the corpse as Class D Subject D-9341. The subject had obviously been \"refined\" by SCP-914 on the \"Rough\" setting, but we are still confused as to how he ended up inside the intake booth and who or what wound the key.\"");
                    break;
                case 1:
                    G.pl.injuries = 4.0f;
                    player_msg("You notice countless small incisions all around your body. They are bleeding heavily.", 8);
                    break;
                case 2: G.set.invert_y = !G.set.invert_y; break;
                default: G.pl.superman = 1; break;
                }
                G.pl.blur_timer = 1000;
                player_teleport(v3add(output, v3(0, 1.0f, 0)));
            }
            if (in) in->open = 1;
            if (out) out->open = 1;
            snd_play3d(snd_get("SCP/914/DoorOpen"), intake, 10.0f, 1.0f, 0);
            snd_play3d(snd_get("SCP/914/DoorOpen"), output, 10.0f, 1.0f, 0);
            e->state = 0;
        }
    }
    e->timer = curve_value(k914_angle[(int)e->state2], e->timer, 20.0f);
    e->state3 = e->state > 0 && e->state < 70.0f * 6.0f ? 2 : 1;
    (void)yaw;
}

void events_draw_914(void)
{
    int i = event_find("914");
    Event *e;
    ModelLight l;
    mat4 xf;
    float yaw;
    if (i < 0 || !g_914key) return;
    e = &g_events[i];
    if (G.w->rooms[e->room].dist > 6.0f) return;
    yaw = world_room_yaw(G.w, e->room);
    world_model_light(G.w, rp(e, 0, 200, 374), &l);
    xf = m4_entity(rp(e, 0, 190, 374), 0, yaw, e->state3 == 2 ? 180.0f : 0.0f, 1, 1, 1);
    model_draw(g_914key, &xf, &l);
    xf = m4_entity(rp(e, 0, 230, 374), 0, yaw, e->timer, 1, 1, 1);
    model_draw(g_914knob, &xf, &l);
}

/* ---- the gates: elevators up to the surface, then the end ---- */


/* rides an elevator: standing inside (local point a of room ra) for 2 s moves the player to b of room rb */
static void elevator_ride(Event *e, int ra, float ax, float ay, float az, int rb, float bx, float by, float bz)
{
    vec3 in = world_room_point(G.w, ra, ax, ay, az);
    if (rb < 0) return;
    if (e->state2 == 0) {
        if (v3dist_xz(G.pl.pos, in) < 0.9f && fabsf(G.pl.pos.y - in.y) < 1.5f) {
            e->timer += G.fps_factor;
            if (e->timer > 70.0f * 2.0f) {
                int d = world_door_near(G.w, in, 2.5f);
                if (d >= 0) world_door_set(G.w, d, 0, 1);
                e->ch[0] = snd_play(snd_get("General/Elevator/Moving"), 1.0f, 0, 0);
                e->state2 = 1;
                e->timer = 0;
                world_pin_room(G.w, rb, 1);
            }
        } else
            e->timer = 0;
        return;
    }
    if (e->state2 == 1) {
        /* SCP-096 after the player: instead of the ride, it slams the elevator's door open (Update096ElevatorEvent) */
        int k;
        for (k = 0; k < g_nnpcs; k++)
            if (g_npcs[k].alive && g_npcs[k].type == NPC_096 && g_npcs[k].state != 0 && g_npcs[k].state != 5) {
                ch_stop(e->ch[0]);
                world_pin_room(G.w, rb, 0);
                e->state2 = 10;
                e->timer = 0;
                break;
            }
    }
    if (e->state2 == 10) {
        int d = world_door_near(G.w, in, 2.5f), k;
        float before = e->timer;
        Npc *n96 = NULL;
        for (k = 0; k < g_nnpcs; k++)
            if (g_npcs[k].alive && g_npcs[k].type == NPC_096) n96 = &g_npcs[k];
        if (d < 0 || !n96) return;
        if (before == 0) {
            WDoor *w = &G.w->doors[d];
            vec3 back = yaw_dir(point_yaw(in, w->pos));
            w->locked = 1;
            npc_teleport(n96, v3(w->pos.x + back.x * 0.5f, w->pos.y + 1.0f, w->pos.z + back.z * 0.5f));
            n96->yaw = point_yaw(n96->pos, in);
            n96->state = 6;
            n96->frame = 0;
            e->ch[1] = snd_play(snd_get("SCP/096/ElevatorSlam"), 1.0f, 0, 0);
        }
        e->timer += G.fps_factor * 1.4f;
#define CROSS(t) (before <= 70.0f * (t) && e->timer > 70.0f * (t))
        if (CROSS(1.9f)) G.pl.camera_shake = 7.0f;
        if (CROSS(4.2f) || CROSS(5.9f) || CROSS(8.1f)) G.pl.camera_shake = 1.0f;
        if (CROSS(7.25f)) {
            WDoor *w = &G.w->doors[d];
            G.pl.camera_shake = 1.0f;
            w->fastopen = 1;
            w->open = 1;
            n96->state = 4;
            n96->last_seen = 1;
        }
#undef CROSS
        if (e->timer <= 70.0f * 8.1f) G.w->doors[d].openstate = minf(G.w->doors[d].openstate, 20.0f);
        return;
    }
    e->timer += G.fps_factor;
    if (e->state2 == 1 && e->timer > 70.0f * 5.0f) {
        vec3 out = world_room_point(G.w, rb, bx, by, bz);
        world_stream(G.w, out, 1, NULL);
        player_teleport(v3add(out, v3(0, 0.3f, 0)));
        snd_play(snd_get("General/Elevator/Beep"), 1.0f, 0, 0);
        {
            int d = world_door_near(G.w, out, 2.5f);
            if (d >= 0) world_door_set(G.w, d, 1, 1);
        }
        world_pin_room(G.w, rb, 0);
        e->state2 = 2;
    }
}

static void ev_gate_a(Event *e)
{
    /* Gate A's entrance: the elevator goes up to the surface (room gatea, off the grid) */
    int ga = G.w->map->gatea_room;
    if (G.pl.room == e->room) gate_door(e, 0, -360);
    if (G.pl.room == e->room && (e->state2 < 2 || e->state2 == 10) && e->state3 > 0) elevator_ride(e, e->room, 4.125f, 0.375f, 2.0f, ga, 7.25f, 0.375f, -0.25f);
    if (ga >= 0 && G.pl.room == ga) endings_gatea(ga);
}

static void ev_gate_b(Event *e)
{
    /* Gate B (exit1): the elevator in the room takes the player up to the surface */
    if (G.pl.room != e->room) return;
    gate_door(e, 0, -320);
    if ((e->state2 < 2 || e->state2 == 10) && e->state3 > 0) elevator_ride(e, e->room, 720.0f * RS, 0.3f, 1744.0f * RS, e->room, -5424.0f * RS, 10784.0f * RS + 0.3f, -1068.0f * RS);
    if (G.pl.pos.y > G.w->rooms[e->room].off.y + 1040.0f * RS) endings_exit1(e->room);
}


/* =========================================================================================================
 * Smaller room events (UpdateEvents.bb): ducks, SCP-372's room, the archive's keycard, SCP-173 and SCP-106
 * appearances in the pits, pipes and servers, the gas test room with SCP-1048, the blackout tunnel...
 * ========================================================================================================= */

static int eyes_shut(void) { return G.pl.blink_timer < -8.0f && G.pl.blink_timer > -12.0f; }

static vec3 eye_now(void)
{
    vec3 e;
    float p, y, r;
    player_camera(&e, &p, &y, &r);
    return e;
}

/* a static prop (models/<name>.scm), lit by the room */
static void draw_prop(const char *name, vec3 p, float pitch, float yaw, float roll, float s)
{
    ModelLight l;
    mat4 xf;
    Model *m = model_get(name);
    if (!m) return;
    world_model_light(G.w, p, &l);
    xf = m4_entity(p, pitch, yaw, roll, s, s, s);
    model_draw(m, &xf, &l);
}

/* The props the events draw (draw_prop and their own model_get: the ducks, the pipes, SCP-1123's doors, the
 * cameras, the levers, SCP-012's and SCP-079's rooms...) read at the loading screen: each was read off the memory
 * card, its textures too, in the frame it first came into view (the bench tour met a dozen of them). 1.5 MB of
 * models and their textures, kept as before (models are never freed). The intro's own only with the intro. */
void events_preload(void)
{
    static const char *const k[] = {
        "duck1", "duck2", "duck3", "room2gw_pipes", "room3gw_pipes", "medibay_props", "room2tesla_caution",
        "forestdoor", "forestdoorframe", "008_2", "monitor", "cambase", "camhead", "lightcone", "pdpillar",
        "leverbase", "leverhandle", "button", "room1062", "monitor_checkpoint", "monitor_checkpoint_scr", "fan",
        "room012_2", "room012_3a", "room012_3b", "room012_3c", "room012_3d", "079", "914key", "914knob",
        "173box", "682arm", "items/cupliquid",
    };
    static const char *const ki[] = { "173_2", "intro_labels", "introdesk", "introdrawer" };
    size_t i;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) model_get(k[i]);
    if (G.intro)
        for (i = 0; i < sizeof(ki) / sizeof(ki[0]); i++) model_get(ki[i]);
}

static Event *room_event(int ri, const char *name)
{
    int i;
    for (i = 0; i < g_nevents; i++)
        if (g_events[i].room == ri && !strcmp(g_events[i].name, name)) return &g_events[i];
    return NULL;
}

/* ---- pj: SCP-372's containment room; walking in lets it out ---- */
static void ev_pj(Event *e)
{
    if (G.pl.room != e->room || e->state != 0) return;
    if (v3dist(G.pl.pos, G.w->rooms[e->room].off) < 2.5f) {
        char rel[32];
        int k;
        snprintf(rel, sizeof(rel), "SCP/372/Rustle%d", Rand(0, 2));
        snd_play(snd_get(rel), 1.0f, 0, 0);
        k = npc_create(NPC_372, v3(0, 0, 0), 0);
        if (k >= 0) { g_npcs[k].idle = 1; g_npcs[k].hidden = 1; }
        e->state = 1;
        e->active = 0;
    }
}

/* ---- room1archive: the archive's door wants a random keycard level (1-3) ---- */
static void ev_room1archive(Event *e)
{
    int di;
    if (e->state == 0) e->state = (float)Rand(1, 3);
    if (G.w->rooms[e->room].dist > 8.0f) return;
    di = world_door_near(G.w, rp(e, 0, 0, -528), 0.6f);
    if (di >= 0) G.w->doors[di].keycard = (int)e->state;
}

/* ---- room2offices2: the rubber duck that is somewhere else every time the player blinks ---- */
static const float k_duck_spots[4][3] = { { -808, -72, -40 }, { -488, 160, 700 }, { -488, 160, -668 }, { -572, 350, -4 } };

static void ev_room2offices2(Event *e)
{
    if (e->state2 == 0) e->state2 = (float)Rand(1, 4);
    if (G.pl.room == e->room && eyes_shut()) {
        e->state2 = (float)Rand(1, 4);
        e->state3 = Rnd(0.0f, 360.0f);
    }
}

static void draw_ducks(void)
{
    int ri;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        const char *n;
        if (G.w->rooms[ri].dist > 6.0f || !world_room_ready(G.w, ri)) continue;
        n = world_room_name(G.w, ri);
        if (!strcmp(n, "room2offices2")) {
            Event *e = room_event(ri, "room2offices2");
            int s = e && e->state2 >= 1 ? (int)e->state2 - 1 : ri % 4;
            const float *k = k_duck_spots[s];
            draw_prop("duck3", world_room_point_rs(G.w, ri, k[0], k[1], k[2]), 0, world_room_yaw(G.w, ri) + (e ? e->state3 : 0.0f), 0, 1.0f);
        } else if (!strcmp(n, "room3servers")) {
            Event *e = room_event(ri, "room3servers");
            vec3 p = world_room_point_rs(G.w, ri, 928, -608, 704);
            p.y += 0.05f + (e ? sinf((e->state + 270.0f) * DEG2RAD) * 0.05f : -0.05f);
            draw_prop("duck2", p, 0, e && e->timer != 0 ? e->timer : world_room_yaw(G.w, ri), 0, 1.0f);
        } else if (!strcmp(n, "room3pit")) {
            Event *e = room_event(ri, "room3pitduck");
            vec3 p;
            if (!e || G.pl.room != ri) continue;
            p = world_room_point_rs(G.w, ri, 704, 112, -416);
            draw_prop("duck1", p, 0, point_yaw(p, G.w->rooms[ri].off), 0, 1.0f);
        }
    }
}

/* ---- room2offices3: the door upstairs closes behind the player's back after a while ---- */
static void ev_room2offices3(Event *e)
{
    int di;
    if (G.pl.room != e->room) return;
    e->state += G.fps_factor;
    if (e->state <= 700.0f) return;
    di = world_door_near(G.w, rp(e, -1056, 384, 290), 0.6f);
    if (di < 0) { e->active = 0; return; }
    if (v3dist(G.w->doors[di].pos, G.pl.pos) > 0.5f && !gfx_sphere_visible(v3add(G.w->doors[di].pos, v3(0, 1.0f, 0)), 1.0f)) {
        world_door_set(G.w, di, 0, 1);
        e->active = 0;
    }
}

/* ---- room2pit (and room2_4): SCP-173 waits further down the corridor ---- */
static void ev_room2pit(Event *e)
{
    Npc *n = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    float d = room_cdist(e->room);
    vec3 eye, o6;
    if (!n || n->idle != 0 || d >= 8.0f || d <= 0.0f || !world_room_ready(G.w, e->room)) return;
    eye = eye_now();
    o6 = rp(e, 640, 8, -896);
    if (!world_visible(G.w, v3add(n->pos, v3(0, 0.3f, 0)), eye) && !world_visible(G.w, v3add(o6, v3(0, 0.3f, 0)), eye)) {
        npc_teleport(n, v3(o6.x, G.w->rooms[e->room].off.y + 0.5f, o6.z));
        e->active = 0;
    }
}

/* ---- room2pit106: SCP-106 stands in the pit below the catwalk, watching ---- */
static void ev_room2pit106(Event *e)
{
    Npc *n = g_n106 >= 0 ? &g_npcs[g_n106] : NULL;
    float ms = (float)fmod(G.time * 1000.0, 720000.0);
    vec3 p;
    if (!n || G.contained_106 || n->state <= 0) return;
    if (e->state == 0) { if (G.pl.room == e->room) e->state = 1; return; }
    e->state += G.fps_factor;
    p = rp(e, -864, -400, -632);
    n->yaw = point_yaw(p, eye_now()) + sinf(ms / 20.0f * DEG2RAD) * 6.0f;
    n->pos = v3add(p, v3scale(yaw_dir(n->yaw), sinf(ms / 15.0f * DEG2RAD) * 0.06f));
    n->idle = 1;
    n->hidden = 0;
    npc_animate(n, 334, 494, 0.3f, 1);
    if (e->state > 800.0f && G.pl.blink_timer < -5.0f) { n->idle = 0; e->active = 0; }
}

/* ---- room2pipes106: SCP-106 walks across the pipe corridor, looks around and leaves (or sees the player) ---- */
static void ev_room2pipes106(Event *e)
{
    Npc *n = g_n106 >= 0 ? &g_npcs[g_n106] : NULL;
    float before, len, y;
    vec3 a, b;
    if (!n || G.contained_106) return;
    if (e->state == 0) { if (G.pl.room == e->room) e->state = 1; return; }
    before = e->state;
    e->state += G.fps_factor * 0.7f;
    a = rp(e, 368, 0, 0);
    b = rp(e, -368, 0, 0);
    len = v3dist(a, b);
    y = G.pl.pos.y - 0.15f;
    if (e->state < 50.0f) {
        n->idle = 1;
        n->yaw = point_yaw(a, b);
        n->pos = v3add(a, v3scale(yaw_dir(n->yaw), len * 0.5f * (e->state / 50.0f)));
        npc_animate(n, 284, 333, 0.02f * 35.0f, 1);
    } else if (e->state < 200.0f) {
        n->idle = 1;
        npc_animate(n, 334, 494, 0.2f, 1);
        n->pos = v3scale(v3add(a, b), 0.5f);
        n->yaw = curve_angle(e->state, n->yaw, 30.0f);
        if (v3dist(n->pos, G.pl.pos) < 4.0f && wrap_angle(point_yaw(n->pos, G.pl.pos) - n->yaw) < 80.0f) {
            n->state = -11.0f;
            n->idle = 0;
            snd_play(horror_snd(10), 1.0f, 0, 0);
            e->state = 260.0f;
        }
    } else if (e->state < 250.0f) {
        n->idle = 1;
        n->yaw = point_yaw(a, b);
        n->pos = v3add(a, v3scale(yaw_dir(n->yaw), len * ((e->state - 150.0f) / 100.0f)));
        npc_animate(n, 284, 333, 0.02f * 35.0f, 1);
    }
    n->pos.y = y;
    n->hidden = 0;
    if (before / 250.0f <= 0.3f && e->state / 250.0f > 0.3f) {
        Decal *d = decal_create(0, rp(e, 224, 192, 0), 0, world_room_yaw(G.w, e->room) - 90.0f, Rnd(0.0f, 360.0f), 0.1f, 0.01f);
        snd_play(horror_snd(6), 1.0f, 0, 0);
        G.pl.blur_timer = 800;
        d->alpha_change = 0.005f;
        d->size_change = 0.003f;
        d->lifetime = 90000;
    }
    if (before / 250.0f <= 0.65f && e->state / 250.0f > 0.65f) {
        Decal *d = decal_create(0, rp(e, -224, 192, 0), 0, world_room_yaw(G.w, e->room) + 90.0f, Rnd(0.0f, 360.0f), 0.1f, 0.01f);
        d->alpha_change = 0.005f;
        d->size_change = 0.003f;
        d->lifetime = 90000;
    }
    if (e->state > 250.0f) { n->idle = 0; e->active = 0; }
}

/* ---- room2poffices2: Dr. L's office: the locked door opens by itself; inside, SCP-106 breathes ---- */
static void ev_room2poffices2(Event *e)
{
    int di;
    if (G.pl.room != e->room) return;
    if (e->state == 0) {
        WDoor *d;
        di = world_door_near(G.w, rp(e, -432, 0, 0), 0.6f);
        if (di < 0) return;
        d = &G.w->doors[di];
        if (d->open) {
            if (d->openstate >= 180.0f) { e->state = 1; snd_play(horror_snd(5), 1.0f, 0, 0); }
        } else if (v3dist(G.pl.pos, d->pos) < 1.5f && G.remote_door_on)
            d->open = 1;
    } else {
        vec3 o = rp(e, -808, 0, -72);
        o.y = G.w->rooms[e->room].off.y + 1.0f;
        if (v3dist(o, G.pl.pos) < 2.0f) {
            G.pl.heartbeat_volume = curve_value(0.5f, G.pl.heartbeat_volume, 5.0f);
            G.pl.heartbeat_rate = curve_value(120.0f, G.pl.heartbeat_rate, 150.0f);
            e->ch[0] = loop3d(e->ch[0], "SCP/106/Breathing", o, 5.0f, 0.3f);
            if (g_n106 >= 0 && !G.contained_106) g_npcs[g_n106].state -= G.fps_factor * 3.0f;
        }
    }
}

/* ---- room2scps2: Emily Ross screams behind the locked door of the SCP-1499 room ---- */
static void ev_room2scps2(Event *e)
{
    vec3 o = rp(e, 576, 160, 632);
    int di;
    if (G.w->rooms[e->room].dist >= 15.0f) return;
    if (G.contained_106 || (g_n106 >= 0 && g_npcs[g_n106].state < 0)) e->state = 2;
    di = world_door_near(G.w, rp(e, 288, 0, 576), 0.6f);
    if (e->state < 2.0f) {
        if (e->state == 0) {
            Decal *d;
            e->ch[0] = snd_play3d(snd_get("Character/Scientist/EmilyScream"), o, 100.0f, 1.0f, 0);
            d = decal_create(0, v3(o.x, G.w->rooms[e->room].off.y + 2.0f * RS, o.z), 90, (float)Rand(0, 360), 0, 0.5f, 0.8f);
            d->fullbright = 1;
            e->state = 1;
        } else if (!ch_playing(e->ch[0])) {
            e->state = 2;
            if (di >= 0) G.w->doors[di].locked = 0;
        }
    } else {
        Decal *d;
        if (di >= 0) G.w->doors[di].locked = 0;
        d = decal_create(0, v3(o.x, G.w->rooms[e->room].off.y + 2.0f * RS, o.z), 90, (float)Rand(0, 360), 0, 0.5f, 0.8f);
        d->fullbright = 1;
        e->active = 0;
    }
}

/* ---- room2shaft: a dead guard at the bottom of the shaft; the elevator button does nothing ---- */
static void ev_room2shaft(Event *e)
{
    if (e->state == 0) {
        vec3 p = rp(e, 1344, -752, -384);
        int k = npc_create(NPC_GUARD, v3add(p, v3(0, 0.5f, 0)), world_room_yaw(G.w, e->room) + 180.0f);
        if (k >= 0) {
            g_npcs[k].frame = 286;
            g_npcs[k].is_dead = 1;
            g_npcs[k].event = (int)(e - g_events);
        }
        e->npc[0] = k;
        e->state = 1;
    }
    if (G.pl.room == e->room && look_at(rp(e, 1181, 180, -512), 1.0f)) {
        extern void hud_prompt(const char *);
        hud_prompt("X  call the elevator");
        hud_hand(1, rp(e, 1181, 180, -512));
        if (G.in.pressed & BTN_CROSS) {
            player_msg("The elevator appears to be broken.", 5);
            snd_play3d(snd_get("Interact/Button2"), rp(e, 1181, 180, -512), 5.0f, 1.0f, 0);
        }
    }
}

/* ---- room3pitduck: a rubber duck by the pit plays the saxophone when nobody is looking ---- */
static void ev_room3pitduck(Event *e)
{
    vec3 d;
    if (G.pl.room != e->room) return;
    d = rp(e, 704, 112, -416);
    if (!gfx_sphere_visible(v3add(d, v3(0, 0.05f, 0)), 0.08f)) {
        e->state += G.fps_factor;
        if (Rand(1, 200) == 1 && e->state > 300.0f) {
            e->state = 0;
            e->ch[0] = snd_play3d(snd_get("SCP/Joke/Saxophone"), d, 6.0f, 1.0f, 0);
        }
    } else if (ch_playing(e->ch[0])) {
        ch_stop(e->ch[0]);
        e->ch[0] = -1;
    }
}

/* ---- room3servers(2): SCP-173 waits down in the servers once; the floating duck turns to face the player ---- */
static void ev_room3servers(Event *e)
{
    static const float k_s1[3][3] = { { 736, -512, -400 }, { -552, -512, -528 }, { 736, -512, 272 } };
    static const float k_s2[3][3] = { { -504, -512, 271 }, { 628, -512, 271 }, { -532, -512, -877 } };
    int is2 = !strcmp(world_room_name(G.w, e->room), "room3servers2");
    Npc *n = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    if (G.pl.room != e->room) return;
    if (e->state3 == 0 && n && n->idle == 0 && G.pl.blink_timer < -10.0f) {
        const float *k = (is2 ? k_s2 : k_s1)[Rand(0, 2)];
        npc_teleport(n, v3add(rp(e, k[0], k[1], k[2]), v3(0, 0.3f, 0)));
        e->state3 = 1;
    }
    if (is2) return;
    if (eyes_shut()) {
        vec3 p = rp(e, 928, -608, 704);
        e->timer = point_yaw(p, eye_now());
    }
    if (e->state2 == 0) {
        e->state = curve_value(0, e->state, 15.0f);
        if (Rand(1, 800) == 1) e->state2 = 1;
    } else {
        e->state += G.fps_factor * 0.5f;
        if (e->state > 360.0f) e->state = 0;
        if (Rand(1, 1200) == 1) e->state2 = 0;
    }
}

/* ---- room4: SCP-049, chasing from far away, cuts through a four-way junction near the player ---- */
static void ev_room4(Event *e)
{
    int i;
    vec3 o = G.w->rooms[e->room].off;
    if ((float)G.time < e->timer) return;
    e->timer = (float)G.time + 5.0f;
    if (G.pl.room == e->room || v3dist_xz(G.pl.pos, o) >= 16.0f) return;
    for (i = 0; i < g_nnpcs; i++) {
        Npc *n = &g_npcs[i];
        if (!n->alive || n->type != NPC_049) continue;
        if (n->state == 2 && !n->idle && v3dist(n->pos, G.pl.pos) > 16.0f && world_room_ready(G.w, e->room)) {
            /* up on the catwalk (TFormVector 368, 528, 176) */
            vec3 p = rp(e, 368, 528, 176);
            npc_teleport(n, v3(p.x, p.y + 0.3f, p.z));
            n->npath = 0;
            n->path_status = 0;
            n->state = 4;
            n->state2 = 0;
            n->state3 = 0;
            e->active = 0;
        }
        break;
    }
}

/* ---- room4tunnels: a dead Class D in the junction ---- */
static void ev_room4tunnels(Event *e)
{
    float d = room_cdist(e->room);
    vec3 o = G.w->rooms[e->room].off;
    int k;
    if (d >= 10.0f || d <= 0.0f) return;
    k = npc_create(NPC_CLASSD, v3(o.x + 1.0f, o.y + 0.5f, o.z + 1.0f), world_room_yaw(G.w, e->room) - (float)Rand(20, 60));
    if (k >= 0) {
        npc_set_texture(&g_npcs[k], "body1");
        g_npcs[k].frame = 19;
        g_npcs[k].is_dead = 1;
    }
    e->active = 0;
}

/* ---- room2gw_b: a dead guard in the gateway, a broken pipe venting, the alarm ---- */
static void ev_room2gw_b(Event *e)
{
    Particle *p;
    if (G.w->rooms[e->room].dist >= 8.0f) return;
    if (e->state == 0) {
        vec3 c = rp(e, -156.825f, -37.3458f, 121.364f);
        int k = npc_create(NPC_GUARD, v3add(c, v3(0, 0.5f, 0)), point_yaw(c, G.w->rooms[e->room].off));
        if (k >= 0) {
            g_npcs[k].frame = 288;
            g_npcs[k].is_dead = 1;
            g_npcs[k].event = (int)(e - g_events);
        }
        e->npc[0] = k;
        e->state = 1;
    }
    p = particle_create(rp(e, 280, 345, -340), PT_SMOKE2, 0.2f, 0.0f, 10.0f);
    p->speed = 0.01f;
    particle_turn(p, -60.0f, world_room_yaw(G.w, e->room) - 90.0f);
    p->a_change = -0.02f;
    e->ch[0] = loop3d(e->ch[0], "Alarm/Alarm4", G.w->rooms[e->room].off, 5.0f, 1.0f);
}

/* ---- tunnel2: the lights go out; when they come back SCP-173 is standing in the corridor ---- */
static void ev_tunnel2(Event *e)
{
    Npc *n = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    float before = e->state;
    if (!n) return;
    if (G.pl.room == e->room) {
        if (n->idle > 1) { e->active = 0; return; }
        if (e->state == 0 && v3dist_xz(G.pl.pos, G.w->rooms[e->room].off) < 3.5f) {
            snd_play(snd_get("General/LightSwitch"), 1.0f, 0, 0);
            e->state = 1;
        }
    }
    if (e->state > 0 && e->state < 200.0f) {
        G.pl.blink_timer = -10.0f;
        if (e->state > 30.0f && before <= 30.0f) snd_play(snd_get("Ambient/General/Ambient3"), 1.0f, 0, 0);
        if (before <= 100.0f && e->state > 100.0f) {
            vec3 o = G.w->rooms[e->room].off;
            snd_play(snd_get("Ambient/General/Ambient6"), 1.0f, 0, 0);
            npc_teleport(n, v3(o.x, o.y + 0.6f, o.z));
            n->idle = 1;
        }
        g_light_blink = 1.0f;
        e->state += G.fps_factor;
    } else if (e->state != 0) {
        G.pl.blink_timer = G.pl.blink_freq;
        n->idle = 0;
        e->active = 0;
    }
}

/* ---- tunnel2smoke: a pipe bursts as the player walks by (the vents keep hissing) ---- */
static void ev_tunnel2smoke(Event *e)
{
    int i, z;
    if (G.pl.room != e->room || room_cdist(e->room) >= 3.5f) return;
    snd_play3d(snd_get("Room/TunnelBurst"), G.w->rooms[e->room].off, 10.0f, 1.0f, 0);
    for (i = 0; i < 2; i++) {
        /* tunnel2's Objects[0] and [1]: the pipes overhead */
        float lz = i == 0 ? 512.0f : -512.0f;
        Emitter *em = emitter_create(e->room, 0, 544, lz, 0);
        if (em) {
            emitter_angles(em, 90, 0);
            em->size = 0.05f;
            em->rand_angle = 10;
            em->speed = 0.06f;
            em->size_change = 0.007f;
        }
        for (z = 0; z < 7; z++) {
            Particle *p = particle_create(rp(e, 0, 448, lz), Rand(0, 0), 0.05f, -0.2f, 200.0f);
            p->speed = 0.06f;
            particle_turn(p, Rnd(0.0f, 360.0f), Rnd(0.0f, 360.0f));
            p->size_change = 0.008f;
            p->a_change = -0.008f;
        }
    }
    e->active = 0;
}

/* ---- testroom: SCP-1048 walks past behind the glass; downstairs, SCP-079 floods the chamber with gas ---- */
static void ev_testroom(Event *e)
{
    vec3 o6;
    if (G.pl.room != e->room) return;
    o6 = rp(e, 754, -1248, 0);
    if (e->state == 0) {
        /* the bear walks on the far side from the player: local z = -sign(player z) * 816 */
        vec3 o = G.w->rooms[e->room].off;
        float lx, lz;
        rot_xz(-world_room_yaw(G.w, e->room), G.pl.pos.x - o.x, G.pl.pos.z - o.z, &lx, &lz);
        e->state2 = lz == 0 ? -1.0f : (lz > 0 ? -1.0f : 1.0f);    /* the side */
        e->state3 = -720.0f;                                       /* local x */
        e->timer = 297;                                            /* frame */
        e->state = 1;
    }
    if (v3dist(G.pl.pos, o6) < 2.5f && e->state > 0) {
        int i, x, z;
        snd_play(snd_get("SCP/079/TestroomWarning"), 1.0f, 0, 0);
        for (x = 0, i = 0; x <= 1; x++)
            for (z = -1; z <= 1; z++, i++) {
                Emitter *em = emitter_create(e->room, -236.0f + 280.0f * (float)x, -700, 384.0f * (float)z, 0);
                if (!em) continue;
                emitter_angles(em, 90, 0);
                em->rand_angle = 5;
                em->speed = 0.042f;
                em->size_change = 0.0025f;
            }
        e->state = -e->state;
    }
    if (e->state3 > -1000.0f) {
        /* Animate2 284..295 at 0.3, MoveEntity 0, -0.008, 0 on the z-up model = forward along local +x */
        e->timer += 0.3f * G.fps_factor;
        if (e->timer < 284.0f || e->timer > 295.0f) e->timer = 284.0f + fmodf(maxf(e->timer - 284.0f, 0.0f), 11.0f);
        e->state3 += 0.008f / RS * G.fps_factor;
        if (fabsf(e->state3) > 725.0f && e->state3 > 0) {
            e->state3 = -1000.0f;
            e->state *= 2.0f;
        }
    }
    if (e->state == -2.0f) e->active = 0;
}

static void draw_testroom(void)
{
    static AnimModel *bear;
    static int tried;
    int i = event_find("testroom");
    Event *e;
    ModelLight l;
    mat4 xf;
    vec3 p;
    if (i < 0) return;
    e = &g_events[i];
    if (!e->active || G.pl.room != e->room || e->state == 0 || e->state3 <= -1000.0f) return;
    if (!tried) { tried = 1; bear = anim_get("1048"); }
    if (!bear) return;
    p = rp(e, e->state3, 0, 816.0f * e->state2);
    world_model_light(G.w, v3add(p, v3(0, 0.3f, 0)), &l);
    xf = m4_entity(p, -90.0f, world_room_yaw(G.w, e->room) - 90.0f, 0, 0.05f, 0.05f, 0.05f);
    anim_draw_tex(bear, e->timer, &xf, &l, NULL);
}

/* ---- medibay: an SCP-008 victim on the floor gets up once the lights flicker ---- */
static void ev_medibay(Event *e)
{
    Npc *n;
    if (G.pl.room == e->room && e->state == 0) {
        vec3 p = rp(e, -820, 0, -318.399f);
        e->npc[0] = npc_create(NPC_008, v3(p.x, G.w->rooms[e->room].off.y + 0.5f, p.z), world_room_yaw(G.w, e->room) - 90.0f);
        e->state = 1;
    }
    if (e->state == 0 || e->npc[0] < 0) return;
    n = &g_npcs[e->npc[0]];
    if (G.pl.room == e->room && v3dist(n->pos, G.pl.pos) < 1.2f && e->state2 == 0) {
        g_light_blink = 12.0f;
        snd_play(snd_get("General/LightSwitch"), 1.0f, 0, 0);
        e->state2 = G.fps_factor;
    }
    if (e->state2 > 0 && e->state2 < 70.0f * 4.0f) e->state2 += G.fps_factor;
    else if (e->state2 >= 70.0f * 4.0f && n->state == 0) n->state = 2;
}

/* props FillRoom loads with collisions (HIT_MAP): the medibay's beds, trolleys and cabinets (the collision
 * mesh is a 2300-triangle cut of the 18500 the model has; the drawn one keeps 8500) */
/* room2gw's broken door (FillRoom: the first room2gw that wins a coin toss): its second leaf wrecked, stuck
 * 120 RU open. (The toss comes from the seed here, so a loaded game gets the same room.) */
static void gw_broken_door(void)
{
    unsigned h = 2166136261u;
    const char *c;
    int ri;
    for (c = G.seed; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        int d;
        if (strcmp(world_room_name(G.w, ri), "room2gw")) continue;
        h = (h ^ (unsigned)ri) * 16777619u;
        if (!((h >> 7) & 1)) continue;
        d = world_door_near(G.w, world_room_point_rs(G.w, ri, 336, 0, 462), 0.6f);
        if (d >= 0) G.w->doors[d].stuck = 120.0f * RS;
#ifndef __vita__
        if (d >= 0 && getenv("SCP_GW_STUCK")) G.w->doors[d].stuck = (float)atof(getenv("SCP_GW_STUCK")) * RS;
#endif
        plat_log("events: room2gw %d has the broken door (%d)", ri, d);
        break;
    }
}

static void props_create(void)
{
    gw_broken_door();
    /* + the invisible hitboxes (EntityAlpha 0, HIT_MAP): Gate A's, SCP-372's chamber, room3storage's */
    static const char *const k[4][2] = { { "medibay", "medibay_coll" }, { "gatea", "gatea_hitbox1" }, { "roompj", "372_hb" },
                                         { "room3storage", "room3storage_hb" } };
    int i;
    for (i = 0; i < 4; i++) {
        int ri = world_find_room(G.w, k[i][0]);
        world_set_prop_coll(G.w, i, ri >= 0 ? k[i][1] : NULL, ri >= 0 ? G.w->rooms[ri].off : v3(0, 0, 0), ri >= 0 ? world_room_yaw(G.w, ri) : 0);
    }
}

static void draw_gw_pipes(void)
{
    int ri;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        const char *n;
        if (G.w->rooms[ri].dist > 6.0f || !world_room_ready(G.w, ri)) continue;
        n = world_room_name(G.w, ri);
        if (!strcmp(n, "room2gw") || !strcmp(n, "room2gw_b")) draw_prop("room2gw_pipes", G.w->rooms[ri].off, 0, world_room_yaw(G.w, ri), 0, 1.0f);
        else if (!strcmp(n, "medibay")) draw_prop("medibay_props", G.w->rooms[ri].off, 0, world_room_yaw(G.w, ri), 0, 1.0f);
        else if (!strncmp(n, "room2tesla", 10))     /* the caution sign on the floor (a hair up: no z-fighting) */
            draw_prop("room2tesla_caution", v3add(G.w->rooms[ri].off, v3(0, 0.004f, 0)), 0, world_room_yaw(G.w, ri), 0, 1.0f);
        else if (!strcmp(n, "room3gw")) draw_prop("room3gw_pipes", G.w->rooms[ri].off, 0, world_room_yaw(G.w, ri), 0, 1.0f);
    }
}

/* ---- room1lifts: the entrance zone's elevators are out of order ---- */
static void ev_room1lifts(Event *e)
{
    int i;
    if (G.pl.room != e->room) return;
    for (i = 0; i < 2; i++) {
        vec3 b = rp(e, i == 0 ? 96.0f : -96.0f, 160, 64);
        if (look_at(b, 1.0f)) {
            extern void hud_prompt(const char *);
            hud_prompt("X  call the elevator");
            hud_hand(1, b);
            if (G.in.pressed & BTN_CROSS) {
                player_msg("The elevator appears to be broken.", 5);
                snd_play3d(snd_get("Interact/Button2"), b, 5.0f, 1.0f, 0);
            }
        }
    }
}

static void draw_room1lifts(void)
{
    int ri;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        Event fake;
        if (G.w->rooms[ri].dist > 4.0f || strcmp(world_room_name(G.w, ri), "room1lifts")) continue;
        fake.room = ri;
        draw_button(&fake, 96, 160, 64, 0);
        draw_button(&fake, -96, 160, 64, 0);
    }
}

/* ---- room1162: SCP-1162, the hole in the wall. Put a hand in: an item from the inventory is swapped for
 * another; with empty pockets it takes something from the body (state: the nostalgia item 1-5, state2: the
 * slot, state3: 1 swap, 2 body horror, 3 nostalgia (3.1: with body horror)) ---- */
static int good_for_1162(const ItemTemplate *t)
{
    static const char *const k_ok[] = { "key1", "key2", "key3", "misc", "420", "cigarette", "vest", "finevest", "gasmask",
                                        "radio", "18vradio", "clipboard", "eyedrops", "nvgoggles" };
    int i;
    for (i = 0; i < (int)(sizeof(k_ok) / sizeof(k_ok[0])); i++)
        if (!strcmp(t->temp, k_ok[i])) return 1;
    if (strcmp(t->temp, "paper")) return 0;
    if (strstr(t->name, "Leaflet")) return 0;
    return !strstr(t->name, "Note") && !strstr(t->name, "Log");
}

static void unwear(int idx)
{
    const char *t = g_itpl[g_items[idx].tmpl].temp;
    if (strstr(t, "gasmask")) G.wearing_gasmask = 0;
    else if (strstr(t, "hazmat")) G.wearing_hazmat = 0;
    else if (strstr(t, "nvgoggles") || !strcmp(t, "supernv")) G.wearing_nvg = 0;
    else if (strstr(t, "vest")) G.wearing_vest = 0;
    else if (!strcmp(t, "scp714")) G.wearing_714 = 0;
    else if (!strcmp(t, "scp1499") || !strcmp(t, "super1499")) G.wearing_1499 = 0;
}

static void horror_1162(const char *msg)
{
    char rel[48];
    Decal *d = decal_floor(3, G.pl.pos, 0.6f, 0.75f);
    (void)d;
    G.pl.injuries += 5.0f;
    snprintf(rel, sizeof(rel), "SCP/1162/BodyHorrorExchange%d", Rand(1, 4));
    snd_play(snd_get(rel), 1.0f, 0, 0);
    G.pl.light_flash = 5.0f;
    if (G.pl.injuries > 15.0f) {
        str_copy(G.pl.death_msg, "A dead Class D subject was discovered within the containment chamber of SCP-1162. An autopsy revealed that his right lung was missing, which suggests interaction with SCP-1162.", sizeof(G.pl.death_msg));
        player_kill(NULL);
    } else
        player_msg(msg, 5);
}

static void exchange_snd(void)
{
    char rel[40];
    snprintf(rel, sizeof(rel), "SCP/1162/Exchange%d", Rand(0, 4));
    snd_play(snd_get(rel), 1.0f, 0, 0);
}

static void ev_room1162(Event *e)
{
    vec3 o = rp(e, 1012, 128, -640), pp = rp(e, 976, 128, -640);
    int i, can = 1, grabbed = 0;
    if (G.pl.room != e->room) return;
    e->state = 0;
    for (i = 0; i < g_nitems; i++)
        if (g_items[i].alive && !g_items[i].picked && v3dist(g_items[i].pos, o) < 0.75f) can = 0;
    if (can && v3dist(o, G.pl.pos) < 0.75f + 0.3f && !G.in_menu) {
        extern void hud_prompt(const char *);
        hud_prompt("X  reach into SCP-1162"); hud_hand(3, v3(0, 0, 0));
        if (G.in.pressed & BTN_CROSS) grabbed = 1;
    }
    if (grabbed) {
        e->state2 = (float)Rand(0, 9);
        if (g_inv[(int)e->state2] >= 0) e->state3 = 1;
        else
            for (i = 0; i < 10; i++) {
                int s = (i + (int)e->state2) % 10, empty = g_inv[s] < 0;
                if (!empty) e->state2 = (float)s;
                if (Rand(1, 8) == 1) {
                    static const char *const k_names[5] = { "Lost Key", "Disciplinary Hearing DH-S-4137-17092", "Coin", "Movie Ticket", "Old Badge" };
                    int k, exists = 0;
                    e->state3 = empty ? 3.1f : 3.0f;
                    e->state = (float)Rand(1, 5);
                    for (k = 0; k < g_nitems; k++)
                        if (g_items[k].alive && !strcmp(g_itpl[g_items[k].tmpl].name, k_names[(int)e->state - 1])) { exists = 1; break; }
                    if (exists) { e->state3 = 1; e->state = 0; break; }
                    if (!empty) break;
                } else {
                    if (empty) e->state3 = 2;
                    else { e->state3 = 1; break; }
                }
            }
    }
    if (e->state3 == 1.0f) {
        int slot = (int)e->state2, idx = g_inv[slot];
        const char *have = idx >= 0 ? g_itpl[g_items[idx].tmpl].temp : "";
        if (idx < 0) { e->state3 = 0; return; }
        for (i = 0; i < g_nitpl; i++) {
            const char *t = g_itpl[i].temp;
            int ok = 0;
            if (!good_for_1162(&g_itpl[i])) continue;
            /* (Blitz: "a Or b And c" is a Or (b And c)) */
            if (!strcmp(have, "key")) ok = !strcmp(t, "key1") || (!strcmp(t, "key2") && Rand(1, 2) == 1);
            else if (!strcmp(have, "paper") || !strcmp(have, "oldpaper")) ok = !strcmp(t, "paper") && Rand(1, 12) == 1;
            else if (strstr(have, "gasmask") || strstr(have, "hazmatsuit"))
                ok = !strcmp(t, "gasmask") || !strcmp(t, "gasmask3") || !strcmp(t, "supergasmask") || !strcmp(t, "hazmatsuit") ||
                     !strcmp(t, "hazmatsuit2") || (!strcmp(t, "hazmatsuit3") && Rand(1, 2) == 1);
            else if (!strcmp(have, "key1") || !strcmp(have, "key2") || !strcmp(have, "key3"))
                ok = !strcmp(t, "key1") || !strcmp(t, "key2") || !strcmp(t, "key3") || (!strcmp(t, "misc") && Rand(1, 6) == 1);
            else if (!strcmp(have, "vest") || !strcmp(have, "finevest")) ok = !strcmp(t, "vest") || !strcmp(t, "finevest");
            else ok = !strcmp(t, "misc") && Rand(1, 6) == 1;
            if (ok) {
                unwear(idx);
                item_remove(idx);
                item_create_tmpl(i, pp);
                achv_give(ACHV_1162);
                exchange_snd();
                e->state3 = 0;
                break;
            }
        }
    } else if (e->state3 == 2.0f) {
        for (i = 0; i < g_nitpl; i++)
            if (good_for_1162(&g_itpl[i]) && Rand(1, 6) == 1) {
                item_create_tmpl(i, pp);
                achv_give(ACHV_1162);
                e->state3 = 0;
                horror_1162("You feel a sudden overwhelming pain in your chest.");
                break;
            }
    } else if (e->state3 >= 3.0f) {
        static const char *const k_items[5][2] = { { "Lost Key", "key" }, { "Disciplinary Hearing DH-S-4137-17092", "oldpaper" },
                                                   { "Coin", "coin" }, { "Movie Ticket", "ticket" }, { "Old Badge", "badge" } };
        if (e->state3 < 3.1f) {
            int idx = g_inv[(int)e->state2];
            exchange_snd();
            if (idx >= 0) { unwear(idx); item_remove(idx); }
        } else {
            horror_1162("You notice something moving in your pockets and a sudden pain in your chest.");
            e->state2 = 0;
        }
        if (e->state >= 1 && e->state <= 5) item_create(k_items[(int)e->state - 1][0], k_items[(int)e->state - 1][1], pp);
        achv_give(ACHV_1162);
        e->state3 = 0;
    }
}

/* ---- 1048a: SCP-1048-A, the ear bear. It turns up in a "room2" corridor near the player while they blink;
 * get close and it shrieks; whoever is in the room when it does grows ears until they suffocate
 * (state: 1 idle, 2 shrieking, 3 dying; state2: the dying timer; state3: the clean-up timer; npc0: the bear) ---- */
static void ev_1048a(Event *e)
{
    Npc *n;
    if (e->npc[0] < 0 || e->state == 0) {
        vec3 o = G.w->rooms[e->room].off;
        if (G.pl.room != e->room && G.pl.blink_timer < -10.0f && v3dist_xz(G.pl.pos, o) < 16.0f && world_room_ready(G.w, e->room)) {
            int k = npc_create(NPC_1048A, v3(o.x, o.y + 0.1f, o.z), Rnd(0.0f, 360.0f));
            if (k < 0) return;
            g_npcs[k].gravity = 0;
            g_npcs[k].frame = 2;
            g_npcs[k].event = (int)(e - g_events);
            e->npc[0] = k;
            e->state = 1;
        }
        return;
    }
    n = &g_npcs[e->npc[0]];
    e->state3 = maxf(e->state3, 1.0f);
    if (e->state == 1) {
        npc_animate(n, 2, 395, 1.0f, 1);
        if (v3dist(G.pl.pos, n->pos) < 2.5f) e->state = 2;
    } else if (e->state == 2) {
        float prev = n->frame, vol;
        npc_animate(n, 2, 647, 1.0f, 0);
        if (prev <= 400.0f && n->frame > 400.0f) e->ch[0] = snd_play(snd_get("SCP/1048A/Shriek"), 1.0f, 0, 0);
        vol = maxf(1.0f - fabsf(prev - 600.0f) / 100.0f, 0.0f);
        G.pl.blur_timer = vol * 1000.0f;
        G.pl.camera_shake = vol * 10.0f;
        n->yaw = point_yaw(n->pos, G.pl.pos);
        if (prev > 646.0f) {
            if (G.pl.room == e->room) {
                e->state = 3;
                snd_play(snd_get("SCP/1048A/Growth"), 1.0f, 0, 0);
                player_msg("Something is growing all around your body.", 3);
            } else
                e->state3 = 70.0f * 30.0f;
        }
    } else if (e->state == 3) {
        float before = e->state2;
        e->state2 += G.fps_factor;
        G.pl.blur_timer = e->state2 * 2.0f;
        if (e->state2 > 250.0f && before <= 250.0f) {
            static const char *const k1[3] = { "Ears are growing all over your body.", "Ear-like organs are growing all over your body.",
                                               "Ears are growing all over your body. They are crawling on your skin." };
            player_msg(k1[Rand(0, 2)], 3);
        } else if (e->state2 > 600.0f && before <= 600.0f) {
            static const char *const k2[4] = { "It is becoming difficult to breathe.", "You have excellent hearing now. Also, you are dying.",
                                               "The ears are growing inside your body.", "\"Can't... Breathe...\"" };
            player_msg(k2[Rand(0, 3)], 5);
        }
        if (e->state2 > 70.0f * 15.0f) {
            str_copy(G.pl.death_msg, "A dead body covered in ears was found in [REDACTED]. Subject was presumably attacked by an instance of SCP-1048-A and suffocated to death by the ears. Body was sent for autopsy.", sizeof(G.pl.death_msg));
            player_kill(NULL);
            e->state = 4;
            e->active = 0;
            return;
        }
    }
    if (G.pl.room != e->room && e->state3 > 0) {
        e->state3 += G.fps_factor;
        if (e->state3 > 70.0f * 25.0f) { npc_remove(e->npc[0]); e->npc[0] = -1; e->active = 0; }
    }
}

/* ---- room3pit1048: SCP-1048 by the pit, drawing; it offers the player its drawing (state: 0 waiting, 1 getting
 * up, 2 holding it out; timer: its frame; state2: which drawing, 1-20) ---- */
static void ev_room3pit1048(Event *e)
{
    vec3 p;
    if (G.pl.room != e->room) return;
    p = rp(e, 704, 112, -416);
    if (e->timer == 0) { e->timer = 414; e->state2 = (float)Rand(1, 20); }
    if (e->state == 0) {
        if (v3dist(G.pl.pos, p) < 3.0f && gfx_sphere_visible(v3add(p, v3(0, 0.2f, 0)), 0.2f)) { e->state = 1; achv_give(ACHV_1048); }
    } else if (e->state == 1) {
        if (e->timer < 1 || e->timer > 205) e->timer = 1;
        e->timer = minf(e->timer + 0.5f * G.fps_factor, 205.0f);
        if (e->timer >= 205.0f) e->state = 2;
    } else if (e->state == 2) {
        e->timer += G.fps_factor;
        if (e->timer > 353.0f) e->timer = 205.0f + fmodf(e->timer - 353.0f, 148.0f);
        if (v3dist(G.pl.pos, p) < 1.5f) {
            extern void hud_prompt(const char *);
            hud_prompt("X  take the drawing"); hud_hand(3, v3(0, 0, 0));
            if (G.in.pressed & BTN_CROSS) {
                if (inv_count() >= 10) player_msg("You cannot carry any more items.", 5);
                else {
                    int k = item_create("Drawing", "paper", G.pl.pos);
                    if (k >= 0) { g_items[k].state = e->state2; item_give(k); }
                    snd_play(snd_get("Interact/PickItem0"), 0.8f, 0, 0);
                    e->state = 3;
                    e->active = 0;
                }
            }
        }
    }
}

static void draw_room3pit1048(void)
{
    static AnimModel *bear;
    static int tried;
    int i;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        ModelLight l;
        mat4 xf;
        vec3 p;
        if (strcmp(e->name, "room3pit1048") || !e->active || G.pl.room != e->room || e->timer == 0) continue;
        if (!tried) { tried = 1; bear = anim_get("1048pp"); }
        if (!bear) return;
        p = rp(e, 704, 112, -416);
        world_model_light(G.w, v3add(p, v3(0, 0.3f, 0)), &l);
        xf = m4_entity(p, -90.0f, point_yaw(p, G.pl.pos), 0, 0.05f, 0.05f, 0.05f);
        anim_draw_tex(bear, e->timer, &xf, &l, NULL);
    }
}

/* ---- room2storage: SCP-970, the recursive corridor. Walking out of either end puts the player back 1024 units,
 * the doors keep their states, and every loop something else changes (state: the loops; state2: the door lock
 * check timer; npc0: the corpse, npc1: the guard) ---- */
static int door970(Event *e, int i)
{
    static const float k_x[6] = { -1288, -760, -264, 264, 760, 1288 };
    return world_door_near(G.w, rp(e, k_x[i], 0, 0), 0.5f);
}

static void ev_room2storage(Event *e)
{
    vec3 o = G.w->rooms[e->room].off;
    float yaw = world_room_yaw(G.w, e->room), lx, lz;
    int i, moved = 0;
    if (G.pl.room == e->room) {
        int d1 = door970(e, 1), d4 = door970(e, 4);
        G.light_vol = minf(G.light_vol, G.temp_light_vol * 0.5f);   /* (LightVolume = TempLightVolume * 0.5: the dark corridors) */
        if (e->state2 <= 0) {
            int lock = 0;
            if (d1 >= 0) G.w->doors[d1].locked = 0;
            if (d4 >= 0) G.w->doors[d4].locked = 0;
            if ((g_n173 >= 0 && v3dist(G.pl.pos, g_npcs[g_n173].pos) < 8.0f) || (g_n106 >= 0 && !g_npcs[g_n106].hidden && v3dist(G.pl.pos, g_npcs[g_n106].pos) < 8.0f)) lock = 1;
            if (lock) {
                if (d1 >= 0) G.w->doors[d1].locked = 1;
                if (d4 >= 0) G.w->doors[d4].locked = 1;
            }
            e->state2 = 70.0f * 5.0f;
        } else
            e->state2 -= G.fps_factor;
        rot_xz(-yaw, G.pl.pos.x - o.x, G.pl.pos.z - o.z, &lx, &lz);
        if (lx > 730.0f * RS || lx < -730.0f * RS) {
            achv_give(ACHV_970);
            int dir = lx > 0 ? 1 : -1;
            float wx, wz;
            /* the doors on the side the player comes back to take the states of the ones they left */
            for (i = 1; i <= 2; i++) {
                int from = door970(e, dir > 0 ? i + 2 : i), to = door970(e, dir > 0 ? i : i + 2);
                if (from < 0 || to < 0) continue;
                G.w->doors[to].open = G.w->doors[from].open;
                G.w->doors[to].openstate = G.w->doors[from].openstate;
                G.w->doors[from].open = 0;
                G.w->doors[from].openstate = 0;
            }
            rot_xz(yaw, -(float)dir * 1024.0f * RS, 0, &wx, &wz);
            G.pl.pos.x += wx;
            G.pl.pos.z += wz;
            for (i = 0; i < g_nitems; i++) {
                Item *it = &g_items[i];
                float ix, iz;
                if (!it->alive || it->picked || v3dist(it->pos, G.pl.pos) > 6.0f) continue;
                rot_xz(-yaw, it->pos.x - o.x, it->pos.z - o.z, &ix, &iz);
                if (ix > 264.0f * RS || ix < -264.0f * RS) {
                    float sx, sz;
                    rot_xz(yaw, (ix > 0 ? -1.0f : 1.0f) * 1024.0f * RS, 0, &sx, &sz);
                    it->pos.x += sx;
                    it->pos.z += sz;
                }
            }
            moved = 1;
        }
    }
    if (moved) {
        int k;
        e->state += 1;
        switch ((int)e->state) {
        case 2:
            k = Rand(1, 10);
            if (k < 10 && g_inv[k] >= 0) { unwear(g_inv[k]); item_remove(g_inv[k]); }
            break;
        case 5: G.pl.injuries += 0.3f; break;
        case 10: decal_create(3, v3add(rp(e, 0, 0, -760), v3(0, 0.0005f, 0)), 90, Rnd(0.0f, 360.0f), 0, 0.5f, 1.0f); break;
        case 14:
            for (k = 0; k < 10; k++) {
                int idx = g_inv[k];
                if (idx >= 0 && !strcmp(g_itpl[g_items[idx].tmpl].temp, "paper")) {
                    int t;
                    item_remove(idx);
                    for (t = 0; t < g_nitpl; t++)
                        if (!strcmp(g_itpl[t].temp, "paper") && Rand(1, 6) == 1) {
                            int ni = item_create_tmpl(t, G.pl.pos);
                            if (ni >= 0) item_give(ni);
                            break;
                        }
                    break;
                }
            }
            break;
        case 18: item_create("Strange Note", "paper", rp(e, -344, 176, 272)); break;
        case 25: {
            vec3 p = rp(e, 0, 0, -760);
            e->npc[0] = npc_create(NPC_CLASSD, v3(p.x, o.y + 0.35f, p.z), yaw - 200.0f);
            if (e->npc[0] >= 0) {
                Npc *n = &g_npcs[e->npc[0]];
                npc_set_texture(n, "corpse");
                n->frame = 80;
                n->is_dead = 1;
                n->event = (int)(e - g_events);
            }
            break;
        }
        case 30:
            k = Rand(0, 9);
            if (g_inv[k] >= 0) { unwear(g_inv[k]); item_remove(g_inv[k]); }
            {
                int ni = item_create("Strange Note", "paper", G.pl.pos);
                if (ni >= 0) item_give(ni);
            }
            break;
        case 35:
            for (k = 0; k < 4; k++) {
                Decal *d = decal_create(17, v3(o.x + Rnd(-2, 2), o.y + 700.0f * RS, o.z + Rnd(-2, 2)), 270, (float)Rand(0, 360), 0, 0.05f, 0.8f);
                d->size_change = 0.0005f;
            }
            break;
        case 40: snd_play(snd_get("Radio/franklin4"), 1.0f, 0, 0); break;
        case 50: {
            vec3 p = rp(e, 0, 0, 600);
            e->npc[1] = npc_create(NPC_GUARD, v3(p.x, o.y + 0.35f, p.z), yaw + 180.0f);
            if (e->npc[1] >= 0) { g_npcs[e->npc[1]].event = (int)(e - g_events); g_npcs[e->npc[1]].frame = 346; }
            break;
        }
        case 52:
            if (e->npc[1] >= 0) { npc_remove(e->npc[1]); e->npc[1] = -1; }
            break;
        }
        if (Rand(1, 10) == 1) {
            char rel[48];
            int z = Rand(1, 3);
            snprintf(rel, sizeof(rel), "Ambient/Zone%d/Ambient%d", z, Rand(1, z == 1 ? 11 : 9));
            snd_play(snd_get(rel), 1.0f, 0, 0);
        }
    } else if (G.pl.room == e->room) {
        if (e->npc[0] >= 0 && v3dist(G.pl.pos, g_npcs[e->npc[0]].pos) < 3.0f && npc_in_view(&g_npcs[e->npc[0]])) {
            G.pl.curr_zoom = (sinf((float)fmod(G.time * 1000.0 / 20.0, 360.0) * DEG2RAD) + 1.0f) * 15.0f;
            G.pl.heartbeat_volume = maxf(curve_value(0.3f, G.pl.heartbeat_volume, 2.0f), G.pl.heartbeat_volume);
            G.pl.heartbeat_rate = maxf(G.pl.heartbeat_rate, 120.0f);
        }
        if (e->npc[1] >= 0) g_npcs[e->npc[1]].yaw = curve_angle(point_yaw(g_npcs[e->npc[1]].pos, G.pl.pos), g_npcs[e->npc[1]].yaw, 35.0f);
    }
    if (e->state > 26 && e->npc[0] >= 0 && fabsf(G.pl.pos.x - o.x) < 8.0f && fabsf(G.pl.pos.z - o.z) < 8.0f) {
        Npc *n = &g_npcs[e->npc[0]];
        e->ch[0] = loop3d(e->ch[0], "SCP/970/Corpse", n->pos, 10.0f, 1.0f);
        if (e->state > 60) {
            npc_animate(n, 80, 61, -0.02f, 0);
            n->pos.y = curve_value(o.y + 1.5f + sinf((float)fmod(G.time * 1000.0 / 20.0, 360.0) * DEG2RAD) * 0.1f, n->pos.y, 50.0f);
            n->yaw += 0.1f * G.fps_factor;
        }
    }
}

/* ---- endroom106: a janitor comes out of the dead end's big door; SCP-106 rises in the middle of the room and
 * drags him down (state: 0 waiting, 1 the janitor idles, 2 he walks in, 3+ the abduction; npc0: the janitor) ---- */
static void ev_endroom106(Event *e)
{
    Npc *n106 = g_n106 >= 0 ? &g_npcs[g_n106] : NULL, *j;
    vec3 o = G.w->rooms[e->room].off;
    float d = room_cdist(e->room);
    if (!n106 || G.contained_106) return;
    if (e->state == 0) {
        if (d < 8.0f && d > 0.0f && world_room_ready(G.w, e->room)) {
            vec3 door = rp(e, 0, 0, 1136);
            int k;
            if (n106->state < 0) { e->active = 0; return; }
            k = npc_create(NPC_CLASSD, v3(door.x, o.y + 0.5f, door.z), point_yaw(door, o));
            if (k < 0) { e->active = 0; return; }
            j = &g_npcs[k];
            npc_set_texture(j, "janitor");
            j->event = (int)(e - g_events);
            j->pos = v3add(j->pos, v3scale(yaw_dir(j->yaw), 0.5f));
            e->npc[0] = k;
            snd_play3d(snd_get("Door/EndroomDoor"), o, 15.0f, 1.0f, 0);
            e->state = 1;
        }
        return;
    }
    if (e->npc[0] < 0) { e->active = 0; return; }
    j = &g_npcs[e->npc[0]];
    if (e->state == 1) {
        npc_animate(j, 210, 235, 0.1f, 1);
        if (G.pl.room == e->room) {
            e->state = 2;
            snd_play(snd_get("Character/Janitor/106Abduct"), 1.0f, 0, 0);
            ch_stop(e->ch[0]);
            e->ch[0] = -1;
        } else if (d < 8.0f)
            e->ch[0] = loop3d(e->ch[0], "Character/Janitor/Idle", j->pos, 15.0f, 1.0f);
        return;
    }
    if (e->state == 2 || (e->state >= 3 && v3dist_xz(j->pos, o) >= 0.4f)) {
        /* walking to the middle of the room */
        j->yaw = curve_angle(point_yaw(j->pos, o), j->yaw, 10.0f);
        j->curr_speed = curve_value(0.015f, j->curr_speed, 10.0f);
        npc_animate(j, 236, 260, j->curr_speed * 18.0f, 1);
        npc_move(j, j->curr_speed);
        if (e->state == 2 && v3dist_xz(j->pos, o) < 1.5f) {
            Decal *dc = decal_create(0, v3(o.x, o.y + 0.01f, o.z), 90, (float)Rand(0, 360), 0, 0.05f, 1.0f);
            dc->size_change = 0.008f;
            dc->timer = 10000;
            e->state = 3;
        }
    }
    if (e->state >= 3) {
        float dist = v3dist_xz(j->pos, o);
        n106->idle = 1;
        n106->hidden = 0;
        n106->pos = v3(o.x, o.y + 0.2f, o.z);
        n106->yaw = point_yaw(n106->pos, j->pos);
        if (dist < 0.4f) {
            if (j->frame < 41.0f || j->frame > 58.0f) j->frame = 41;
            e->state += G.fps_factor / 2.0f;
            j->pos.x = curve_value(o.x, j->pos.x, 25.0f);
            j->pos.z = curve_value(o.z, j->pos.z, 25.0f);
            j->pos.y = o.y + 0.3f - e->state / 70.0f;
            j->gravity = 0;
            npc_animate(j, 41, 58, 0.1f, 0);
            npc_animate(n106, 206, 112, -1.0f, 0);
        } else
            npc_animate(n106, 112, 206, 1.5f, 0);
        G.pl.curr_speed = minf(G.pl.curr_speed - G.pl.curr_speed * (0.15f / maxf(v3dist(j->pos, G.pl.pos), 0.1f)) * G.fps_factor, G.pl.curr_speed);
        if (e->state > 100.0f) {
            n106->idle = 0;
            n106->hidden = 1;
            n106->pos.y = o.y - 100.0f;
            if (v3dist(G.pl.pos, o) < 2.5f) n106->state = -0.1f;
            npc_remove(e->npc[0]);
            e->npc[0] = -1;
            e->active = 0;
        }
    }
}

/* ---- room205: SCP-205, the shadow lamps. The observation room's big screen shows the chamber through the
 * security camera (a real feed: main.c renders it into a texture); over minutes the woman is joined by the
 * three shadows. Walking into the chamber is fatal (state: the cycle, odd = a scene, even = the screen
 * flickering between them; 65+ the player went in; state2: the time; state3: the flicker timer) ---- */

static void anim205(int i, float start, float end, float speed, int loop)
{
    float *f = &g_205f[i];
    if (*f < start || *f > end + 0.5f) *f = start;
    *f += speed * G.fps_factor;
    if (*f > end) *f = loop ? start + fmodf(*f - end, maxf(end - start, 1.0f)) : end;
}

static void ev_room205(Event *e)
{
    int d0, d1;
    float s;
    if (G.pl.room != e->room) { g_205v &= 16; if (e->state < 65) { e->state = 0; g_205_init = 0; } return; }
    d1 = world_door_near(G.w, rp(e, 128, 0, 640), 0.6f);
    d0 = world_door_near(G.w, rp(e, -1392, -128, -384), 0.6f);
    if (e->state == 0 || !g_205_init) {
        g_205_init = 1;
        g_205v = 16;
        if (e->state == 0) {
            if (d1 >= 0 && G.w->doors[d1].open) { e->state = 1; achv_give(ACHV_205); }
            return;
        }
    }
    g_music_want = "205";
    if (e->state < 65) {
        vec3 o0 = rp(e, -1536, 730, 192);
        if (v3dist_xz(G.pl.pos, o0) < 2.0f) {
            snd_play(snd_get("SCP/205/Enter"), 1.0f, 0, 0);
            e->state = maxf(e->state, 65.0f);
            g_205v = (g_205v & 16) | 7;
            g_205f[0] = 492; g_205f[1] = 434; g_205f[2] = 434;
            if (d0 >= 0) world_door_set(G.w, d0, 0, 1);
        }
        if (e->state > 7 && Rand(0, 300) == 1 && d0 >= 0) world_door_set(G.w, d0, !G.w->doors[d0].open, 1);
        e->state2 += G.fps_factor;
    }
    s = e->state2;
    switch ((int)e->state) {
    case 1: g_205v = 16 | 8; anim205(3, 526, 530, 0.2f, 1); if (s > 20 * 70) e->state++; break;
    case 3: g_205v = 16 | 8; anim205(3, 377, 525, 0.2f, 1); if (s > 30 * 70) e->state++; break;
    case 5:
        g_205v = 16 | 8;
        anim205(3, 228, 376, 0.2f, 1);
        if (s > 40 * 70) { e->state++; snd_play3d(snd_get("SCP/205/Horror"), rp(e, -1536, 730, 192), 10.0f, 0.3f, 0); }
        break;
    case 7:
        g_205v = 16 | 8 | 4;
        anim205(2, 500, 648, 0.2f, 1);
        if (s > 60 * 70) { e->state++; snd_play3d(snd_get("SCP/205/Horror"), rp(e, -1536, 730, 192), 10.0f, 0.5f, 0); }
        break;
    case 9:
        g_205v = 16 | 8 | 4 | 2;
        anim205(1, 2, 200, 0.2f, 1);
        anim205(2, 4, 125, 0.2f, 1);
        if (s > 80 * 70) { e->state++; snd_play(snd_get("SCP/205/Horror"), 1.0f, 0, 0); }
        break;
    case 11:
        g_205v = 31;
        anim205(0, 2, 226, 0.2f, 1);
        anim205(1, 2, 200, 0.2f, 1);
        anim205(2, 4, 125, 0.2f, 1);
        if (s > 85 * 70) e->state++;
        break;
    case 13:
        g_205v = 31;
        g_205f[3] = 227;
        anim205(0, 2, 491, 0.05f, 1);
        anim205(1, 197, 433, 0.05f, 1);
        anim205(2, 2, 433, 0.05f, 1);
        break;
    case 66:
        g_205v |= 16;
        anim205(0, 492, 534, 0.1f, 0);
        anim205(1, 434, 466, 0.1f, 0);
        anim205(2, 434, 494, 0.1f, 0);
        if (g_205f[0] > 533.0f) { e->state = 67; e->state2 = e->state3 = 0; g_205v &= ~16; }
        break;
    case 67:
        if (Rand(1, 150) == 1) {
            char rel[40];
            str_copy(G.pl.death_msg, "The SCP-205 cycle seems to have resumed its normal course after the anomalies observed during [REDACTED]. The body of subject D-9341 was discovered inside the chamber. The subject exhibits signs of blunt force trauma typical for personnel who have entered the chamber when the lights are off.", sizeof(G.pl.death_msg));
            G.pl.injuries += Rnd(0.4f, 0.8f);
            snprintf(rel, sizeof(rel), "Character/D9341/Damage%d", Rand(2, 3));
            snd_play(snd_get(rel), 1.0f, 0, 0);
            G.pl.camera_shake = 0.5f;
            e->state2 = Rnd(-0.1f, 0.1f);
            e->state3 = Rnd(-0.1f, 0.1f);
            if (G.pl.injuries > 5.0f) player_kill(NULL);
        }
        G.pl.pos = world_move(G.w, G.pl.pos, 0.15f, 0.30f, v3(e->state2, 0, e->state3), NULL);
        e->state2 = curve_value(e->state2, 0, 10.0f);
        e->state3 = curve_value(e->state3, 0, 10.0f);
        break;
    default:
        if (Rand(1, 3) == 1) g_205v &= ~16;
        else g_205v |= 16;
        e->state3 += G.fps_factor;
        if (e->state3 > 50.0f) { g_205v |= 16; e->state++; e->state3 = 0; }
        break;
    }
}

/* the security camera of the observation room (FillRoom: x -1152, y 900, z 176, angle 90; zoom 1.5) */
static int g_feed_sel = -1;      /* the camera whose view is in the feed texture: 1000 room205, else a g_cams index */
static int feed_select(vec3 *eye, float *pitch, float *yaw, float *fov);

int events_feed(vec3 *eye, float *pitch, float *yaw, float *fov)
{
    int i = event_find("room205");
    Event *e;
    if (i < 0 || G.pl.room != g_events[i].room || g_events[i].state == 0 || !(g_205v & 16)) return feed_select(eye, pitch, yaw, fov);
    e = &g_events[i];
    g_feed_sel = 1000;
    *yaw = world_room_yaw(G.w, e->room) + 90.0f;
    *eye = v3add(v3add(rp(e, -1152, 900, 176), v3(0, -0.083f, 0)), v3scale(yaw_dir(*yaw), 0.1f));
    *pitch = 0;
    *fov = 2.0f * atanf(1.0f / 1.5f) * RAD2DEG;
    return 1;
}

void events_feed_set(const Tex *t, int drawing) { g_feed_tex = t; g_feed_drawing = drawing; }

static void draw_room205(void)
{
    static AnimModel *mdl[4];
    static int tried;
    static const char *const k_names[4] = { "205_demon1", "205_demon2", "205_demon3", "205_woman" };
    int i = event_find("room205"), k;
    Event *e;
    vec3 p;
    float yaw;
    if (i < 0) return;
    e = &g_events[i];
    if (G.pl.room != e->room || !world_room_ready(G.w, e->room)) return;
    if (!tried) { tried = 1; for (k = 0; k < 4; k++) mdl[k] = anim_get(k_names[k]); }
    p = rp(e, -1536, 730, 192);
    yaw = world_room_yaw(G.w, e->room) - 90.0f;
    for (k = 0; k < 4; k++) {
        ModelLight l;
        mat4 xf;
        if (!(g_205v & (1 << k)) || !mdl[k]) continue;
        world_model_light(G.w, v3add(p, v3(0, 0.5f, 0)), &l);
        xf = m4_entity(p, -90.0f, yaw, 0, 0.05f, 0.05f, 0.05f);
        anim_draw_tex(mdl[k], g_205f[k], &xf, &l, NULL);
    }
    /* the screen (Objects[1]): 896 units square at x -1716, facing into the observation room */
    if (!g_feed_drawing && (g_205v & 16) && e->state > 0 && e->state < 67) {
        vec3 c = rp(e, -1716, 160, 176), q[4];
        float h = 448.0f * RS, sy = world_room_yaw(G.w, e->room) + 90.0f;
        mat4 m = m4_entity(c, 0, sy, 0, 1, 1, 1);
        q[0] = m4_point(m, v3(-h, h, 0));
        q[1] = m4_point(m, v3(h, h, 0));
        q[2] = m4_point(m, v3(h, -h, 0));
        q[3] = m4_point(m, v3(-h, -h, 0));
        spr_begin(0);
        spr_nofog();
        if (g_feed_tex) spr_quad_uv(g_feed_tex, q, 0, 1, 1, 0, COL_WHITE);
        else spr_quad(NULL, q, col4(20, 20, 20, 255));
        spr_end();
    }
}

/* ---- room1123: SCP-1123, the skull. Touching it puts the player in the memory of a man in a 1940s attic: the
 * officer, the doors, the shot (state 1-7 as in the game; state2: the scene's timer; state3: the door sound
 * played). The scene's three wooden doors (forest door models): g_1123_yaw 0 = Objects[9], 1 = [11], 2 = [13] ---- */
static float g_1123_yaw[3] = { 10, 90, 0 };
static float g_1123_prev[2];

void events_touch_1123(void)
{
    int i = event_find("room1123");
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    if (G.wearing_714) return;
    if (strcmp(rn, "room1123")) {
        G.pl.light_flash = 7;
        snd_play(snd_get("SCP/1123/Touch"), 1.0f, 0, 0);
        str_copy(G.pl.death_msg, "Subject D-9341 was shot dead after attempting to attack a member of Nine-Tailed Fox. Surveillance tapes show that the subject had been wandering around the site approximately 9 minutes prior, shouting the phrase \"get rid of the four pests\" in chinese. SCP-1123 was found in [REDACTED] nearby, suggesting the subject had come into physical contact with it. How exactly SCP-1123 was removed from its containment chamber is still unknown.", sizeof(G.pl.death_msg));
        player_kill(NULL);
    }
    if (i >= 0) {
        if (g_events[i].state == 0) {
            G.pl.light_flash = 3;
            snd_play(snd_get("SCP/1123/Touch"), 1.0f, 0, 0);
        }
        g_events[i].state = maxf(1.0f, g_events[i].state);
    }
}

static void ev_room1123(Event *e)
{
    Player *p = &G.pl;
    Npc *n = e->npc[0] >= 0 ? &g_npcs[e->npc[0]] : NULL;
    float before = e->state2;
    int di;
    if (G.pl.room != e->room && e->state < 2) return;
    if (G.pl.room == e->room && e->state > 0 && e->state < 7) G.no_save = 1;
    if (e->state == 1) {
        vec3 o6 = rp(e, -76, 620, 744);
        g_1123_prev[0] = p->injuries;
        g_1123_prev[1] = p->bloodloss;
        G.prev_secondary_light = G.secondary_light;
        G.secondary_light = 1.0f;
        e->npc[0] = npc_create(NPC_OFFICER, o6, 0);
        if (e->npc[0] >= 0) g_npcs[e->npc[0]].event = (int)(e - g_events);
        g_1123_yaw[0] = 10; g_1123_yaw[1] = 90; g_1123_yaw[2] = 0;
        player_teleport(v3add(rp(e, -648, 592, 692), v3(0, 0.3f, 0)));
        p->camera_shake = 1.0f;
        p->blur_timer = 1200;
        p->injuries = 1.0f;
        e->state = 2;
        return;
    }
    if (!n) { if (e->state >= 2) e->state = 7; else return; }
    if (e->state == 2) {
        e->state2 += G.fps_factor;
        npc_point_at(n, G.pl.pos, 0);
        p->blur_timer = maxf(p->blur_timer, 100);
        if (e->state2 > 200 && before <= 200) e->ch[0] = snd_play(snd_get("Music/1123"), 1.0f, 0, 0);
        if (e->state2 > 1000) {
            if (e->state3 == 0) { e->state3 = 1; e->ch[1] = snd_play(snd_get("Door/1123DoorOpen"), 1.0f, 0, 0); }
            g_1123_yaw[1] = curve_angle(10, g_1123_yaw[1], 40);
            if (e->state2 >= 1040 && before < 1040) snd_play3d(snd_get("SCP/1123/Officer1"), n->pos, 10.0f, 1.0f, 0);
            else if (e->state2 >= 1400 && before < 1400) snd_play3d(snd_get("SCP/1123/Officer2"), n->pos, 10.0f, 1.0f, 0);
            npc_animate(n, 3, 26, 0.2f, 1);
            if (v3dist(G.pl.pos, rp(e, -648, 592, 692)) > 392.0f * RS + 0.3f) {
                p->blink_timer = -10;
                p->blur_timer = 500;
                player_teleport(v3add(rp(e, 828, 592, 592), v3(0, 0.3f, 0)));
                p->yaw = world_room_yaw(G.w, e->room) + 180.0f;
                e->state = 3;
            }
        }
    } else if (e->state == 3) {
        di = world_door_near(G.w, rp(e, 280, 512, -607), 0.6f);
        if (di < 0 || G.w->doors[di].openstate > 160.0f) {
            e->ch[0] = snd_play(snd_get("Music/1123"), 1.0f, 0, 0);
            npc_teleport(n, rp(e, -640, 620, -864));
            e->state = 4;
        }
    } else if (e->state == 4) {
        float lx, lz;
        vec3 o = G.w->rooms[e->room].off;
        rot_xz(-world_room_yaw(G.w, e->room), G.pl.pos.x - o.x, G.pl.pos.z - o.z, &lx, &lz);
        if (lx < 256.0f * RS && lz > -480.0f * RS) {
            di = world_door_near(G.w, rp(e, 280, 512, -607), 0.6f);
            if (di >= 0 && G.w->doors[di].open) world_door_set(G.w, di, 0, 1);
        }
        if (g_1123_yaw[2] == 0) {
            if (v3dist(G.pl.pos, rp(e, -592, 512, -704)) < 1.0f) {
                extern void hud_prompt(const char *);
                hud_prompt("X  open the door"); hud_hand(3, v3(0, 0, 0));
                if (G.in.pressed & BTN_CROSS) {
                    g_1123_yaw[2] = 1;
                    g_1123_yaw[1] = 90;
                    snd_play(snd_get("SCP/1123/Horror"), 1.0f, 0, 0);
                }
            }
        } else {
            g_1123_yaw[2] = curve_angle(90, g_1123_yaw[2], 40);
            if (g_1123_yaw[2] > 30) {
                npc_point_at(n, G.pl.pos, 0);
                npc_animate(n, 27, 54, 0.5f, 0);
                if (n->frame >= 54.0f) {
                    vec3 o2 = G.w->rooms[e->room].off;
                    e->state = 5;
                    e->state2 = 0;
                    player_teleport(v3(o2.x, o2.y + 0.3f, o2.z));
                    p->blink_timer = -10;
                    p->blur_timer = 500;
                    p->injuries = 1.5f;
                    p->bloodloss = 70;
                }
            }
        }
    } else if (e->state == 5) {
        e->state2 += G.fps_factor;
        if (e->state2 > 500) {
            vec3 a = rp(e, -272, 512, 288), b = rp(e, -592, 512, -704), c;
            float y = rp(e, 828, 592, 592).y;
            g_1123_yaw[0] = 90;
            g_1123_yaw[2] = 0;
            c = v3((a.x + b.x) / 2, y, (a.z + b.z) / 2);
            player_teleport(v3add(c, v3(0, 0.3f, 0)));
            npc_teleport(n, v3((c.x + b.x) / 2, y + 0.2f, (c.z + b.z) / 2));
            p->injuries = 1.5f;
            p->bloodloss = 70;
            p->blink_timer = -10;
            decal_create(3, v3(c.x, G.w->rooms[e->room].off.y + 512.0f * RS + 0.0005f, c.z), 90, Rnd(0.0f, 360.0f), 0, 0.5f, 1.0f);
            n->ch[0] = snd_play3d(snd_get("SCP/1123/Officer3"), n->pos, 7.0f, 1.0f, 0);
            e->state3 = 2;
            e->state = 6;
        }
    } else if (e->state == 6) {
        npc_point_at(n, G.pl.pos, 0);
        npc_animate(n, 75, 128, 0.04f, 1);
        if (!ch_playing(n->ch[0])) {
            snd_play(snd_get("SCP/1123/Gunshot"), 1.0f, 0, 0);
            e->state = 7;
        }
    }
    if (e->state == 7) {
        vec3 o = G.w->rooms[e->room].off;
        int s;
        player_teleport(v3(o.x, o.y + 0.3f, o.z));
        p->light_flash = 6;
        p->blur_timer = 500;
        p->injuries = g_1123_prev[0];
        p->bloodloss = g_1123_prev[1];
        G.secondary_light = G.prev_secondary_light;
        G.prev_secondary_light = 0;
        g_1123_yaw[0] = 0;
        p->crouch = 0;
        G.no_save = 0;
        achv_give(ACHV_1123);
        for (s = 0; s < 10; s++)
            if (g_inv[s] >= 0 && !strcmp(g_itpl[g_items[g_inv[s]].tmpl].name, "Leaflet")) { item_remove(g_inv[s]); break; }
        if (e->npc[0] >= 0) { npc_remove(e->npc[0]); e->npc[0] = -1; }
        e->active = 0;
    }
}

static void draw_room1123(void)
{
    static const float k_frames[3][4] = { { -272, 512, 288, 90 }, { -272, 512, 736, 90 }, { -592, 512, -704, 0 } };
    static const float k_doors[3][3] = { { -272, 512, 218 }, { -272, 512, 666 }, { -662, 512, -704 } };
    int i = event_find("room1123"), k;
    Event *e;
    float ry;
    if (i < 0) return;
    e = &g_events[i];
    if (G.w->rooms[e->room].dist > 6.0f || !world_room_ready(G.w, e->room)) return;
    ry = world_room_yaw(G.w, e->room);
    for (k = 0; k < 3; k++) {
        draw_prop("forestdoorframe", rp(e, k_frames[k][0], k_frames[k][1], k_frames[k][2]), 0, ry + k_frames[k][3], 0, 1.0f);
        draw_prop("forestdoor", rp(e, k_doors[k][0], k_doors[k][1], k_doors[k][2]), 0, ry + g_1123_yaw[k], 0, 1.0f);
    }
}

/* ---- room_gw: the decontamination gateways (room2gw / room3gw). Walk to the middle: the alarm, both doors
 * shut for seven seconds, gas from the ceiling, the airlock hiss, the doors open again (state: 1 running;
 * state2: the timer; state3: 1 = done until the player steps away) ---- */
static void ev_room_gw(Event *e)
{
    int is3 = !strcmp(world_room_name(G.w, e->room), "room3gw");
    vec3 o0 = is3 ? rp(e, -48, 128, 320) : rp(e, 344, 128, 0);
    int d0 = world_door_near(G.w, is3 ? rp(e, -459, 0, 339) : rp(e, 336, 0, -382), 0.6f);
    int d1 = world_door_near(G.w, is3 ? rp(e, 385, 0, 339) : rp(e, 336, 0, 462), 0.6f);
    float before = e->state2;
    if (d0 >= 0) G.w->doors[d0].locked = 1;
    if (d1 >= 0) G.w->doors[d1].locked = 1;
    int broken = !is3 && d1 >= 0 && G.w->doors[d1].stuck > 0;
    vec3 o1 = v3(0, 0, 0);
    if (broken) {
        /* Objects[1]: the wrecked leaf */
        WDoor *bd = &G.w->doors[d1];
        float wx, wz;
        rot_xz((float)bd->angle + 180.0f, bd->stuck, 5.0f * RS, &wx, &wz);
        o1 = v3(bd->pos.x + wx, bd->pos.y, bd->pos.z + wz);
    }
    if (G.pl.room != e->room) { e->state3 = 0; return; }
    if (broken && ch_playing(e->ch[1])) ch_set_pos(e->ch[1], o1);
    if (e->state == 0) {
        float d = v3dist(o0, G.pl.pos);
        if (d < 1.4f && e->state3 == 0) {
            e->state = 1;
            if (broken) {
                ch_stop(e->ch[1]);
                e->ch[1] = snd_play3d(snd_get("Door/DoorSparks"), o1, 5.0f, 1.0f, 0);
            }
            if (d0 >= 0) { G.w->doors[d0].locked = 0; world_door_set(G.w, d0, 0, 1); G.w->doors[d0].locked = 1; }
            if (d1 >= 0) { G.w->doors[d1].locked = 0; world_door_set(G.w, d1, 0, 1); G.w->doors[d1].locked = 1; }
            snd_play(snd_get("Alarm/Alarm5"), 1.0f, 0, 0);
            ch_stop(e->ch[0]);
            e->ch[0] = -1;
        } else if (d > 2.4f)
            e->state3 = 0;
        return;
    }
    if (e->state2 < 70.0f * 7.0f) {
        e->state2 += G.fps_factor;
        if (d0 >= 0) G.w->doors[d0].open = 0;
        if (d1 >= 0) G.w->doors[d1].open = 0;
        if (e->state2 < 70.0f) {
            if (broken) {
                /* sparks off the wrecked leaf */
                int i;
                float yaw = (float)G.w->doors[d1].angle + 180.0f + 90.0f;
                vec3 dir = yaw_dir(yaw), at = v3(o1.x + dir.x * 0.2f, o1.y + Rnd(0.0f, 0.05f), o1.z + dir.z * 0.2f);
                for (i = 0; i < 2; i++) {
                    Particle *p = particle_create(at, PT_SPARK, 0.002f, 0, 25);
                    if (!p) break;
                    p->speed = Rnd(0.01f, 0.05f);
                    particle_turn(p, Rnd(-45.0f, 0.0f), yaw + Rnd(-10.0f, 10.0f));
                    p->size = 0.0075f;
                    p->a_change = -0.05f;
                }
            }
        } else if (e->state2 > 70.0f * 3.0f) {           /* (the game tests EventState < 5.5 s there: always true, so the gas runs to the end) */
            int i;
            /* (two puffs a frame, as many frames as the game; 25 a second here) */
            if ((int)(e->state2 / 2.8f) != (int)(before / 2.8f))
                for (i = 0; i < 2; i++) {
                    vec3 v = is3 ? rp(e, i == 0 ? -288.0f : 192.0f, 416, 320) : rp(e, 312, 416, i == 0 ? -128.0f : 224.0f);
                    Particle *p = particle_create(v, PT_SMOKE2, 0.8f, 0, 50);
                    if (!p) break;
                    p->speed = 0.025f;
                    particle_turn(p, 90, 0);
                    p->a_change = -0.02f;
                }
            if (!ch_playing(e->ch[0]) && before <= 70.0f * 3.0f) e->ch[0] = snd_play3d(snd_get("Door/Airlock"), o0, 5.0f, 1.0f, 0);
        }
    } else {
        e->state = 0;
        e->state2 = 0;
        e->state3 = 1;
        if (d0 >= 0 && !G.w->doors[d0].open) { G.w->doors[d0].locked = 0; world_door_set(G.w, d0, 1, 1); G.w->doors[d0].locked = 1; }
        if (d1 >= 0 && !G.w->doors[d1].open) { G.w->doors[d1].locked = 0; world_door_set(G.w, d1, 1, 1); G.w->doors[d1].locked = 1; }
    }
}

/* ---- room2cafeteria: SCP-294 takes two quarters (select a Quarter/coin, then X at the machine); SCP-066 rolls
 * about the cafeteria (state: 066 created; state2: the coins inserted) ---- */
static void ev_room2cafeteria(Event *e)
{
    vec3 m = rp(e, 1847, -240, -321), cup = rp(e, 1780, -248, -276);
    if (e->state == 0) {
        vec3 o = G.w->rooms[e->room].off;
        npc_create(NPC_066, v3(o.x, o.y + 0.5f, o.z), 0);
        e->state = 1;
    }
    if (G.pl.room != e->room || scp294_active()) return;
    if (v3dist(m, G.pl.pos) < 1.5f) achv_give(ACHV_294);
    if (v3dist(m, G.pl.pos) < 1.5f && look_at(m, 1.5f)) {
        extern void hud_prompt(const char *);
        hud_prompt("X  use SCP-294"); hud_hand(3, v3(0, 0, 0));
        if (G.in.pressed & BTN_CROSS) {
            int i, free_spot = 1, inserted = 0;
            for (i = 0; i < g_nitems; i++)
                if (g_items[i].alive && !g_items[i].picked && v3dist_xz(g_items[i].pos, cup) < 0.05f) free_spot = 0;
            if (e->state2 < 2 && G.selected_item >= 0) {
                const char *t = g_itpl[g_items[G.selected_item].tmpl].temp;
                if (!strcmp(t, "25ct") || !strcmp(t, "coin")) {
                    item_remove(G.selected_item);
                    G.selected_item = -1;
                    e->state2 += 1;
                    snd_play(snd_get("SCP/294/coin_drop"), 1.0f, 0, 0);
                    inserted = 1;
                }
            }
            if (e->state2 >= 2) { if (free_spot) scp294_open(cup, &e->state2); }
            else if (e->state2 == 1 && !inserted) player_msg("You need to insert another Quarter in order to use this machine.", 5);
            else if (!inserted) player_msg("You need to insert two Quarters in order to use this machine.", 5);
            G.in.pressed &= ~(unsigned)BTN_CROSS;
        }
    }
}

/* ---- room035: SCP-035, the possessive mask. The host sits in the chamber and talks; the gas valves (lever 1)
 * slowly kill it, the door lever (lever 0) lets it out. Once it has left, the chamber grows tentacles and
 * whispers (state: the talk timer, 60*70+ after it is gassed, -1 once it has left; state2: 1 the closet was
 * opened, 20 escaping; state3: the gas timer, negative while the valves are shut again; timer: the levers,
 * bit 0 the door, bit 1 the gas; npc0: the host / a tentacle, npc1: the second tentacle) ---- */
static void say035(Event *e, Npc *n, const char *what)
{
    char rel[48];
    ch_stop(n->ch[0]);
    snprintf(rel, sizeof(rel), "SCP/035/%s", what);
    n->ch[0] = snd_play(snd_get(rel), 1.0f, 0, 0);
    (void)e;
}

static void ev_room035(Event *e)
{
    Npc *n = e->npc[0] >= 0 ? &g_npcs[e->npc[0]] : NULL;
    int lever0 = ((int)e->timer & 1) != 0, lever1 = ((int)e->timer & 2) != 0;
    float before = e->state, b3 = e->state3, f = G.fps_factor;
    vec3 o4 = rp(e, -576, 0, 640);
    o4.y = G.w->rooms[e->room].off.y + 0.5f;
    if (G.pl.room != e->room) {
        if (e->state == 0) {
            if (e->ch[1] == 0 && v3dist(G.pl.pos, G.w->rooms[e->room].off) < 20.0f) {
                snd_play(snd_get("Room/035Chamber/InProximity"), 1.0f, 0, 0);
                e->ch[1] = -2;
            }
        } else if (e->state < 0) {
            int k;
            for (k = 0; k < 2; k++)
                if (e->npc[k] >= 0) { npc_remove(e->npc[k]); e->npc[k] = -1; }
        }
        return;
    }
    if (e->state == 0) {
        if (v3dist(G.pl.pos, rp(e, 456, 0, 400)) < 2.5f) {
            e->npc[0] = npc_create(NPC_035, o4, world_room_yaw(G.w, e->room) + 270.0f);
            if (e->npc[0] >= 0) {
                g_npcs[e->npc[0]].frame = 501;
                g_npcs[e->npc[0]].state = 6;
                g_npcs[e->npc[0]].event = (int)(e - g_events);
            }
            e->state = 1;
        }
        return;
    }
    /* the levers (Levers[0] the door, [1] the gas) */
    if (e->state > 0 && e->state != 1) {
        float l = (float)lever0;
        if (e->state2 != 20 && lever(e, 210, 224, -208, &l, "containment door")) e->timer = (float)((l > 0 ? 1 : 0) | (lever1 ? 2 : 0));
    }
    {
        float l = (float)lever1;
        if (lever(e, 210, 224, -132, &l, "gas valves")) e->timer = (float)((lever0 ? 1 : 0) | (l > 0 ? 2 : 0));
    }
    lever0 = ((int)e->timer & 1) != 0;
    lever1 = ((int)e->timer & 2) != 0;
    if (e->state > 0) {
        if (!n) { e->state = -1; return; }
        if (e->state == 1) {
            if (v3dist(G.pl.pos, rp(e, 456, 0, 400)) < 1.2f + 0.3f && npc_in_view(n)) {
                achv_give(ACHV_035);
                snd_play(snd_get("SCP/035/GetUp"), 1.0f, 0, 0);
                e->state = 1.5f;
            }
            return;
        }
        {
            int d3 = world_door_near(G.w, rp(e, 768, 0, 512), 0.6f);
            if (d3 >= 0 && G.w->doors[d3].open) e->state2 = maxf(e->state2, 1);
        }
        if (!lever0) {
            int gas = lever1 || (e->state3 > 25 * 70 && e->state3 < 50 * 70);
            particles_room_enable(e->room, lever1);
            if (gas) {
                if (e->state3 > -30 * 70) {
                    e->state3 = fabsf(e->state3) + f;
                    if (e->state3 > 1 && e->state3 - f <= 1) { n->state = 0; say035(e, n, "Gased1"); }
                    else if (e->state3 > 15 * 70 && e->state3 < 25 * 70) {
                        if (e->state3 - f <= 15 * 70) { say035(e, n, "Gased2"); n->frame = 553; }
                        n->state = 6;
                        npc_animate(n, 553, 529, -0.12f, 0);
                    } else if (e->state3 > 25 * 70 && e->state3 < 35 * 70) {
                        n->state = 6;
                        npc_animate(n, 529, 524, -0.08f, 0);
                    } else if (e->state3 > 35 * 70) {
                        if (n->state == 6) {
                            G.pl.sanity = -150.0f * sinf((n->frame - 524.0f) * DEG2RAD) * 9.0f;
                            npc_animate(n, 524, 553, 0.08f, 0);
                            if (n->frame >= 552.5f) n->state = 0;
                        }
                        if (e->state3 - f <= 35 * 70) {
                            say035(e, n, "GasedKilled1");
                            snd_play(snd_get("SCP/035/KilledGetUp"), 1.0f, 0, 0);
                            e->state = 60 * 70;
                        }
                    }
                }
            } else {
                /* the valves are shut */
                if (n->state == 6) {
                    if (n->frame >= 501 && n->frame <= 523) { npc_animate(n, 501, 523, 0.08f, 0); if (n->frame >= 522.5f) n->state = 0; }
                    if (n->frame >= 524 && n->frame <= 553) { npc_animate(n, 524, 553, 0.08f, 0); if (n->frame >= 552.5f) n->state = 0; }
                }
                if (n->state == 0) {
                    n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 15.0f);
                    npc_animate(n, 210, 235, 0.1f, 1);
                    if (Rand(1, 500) == 1) { n->state2 = v3dist(n->pos, o4) > 2.0f ? 1.0f : 0.0f; n->state = 1; }
                } else if (n->state == 1) {
                    float target;
                    if (n->state2 == 1) {
                        target = point_yaw(n->pos, o4);
                        if (v3dist_xz(n->pos, o4) < 0.2f) n->state = 0;
                    } else {
                        target = world_room_yaw(G.w, e->room) - 180.0f;
                        if (v3dist_xz(n->pos, o4) > 2.0f) n->state = 0;
                    }
                    n->yaw = curve_angle(target, n->yaw, 15.0f);
                    npc_animate(n, 236, 260, 0.27f, 1);
                    npc_move(n, 0.015f);
                }
                if (e->state3 > 0) {
                    e->state3 = -e->state3;
                    if (e->state3 < -35 * 70) { say035(e, n, "GasedKilled2"); e->state = 60 * 70; }
                    else {
                        if (e->state3 < -20 * 70) say035(e, n, "GasedStop2");
                        else { e->state3 = -21 * 70; say035(e, n, "GasedStop1"); }
                        e->state = 61 * 70;
                    }
                } else {
                    e->state += f;
                    before = e->state - f;
                    if (e->state > 4 * 70 && before <= 4 * 70) { say035(e, n, "Help1"); e->state = 10 * 70; }
                    else if (e->state > 20 * 70 && before <= 20 * 70) say035(e, n, "Help2");
                    else if (e->state > 40 * 70 && before <= 40 * 70) say035(e, n, "Idle1");
                    else if (e->state > 50 * 70 && before <= 50 * 70) say035(e, n, "Idle2");
                    else if (e->state > 80 * 70 && before <= 80 * 70) {
                        if (e->state2 != 0) e->state = 130 * 70;
                        else if (e->state3 < -30 * 70) say035(e, n, "GasedCloset");
                        else if (e->state3 == 0) say035(e, n, "Closet1");
                        else say035(e, n, "GasedCloset");
                    } else if (e->state > 80 * 70) {
                        if (e->state2 != 0) e->state = maxf(e->state, 100 * 70);
                        if (e->state > 110 * 70 && before <= 110 * 70) {
                            if (e->state2 != 0) { say035(e, n, "Closet2"); e->state = 130 * 70; }
                            else say035(e, n, "Idle3");
                        } else if (e->state > 125 * 70 && before <= 125 * 70) say035(e, n, e->state2 != 0 ? "Closet2" : "Idle4");
                        else if (e->state > 150 * 70 && before <= 150 * 70) say035(e, n, "Idle5");
                        else if (e->state > 200 * 70 && before <= 200 * 70) say035(e, n, "Idle6");
                    }
                }
            }
        } else {
            /* the door lever: it walks out */
            int d0 = world_door_near(G.w, rp(e, -296, 0, -672), 0.6f), d1 = world_door_near(G.w, rp(e, -296, 0, -144), 0.6f);
            int d2 = world_door_near(G.w, rp(e, 384, 0, -672), 0.6f);
            particles_room_enable(e->room, lever1);
            if (e->state2 < 10) {
                if (d2 >= 0) { world_door_set(G.w, d2, 0, 1); G.w->doors[d2].locked = 1; }
                if (d1 >= 0 && !G.w->doors[d1].open) world_door_set(G.w, d1, 1, 1);
                if (d0 >= 0) G.w->doors[d0].locked = 1;
                if (d1 >= 0) G.w->doors[d1].locked = 1;
                if (e->state3 == 0) say035(e, n, "Escape");
                else if (fabsf(e->state3) > 35 * 70) say035(e, n, "KilledEscape");
                else say035(e, n, "GasedEscape");
                e->state2 = 20;
            }
            if (e->state2 == 20 && d0 >= 0 && d1 >= 0) {
                float dist = v3dist_xz(G.w->doors[d0].pos, n->pos);
                n->state = 1;
                if (dist > 2.5f) n->yaw = curve_angle(point_yaw(n->pos, G.w->doors[d1].pos), n->yaw, 15.0f);
                else if (dist > 0.7f) {
                    if (ch_playing(n->ch[0])) { n->state = 0; n->yaw = curve_angle(point_yaw(n->pos, G.pl.pos), n->yaw, 15.0f); }
                    else n->yaw = curve_angle(point_yaw(n->pos, G.w->doors[d0].pos), n->yaw, 15.0f);
                } else {
                    int i;
                    npc_remove(e->npc[0]);
                    e->npc[0] = -1;
                    e->state = -1;
                    e->state2 = e->state3 = 0;
                    G.w->doors[d0].locked = G.w->doors[d1].locked = 0;
                    if (d2 >= 0) G.w->doors[d2].locked = 0;
                    world_door_set(G.w, d1, !G.w->doors[d1].open, 1);
                    for (i = 0; i < G.w->ndoors; i++)
                        if (G.w->doors[i].dir == DOOR_HEAVY && fabsf(G.w->doors[i].pos.x - G.w->rooms[e->room].off.x) < 4.5f &&
                            fabsf(G.w->doors[i].pos.z - G.w->rooms[e->room].off.z) < 4.5f) { world_door_set(G.w, i, !G.w->doors[i].open, 1); break; }
                    return;
                }
                if (n->state == 1) { npc_animate(n, 236, 260, 0.27f, 1); npc_move(n, 0.015f); }
                else npc_animate(n, 210, 235, 0.1f, 1);
            }
        }
        (void)b3;
        return;
    }
    /* SCP-035 has left: the chamber (between Objects[7] and [8]) */
    particles_room_enable(e->room, lever1);
    {
        vec3 a = rp(e, -720, 0, 880), b = rp(e, 176, 0, -144);
        int inside = G.pl.pos.x > minf(a.x, b.x) && G.pl.pos.x < maxf(a.x, b.x) && G.pl.pos.z > minf(a.z, b.z) && G.pl.pos.z < maxf(a.z, b.z);
        if (inside) {
            g_music_want = "";
            if (e->npc[0] < 0) {
                e->npc[0] = npc_create(NPC_TENTACLE, v3(o4.x, G.w->rooms[e->room].off.y, o4.z), 0);
                if (e->npc[0] >= 0) g_npcs[e->npc[0]].event = -1;
            }
            if (e->npc[0] >= 0) {
                g_npcs[e->npc[0]].pos = v3(o4.x, G.w->rooms[e->room].off.y, o4.z);
                if (g_npcs[e->npc[0]].state > 0 && e->npc[1] < 0) {
                    vec3 o = G.w->rooms[e->room].off;
                    e->npc[1] = npc_create(NPC_TENTACLE, o, world_room_yaw(G.w, e->room));
                }
            }
            G.pl.stamina = curve_value(minf(60.0f, G.pl.stamina), G.pl.stamina, 20.0f);
            e->state2 = minf(e->state2 + f / 6000.0f, 1.0f);
            e->state3 = curve_value(e->state2, e->state3, 50.0f);
            if (!G.wearing_714 && G.wearing_hazmat < 3 && G.wearing_gasmask < 3) {
                G.pl.sanity -= f * 1.1f;
                G.pl.blur_timer = sinf((float)fmod(G.time * 1000.0 / 10.0, 360.0) * DEG2RAD) * fabsf(G.pl.sanity);
            }
            G.pl.injuries += G.wearing_hazmat ? f / 10000.0f : f / 5000.0f;
            if (G.pl.kill_timer < 0 && G.pl.bloodloss >= 100)
                str_copy(G.pl.death_msg, "Class D Subject D-9341 found dead inside SCP-035's containment chamber. The subject exhibits heavy hemorrhaging of blood vessels around the eyes and inside the mouth and nose. Sent for autopsy.", sizeof(G.pl.death_msg));
        } else {
            e->state2 = maxf(e->state2 - f / 2000.0f, 0.0f);
            e->state3 = maxf(e->state3 - f / 100.0f, 0.0f);
        }
        if (e->npc[1] >= 0) {
            Npc *t = &g_npcs[e->npc[1]];
            float ang;
            t->pos = G.w->rooms[e->room].off;
            ang = wrap_angle(t->yaw - world_room_yaw(G.w, e->room));
            if (ang > 90.0f) t->yaw = ang < 225.0f ? world_room_yaw(G.w, e->room) - 89.0f - 180.0f : world_room_yaw(G.w, e->room) - 1.0f;
        }
        if (e->state3 > 0 && !G.wearing_714 && G.wearing_hazmat < 3 && G.wearing_gasmask < 3) {
            e->ch[0] = loop3d(e->ch[0], "Room/035Chamber/Whispers1", G.w->rooms[e->room].off, 10.0f, e->state3);
            e->ch[1] = loop3d(e->ch[1] > 0 ? e->ch[1] : -1, "Room/035Chamber/Whispers2", G.w->rooms[e->room].off, 10.0f, maxf((e->state3 - 0.5f) * 2.0f, 0.0f));
        }
    }
}

static void draw_room035(void)
{
    int i = event_find("room035");
    Event *e;
    if (i < 0) return;
    e = &g_events[i];
    if (G.w->rooms[e->room].dist > 5.0f || !world_room_ready(G.w, e->room)) return;
    draw_lever_yaw(e, 210, 224, -208, ((int)e->timer & 1) ? 1.0f : 0.0f, 90.0f);
    draw_lever_yaw(e, 210, 224, -132, ((int)e->timer & 2) ? 1.0f : 0.0f, 90.0f);
}

/* ---- room2offices035: once SCP-035 is out, a tentacle grows out of a victim in an office ---- */
static void ev_room2offices035(Event *e)
{
    int k = event_find("room035");
    vec3 o = G.w->rooms[e->room].off;
    if (k < 0 || g_events[k].state >= 0) return;
    if (G.w->rooms[e->room].dist < 8.0f) {
        if (e->npc[0] < 0) {
            float y = world_room_yaw(G.w, e->room) + 180.0f;
            vec3 p = v3sub(v3(o.x, o.y + 0.5f, o.z), v3scale(yaw_dir(y), 0.5f));
            e->npc[0] = npc_create(NPC_CLASSD, p, y);
            if (e->npc[0] >= 0) {
                npc_set_texture(&g_npcs[e->npc[0]], "035victim");
                g_npcs[e->npc[0]].frame = 19;
                g_npcs[e->npc[0]].is_dead = 1;
                g_npcs[e->npc[0]].event = (int)(e - g_events);
            }
        }
        if (e->npc[1] < 0 && e->npc[0] >= 0 && v3dist(g_npcs[e->npc[0]].pos, G.pl.pos) < 2.5f) {
            Npc *v = &g_npcs[e->npc[0]];
            float y = world_room_yaw(G.w, e->room);
            e->npc[1] = npc_create(NPC_TENTACLE, v3add(v3(v->pos.x, o.y, v->pos.z), v3scale(yaw_dir(y), 0.6f)), y);
        }
    } else if (G.w->rooms[e->room].dist > 15.0f && e->npc[1] >= 0) {
        npc_remove(e->npc[1]);
        e->npc[1] = -1;
    }
}

/* ---- room2sl: the security room. Watching the camera's monitor for five seconds lets SCP-049 in at the far
 * end of the corridor; it walks its round through the room (state 5: to Objects[15], [16], [15], [17] and back,
 * talking now and then) while SCP-079 works the hallway door for it, and goes for the player once it sees him
 * (state: 1 entered; state2: -350..0 the monitor timer, 1..6 the walk, 7 done; state3: the lockdown lever;
 * npc0: SCP-049, -1 when it was already out somewhere) ---- */
static void sl_door_open(int di, int fast_079)
{
    char rel[32];
    WDoor *d;
    if (di < 0) return;
    d = &G.w->doors[di];
    if (d->open) return;
    d->fastopen = 0;
    world_door_set(G.w, di, 1, 0);
    snprintf(rel, sizeof(rel), "Door/DoorOpen%d", Rand(1, 3));
    snd_play3d(snd_get(rel), d->pos, 10.0f, 1.0f, 0);
    if (fast_079) snd_play(snd_get("Door/DoorOpen079"), 1.0f, 0, 0);
}

static void ev_room2sl(Event *e)
{
    int i;
    Npc *n;
    int d0 = world_door_near(G.w, rp(e, 480, 0, -640), 0.6f), d1 = world_door_near(G.w, rp(e, 544, 480, 256), 0.6f);
    /* the lever for the checkpoint's lockdown (EventState3 = UpdateLever: up at the start, so the light
     * containment checkpoint locks once the player has been here; here 0 not yet, 1 up, -1 pulled down) */
    if (G.pl.room == e->room) {
        float on = e->state3 >= 0 ? 1.0f : 0.0f;
        lever(e, -49, 689, 912, &on, "checkpoint lockdown");
        e->state3 = on > 0 ? 1.0f : -1.0f;
        cp_monitors_set(0, e->state3 == 1);
    }
    if (G.pl.room == e->room && e->state == 0) {
        /* (QuickLoadEvents: SCP-049 waits out of sight, unless it is already out somewhere) */
        for (i = 0; i < g_nnpcs; i++)
            if (g_npcs[i].alive && g_npcs[i].type == NPC_049) break;
        e->npc[0] = -1;
        if (i == g_nnpcs) {
            vec3 p = rp(e, 0, 100, -800);
            int k = npc_create(NPC_049, v3(p.x, p.y + 5.0f, p.z), world_room_yaw(G.w, e->room) + 180.0f);
            if (k >= 0) {
                g_npcs[k].state = 0;
                g_npcs[k].prev_state = 2;
                g_npcs[k].hidden = 1;
                g_npcs[k].gravity = 0;
                e->npc[0] = k;
            }
        }
        e->state = 1;
        if (e->state2 == 0) e->state2 = -(70.0f * 5.0f);
        return;
    }
    if (e->state != 1) return;
    n = e->npc[0] >= 0 && g_npcs[e->npc[0]].alive && g_npcs[e->npc[0]].type == NPC_049 ? &g_npcs[e->npc[0]] : NULL;
    if (e->state2 < 0) {
        if (e->state2 == -(70.0f * 5.0f)) {
            vec3 scr = rp(e, -231.489f + 100.0f, 760, 255.744f);    /* (in front of the monitor wall's collision) */
#ifndef __vita__
            if (getenv("SCP_DEBUG_049") && G.frame % 70 == 0)
            {
                float t = -1;
                int hit = world_pick(G.w, eye_now(), scr, &t, NULL);
                plat_log("room2sl: screen %.2f %.2f %.2f eye %.2f %.2f %.2f dist %.2f vis %d inroom %d hit %d t %.3f", scr.x, scr.y, scr.z, eye_now().x, eye_now().y, eye_now().z,
                         v3dist(scr, eye_now()), world_visible(G.w, eye_now(), scr), G.pl.room == e->room, hit, t);
            }
#endif
            if (G.pl.room == e->room && v3dist(scr, eye_now()) < 5.0f && world_visible(G.w, eye_now(), scr))
                e->state2 = minf(e->state2 + G.fps_factor, 0.0f);
        } else
            e->state2 = minf(e->state2 + G.fps_factor, 0.0f);
    } else if (e->state2 == 0) {
        if (n) {
            /* in at the adjacent door further from Objects[7], a metre outside, facing the room */
            const MapRoom *mr = &G.w->map->rooms[e->room];
            vec3 o7 = rp(e, 0, 100, -800), o = G.w->rooms[e->room].off, p;
            float dmax = -1.0f;
            int k, best = -1;
            for (k = 0; k < 4; k++) {
                float d;
                if (mr->adj_door[k] < 0) continue;
                d = v3dist(o7, G.w->doors[mr->adj_door[k]].pos);
                if (d > dmax) { dmax = d; best = mr->adj_door[k]; }
            }
            p = best >= 0 ? G.w->doors[best].pos : rp(e, 0, 0, 1024);
            {
                vec3 away = v3norm(v3sub(v3(p.x, 0, p.z), v3(o.x, 0, o.z)));
                p = v3add(v3(p.x, o7.y + 0.3f, p.z), away);
            }
            npc_teleport(n, p);
            n->yaw = point_yaw(p, o);
            n->hidden = 0;
            n->gravity = 1;
            n->path_x = p.x;
            n->path_z = p.z;
            n->state = 5;
            e->state2 = 1;
        }
    } else if (n && e->state2 == 1) {
        if (n->path_status != 1) npc049_find_path(n, rp(e, 700, 700, 256));
        else e->state2 = 2;
    } else if (n && e->state2 == 2) {
        if (n->path_status != 1) {
            n->state3 = 1;
            e->state2 = 3;
            n->path_timer = 0;
        } else if (d0 >= 0 && v3dist(n->pos, G.w->doors[d0].pos) < 5.0f) {
            G.w->doors[d0].locked = 1;
            if (d1 >= 0) G.w->doors[d1].locked = 1;
            if (n->reload == 0) {
                snd_play(snd_get("Door/DoorOpen079"), 1.0f, 0, 0);
                n->reload = 1;
            }
            sl_door_open(d0, 0);
            sl_door_open(d1, 0);
        }
        if (n->reload == 1) n->drop_speed = 0;
        if (n->state != 5) e->state2 = 7;
    } else if (n && e->state2 == 3) {
        if (n->state != 5) e->state2 = 7;
        if (mtf_sees_player(n, 1) == 2) e->state2 = 4;
        if (n->path_status != 1) {
            if (n->path_timer == 0) {
                /* it stops: a line or the end of its looking around */
                if (n->prev_state == 1 || (n->prev_state == 2 && n->state3 == 3)) {
                    if (!n->ch[2]) {
                        n->ch[2] = snd_play3d(snd_get(n->prev_state == 1 ? "SCP/049/Room2SL1" : "SCP/049/Room2SL2"), n->pos, 10.0f, 1.0f, 0);
                        if (!n->ch[2]) n->ch[2] = -1;        /* (no sound: on at once) */
                    } else if (!ch_playing(n->ch[2])) { n->path_timer = 1; n->ch[2] = 0; }
                } else if (n->prev_state == 2 && n->frame >= 1118.0f)
                    n->path_timer = 1;
            } else {
                switch ((int)n->state3) {
                case 1: npc049_find_path(n, rp(e, -60, 700, 200)); n->prev_state = 1; break;
                case 2: npc049_find_path(n, rp(e, 700, 700, 256)); n->prev_state = 2; break;
                case 3: npc049_find_path(n, rp(e, -48, 540, 656)); n->prev_state = 2; break;
                case 4: npc049_find_path(n, v3(n->path_x, G.w->rooms[e->room].off.y + 0.1f, n->path_z)); n->prev_state = 2; break;
                case 5: e->state2 = 5; break;
                default: break;
                }
                n->path_timer = 0;
                n->state3 += 1;
            }
        }
        if (ch_playing(n->ch[2])) ch_set_pos(n->ch[2], n->pos);
    } else if (n && e->state2 == 4) {
        if (n->state != 5) { e->state2 = 7; n->state3 = 6; }
    } else if (n && e->state2 == 5) {
        /* off to a room 15..30 units away, then out of the way for a minute */
        n->state = 2;
        for (i = 0; i < G.w->nrooms; i++) {
            float d = v3dist(G.w->rooms[i].off, n->pos);
            if (i == G.pl.room || G.w->map->rooms[i].offgrid) continue;
            if (d < 30.0f && d > 15.0f) {
                npc049_find_path(n, G.w->rooms[i].off);
                n->path_timer = 0;
                if (n->path_status == 1) e->state2 = 6;
                break;
            }
        }
    } else if (n && e->state2 == 6) {
        if (mtf_sees_player(n, 1) || n->state2 > 0 || n->last_seen > 0)
            e->state2 = 7;
        else {
            if (G.pl.room == e->room) g_music_want = "049Chase";
            if (n->path_status != 1) {
                n->idle_timer = 70.0f * 60.0f;
                n->idle = 1;
                n->hidden = 1;
                e->state2 = 7;
            }
        }
    }
    if (n && e->state2 > 0 && e->state2 < 7 && n->state == 5 && G.pl.room == e->room) g_music_want = "049Chase";
    /* SCP-079 at the hallway door: shut while SCP-049 is on the other floor than the player, open else */
    if (n && d0 >= 0) {
        WDoor *d = &G.w->doors[d0];
        if (e->state2 < 7) {
            if (e->state2 > 2) {
                if (fabsf(d->pos.y - n->pos.y) > 1.0f) {
                    if (fabsf(d->pos.y - G.pl.pos.y) < 1.0f && d->open) {
                        world_door_set(G.w, d0, 0, 0);
                        d->fastopen = 1;
                        snd_play(snd_get("Door/DoorClose079"), 1.0f, 0, 0);
                    }
                } else
                    sl_door_open(d0, 1);
            }
        } else
            sl_door_open(d0, 1);
    }
}

static void draw_room2shaft(void)
{
    int i = event_find("room2shaft");
    if (i < 0 || G.w->rooms[g_events[i].room].dist > 4.0f) return;
    draw_button(&g_events[i], 1181, 180, -512, 270);
}

/* ---- 008: SCP-008's containment. The container is open (alarm, vapour): close the lid. SCP-173 comes through
 * the observation window, and the glass cuts the player (state: 0..2; state2: the glass is broken;
 * timer: the lid's pitch, 89 open .. 1 shut) ---- */
static void ev_008(Event *e)
{
    vec3 o0 = rp(e, 292, 130, 516), floor_y = G.w->rooms[e->room].off;
    Npc *n = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    int k, di;
    if (e->timer == 0) e->timer = 89.0f;
    if (G.pl.room != e->room) return;
    achv_give(ACHV_008);
    if (e->state == 0) {
        if (n && n->idle < 2 && v3dist(n->pos, G.pl.pos) > 15.0f) {
            vec3 p = rp(e, -445, 120, 544);
            npc_teleport(n, v3(p.x, floor_y.y + 0.5f, p.z));
        }
        e->state = 1;
    } else if (e->state == 1) {
        float dist = v3dist(G.pl.pos, o0);
        e->ch[0] = loop3d(e->ch[0], "Alarm/Alarm", o0, 5.0f, 1.0f);
        if (dist < 2.0f) {
            static const float k_doors[2][3] = { { 296, 0, -672 }, { 296, 0, -144 } };
            for (k = 0; k < 2; k++) {
                di = world_door_near(G.w, rp(e, k_doors[k][0], k_doors[k][1], k_doors[k][2]), 0.6f);
                if (di >= 0) G.w->doors[di].locked = 1;
            }
            if (e->state2 == 0 && n && v3dist(n->pos, rp(e, 67, 120, 464)) < 3.0f &&
                (G.pl.blink_timer < -10.0f || !npc_in_view(n)) && n->idle == 0) {
                vec3 p = rp(e, 67, 120, 464);
                npc_teleport(n, v3(p.x, floor_y.y + 0.5f, p.z));
                if (!G.wearing_hazmat) {
                    G.pl.injuries += 0.1f;
                    if (G.pl.infect == 0) G.pl.infect = 1;
                    player_msg("The window shattered and a piece of glass cut your arm.", 8);
                }
                snd_play3d(snd_get("General/GlassBreak"), o0, 10.0f, 1.0f, 0);
                e->state2 = 1;
            }
            if (dist < 1.0f && look_at(o0, 1.0f)) {
                extern void hud_prompt(const char *);
                hud_prompt("hold X  push the lid shut"); hud_hand(3, v3(0, 0, 0));
                if (G.in.held & BTN_CROSS) e->timer = clampf(e->timer - 1.5f * G.fps_factor, 35.0f, 89.0f);
            }
            if (!G.wearing_hazmat && G.pl.bloodloss > 0 && G.pl.infect == 0) G.pl.infect = 1;
        }
        if (e->timer < 40.0f) {
            e->state = 2;
            snd_play3d(snd_get("Interact/LeverFlip"), o0, 5.0f, 1.0f, 0);
        } else {
            Particle *p = particle_create(o0, PT_SMOKE2, 0.02f, -0.12f, 200.0f);
            vec3 d;
            float a = Rnd(-26.0f, 26.0f), b = Rnd(-26.0f, 26.0f);
            /* RotateEntity -90 (up), then a local turn of up to 26 degrees */
            d = v3(-sinf(b * DEG2RAD) * cosf(a * DEG2RAD), cosf(a * DEG2RAD) * cosf(b * DEG2RAD), sinf(a * DEG2RAD));
            p->dir = v3norm(d);
            p->speed = 0;
            p->size_change = 0.012f;
            p->a_change = -0.015f;
        }
    } else {
        static const float k_doors[3][3] = { { 296, 0, -672 }, { 296, 0, -144 }, { -384, 0, -672 } };
        for (k = 0; k < 3; k++) {
            di = world_door_near(G.w, rp(e, k_doors[k][0], k_doors[k][1], k_doors[k][2]), 0.6f);
            if (di >= 0) G.w->doors[di].locked = 0;
        }
        e->timer = curve_angle(1.0f, e->timer, 15.0f);
        if (e->timer <= 1.0f || e->timer > 180.0f) { e->timer = 1.0f; e->state = 3; e->active = 0; }
    }
}

static void draw_008(void)
{
    int i = event_find("008");
    Event *e;
    ModelLight l;
    mat4 xf;
    vec3 p;
    if (i < 0) return;
    e = &g_events[i];
    if (G.w->rooms[e->room].dist > 6.0f || !world_room_ready(G.w, e->room)) return;
    /* the lid (Levers[0]: 008_2.b3d) */
    p = rp(e, 292, 151, 576);
    draw_prop("008_2", p, e->timer == 0 ? 89.0f : e->timer, world_room_yaw(G.w, e->room), 0, 1.0f);
    (void)l; (void)xf;
    /* the observation window until SCP-173 breaks it */
    if (e->state2 == 0) {
        vec3 c = rp(e, -176, 224, 448), k[4];
        float hw = 256.0f * RS * 0.5f, hh = 194.0f * RS * 0.5f, yaw = world_room_yaw(G.w, e->room) + 90.0f;
        vec3 r = v3(cosf(yaw * DEG2RAD) * hw, 0, sinf(yaw * DEG2RAD) * hw);
        k[0] = v3add(v3sub(c, r), v3(0, hh, 0));
        k[1] = v3add(v3add(c, r), v3(0, hh, 0));
        k[2] = v3sub(v3add(c, r), v3(0, hh, 0));
        k[3] = v3sub(v3sub(c, r), v3(0, hh, 0));
        spr_begin(0);
        spr_quad(img_get("gfx/glass.png", TEXF_CLAMP), k, COL_WHITE);
        spr_end();
    }
    /* the red warning light blinks while the container is open */
    if (e->state == 1 && fmod(G.time * 1000.0, 1000.0) < 500.0) {
        spr_begin(1);
        spr_billboard(img_get("gfx/light2.jpg", TEXF_CLAMP), rp(e, -158, 368, 298), 0.04f, 0, col4(255, 0, 0, 255));
        spr_end();
    }
}

/* ---- UpdateInfect: SCP-008. The fever, the voices; at the end the player turns and is taken to SCP-008's
 * room where a scientist is waiting ---- */

static void update_infect(void)
{
    Player *p = &G.pl;
    float f = G.fps_factor, temp;
    int i, can_teleport = 1;
    const char *rn;
    if (p->infect <= 0 || p->kill_timer < 0) return;
    rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    if (!strcmp(rn, "dimension1499") || !strcmp(rn, "pocketdimension") || !strcmp(rn, "gatea") || G.forest) can_teleport = 0;
    if (!strcmp(rn, "exit1") && p->pos.y > G.w->rooms[G.pl.room].off.y + 1040.0f * RS) can_teleport = 0;
    temp = p->infect;
    if (p->infect < 93.0f) {
        p->infect = minf(p->infect + f * 0.002f, 100.0f);
        p->blur_timer = maxf(p->infect * 3.0f * (2.0f - p->crouch_state), p->blur_timer);
        p->heartbeat_rate = maxf(p->heartbeat_rate, 100.0f);
        p->heartbeat_volume = maxf(p->heartbeat_volume, p->infect / 120.0f);
        for (i = 0; i <= 6; i++)
            if (p->infect > (float)(i * 15 + 10) && temp <= (float)(i * 15 + 10)) {
                char rel[32];
                snprintf(rel, sizeof(rel), "SCP/008/Voices%d", i);
                snd_play(snd_get(rel), 1.0f, 0, 0);
            }
        if (p->infect > 20.0f && temp <= 20.0f) player_msg("You feel kinda feverish.", 6);
        else if (p->infect > 40.0f && temp <= 40.0f) player_msg("You feel nauseated.", 6);
        else if (p->infect > 60.0f && temp <= 60.0f) player_msg("The nausea's getting worse.", 6);
        else if (p->infect > 80.0f && temp <= 80.0f) player_msg("You feel very faint.", 6);
        else if (p->infect >= 91.5f) {
            p->blink_timer = maxf(minf(-10.0f * (p->infect - 91.5f), p->blink_timer), -10.0f);
            p->unable_to_move = 1;
            if (p->infect >= 92.7f && temp < 92.7f && can_teleport) {
                int r8 = world_find_room(G.w, "008");
                if (r8 >= 0) {
                    vec3 a = world_room_point_rs(G.w, r8, 0, 672, 352), b = world_room_point_rs(G.w, r8, 160, 672, -384);
                    world_stream(G.w, a, 1, NULL);
                    player_teleport(v3add(a, v3(0, 0.3f, 0)));
                    g_inf_npc = npc_create(NPC_CLASSD, v3add(b, v3(0, 0.3f, 0)), 0);
                    if (g_inf_npc >= 0) {
                        npc_set_texture(&g_npcs[g_inf_npc], "scientist2");
                        g_npcs[g_inf_npc].event = 9999;          /* scripted here */
                        g_npcs[g_inf_npc].ch[0] = snd_play(snd_get("SCP/008/KillScientist1"), 1.0f, 0, 0);
                    }
                }
            }
        }
        return;
    }
    p->infect = minf(p->infect + f * 0.004f, 100.0f);
    if (!can_teleport || g_inf_npc < 0 || !g_npcs[g_inf_npc].alive) {
        /* nowhere to be taken: the end, here (the message by where) */
        if (!strcmp(rn, "dimension1499"))
            str_copy(p->death_msg, "The whereabouts of SCP-1499 are still unknown, but a recon team has been dispatched to investigate reports of a violent attack to a church in the Russian town of [REDACTED].", sizeof(p->death_msg));
        else if (!strcmp(rn, "gatea") || !strcmp(rn, "exit1"))
            snprintf(p->death_msg, sizeof(p->death_msg), "Subject D-9341 found wandering around Gate %s. Subject was immediately terminated by Nine-Tailed Fox and sent for autopsy. SCP-008 infection was confirmed, after which the body was incinerated.", !strcmp(rn, "gatea") ? "A" : "B");
        else
            p->death_msg[0] = 0;
        player_kill(NULL);
        p->blink_timer = maxf(minf(-10.0f * (p->infect - 96.0f), p->blink_timer), -10.0f);
        return;
    }
    {
        Npc *n = &g_npcs[g_inf_npc];
        if (p->infect < 94.7f) {
            p->blur_timer = 900;
            if (p->infect > 94.5f) p->blink_timer = maxf(minf(-50.0f * (p->infect - 94.5f), p->blink_timer), -10.0f);
            p->yaw = point_yaw(p->pos, n->pos);
            n->yaw = point_yaw(n->pos, p->pos);
            p->force_move = 0.75f;
            p->force_angle = 0;
            p->injuries = 2.5f;
            p->bloodloss = 0;
            npc_animate(n, 357, 381, 0.3f, 1);
        } else {
            p->blur_timer = 950;
            p->unable_to_move = 1;
            p->yaw = point_yaw(p->pos, n->pos);
            if (temp < 94.7f) {
                Decal *d;
                n->ch[0] = snd_play(snd_get("SCP/008/KillScientist2"), 1.0f, 0, 0);
                str_copy(p->death_msg, "Subject D-9341 found ingesting Dr. [REDACTED] at Sector [REDACTED]. Subject was immediately terminated by Nine-Tailed Fox and sent for autopsy. SCP-008 infection was confirmed, after which the body was incinerated.", sizeof(p->death_msg));
                player_kill(NULL);
                d = decal_floor(3, n->pos, 1.0f, 0.8f);
                (void)d;
            }
            if (n->state2 == 0) { npc_animate(n, 13, 19, 0.3f, 0); if (n->frame >= 19.0f) n->state2 = 1; }
            else { npc_animate(n, 19, 13, -0.3f, 0); if (n->frame <= 13.0f) n->state2 = 0; }
        }
    }
}

/* a monitor (monitor.scm, already scaled) with its screen: frame 0-7 of SL_monitors, 8-11 of
 * SL_monitors_checkpoint (one 512x384 atlas of 128 px frames), -1 a dim live-feed screen. Drawn in three passes
 * so a wall of them is three batches: pass 0 the model, 1 the screen (inside spr_begin(0)), 2 the glare
 * (inside spr_begin(1)) */
static void draw_monitor_pass(vec3 p, float yaw, int frame, int pass)
{
    mat4 m;
    const float hw = 0.549f * 0.95f * 0.5f, hh = 0.370f * 0.95f * 0.5f, z = -0.004f;
    vec3 k[4];
    if (pass == 0) { draw_prop("monitor", p, 0, yaw, 0, 1.0f); return; }
    m = m4_entity(p, 0, yaw, 0, 1, 1, 1);
    k[0] = m4_point(m, v3(-hw, hh, z));
    k[1] = m4_point(m, v3(hw, hh, z));
    k[2] = m4_point(m, v3(hw, -hh, z));
    k[3] = m4_point(m, v3(-hw, -hh, z));
    if (pass == 1) {
        if (frame >= 0) {
            const Tex *t = img_get("gfx/sl_monitors_vita.jpg", TEXF_CLAMP);
            float u0 = frame < 8 ? (float)(frame % 4) * 0.25f : (float)(frame - 8) * 0.25f;
            float v0 = frame < 8 ? (float)(frame / 4) / 3.0f : 2.0f / 3.0f;
            spr_quad_uv(t, k, u0, v0, u0 + 0.25f, v0 + 1.0f / 3.0f, col4(200, 200, 200, 255));
        } else if (frame == -2 && g_feed_tex)
            spr_quad_uv(g_feed_tex, k, 0, 1, 1, 0, col4(190, 200, 190, 255));
        else if (frame == -3)
            spr_quad(img_get("gfx/aiface.jpg", TEXF_CLAMP), k, COL_WHITE);         /* (OldAiPics(0)) */
        else if (frame <= -10 && frame >= -15) {
            char rel[24];
            snprintf(rel, sizeof(rel), "gfx/895pic%d.jpg", -9 - frame);             /* (GorePics) */
            spr_quad(img_get(rel, TEXF_CLAMP), k, COL_WHITE);
        }
        else
            spr_quad(NULL, k, col4(22, 26, 24, 255));
    } else
        spr_quad(img_get("gfx/monitoroverlay.jpg", TEXF_CLAMP), k, col4(70, 70, 70, 255));
}

static void draw_monitor(vec3 p, float yaw, int frame)
{
    draw_monitor_pass(p, yaw, frame, 0);
    spr_begin(0);
    draw_monitor_pass(p, yaw, frame, 1);
    spr_end();
    spr_begin(1);
    draw_monitor_pass(p, yaw, frame, 2);
    spr_end();
}

static int feed_of_room(int ri);

/* room2sl: the wall of monitors (FillRoom: 15 slots, 7 is the camera's live screen) */
static void draw_room2sl_monitors(void)
{
    static const signed char k_frame[15] = { 0, 11, 2, 1, 10, 11, 11, -1, 4, 5, 3, 7, 11, 6, 11 };
    int ri, i, pass;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        vec3 pos[15];
        float yaws[15];
        int vis[15], any = 0;
        Event *sl;
        if (G.w->rooms[ri].dist > 6.0f || !world_room_ready(G.w, ri) || strcmp(world_room_name(G.w, ri), "room2sl")) continue;
        sl = room_event(ri, "room2sl");
        if (sl) draw_lever(sl, -49, 689, 912, sl->state3 >= 0 ? 1.0f : 0.0f);
        for (i = 0; i < 15; i++) {
            float x, y, z, yaw;
            if (i <= 2) { x = -207.94f; y = 648.0f + 112.0f * (float)i; z = -60.0686f; yaw = 105; }
            else if (i <= 5) { x = -231.489f; y = 648.0f + 112.0f * (float)(i - 3); z = 95.7443f; yaw = 90; }
            else if (i <= 8) { x = -231.489f; y = 648.0f + 112.0f * (float)(i - 6); z = 255.744f; yaw = 90; }
            else if (i <= 11) { x = -231.489f; y = 648.0f + 112.0f * (float)(i - 9); z = 415.744f; yaw = 90; }
            else { x = -208.138f; y = 648.0f + 112.0f * (float)(i - 12); z = 571.583f; yaw = 75; }
            pos[i] = world_room_point_rs(G.w, ri, x, y, z);
            yaws[i] = world_room_yaw(G.w, ri) + yaw;
            vis[i] = gfx_sphere_visible(pos[i], 0.4f);
            any |= vis[i];
        }
        if (!any) continue;
        for (pass = 0; pass < 3; pass++) {
            if (pass == 1) spr_begin(0);
            if (pass == 2) spr_begin(1);
            for (i = 0; i < 15; i++)
                if (vis[i]) {
                    int f = i == 7 && feed_of_room(ri) ? -2 : k_frame[i];
                    if (i == 4 && sl) f = sl->state3 == 1 ? (g_cp_timer[0] < 50.0f ? 9 : 10) : sl->state3 < 0 ? 8 : 10;
                    draw_monitor_pass(pos[i], yaws[i], f, pass);
                }
            if (pass) spr_end();
        }
    }
}

/* ---- security cameras (CreateSecurityCam / UpdateSecurityCams): the base turns back and forth through
 * +-turn around its angle (or follows the player); the head hangs 0.083 below it. The monitors of the camera
 * rooms are drawn with a dim static screen (the live feeds are not rendered: a second camera per monitor is
 * too much for the Vita) ---- */
typedef struct {
    const char *room;
    float x, y, z, angle, turn, pitch;
    int follow, screen;
    float sx, sy, sz, syaw;      /* the monitor, room units */
} CamDef;

static const CamDef k_cams[] = {
    { "lockroom", -688, 384, 688, 225, 45, 40, 0, 1, 668, 1.1f / RS, -96, 90 },
    { "lockroom", -112, 384, 112, 45, 45, 40, 0, 1, 96, 1.1f / RS, -668, 0 },
    { "lockroom2", 512, 384, 384, 135, 45, 40, 0, 1, 668, 1.1f / RS, -96, 90 },
    { "lockroom2", -384, 384, -512, 315, 45, 40, 0, 1, 96, 1.1f / RS, -668, 0 },
    { "checkpoint1", 192, 704, -960, 45, 0, 20, 0, 0, 0, 0, 0, 0 },
    { "room2nuke", 624, 1888, -312, 90, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "008", 578.956f, 444.956f, 772, 135, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "room513", -312, 414, 656, 0, 0, 0, 1, 0, 0, 0, 0, 0 },
    { "room966", -312, 414, 656, 225, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "testroom", 744, -856, 236, 0, 0, 0, 1, 0, 0, 0, 0, 0 },
    { "room2closets", 0, 704, 863, 180, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "start", -336, 352, 48, 270, 45, 20, 0, 1, 1456, 608, 352, 90 },
    { "room2scps", 560, 386, -416, 180, 30, 30, 0, 0, 0, 0, 0, 0 },
    { "room2scps", -560, 386, -416, 180, 30, 30, 0, 0, 0, 0, 0, 0 },
    { "room2scps", 560, 386, 480, 0, 30, 30, 0, 0, 0, 0, 0, 0 },
    { "room2scps", -560, 386, 480, 0, 30, 30, 0, 0, 0, 0, 0, 0 },
    { "room205", -1152, 900, 176, 90, 0, 0, 0, 0, 0, 0, 0, 0 },
    { "coffin", -320, 704, 288, 225, 45, 120, 0, 1, -800, 288, -340, 180 },
    { "room2ccont", -265, 1280, 105, 45, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "room106", 768, 1392, 1696, 315, 20, 45, 0, 1, -272, -544, 3020, -10 },
    { "room1archive", -256, 384, 640, 180, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "room3z3", -320, 384, 512.25f, 225, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "room1lifts", 384, 384, -960, 45, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "room1162", -192, 704, 192, 225, 45, 20, 0, 0, 0, 0, 0, 0 },
    { "room2scps2", 850, 350, 876, 220, 30, 30, 0, 0, 0, 0, 0, 0 },
    { "room2scps2", 600, 514, 150, 180, 30, 30, 0, 0, 0, 0, 0, 0 },
    { "room2sl", -159, 384, -929, 315, 0, 20, 0, 0, 0, 0, 0, 0 },
};

/* coffin: CoffinEffect (1 the coffin's own monitor, showing SCP-895; 0 the others, where SCP-079 shows itself
 * now and then); pstate: PlayerState; overlay: what the monitor shows over its picture (0 nothing, 1 SCP-079's
 * face, 2..7 one of SCP-895's pictures); ch: its sound (the camera's whirr, SCP-079's voice, the horror) */
typedef struct { int def, room; float curr, yaw, pitch; int dir; int coffin, overlay, ch; float pstate; } Cam;
#define MAX_CAMS 64
static Cam g_cams[MAX_CAMS];
static int g_ncams;

/* UpdateMonitorSaving: a security camera's monitor (AllowSaving: not room205's) within 1 of the eye, looked at,
 * nothing in between (Euclid saves only there or at a room's screen) */
int events_save_monitor_near(vec3 eye, vec3 fwd)
{
    int i;
    for (i = 0; i < g_ncams; i++) {
        const CamDef *d = &k_cams[g_cams[i].def];
        vec3 m, v;
        float len;
        if (!d->screen || !strcmp(d->room, "room205")) continue;
        if (G.w->rooms[g_cams[i].room].dist >= 6.0f && G.pl.room != g_cams[i].room) continue;
        m = world_room_point_rs(G.w, g_cams[i].room, d->sx, d->sy, d->sz);
        v = v3sub(m, eye);
        len = v3len(v);
        if (len >= 1.0f || len < 0.01f || v3dot(v3scale(v, 1.0f / len), fwd) < 0.7f) continue;
        if (world_visible(G.w, eye, v3sub(m, v3scale(v, 0.1f / len)))) return 1;
    }
    return 0;
}

static void cams_create(void)
{
    int ri, k;
    g_ncams = 0;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        const char *n = world_room_name(G.w, ri);
        for (k = 0; k < (int)(sizeof(k_cams) / sizeof(k_cams[0])) && g_ncams < MAX_CAMS; k++)
            if (!strcmp(n, k_cams[k].room)) {
                Cam *c = &g_cams[g_ncams++];
                memset(c, 0, sizeof(*c));
                c->def = k;
                c->room = ri;
                c->pitch = k_cams[k].pitch;
                c->yaw = world_room_yaw(G.w, ri) + k_cams[k].angle;
                c->coffin = !strcmp(n, "coffin");
            }
    }
}

/* UpdateSecurityCams for a camera near the player: its monitor (SCP-895 through the coffin's, SCP-079 on the
 * others) and the camera's whirr */
static void cam_screen(Cam *c, const CamDef *d)
{
    Player *p = &G.pl;
    int insight = 0;
    if (!strcmp(d->room, "room2sl")) c->coffin = 0;
    if (d->screen) {
        const vec3 s = world_room_point_rs(G.w, c->room, d->sx, d->sy, d->sz), eye = eye_now();
        const int prot = G.wearing_714 || G.wearing_hazmat >= 3 || G.wearing_gasmask >= 3, coffin = c->coffin == 1 || c->coffin == 3;
        vec3 v = v3sub(s, eye);
        float len = v3len(v);
        insight = p->blink_timer > -5.0f && len > 0.01f && gfx_sphere_visible(s, 0.2f) && world_visible(G.w, eye, v3sub(s, v3scale(v, 0.1f / len)));
        if (insight && coffin && !prot) { p->sanity -= G.fps_factor; G.sanity_hold = 1; }
        if (p->sanity < -1000.0f) {
            str_copy(p->death_msg, "\"What we know is that he died of cardiac arrest. My guess is that it was caused by SCP-895, although it has never been observed affecting video equipment from this far before. Further testing is needed to determine whether SCP-895's \"Red Zone\" is increasing.\"", sizeof(p->death_msg));
            if (p->vomit_timer < -10.0f) player_kill(NULL);
        }
        if (p->vomit_timer < 0 && p->sanity < -800.0f) { G.sanity_hold = 1; p->sanity = -1010.0f; }
        if (coffin && !prot) {
            if (insight) {
                /* it pulls the eyes in, more and more */
                pull_view(s, clampf(15000.0f / maxf(-p->sanity, 1.0f), 20.0f, 200.0f));
                if (p->sanity < -800.0f) {
                    if (Rand(1, 3) == 1) c->overlay = 0;
                    if (Rand(1, 6) < 5) {
                        c->overlay = 2 + Rand(0, 5);
                        if (c->pstate == 1) snd_play(horror_snd(1), 1.0f, 0, 0);
                        c->pstate = 2;
                        if (!ch_playing(c->ch)) c->ch = snd_play(horror_snd(4), 1.0f, 0, 0);
                        if (c->coffin == 3 && Rand(1, 200) == 1) { c->coffin = 2; c->pstate = (float)Rand(10000, 20000); }
                    }
                    p->blur_timer = 1000;
                    if (p->vomit_timer == 0) p->vomit_timer = 1;
                } else if (p->sanity < -500.0f) {
                    if (Rand(1, 7) == 1) c->overlay = 0;
                    if (Rand(1, 50) == 1) {
                        c->overlay = 2 + Rand(0, 5);
                        if (c->pstate == 0) snd_play(horror_snd(0), 1.0f, 0, 0);
                        c->pstate = maxf(c->pstate, 1.0f);
                        if (c->coffin == 3 && Rand(1, 100) == 1) { c->coffin = 2; c->pstate = (float)Rand(10000, 20000); }
                    }
                } else
                    c->overlay = 0;
            }
        } else if (insight && prot)
            c->overlay = 0;
        if ((insight && c->coffin == 0) || c->coffin == 2) {
            /* SCP-079 breaking in: a moment about once a minute, its face and its voice */
            long ms = (long)(G.time * 1000.0);
            if (c->pstate == 0) c->pstate = (float)Rand(60000, 65000);
            if (Rand(1, 500) == 1) c->overlay = 1;
            if (ms % (long)c->pstate >= Rand(0, 600)) c->overlay = 0;
            else {
                if (!ch_playing(c->ch)) {
                    char rel[32];
                    snprintf(rel, sizeof(rel), "SCP/079/Broadcast%d", Rand(1, 3));
                    c->ch = snd_play(snd_get(rel), 1.0f, 0, 0);
                    if (c->coffin == 2) { c->coffin = 3; c->pstate = 0; }
                }
                c->overlay = 1;
            }
        }
    }
    if (!insight) c->ch = loop3d(c->ch, "General/Camera", world_room_point_rs(G.w, c->room, d->x, d->y, d->z), 4.0f, 1.0f);
}

static void cams_update(void)
{
    int i;
    /* the MTF's camera check: 90 seconds, then they announce what they saw */
    if (G.mtf_cam_timer > 0 && G.mtf_cam_timer < 70.0f * 90.0f) G.mtf_cam_timer += G.fps_factor;
    else if (G.mtf_cam_timer >= 70.0f * 90.0f) {
        G.mtf_cam_timer = 0;
        if (!G.player_detected) {
            if (G.mtf_cam_seen) {
                char rel[48];
                snprintf(rel, sizeof(rel), "Character/MTF/AnnouncCameraFound%d", Rand(1, 2));
                snd_play(snd_get(rel), 1.0f, 0, 0);
                G.player_detected = 1;          /* they know where the player is for 30 s */
                G.mtf_cam_timer = 70.0f * 60.0f;
            } else
                snd_play(snd_get("Character/MTF/AnnouncCameraNoFound"), 1.0f, 0, 0);
        }
        G.mtf_cam_seen = 0;
        if (G.mtf_cam_timer == 0) G.player_detected = 0;
    }
    for (i = 0; i < g_ncams; i++) {
        Cam *c = &g_cams[i];
        const CamDef *d = &k_cams[c->def];
        if (G.w->rooms[c->room].dist >= 6.0f && G.pl.room != c->room) continue;
        if (d->follow) {
            vec3 head = v3add(world_room_point_rs(G.w, c->room, d->x, d->y, d->z), v3(0, -0.083f, 0)), eye = eye_now();
            float dx = eye.x - head.x, dz = eye.z - head.z, py = -atan2f(eye.y - head.y, sqrtf(dx * dx + dz * dz)) * RAD2DEG;
            c->yaw = curve_angle(point_yaw(head, eye), c->yaw, 75.0f);
            c->pitch = curve_angle(clampf(py, 40.0f, 70.0f), c->pitch, 75.0f);
        } else {
            if (d->turn > 0) {
                if (c->dir == 0) { c->curr += 0.2f * G.fps_factor; if (c->curr > d->turn * 1.3f) c->dir = 1; }
                else { c->curr -= 0.2f * G.fps_factor; if (c->curr < -d->turn * 1.3f) c->dir = 0; }
            }
            c->yaw = world_room_yaw(G.w, c->room) + d->angle + clampf(c->curr, -d->turn, d->turn);
        }
        if (G.mtf_cam_timer > 0 && !G.mtf_cam_seen) {
            vec3 head = v3add(world_room_point_rs(G.w, c->room, d->x, d->y, d->z), v3(0, -0.083f, 0)), eye = eye_now();
            if (fabsf(wrap_angle(point_yaw(head, eye) - c->yaw + 180.0f) - 180.0f) < 60.0f && world_visible(G.w, head, eye)) G.mtf_cam_seen = 1;
        }
        cam_screen(c, d);
    }
#ifndef __vita__
    if (getenv("SCP_LOOK_CAM") && G.frame == 5) {
        /* (tests: stand 1.2 in front of the nearest camera monitor, looking at it) */
        int best = -1, k;
        float bd = 1e9f;
        for (i = 0; i < g_ncams; i++)
            if (k_cams[g_cams[i].def].screen) {
                const CamDef *d = &k_cams[g_cams[i].def];
                float dd = v3dist(world_room_point_rs(G.w, g_cams[i].room, d->sx, d->sy, d->sz), G.pl.pos);
                if (dd < bd) { bd = dd; best = i; }
            }
        for (k = 0; k < 2 && best >= 0; k++) {
            const CamDef *d = &k_cams[g_cams[best].def];
            vec3 s = world_room_point_rs(G.w, g_cams[best].room, d->sx, d->sy, d->sz);
            vec3 at = v3mad(s, yaw_dir(world_room_yaw(G.w, g_cams[best].room) + d->syaw + (k ? 0.0f : 180.0f)), 1.2f);
            if (!world_visible(G.w, s, at)) continue;
            player_teleport(v3(at.x, s.y - 0.4f, at.z));
            G.pl.yaw = point_yaw(at, s);
            plat_log("look cam: %s monitor at %.2f %.2f %.2f", d->room, s.x, s.y, s.z);
            break;
        }
    }
#endif
}

static void cams_draw(void)
{
    int i;
    for (i = 0; i < g_ncams; i++) {
        Cam *c = &g_cams[i];
        const CamDef *d = &k_cams[c->def];
        vec3 p;
        if (G.w->rooms[c->room].dist > 6.0f || !world_room_ready(G.w, c->room)) continue;
        p = world_room_point_rs(G.w, c->room, d->x, d->y, d->z);
        if (gfx_sphere_visible(p, 0.3f)) {
            draw_prop("cambase", p, 0, c->yaw, 0, 1.0f);
            draw_prop("camhead", v3add(p, v3(0, -0.083f, 0)), c->pitch, c->yaw, 0, 1.0f);
        }
        if (d->screen) {
            vec3 s = world_room_point_rs(G.w, c->room, d->sx, d->sy, d->sz);
            if (gfx_sphere_visible(s, 0.4f))
                draw_monitor(s, world_room_yaw(G.w, c->room) + d->syaw, c->overlay == 1 ? -3 : (c->overlay >= 2 ? -8 - c->overlay : (g_feed_sel == i && g_feed_tex && !g_feed_drawing ? -2 : -1)));
        }
    }
}

/* the camera whose monitor the player is nearest to (within 4 units, on screen) gets the live feed */
static int feed_select(vec3 *eye, float *pitch, float *yaw, float *fov)
{
    float best = 4.0f;
    int i, sel = -1;
    vec3 e = eye_now(), head;
    for (i = 0; i < g_ncams; i++) {
        Cam *c = &g_cams[i];
        const CamDef *d = &k_cams[c->def];
        vec3 s;
        float dist;
        if (G.w->rooms[c->room].dist > 6.0f) continue;
        if (d->screen) s = world_room_point_rs(G.w, c->room, d->sx, d->sy, d->sz);
        else if (!strcmp(d->room, "room2sl")) s = world_room_point_rs(G.w, c->room, -231.489f, 760, 255.744f);
        else continue;
        dist = v3dist(s, e);
        if (dist < best && gfx_sphere_visible(s, 0.3f)) { best = dist; sel = i; }
    }
    g_feed_sel = sel;
    if (sel < 0) return 0;
    {
        Cam *c = &g_cams[sel];
        const CamDef *d = &k_cams[c->def];
        head = v3add(world_room_point_rs(G.w, c->room, d->x, d->y, d->z), v3(0, -0.083f, 0));
        *yaw = c->yaw;
        *pitch = c->pitch;
        *eye = v3add(head, v3scale(yaw_dir(c->yaw), 0.1f));
        *fov = 2.0f * atanf(1.0f / 0.8f) * RAD2DEG;
    }
    return 1;
}

static int feed_of_room(int ri)
{
    return g_feed_sel >= 0 && g_feed_sel < g_ncams && g_cams[g_feed_sel].room == ri && g_feed_tex && !g_feed_drawing;
}

/* ---- room ambience (the RMesh "soundemitter" entities, roomsounds.txt from data part 49): up to 4 looping
 * sounds per room, heard within their range while the player is within 16 units of the room ---- */
typedef struct { int room, snd; vec3 pos; float range; int ch; } RoomSound;
#define MAX_RSOUNDS 96
static RoomSound g_rsnd[MAX_RSOUNDS];
static int g_nrsnd;

static void room_sounds_create(void)
{
    static const char *const k_amb[11] = { NULL, "Ambient/Room ambience/rumble", "Ambient/Room ambience/lowdrone",
                                           "Ambient/Room ambience/pulsing", "Ambient/Room ambience/ventilation",
                                           "Ambient/Room ambience/drip", "Alarm/Alarm", "Ambient/Room ambience/895",
                                           "Ambient/Room ambience/fuelpump", "Ambient/Room ambience/Fan",
                                           "Ambient/Room ambience/servers1" };
    char path[600], *buf;
    size_t size;
    int ri;
    (void)k_amb;
    g_nrsnd = 0;
    buf = (char *)file_read_all(data_path(path, sizeof(path), "roomsounds.txt"), &size);
    if (!buf) return;
    for (ri = 0; ri < G.w->nrooms && g_nrsnd < MAX_RSOUNDS; ri++) {
        const char *l = table_find(buf, world_room_name(G.w, ri));
        while (l && *l && *l != '\n' && *l != '\r' && g_nrsnd < MAX_RSOUNDS) {
            float x, y, z, r;
            int s;
            if (sscanf(l, "%f,%f,%f,%d,%f", &x, &y, &z, &s, &r) == 5 && s >= 1 && s <= 10) {
                RoomSound *q = &g_rsnd[g_nrsnd++];
                q->room = ri;
                q->snd = s;
                q->pos = world_room_point_rs(G.w, ri, x, y, z);
                q->range = r;
                q->ch = -1;
            }
            l += strcspn(l, ";\n\r");
            if (*l == ';') l++;
        }
    }
    free(buf);
}

static void room_sounds_update(void)
{
    static const char *const k_amb[11] = { NULL, "Ambient/Room ambience/rumble", "Ambient/Room ambience/lowdrone",
                                           "Ambient/Room ambience/pulsing", "Ambient/Room ambience/ventilation",
                                           "Ambient/Room ambience/drip", "Alarm/Alarm", "Ambient/Room ambience/895",
                                           "Ambient/Room ambience/fuelpump", "Ambient/Room ambience/Fan",
                                           "Ambient/Room ambience/servers1" };
    int i;
    for (i = 0; i < g_nrsnd; i++) {
        RoomSound *q = &g_rsnd[i];
        vec3 o = G.w->rooms[q->room].off;
        if (fabsf(o.x - G.pl.pos.x) < 16.0f && fabsf(o.z - G.pl.pos.z) < 16.0f && v3dist(q->pos, G.pl.pos) < q->range)
            q->ch = loop3d(q->ch, k_amb[q->snd], q->pos, q->range, 1.0f);
        else if (q->ch > 0 && ch_playing(q->ch) && v3dist(q->pos, G.pl.pos) > q->range + 1.0f) {
            ch_stop(q->ch);
            q->ch = -1;
        }
    }
}

/* PlayerInReachableRoom: not in the pocket dimension, Gate A, SCP-1499's world, the intro, Gate B's surface,
 * the forest, or (unless asked, or on Keter) the bottom of SCP-049's chamber */
int player_in_reachable_room(int can_049)
{
    const char *rn;
    if (G.pl.room < 0) return 0;
    rn = world_room_name(G.w, G.pl.room);
    if (!strcmp(rn, "pocketdimension") || !strcmp(rn, "gatea") || !strcmp(rn, "dimension1499") || !strcmp(rn, "173"))
        return 0;
    if (!strcmp(rn, "exit1") && G.pl.pos.y > G.w->rooms[G.pl.room].off.y + 1040.0f * RS) return 0;
    if (!strcmp(rn, "room860") && G.forest > 0.0f) return 0;
    if (!can_049 && G.set.difficulty < 2 && !strcmp(rn, "room049") && G.pl.pos.y <= G.w->rooms[G.pl.room].off.y - 2848.0f * RS)
        return 0;
    return 1;
}

/* PlayAnnouncement: the intercom; a new announcement cuts off the one playing */
static int g_announce_ch;
static void announce(const char *rel)
{
    if (g_announce_ch && ch_playing(g_announce_ch)) ch_stop(g_announce_ch);
    g_announce_ch = snd_play(snd_get(rel), 0.8f, 0, 0);
}

static void evw_room966(Event *e) { ev_spawn_room(e, NPC_966, 2, 0, 0, 1.0f); }
static void ev_none(Event *e) { (void)e; }

/* the events' updates by name (resolved once per event: the name chain cost ~80 string compares per event a
 * frame) */
static EventFn ev_handler(const char *name)
{
    static const struct { const char *name; EventFn fn; } t[] = {
        { "alarm", ev_alarm },
        { "173intro", intro_update },
        { "room2servers", ev_room2servers },
        { "room049", ev_room049 },
        { "room3storage", ev_storage },
        { "room2nuke", ev_room2nuke },
        { "tunnel106", ev_tunnel106 },
        { "lockroom173", ev_lockroom173 },
        { "room2doors173", ev_room2doors173 },
        { "lockroom096", ev_lockroom096 },
        { "room2trick", ev_room2trick },
        { "106victim", ev_106victim },
        { "106sinkhole", ev_106sinkhole },
        { "096spawn", ev_096spawn },
        { "682roar", ev_682roar },
        { "room3door", ev_room3door },
        { "buttghost", ev_buttghost },
        { "toiletguard", ev_toiletguard },
        { "room2elevator", ev_room2elevator },
        { "room2elevator2", ev_room2elevator2 },
        { "room3tunnel", ev_room3tunnel },
        { "checkpoint", ev_checkpoint },
        { "room2fan", ev_room2fan },
        { "room012", ev_room012 },
        { "room2closets", ev_room2closets },
        { "testroom173", ev_testroom173 },
        { "room2ccont", ev_room2ccont },
        { "room079", ev_room079 },
        { "pj", ev_pj },
        { "room1archive", ev_room1archive },
        { "room2offices2", ev_room2offices2 },
        { "room2offices3", ev_room2offices3 },
        { "room2pit", ev_room2pit },
        { "room2pit106", ev_room2pit106 },
        { "room2pipes106", ev_room2pipes106 },
        { "room2poffices2", ev_room2poffices2 },
        { "room2scps2", ev_room2scps2 },
        { "room2shaft", ev_room2shaft },
        { "room3pitduck", ev_room3pitduck },
        { "room3servers", ev_room3servers },
        { "room4", ev_room4 },
        { "room4tunnels", ev_room4tunnels },
        { "room2gw_b", ev_room2gw_b },
        { "tunnel2", ev_tunnel2 },
        { "tunnel2smoke", ev_tunnel2smoke },
        { "testroom", ev_testroom },
        { "medibay", ev_medibay },
        { "008", ev_008 },
        { "room1lifts", ev_room1lifts },
        { "room1162", ev_room1162 },
        { "room2storage", ev_room2storage },
        { "endroom106", ev_endroom106 },
        { "room205", ev_room205 },
        { "room1123", ev_room1123 },
        { "room_gw", ev_room_gw },
        { "room2cafeteria", ev_room2cafeteria },
        { "room035", ev_room035 },
        { "room2sl", ev_room2sl },
        { "dimension1499", d1499_event },
        { "room2offices035", ev_room2offices035 },
        { "1048a", ev_1048a },
        { "room3pit1048", ev_room3pit1048 },
        { "room966", evw_room966 },
        { "pocketdimension", ev_pocket },
        { "914", ev_914 },
        { "room2tesla", ev_tesla },
        { "room106", ev_room106 },
        { "coffin", ev_coffin },
        { "room2tunnel", ev_room2tunnel },
        { "room860", ev_room860 },
        { "exit1", ev_gate_b },
        { "gateaentrance", ev_gate_a },
    };
    size_t k;
    for (k = 0; k < sizeof(t) / sizeof(t[0]); k++)
        if (!strcmp(t[k].name, name)) return t[k].fn;
    return ev_none;
}

void events_update(void)
{
    G.no_save = 0;
    int i;
    G.forest = 0.0f;
    endings_frame();
    cp_monitors_time();
    G.fog_override = 0;
    G.ambient_override = 0;
    g_music_want = g_music_npc;
    g_music_npc = NULL;
    for (i = 0; i < g_nevents; i++) {
        Event *e = &g_events[i];
        if (!e->active) continue;
        if (!e->fn) e->fn = ev_handler(e->name);
        if (e->fn != ev_none) e->fn(e);
    }
    rlifts_update();
    update_infect();
    cams_update();
    scp294_tick();
    room_sounds_update();
    /* SCP-106's grab: falling into the floor, then the pocket dimension; (room049: falling over) */
    if (G.pl.fall_timer < 0 && G.pl.kill_timer >= 0) {
        if (g_fall_049) {
            if (G.pl.fall_timer > -231.0f) G.pl.fall_timer = maxf(G.pl.fall_timer - G.fps_factor, -232.0f);
            G.pl.pitch = curve_value(-30.0f, G.pl.pitch, 30.0f);
            G.pl.roll = curve_value(70.0f, G.pl.roll, 25.0f);
            G.pl.crouch_state = curve_value(1.6f, G.pl.crouch_state, 20.0f);
            G.pl.unable_to_move = 1;
        } else {
            G.pl.fall_timer -= G.fps_factor;
            G.pl.pos.y -= 0.003f * G.fps_factor;
            G.pl.blink_timer = maxf(G.pl.blink_timer, -10.0f);
            if (G.pl.fall_timer < -250.0f) pocket_enter();
        }
    }
    /* zone ambience and music */
    if (G.pl.room >= 0) {
        int z = G.w->map->rooms[G.pl.room].zone;
        static const char *const zmusic[4] = { NULL, "The Dread", "HeavyContainment", "EntranceZone" };
        if (g_music_want) {
            char rel[64];
            snprintf(rel, sizeof(rel), "SFX/Music/%s.ogg", g_music_want);
            if (!g_music_want[0]) { if (music_current()[0]) music_stop(); }
            else if (strcmp(music_current(), rel)) music_play(g_music_want, 0.5f);
            g_zone_music = -1;
        } else if (z >= 1 && z <= 3 && (z != g_zone_music || !music_current()[0] || !strcmp(music_current(), "SFX/Music/Menu.ogg")) && !(event_find("alarm") >= 0 && g_events[event_find("alarm")].state2 == 0 &&
                                                     g_events[event_find("alarm")].room == G.pl.room)) {
            music_play(zmusic[z], 0.5f);
            g_zone_music = z;
        }
        g_amb_timer -= G.fps_factor;
        {
            const char *rn = world_room_name(G.w, G.pl.room);
            int quiet = !strcmp(rn, "pocketdimension") || !strcmp(rn, "gatea") || !strcmp(rn, "exit1");
            if (g_amb_timer <= 0 && !quiet && ((z >= 1 && z <= 3) || G.forest > 0.0f || !strcmp(rn, "173"))) {
                /* the ambience (PlayerZone): the zone's (11, 11, 12), 1 in 3 the general ones (15), the cells before
                 * the breach (Pre-breach, 5), the forest's (10) */
                char rel[48];
                static const int zn[4] = { 0, 11, 11, 12 };
                if (G.forest > 0.0f) snprintf(rel, sizeof(rel), "Ambient/Forest/ambient%d", Rand(1, 10));
                else if (!strcmp(rn, "173")) snprintf(rel, sizeof(rel), "Ambient/Pre-breach/Ambient%d", Rand(1, 5));
                else if (Rand(1, 3) == 1) snprintf(rel, sizeof(rel), "Ambient/General/Ambient%d", Rand(1, 15));
                else snprintf(rel, sizeof(rel), "Ambient/Zone%d/Ambient%d", z, Rand(1, zn[z]));
                snd_play(snd_get(rel), Rnd(0.3f, 0.6f), Rnd(-0.8f, 0.8f), 0);
                g_amb_timer = Rnd(70.0f * 15.0f, 70.0f * 40.0f);
            }
            /* SCP-079 breaks into the intercom now and then (Rand(50000) = 3 a frame, at 60 a second) */
            if (!quiet && strcmp(rn, "room860") && strcmp(rn, "room1123") && strcmp(rn, "173") && strcmp(rn, "dimension1499") &&
                Rnd(0.0f, 50000.0f) < G.fps_factor * (60.0f / 70.0f)) {
                char rel[32];
                g_light_blink = Rnd(1.0f, 2.0f);
                snprintf(rel, sizeof(rel), "SCP/079/Broadcast%d", Rand(1, 7));
                snd_play(snd_get(rel), 1.0f, 0, 0);
            }
        }
    }
    /* UpdateMTF: Nine-Tailed Fox arrives when the player gets near the entrance zone */
    if (G.pl.room >= 0 && !strcmp(world_room_name(G.w, G.pl.room), "gateaentrance")) {
    } else if (G.mtf_timer == 0) {
        int ent = map_room_named(G.w->map, &G.w->mt, "gateaentrance");
        if (ent >= 0 && Rand(1, 30) == 1 && fabsf(G.w->rooms[ent].off.z - G.pl.pos.z) < 30.0f && G.pl.room >= 0 &&
            !G.w->map->rooms[G.pl.room].offgrid) {
            int k;
            snd_play(snd_get("Character/MTF/Announc"), 0.8f, 0, 0);
            G.mtf_timer = G.fps_factor;
            G.mtf_spawned = 1;
            (void)k;
            mtf_spawn(world_room_point(G.w, ent, 0, 0.5f, 0));
        }
    } else {
        float t0 = G.mtf_timer;
        int reach = player_in_reachable_room(0);
        G.mtf_timer += G.fps_factor;
        if (t0 < 70.0f * 120.0f && G.mtf_timer >= 70.0f * 120.0f && reach) announce("Character/MTF/AnnouncAfter1");
        if (t0 < 70.0f * 240.0f && G.mtf_timer >= 70.0f * 240.0f && reach) announce("Character/MTF/AnnouncAfter2");
        if (t0 < 70.0f * 300.0f && G.mtf_timer >= 70.0f * 300.0f && reach) {
            /* (carrying an SCP item other than 035 and 093: their own line) */
            char rel[48];
            int k, scp = 0;
            for (k = 0; k < 10; k++) {
                const char *nm = g_inv[k] >= 0 ? g_itpl[g_items[g_inv[k]].tmpl].name : "";
                if (!strncmp(nm, "SCP-", 4) && strncmp(nm, "SCP-035", 7) && strncmp(nm, "SCP-093", 7)) scp = 1;
            }
            if (scp) str_copy(rel, "Character/MTF/ThreatAnnouncPossession", sizeof(rel));
            else snprintf(rel, sizeof(rel), "Character/MTF/ThreatAnnounc%d", Rand(1, 3));
            announce(rel);
        }
        if (t0 < 70.0f * 360.0f && G.mtf_timer >= 70.0f * 360.0f && reach) announce("Character/MTF/ThreatAnnouncFinal");
    }
    /* LightBlink: the lights flickering darken the view (darkA) */
    if (g_light_blink > 0) g_light_blink = maxf(g_light_blink - G.fps_factor / 35.0f, 0.0f);
    if (g_light_blink > 0) G.pl.dark = minf(maxf(G.pl.dark, g_light_blink * Rnd(0.3f, 0.8f)), 1.0f);
    endings_update();
    if (G.pl.room >= 0) G.w->rooms[G.pl.room].found = 1;
}

void events_draw(void)
{
    d1499_draw();
    intro_draw();
    draw_checkpoint_1048();
    draw_checkpoint_monitors();
    draw_coffin();
    draw_start_props();
    draw_room2servers();
    events_draw_914();
    draw_tesla();
    draw_storage();
    draw_room106();
    draw_room860();
    draw_pocket();
    draw_room049();
    draw_room2nuke();
    draw_fans();
    draw_room012();
    draw_testroom173();
    draw_room2ccont();
    draw_room079();
    draw_ducks();
    draw_testroom();
    draw_gw_pipes();
    draw_room2shaft();
    draw_room1lifts();
    draw_room3pit1048();
    draw_room205();
    draw_room1123();
    draw_room035();
    draw_008();
    cams_draw();
    draw_room2sl_monitors();
    endings_draw();
}

void events_hud(void)
{
    if (g_895_flash > 0) {
        char rel[32];
        snprintf(rel, sizeof(rel), "gfx/895pic%d.jpg", g_895_pic);
        ui_image(img_get(rel, TEXF_CLAMP | TEXF_NOMIP), 0, 0, 960, 544, col4(255, 255, 255, (int)(minf(g_895_flash * 4.0f, 1.0f) * 200.0f)));
        g_895_flash -= G.dt;
    }
    if (g_pd_img && G.w->map->pd_room >= 0 && G.pl.room == G.w->map->pd_room) {
        /* (drawn at its own size at the game's resolution, shaking: scaled for 544 lines as from 768) */
        const float k = 544.0f / 768.0f;
        const Tex *t = img_get(g_pd_img == 1 ? "gfx/106face.jpg" : "gfx/kneelmortal.jpg", TEXF_CLAMP | TEXF_NOMIP);
        float w = (g_pd_img == 1 ? 585.0f : 512.0f) * k, h = (g_pd_img == 1 ? 569.0f : 512.0f) * k;
        ui_image(t, 480.0f - (float)Rand(310, 390) * k, 272.0f - (float)Rand(290, 310) * k, w, h, COL_WHITE);
    }
    endings_hud();
}

void events_save(Buf *b)
{
    int i, k;
    buf_i32(b, g_nevents);
    for (i = 0; i < g_nevents; i++) {
        const Event *e = &g_events[i];
        buf_str(b, e->name);
        buf_i32(b, e->room);
        buf_f32(b, e->state);
        buf_f32(b, e->state2);
        buf_f32(b, e->state3);
        buf_f32(b, e->timer);
        buf_i32(b, e->active);
        for (k = 0; k < 6; k++) buf_i32(b, e->npc[k]);
    }
}

void events_load(Buf *b)
{
    int i, k, n = rd_i32(b);
    events_reset();
    cams_create();
    room_sounds_create();
    props_create();
    for (i = 0; i < n && i < MAX_EVENTS && !b->bad; i++) {
        Event *e = &g_events[i];
        rd_str(b, e->name, sizeof(e->name));
        e->room = rd_i32(b);
        e->state = rd_f32(b);
        e->state2 = rd_f32(b);
        e->state3 = rd_f32(b);
        e->timer = rd_f32(b);
        e->active = rd_i32(b);
        for (k = 0; k < 6; k++) e->npc[k] = rd_i32(b);
        g_nevents = i + 1;
    }
    /* a save made in the middle of the start room's scene: the NPCs' paths and motion are not saved, so they
     * stood there for good. Start the scene again from its beginning. */
    i = event_find("alarm");
    if (i >= 0 && g_events[i].active && g_events[i].state > 0 && g_events[i].state2 == 0) {
        Event *e = &g_events[i];
        for (k = 1; k <= 5; k++)
            if (e->npc[k] >= 0) { npc_remove(e->npc[k]); e->npc[k] = -1; }
        e->state = e->state3 = e->timer = 0;
    }
}

void events_music(const char *name) { g_music_want = name; }
int events_refined(void) { return g_refined; }
