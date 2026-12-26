/* The intro: UpdateEvents "173" and FillRoom "173". The player wakes up in a Class D cell, reads the
 * orientation leaflet, is let out by Agent Ulgrin and escorted (the PA, a scientist at a door, guards and a
 * Class D walking by downstairs) to SCP-173's chamber; at the chamber door Ulgrin hands over SCP-173's
 * document. Inside, Dr. Franklin talks the player and two Class D up to SCP-173 (refusing: the balcony guard
 * shoots); the door bangs, the lights go out, SCP-173 kills both Class D and the guard, and the player is moved
 * into the same chamber in the start room.
 *
 * Event fields as the original's: state (EventState: 0, 1..5000 the Class D walking in, 10000.. inside,
 * 14000.. the blackout, 20000.. the guard), state2 (EventState2: 1 over), state3 (EventState3: 1..15 waking
 * up, ..170 the cell, ..700 the guard opens it, ..800, ..900 the escort, 905 the document, 910, 0 the chamber).
 * NPCs (e\room\NPC): 0 the balcony guard, 1-2 the Class D in the chamber, 3 Ulgrin, 4 the second escort, 5 the
 * guard with the music in the cell block, 6 Dr. Franklin, 7 the scientist at his desk, 8-10 guards and a Class
 * D walking past downstairs. */
#include "intro.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "decals.h"
#include "events.h"
#include "game.h"
#include "hud.h"
#include "items.h"
#include "nav.h"
#include "particles.h"
#include "plat.h"
#include "scp049.h"

#define anim npc_animate_b

static struct {
    int room;
    int npc[11];
    int ch[11];                  /* n\SoundChn of each */
    int ch2[11];                 /* n\SoundChn2 */
    int snd2_played[11];         /* (n\Sound2 <> 0) */
    char pa[512];                /* e\EventStr: the PA announcement still to play ("done" when over) */
    int pa_ch;                   /* e\SoundCHN */
    int amb_ch;                  /* e\SoundCHN2: the chamber's ambience */
    int see173;                  /* IntroSFX(17) still to play */
    int extra;                   /* 173_2 and the labels are still there */
    int d1, d2, d3, d6, d7;      /* RoomDoors */
    int npc5_loop;
    int npc7_snd;
} I;

static vec3 rp(float x, float y, float z) { return world_room_point_rs(G.w, I.room, x, y, z); }
static vec3 off(void) { return G.w->rooms[I.room].off; }

static Npc *N(int i) { return I.npc[i] >= 0 && g_npcs[I.npc[i]].alive ? &g_npcs[I.npc[i]] : NULL; }

static float dist_xz(vec3 a, vec3 b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z)); }

static int door_at(float x, float z) { return world_door_near(G.w, rp(x, 0, z), 0.6f); }

/* UseDoor(d, False): toggles it (locked ones too: the event unlocks them around the call) */
static void use_door(int di)
{
    if (di < 0) return;
    world_door_set(G.w, di, !G.w->doors[di].open, 1);
}

static void say(int i, const char *rel, float range)
{
    Npc *n = N(i);
    if (!n) return;
    ch_stop(I.ch[i]);
    I.ch[i] = snd_play3d(snd_get(rel), n->pos, range, 1.0f, 0);
}

static void sayf(int i, const char *fmt, int k, float range)
{
    char rel[96];
    snprintf(rel, sizeof(rel), fmt, k);
    say(i, rel, range);
}

static void face_to(Npc *n, vec3 p, float smooth) { n->yaw = curve_angle(point_yaw(n->pos, p), n->yaw, smooth); }

static void sfx(const char *rel) { snd_play(snd_get(rel), 1.0f, 0, 0); }

/* FindPath (the original's ignores the doors: the escort walks through the ones the event opens) */
static void find_path(Npc *n, vec3 to)
{
    n->npath = nav_find(n->pos, to, n->path, 20, 2);
    n->path_i = 0;
    n->path_status = n->npath > 0 ? 1 : 2;
}

static int intro_npc(int type, vec3 p, float yaw)
{
    int k = npc_create(type, p, yaw);
    if (k >= 0) g_npcs[k].angle = yaw;
    return k;
}

void intro_create(int room)
{
    int x, z;
    vec3 o;
    memset(&I, 0, sizeof(I));
    I.room = -1;
    I.room = room;
    for (x = 0; x < 11; x++) I.npc[x] = -1;
    I.extra = 1;
    I.see173 = 1;
    if (room < 0) return;
    o = off();
    /* 173_2: the offices downstairs (HIT_MAP), until the chamber */
    world_set_prop_coll(G.w, 4, "173_2", o, world_room_yaw(G.w, room));
    /* FillRoom's blood: a big stain where SCP-173 stands, four around the Class D's spots */
    {
        vec3 p5 = rp(1472, 0, 912);
        Decal *d = decal_create(Rand(4, 5), v3(p5.x, o.y + 0.002f, p5.z), 90, Rnd(0, 360), 0, 1.2f, 1.0f);
        (void)d;
    }
    for (x = 0; x < 2; x++)
        for (z = 0; z < 2; z++) {
            vec3 p = rp(700.0f + (float)x * 700.0f, 0, 600.0f * (float)z);
            decal_create(Rand(4, 6), v3(p.x + Rnd(-0.5f, 0.5f), o.y + Rnd(0.001f, 0.0018f), p.z + Rnd(-0.5f, 0.5f)), 90, Rnd(0, 360), 0,
                         Rnd(0.5f, 0.8f), Rnd(0.8f, 1.0f));
        }
}

int intro_active(void)
{
    int ie = event_find("173intro");
    return ie >= 0 && g_events[ie].active && g_events[ie].state2 == 0;
}

/* the PA: e\EventStr built from the clips, played one after another */
static void pa_make(void)
{
    char *s = I.pa;
    const char *who = "";
    int n = 0;
    if (Rand(1, 3) == 1) {
        snprintf(s, sizeof(I.pa), "scripted/scripted%d.ogg|off.ogg|", Rand(1, 5));
        return;
    }
    n += snprintf(s + n, sizeof(I.pa) - n, "1/attention%d.ogg", Rand(1, 2));
    switch (Rand(1, 3)) {
    case 1: who = "crew"; n += snprintf(s + n, sizeof(I.pa) - n, "|2/crew%d.ogg", Rand(0, 5)); break;
    case 2: who = "scientist"; n += snprintf(s + n, sizeof(I.pa) - n, "|2/scientist%d.ogg", Rand(0, 19)); break;
    default: who = "security"; n += snprintf(s + n, sizeof(I.pa) - n, "|2/security%d.ogg", Rand(0, 5)); break;
    }
    if (Rand(1, 2) == 1 && !strcmp(who, "scientist")) {
        n += snprintf(s + n, sizeof(I.pa) - n, "|3/callonline.ogg|numbers/%d.ogg", Rand(1, 9));
        if (Rand(1, 2) == 1) n += snprintf(s + n, sizeof(I.pa) - n, "|numbers/%d.ogg", Rand(1, 9));
    } else {
        n += snprintf(s + n, sizeof(I.pa) - n, "|3/report%d.ogg", Rand(0, 1));
        if (!strcmp(who, "crew")) {
            n += snprintf(s + n, sizeof(I.pa) - n, "|4/crew%d.ogg", Rand(0, 6));
            if (Rand(1, 2) == 1) n += snprintf(s + n, sizeof(I.pa) - n, "|5/crew%d.ogg", Rand(0, 6));
        } else if (!strcmp(who, "scientist")) {
            n += snprintf(s + n, sizeof(I.pa) - n, "|4/scientist%d.ogg", Rand(0, 7));
            if (Rand(1, 2) == 1) n += snprintf(s + n, sizeof(I.pa) - n, "|5/scientist0.ogg");
        } else {
            n += snprintf(s + n, sizeof(I.pa) - n, "|4/security%d.ogg", Rand(0, 5));
            if (Rand(1, 2) == 1) n += snprintf(s + n, sizeof(I.pa) - n, "|5/security%d.ogg", Rand(1, 2));
        }
    }
    snprintf(s + n, sizeof(I.pa) - n, "|off.ogg|");
}

static void pa_update(void)
{
    if (!I.pa[0] || !strcmp(I.pa, "done")) return;
    if (!I.pa_ch) { I.pa_ch = snd_play(snd_get("Room/Intro/PA/on"), 1.0f, 0, 0); if (!I.pa_ch) I.pa_ch = -1; return; }
    if (!ch_playing(I.pa_ch)) {
        char clip[96], rel[128];
        const char *bar = strchr(I.pa, '|');
        size_t len = bar ? (size_t)(bar - I.pa) : strlen(I.pa);
        if (len >= sizeof(clip)) len = sizeof(clip) - 1;
        memcpy(clip, I.pa, len);
        clip[len] = 0;
        if (len > 4 && !strcmp(clip + len - 4, ".ogg")) clip[len - 4] = 0;
        snprintf(rel, sizeof(rel), "Room/Intro/PA/%s", clip);
        I.pa_ch = snd_play(snd_get(rel), 1.0f, 0, 0);
        if (!I.pa_ch) I.pa_ch = -1;
        memmove(I.pa, bar ? bar + 1 : I.pa + len, strlen(bar ? bar + 1 : I.pa + len) + 1);
        if (!I.pa[0]) {
            /* the guards chat once it is over */
            int t = Rand(1, 5);
            char a[64];
            snprintf(a, sizeof(a), "Room/Intro/Guard/Conversation%da", t);
            say(3, a, 10.0f);
            snprintf(a, sizeof(a), "Room/Intro/Guard/Conversation%db", t);
            say(4, a, 10.0f);
            str_copy(I.pa, "done", sizeof(I.pa));
        }
    }
}

/* EventState 0: everyone in place, the player in his cell */
static void setup(Event *e)
{
    vec3 o = off();
    int i, ai = event_find("alarm");
    if (ai >= 0) g_events[ai].active = 0;          /* (the start room's own scene does not play) */
    if (g_n173 >= 0) g_npcs[g_n173].idle = 1;
    I.d1 = door_at(288, 384);
    I.d2 = door_at(-1008, -688);
    I.d3 = door_at(-2320, -1248);
    I.d6 = door_at(-4096, 528);
    I.d7 = world_door_near(G.w, rp(-3712, -385, -128), 0.6f);
    I.npc[3] = intro_npc(NPC_GUARD, v3(rp(-4096, 0, 0).x + Rnd(-0.3f, 0.3f), o.y + 0.3f, rp(0, 0, (float)Rand(860, 896)).z), world_room_yaw(G.w, I.room) + 180.0f);
    I.npc[4] = intro_npc(NPC_GUARD, v3(rp(-3840, 0, 768).x, o.y + 0.3f, rp(-3840, 0, 768).z), world_room_yaw(G.w, I.room) + 135.0f);
    I.npc[5] = intro_npc(NPC_GUARD, v3(rp(-8288, 0, 1096).x, o.y + 0.3f, rp(-8288, 0, 1096).z), world_room_yaw(G.w, I.room) + 180.0f);
    for (i = 3; i <= 5; i++)
        if (N(i)) N(i)->state = 7;
    I.npc[6] = intro_npc(NPC_CLASSD, v3(rp(-3712, 0, -2208).x, o.y - 0.3f, rp(-3712, 0, -2208).z), 0);
    if (N(6)) npc_set_texture(N(6), "scientist2");
    I.npc[7] = intro_npc(NPC_CLASSD, v3(rp(-3712, 0, -2208).x, o.y - 0.3f, rp(-3712, 0, -2208).z), 0);
    if (N(7)) npc_set_texture(N(7), "scientist");
    I.npc7_snd = 1;
    /* downstairs: two guards and a Class D, on the floor below (EntityPick straight down) */
    for (i = 8; i <= 10; i++) {
        float x = i == 8 ? -3800.0f : (i == 9 ? -4000.0f : -4200.0f);
        vec3 p = rp(x, 0, -3900), top = v3(p.x, o.y + 1.0f, p.z);
        float t = -1;
        I.npc[i] = intro_npc(i == 9 ? NPC_CLASSD : NPC_GUARD, top, world_room_yaw(G.w, I.room) + 90.0f);
        if (!N(i)) continue;
        if (world_pick(G.w, top, v3sub(top, v3(0, 20.0f, 0)), &t, NULL)) N(i)->pos.y = top.y - 20.0f * t + 0.3f;
        if (i == 9) { N(i)->state2 = 1.0f; npc_set_texture(N(i), "classd3"); }
        else N(i)->state = 7;
    }
    if (g_n173 >= 0) {
        vec3 p5 = rp(1472, 0, 912);
        npc_teleport(&g_npcs[g_n173], v3(p5.x, o.y + 0.5f, p5.z));
        g_npcs[g_n173].hidden = 0;
    }
    player_teleport(v3(rp(-(3072 + 1024), 0, 192).x, o.y + 0.3f, rp(0, 0, 192).z));
    e->state = 1;
    e->state3 = 1;
#ifndef __vita__
    if (getenv("SCP_INTRO_S3")) e->state3 = (float)atof(getenv("SCP_INTRO_S3"));    /* (tests: skip ahead) */
    if (getenv("SCP_INTRO_AT")) {
        float x = 0, z = 0;
        sscanf(getenv("SCP_INTRO_AT"), "%f,%f", &x, &z);
        player_teleport(v3(rp(x, 0, z).x, o.y + 0.3f, rp(x, 0, z).z));
    }
#endif
}

/* EventState3 1..15: waking up (the camera rises from the bed), then the leaflet */
static void wake_up(Event *e)
{
    Player *p = &G.pl;
    vec3 o = off();
    float f = G.fps_factor, s;
    if (e->state3 == 1.0f) {
        music_play("Intro", 0.5f);
        sfx("Room/Intro/Light2");
        p->blur_timer = 500;
    }
    if (e->state3 < 3) e->state3 += f / 100.0f;
    else if (e->state3 < 15) e->state3 += f / 30.0f;
    else if (e->state3 >= 50) e->state3 += f / 10.0f;   /* (the PC: f / 30, about 40 s until Ulgrin; here 14 s) */
    s = e->state3;
    if (s < 15) {
        float x = rp(-(3224 + 1024), 0, 0).x, y = 136.0f * RS, z = rp(0, 0, 8).z;
        if (s < 14) {
            float x2 = rp(-(3048 + 1024), 0, 0).x, z2 = rp(0, 0, 104).z;
            if (s - f / 30.0f < 12 && s > 12) snd_play3d(snd_get("Step/Step1"), p->pos, 8.0f, 0.3f, 0);
            p->light_flash = maxf(0.0f, 0.9f - s / 2.0f);
            x = x + (x2 - x) * maxf((s - 10.0f) / 4.0f, 0.0f);
            if (s < 10) y = y + 0.2f * minf(maxf((s - 3.0f) / 5.0f, 0.0f), 1.0f);
            else y = (y + 0.2f) + (0.302f + 0.6f - (y + 0.2f)) * maxf((s - 10.0f) / 4.0f, 0.0f);
            z = z + (z2 - z) * minf(maxf((s - 3.0f) / 5.0f, 0.0f), 1.0f);
            G.cam_ovr = 1;
            G.cam_eye = v3(x, o.y + y, z);
            G.cam_pitch = -70.0f + 70.0f * minf(maxf((s - 3.0f) / 5.0f, 0.0f), 1.0f) + sinf(s * 12.857f * DEG2RAD) * 5.0f;
            G.cam_yaw = world_room_yaw(G.w, I.room) - 60.0f * maxf((s - 10.0f) / 4.0f, 0.0f);
            G.cam_roll = sinf(s * 25.7f * DEG2RAD) * 8.0f;
            p->pos = v3(x, o.y + 0.302f, z);
            p->drop_speed = 0;
            p->yaw = G.cam_yaw;
            p->pitch = 0;
            p->unable_to_move = 1;
        } else {
            G.cam_ovr = 0;
            p->light_flash = 0;
            p->drop_speed = 0;
            e->state3 = 15;
            player_msg("Pick up the paper on the desk: look at it and press " BI_CROSS ".", 7);
        }
    } else if (s < 40) {
        if (inv_count() > 0) {
            player_msg("Press " BI_TRIANGLE " to open the inventory.", 7);
            e->state3 = 40;
        }
    }
    if (G.selected_item >= 0 || inventory_open()) e->state3 += f / 5.0f;
}

/* EventState3 170..700: Ulgrin opens the cell; the player has to come out (or the gas) */
static void cell(Event *e)
{
    Player *p = &G.pl;
    Npc *g = N(3);
    float f = G.fps_factor, s;
    if (!g) return;
    if (g->state == 7) {
        if (!I.snd2_played[3]) {
            I.snd2_played[3] = 1;
            I.ch2[3] = snd_play3d(snd_get("Room/Intro/Guard/Ulgrin/BeforeDoorOpen"), g->pos, 10.0f, 1.0f, 0);
        }
        ch_set_pos(I.ch2[3], g->pos);
        if (!ch_playing(I.ch2[3])) {
            say(3, "Room/Intro/Guard/Ulgrin/ExitCell", 10.0f);
            g->state = 9;
            if (N(4)) N(4)->state = 9;
            if (N(5)) N(5)->state = 9;
            use_door(I.d6);
        }
        return;
    }
    s = e->state3 = minf(e->state3 + f / 4.0f, 699.0f);
    if (dist_xz(p->pos, rp(-(3072 + 1024), 0, 192)) > 1.5f) {
        /* outside the cell */
        if (s > 250) {
            sayf(3, "Room/Intro/Guard/Ulgrin/Escort%d", Rand(1, 2), 10.0f);
            find_path(g, rp(-320, 0, -704));
            if (N(4)) find_path(N(4), rp(-320, 0, -704));
            e->state3 = 710;
        }
    } else {
        g->state = 9;
        if (s - f / 4.0f < 350 && s >= 350) sayf(3, "Room/Intro/Guard/Ulgrin/ExitCellRefuse%d", Rand(1, 2), 10.0f);
        else if (s - f / 4.0f < 550 && s >= 550) sayf(3, "Room/Intro/Guard/Ulgrin/CellGas%d", Rand(1, 2), 10.0f);
        else if (s > 630) {
            vec3 o = off();
            p->pos.z = minf(p->pos.z, o.z + 490.0f * RS);
            if (I.d6 >= 0 && G.w->doors[I.d6].open) {
                int k;
                use_door(I.d6);
                for (k = 0; k < 2; k++) {
                    Emitter *em = emitter_create(I.room, k ? -(3168.0f + 1024.0f) : -(2976.0f + 1024.0f), 373.0f, 204.0f, 0);
                    if (em) { emitter_angles(em, 90, 0); em->rand_angle = 7; em->speed = 0.03f; em->size_change = 0.003f; }
                }
            }
            p->eye_irritation = maxf(p->eye_irritation + f * 4.0f, 1.0f);
        }
    }
}

/* the walk to the chamber (EventState3 710..900): the escort, the PA, the scientist, the guards downstairs */
static void escort(Event *e)
{
    Player *p = &G.pl;
    Npc *g = N(3), *g4 = N(4), *g5 = N(5);
    float f = G.fps_factor, dist;
    vec3 o = off();
    if (!g || !g4) return;
    if (e->state3 < 800) {
        e->state3 += f / 4.0f;
        if (g5 && g5->state != 11 && v3dist(g->pos, g5->pos) > 5.0f && v3dist(g5->pos, p->pos) < 3.5f) {
            g5->state = 11;
            g5->state3 = 1;
            I.ch2[5] = snd_play3d(snd_get("Room/Intro/Guard/PlayerEscape"), g5->pos, 10.0f, 1.0f, 0);
            g5->reload = 70 * 3;
        }
        return;
    }
    g4->angle = 0;
    if (p->pos.x < o.x - 5376.0f * RS && !I.pa[0]) pa_make();
    /* the scientist at the door downstairs */
    if (N(6)) {
        Npc *sc = N(6);
        if (sc->state == 0) {
            if (I.d7 >= 0 && G.w->doors[I.d7].open && dist_xz(p->pos, rp(-3328, 0, -1232)) < 5.0f) {
                char rel[64];
                sc->state = 1;
                if (!strcmp(I.pa, "done")) { snprintf(rel, sizeof(rel), "Room/Intro/PA/scripted/announcement%d", Rand(1, 7)); sfx(rel); }
            }
        } else if (sc->pos.z > o.z - 64.0f * RS) {
            sc->yaw = curve_angle(90.0f + world_room_yaw(G.w, I.room), sc->yaw, 15.0f);
            if (I.d7 >= 0 && G.w->doors[I.d7].open) use_door(I.d7);
            if (I.d7 >= 0 && G.w->doors[I.d7].openstate < 1.0f) sc->state = 0;
        }
    }
    /* the two guards and the Class D downstairs */
    if (N(8)) {
        int i;
        if (N(8)->state == 7) {
            if (dist_xz(p->pos, rp(-6688, 0, -1252)) < 2.5f) {
                N(8)->state = 10;
                if (N(9)) N(9)->state = 1;
                if (N(10)) N(10)->state = 10;
            }
        } else if (N(8)->pos.x < o.x - 7100.0f * RS)
            for (i = 8; i <= 10; i++)
                if (N(i)) N(i)->state = 0;
    }
    if (g5) {
        if (!ch_playing(I.npc5_loop) && v3dist(g5->pos, p->pos) < 6.0f) {
            char rel[48];
            snprintf(rel, sizeof(rel), "Room/Intro/Guard/Music%d", Rand(1, 5));
            I.npc5_loop = snd_play3d(snd_get(rel), g5->pos, 2.0f, 0.5f, 1);
        }
        ch_set_pos(I.npc5_loop, g5->pos);
    }
    pa_update();
    dist = dist_xz(p->pos, g->pos);
    if (dist < 3.0f)
        g->state3 = minf(maxf(g->state3 - f, 0.0f), 50.0f);
    else {
        g->state3 = maxf(g->state3 + f, 50.0f);
        if (g->state3 >= 70 * 8 && g->state3 - f < 70 * 8 && g->state == 7) {
            ch_stop(I.ch[4]);
            if (g->state2 < 2) {
                sayf(3, "Room/Intro/Guard/Ulgrin/EscortRefuse%d", Rand(1, 2), 10.0f);
                g->state3 = 50;
                g->state2 = 3;
            } else if (g->state2 == 3) {
                sayf(3, "Room/Intro/Guard/Ulgrin/EscortPissedOff%d", Rand(1, 2), 10.0f);
                g->state3 = 50;
                g->state2 = 4;
            } else if (g->state2 == 4) {
                sayf(3, "Room/Intro/Guard/Ulgrin/EscortKill%d", Rand(1, 2), 10.0f);
                g->state3 = 50 + 70 * 2.5f;
                g->state2 = 5;
            } else if (g->state2 == 5) {
                g->state = 11;
                g4->state = 11;
                if (g5) g5->state = 11;
                g->state3 = g4->state3 = 1;
                if (g5) g5->state3 = 1;
            }
        }
        if (g5 && g5->state != 11 && v3dist(g->pos, g5->pos) > 5.0f && v3dist(g5->pos, p->pos) < 3.5f) {
            g5->state = 11;
            g5->state3 = 1;
            I.ch2[5] = snd_play3d(snd_get("Room/Intro/Guard/PlayerEscape"), g5->pos, 10.0f, 1.0f, 0);
            g5->reload = 70 * 3;
        }
    }
    if (g5 && g5->state == 11) ch_set_pos(I.ch2[5], g5->pos);
    if (g->state != 11) {
        if (dist < minf(maxf(4.0f - g->state3 * 0.05f, 1.5f), 4.0f)) {
            if (g->path_status != 1) {
                g->state = 7;
                face_to(g, p->pos, 20.0f);
                if (g->path_status == 2) {
                    find_path(g, rp(-320, 0, -704));
                    find_path(g4, rp(-320, 0, -704));
                    g->state = 3;
                }
            } else
                g->state = 3;
        } else {
            g->state = 7;
            face_to(g, p->pos, 20.0f);
            if (dist > 5.5f) {
                g->path_status = 2;
                if (g->state2 == 0) {
                    say(3, "Room/Intro/Guard/Ulgrin/EscortRun", 10.0f);
                    g->state2 = 1;
                }
                g->state = 5;
                g->enemy = p->pos;
            }
        }
        if (v3dist(p->pos, g4->pos) > 1.5f && v3dist(g->pos, p->pos) < v3dist(g->pos, g4->pos))
            g4->state = 3;
        else {
            g4->state = 5;
            g4->enemy = p->pos;
        }
    }
    /* at the chamber's door: the balcony guard, the two Class D; the escort hands over */
    if (I.d2 >= 0 && dist_xz(g->pos, G.w->doors[I.d2].pos) < 4.5f && dist_xz(p->pos, G.w->doors[I.d2].pos) < 5.0f) {
        vec3 o0 = rp(40, 460, 1072), o1 = rp(-80, 100, 526), o2 = rp(-128, 100, 320), o5 = rp(1472, 0, 912);
        int i;
        I.npc[0] = intro_npc(NPC_GUARD, o0, 180.0f);
        if (N(0)) N(0)->angle = 180.0f;
        I.npc[1] = intro_npc(NPC_CLASSD, v3(o1.x, o.y + 0.5f, o1.z), 0);
        if (N(1)) N(1)->yaw = point_yaw(N(1)->pos, o5);
        I.npc[2] = intro_npc(NPC_CLASSD, v3(o2.x, o.y + 0.5f, o2.z), 0);
        if (N(2)) { N(2)->yaw = point_yaw(N(2)->pos, o5); npc_set_texture(N(2), "classd2"); }
        g->state = 9;
        ch_stop(I.ch[7]);
        I.npc7_snd = 0;
        I.extra = 0;
        world_set_prop_coll(G.w, 4, NULL, o, 0);
        if (I.npc[5] >= 0) { npc_remove(I.npc[5]); I.npc[5] = -1; }
        ch_stop(I.npc5_loop);
        for (i = 8; i <= 10; i++)
            if (I.npc[i] >= 0) { npc_remove(I.npc[i]); I.npc[i] = -1; }
        sayf(3, "Room/Intro/Guard/Ulgrin/EscortDone%d", Rand(1, 5), 10.0f);
        if (N(6)) {
            Npc *sc = N(6);
            npc_teleport(sc, v3(rp(-1190, 0, 456).x, o.y + 450.0f * RS, rp(0, 0, 456).z));
            sc->yaw = point_yaw(sc->pos, o);
            sc->curr_speed = 0;
            sc->state = 0;
        }
        e->state3 = 905;
        use_door(I.d3);
        g4->state = 9;
    }
}

/* EventState3 905..910+: "oh, and by the way": SCP-173's document, the chamber's door */
static void handover(Event *e)
{
    Player *p = &G.pl;
    Npc *g = N(3);
    vec3 o = off();
    if (!g) return;
    if (e->state3 <= 905) {
        if (!ch_playing(I.ch[3]) && g->frame < 358.0f) {
            g->state = 8;
            say(3, "Room/Intro/Guard/Ulgrin/OhAndByTheWay", 10.0f);
            g->frame = 358;
        } else if (g->frame >= 358.0f) {
            g->yaw = point_yaw(g->pos, p->pos);
            if (g->frame <= 481.5f)
                anim(g, 358, 482, 0.4f, 0);
            else {
                anim(g, 483, 607, 0.2f, 1);
                if (v3dist(p->pos, g->pos) < 1.5f) {
                    extern void hud_prompt(const char *);
                    int take = (G.in.pressed & BTN_CROSS) != 0;
#ifndef __vita__
                    if (getenv("SCP_INTRO_FOLLOW")) take = 1;
#endif
                    hud_prompt("X  take the document"); hud_hand(3, v3(0, 0, 0));
                    if (take) {
                        int it = item_create("Document SCP-173", "paper", p->pos);
                        if (it >= 0) item_give(it);
                        use_door(I.d2);
                        e->state3 = 910;
                        g->frame = 608;
                    }
                }
            }
        }
    } else {
        if (g->frame <= 620.5f && g->state == 8)
            anim(g, 608, 621, 0.4f, 0);
        else {
            g->angle = g->yaw;
            g->state = 9;
            if (N(4)) N(4)->state = 9;
            if (dist_xz(p->pos, o) < 4.0f) {
                use_door(I.d2);
                e->state3 = 0;
                g->state = 0;
                if (N(4)) N(4)->state = 0;
                use_door(I.d1);
            }
        }
    }
}

/* the Class D walking up to their spots (EventState > 230) */
static int class_d_walk(Event *e)
{
    int i, temp = 1;
    vec3 o5 = rp(1472, 0, 912);
    for (i = 1; i <= 2; i++) {
        Npc *d = N(i);
        vec3 t = rp(i == 1 ? 660 : 700, 0, i == 1 ? 526 : 320);
        if (!d) continue;
        if (dist_xz(d->pos, t) > 0.3f) {
            face_to(d, t, 15.0f);
            if (e->state > 200 + i * 30) d->state = 1;
            temp = 0;
        } else {
            d->state = 0;
            face_to(d, o5, 15.0f);
        }
    }
    return temp;
}

/* Dr. Franklin talking (Animate2 on his model) */
static void franklin_talk(float speed_a, float speed_b)
{
    Npc *sc = N(6);
    if (!sc) return;
    if (sc->frame >= 325) anim(sc, 326, 328, speed_a, 0);
    else anim(sc, 320, 328, speed_b, 0);
}

static void chamber(Event *e)
{
    Player *p = &G.pl;
    Npc *n173 = g_n173 >= 0 ? &g_npcs[g_n173] : NULL;
    vec3 o = off(), o5 = rp(1472, 0, 912);
    float f = G.fps_factor;
    Npc *sc = N(6), *g0 = N(0), *d1 = N(1), *d2 = N(2);
    I.amb_ch = !ch_playing(I.amb_ch) ? snd_play3d(snd_get("Room/Intro/173Chamber"), rp(700, 100, 320), 6.0f, 1.0f, 1) : I.amb_ch;
    if (e->state < 10000) {
        if (sc && I.ch[6]) {
            if (ch_playing(I.ch[6])) { sc->state = 6; franklin_talk(0.02f, 0.05f); }
            else anim(sc, 328, 320, -0.02f, 0);
        }
        if (I.see173 && n173 && world_visible(G.w, v3add(n173->pos, v3(0, 0.3f, 0)), v3add(p->pos, v3(0, 0.5f, 0))) &&
            gfx_sphere_visible(n173->pos, 0.4f)) {
            player_msg("Press " BI_L " to blink.", 4);
            sfx("Room/Intro/See173");
            I.see173 = 0;
        }
        e->state = minf(e->state + f / 3.0f, 5000.0f);
        if (e->state >= 130 && e->state - f / 3.0f < 130) {
            if (sc) I.ch[6] = snd_play(snd_get("Room/Intro/Scientist/Franklin/EnterChamber"), 1.0f, 0, 0);
        } else if (e->state > 230) {
            int temp = class_d_walk(e);
            if (p->pos.x < o.x + 408.0f * RS) {
                if (e->state >= 450 && e->state - f / 3.0f < 450)
                    I.ch[6] = snd_play(snd_get("Room/Intro/Scientist/Franklin/Refuse1"), 1.0f, 0, 0);
                else if (e->state >= 650 && e->state - f / 3.0f < 650)
                    I.ch[6] = snd_play(snd_get("Room/Intro/Scientist/Franklin/Refuse2"), 1.0f, 0, 0);
                else if (e->state >= 850 && e->state - f / 3.0f < 850) {
                    use_door(I.d1);
                    I.ch[6] = snd_play(snd_get("Room/Intro/Scientist/Franklin/Refuse3"), 1.0f, 0, 0);
                } else if (e->state > 1000) {
                    /* "fire at will" */
                    if (g0) { g0->state = 1; g0->state2 = 10; g0->state3 = 1; }
                    if (N(3)) N(3)->state = 11;
                    use_door(I.d2);
                    e->state2 = 1;
                    return;
                }
                if (e->state > 850) p->pos.x = minf(p->pos.x, o.x + 352.0f * RS);
            } else if (temp) {
                e->state = 10000;
                use_door(I.d1);
            }
        }
        if (sc) { sc->state = 7; face_to(sc, p->pos, 20.0f); }
        if (n173) { n173->pos.x = o5.x; n173->pos.z = o5.z; n173->yaw = 0; }
    } else if (e->state < 14000) {
        float s;
        e->state = minf(e->state + f, 13000.0f);
        s = e->state;
        if (s < 10300) p->pos.x = maxf(p->pos.x, o.x + 352.0f * RS);
        if (sc) { sc->state = 6; if (n173) face_to(sc, n173->pos, 50.0f); }
        if (s >= 10300 && s - f < 10300) {
            I.pa_ch = snd_play(snd_get("Room/Intro/Scientist/Franklin/Approach173"), 1.0f, 0, 0);
            p->pos.x = maxf(p->pos.x, o.x + 352.0f * RS);
        } else if (s >= 10440 && s - f < 10440) {
            use_door(I.d1);
            sfx("Room/Intro/Bang1");
        } else if (s >= 10740 && s - f < 10740)
            sfx("Room/Intro/Scientist/Franklin/Problem");
        else if (s >= 11145 && s - f < 11145) {
            sfx("Room/Intro/Light1");
            if (d2) snd_play3d(snd_get("Room/Intro/ClassD/DontLikeThis"), d2->pos, 10.0f, 1.0f, 0);
        } else if (s >= 11561 && s - f < 11561) {
            e->state = 14000;
            sfx("Room/Intro/Horror");
            if (d1) snd_play3d(snd_get("Room/Intro/ClassD/Breen"), d1->pos, 10.0f, 1.0f, 0);
        }
        /* the balcony guard sees the player outside */
        if (s >= 10440 && s - f < 11561 && I.d1 >= 0 && p->pos.x < G.w->doors[I.d1].pos.x && g0 && g0->state != 12) {
            char rel[64];
            snprintf(rel, sizeof(rel), "Room/Intro/Guard/Balcony/Alert%d", Rand(1, 2));
            ch_stop(I.ch[0]);
            I.ch[0] = snd_play3d(snd_get(rel), g0->pos, 20.0f, 1.0f, 0);
            g0->state = 12;
            g0->state2 = 1;
        }
        if (s > 10300) {
            if (s > 10560 && d1) {
                if (s < 10750) { d1->state = 1; d1->curr_speed = 0.005f; }
                else { d1->state = 0; d1->curr_speed = curve_value(0, d1->curr_speed, 10.0f); }
            }
            franklin_talk(0.02f, 0.05f);
        }
        if (n173) { n173->pos.x = o5.x; n173->pos.z = o5.z; n173->yaw = 0; }
    } else if (e->state < 20000) {
        /* the blackout: SCP-173 kills the Class D */
        float s;
        if (n173) {
            vec3 eye = v3add(p->pos, v3(0, player_eye_height(), 0));
            float dx = n173->pos.x - eye.x, dz = n173->pos.z - eye.z;
            p->yaw = curve_angle(point_yaw(p->pos, n173->pos), p->yaw, 40.0f);
            p->pitch = curve_value(atan2f(eye.y - (n173->pos.y - 0.05f), sqrtf(dx * dx + dz * dz)) * RAD2DEG, p->pitch, 40.0f);
        }
        if (sc) { sc->state = 6; if (n173) face_to(sc, n173->pos, 20.0f); anim(sc, 357, 381, 0.05f, 1); }
        e->state = minf(e->state + f, 19000.0f);
        s = e->state;
        if (s < 14100) {
            if (s < 14060) {
                p->blink_timer = maxf((14000.0f - s) / 2.0f - Rnd(0, 1.0f), -10.0f);
                if (p->blink_timer == -10.0f && n173 && d1) {
                    n173->yaw = point_yaw(n173->pos, d1->pos);
                    npc_move(n173, n173->speed * 0.6f);
                    if (!ch_playing(n173->ch[0])) n173->ch[0] = snd_play3d(snd_get("SCP/173/StoneDrag"), n173->pos, 10.0f, 1.0f, 1);
                    else ch_set_pos(n173->ch[0], n173->pos);
                }
            } else if (s < 14065) {
                p->blink_timer = -10;
                if (d1 && d1->state == 0) {
                    char rel[32];
                    snprintf(rel, sizeof(rel), "SCP/173/NeckSnap%d", Rand(1, 3));
                    if (n173) snd_play3d(snd_get(rel), n173->pos, 10.0f, 1.0f, 0);
                }
                if (d1) { d1->frame = 0; d1->state = 6; }
                if (n173 && d1) { n173->pos.x = d1->pos.x; n173->pos.z = d1->pos.z; }
                if (n173 && d2) n173->yaw = point_yaw(n173->pos, d2->pos);
                if (d2) {
                    d2->state = 3;
                    anim(d2, 406, 382, -0.01f * 15.0f, 0);
                    npc_move(d2, -0.01f);
                }
                if (g0) {
                    char rel[64];
                    g0->state = 12;
                    ch_stop(I.ch[0]);
                    g0->angle = 180;
                    snprintf(rel, sizeof(rel), "Room/Intro/Guard/Balcony/WTF%d", Rand(1, 2));
                    I.ch[0] = snd_play3d(snd_get(rel), g0->pos, 20.0f, 1.0f, 0);
                    g0->state2 = 0;
                }
            } else {
                if (d1) anim(d1, 0, 19, 0.2f, 0);
                if (d2 && !I.snd2_played[2]) {
                    I.snd2_played[2] = 1;
                    snd_play3d(snd_get("Room/Intro/ClassD/Gasp"), d2->pos, 8.0f, 1.0f, 0);
                }
            }
            if (s > 14080 && s - f < 14080) sfx("Room/Intro/Light3");
            p->camera_shake = 3;
        } else if (s < 14200) {
            /* the other one */
            if (d1) anim(d1, 0, 19, 0.2f, 0);
            if (g0) g0->state = 8;
            if (s > 14105 && d2) {
                if (d2->state != 6 && n173) snd_play3d(snd_get("SCP/173/NeckSnap2"), d2->pos, 8.0f, 1.0f, 0);
                d2->state = 6;
                if (n173) { n173->pos.x = d2->pos.x; n173->pos.z = d2->pos.z; n173->yaw = point_yaw(n173->pos, p->pos); }
            }
            if (s < 14130) {
                if (d2) d2->frame = 50;
                p->blink_timer = -10;
                events_light_blink(1.0f);
            } else {
                if (d2) anim(d2, 50, 60, 0.2f, 0);
                if (n173) n173->idle = 0;
            }
            if (s > 14100 && s - f < 14100) sfx("Room/Intro/Bang2");
            if (s < 14150) p->camera_shake = 5;
        } else {
            if (d2) anim(d2, 45, 60, 0.2f, 0);
            if (s > 14300) {
                if (s > 14600 && s < 14700) { p->blink_timer = -10; events_light_blink(1.0f); }
                if (p->pos.x < o.x + 448.0f * RS) e->state = 20000;
            }
        }
    } else if (e->state < 30000) {
        float s;
        e->state = minf(e->state + f, 30000.0f);
        s = e->state;
        if (s < 20100)
            p->camera_shake = 2;
        else if (s < 20200) {
            /* lights out again: SCP-173 next to the guard on the balcony */
            if (s > 20105 && s - f < 20105) {
                sfx("Room/Intro/Bang3");
                if (g0) {
                    npc_teleport(g0, v3(rp(-160, 0, 0).x, g0->pos.y + 0.1f, rp(0, 0, 1280).z));
                    ch_stop(I.ch[0]);
                    I.ch[0] = snd_play3d(snd_get("Room/Intro/Guard/Balcony/OhSh"), g0->pos, 20.0f, 1.0f, 0);
                }
            }
            if (s > 20105 && n173) {
                n173->idle = 1;
                npc_teleport(n173, rp(-608, 480, 1312));
                if (g0) { g0->yaw = point_yaw(g0->pos, n173->pos); n173->yaw = point_yaw(n173->pos, g0->pos); }
            }
            p->blink_timer = -10;
            events_light_blink(1.0f);
            p->camera_shake = 3;
        } else if (s < 20300) {
            /* the lights come back: the guard shoots at it */
            if (g0 && n173) {
                g0->yaw = point_yaw(g0->pos, n173->pos);
                npc_move(g0, -0.002f);
                g0->state = 2;
                ch_set_pos(I.ch[0], g0->pos);
            }
            if (s > 20260 && s - f < 20260) sfx("Room/Intro/Light3");
        } else if (s - f < 20300) {
            /* lights out: the guard dies; on into the start room's chamber */
            int st = G.w->map->start_room, i;
            vec3 so, io = o;
            p->blink_timer = -10;
            events_light_blink(1.0f);
            p->camera_shake = 3;
            sfx("Room/Intro/Light2");
            if (g0) snd_play3d(snd_get("SCP/173/NeckSnap2"), g0->pos, 8.0f, 1.0f, 0);
            if (n173) n173->idle = 0;
            sfx("Room/Intro/173Vent");
            if (st < 0) { e->state2 = 1; return; }
            so = world_room_point_rs(G.w, st, 3712, 384, 1312);
            world_pin_room(G.w, st, 1);
            world_stream(G.w, v3(so.x + (p->pos.x - io.x), so.y, so.z + (p->pos.z - io.z)), 1, NULL);
            world_pin_room(G.w, st, 0);
            world_pin_room(G.w, I.room, 0);
            player_teleport(v3(so.x + (p->pos.x - io.x), so.y + (p->pos.y - io.y) + 0.4f, so.z + (p->pos.z - io.z)));
            p->drop_speed = 0;
            for (i = 0; i <= 2; i++)
                if (N(i)) {
                    Npc *n = N(i);
                    npc_teleport(n, v3(so.x + (n->pos.x - io.x), so.y + (n->pos.y - io.y) + 0.4f, so.z + (n->pos.z - io.z)));
                    n->is_dead = 1;
                    n->event = 0;
                }
            if (g0) { g0->state = 8; g0->frame = 287; g0->is_dead = 1; }
            if (n173) npc_teleport(n173, world_room_point_rs(G.w, st, -400, 100, 1072));
            for (i = 3; i <= 4; i++)
                if (I.npc[i] >= 0) { npc_remove(I.npc[i]); I.npc[i] = -1; }
            if (I.npc[7] >= 0) { npc_remove(I.npc[7]); I.npc[7] = -1; }
            if (N(6)) {
                Npc *n = N(6);
                npc_teleport(n, v3(so.x + (n->pos.x - io.x), so.y + (n->pos.y - io.y) + 0.4f, so.z + (n->pos.z - io.z)));
                n->event = 0;
            }
            music_stop();
            ch_stop(I.amb_ch);
            e->state2 = 1;
            intro_after(I.npc[0], I.npc[6]);
        }
    }
}

void intro_update(Event *e)
{
    Player *p = &G.pl;
    int i;
    I.room = e->room;
    if (G.pl.room == e->room && e->state2 == 0) G.no_save = 1;
    if (p->kill_timer >= 0 && e->state2 == 0) {
        world_pin_room(G.w, e->room, 1);
        if (e->state3 > 0) {
            Npc *g = N(3);
            events_music_want("Intro");
            if (g) {
                float d = maxf(v3dist(g->pos, p->pos), 0.01f);
                p->curr_speed = minf(p->curr_speed - p->curr_speed * (0.008f / d) * G.fps_factor, p->curr_speed);
            }
            if (e->state3 < 170) wake_up(e);
            else if (e->state3 < 700) cell(e);
            else if (e->state3 < 900) escort(e);
            else handover(e);
            /* the scientist at his desk */
            if (N(7)) {
                Npc *s7 = N(7);
                vec3 dp = rp(-3361, -315, -2165);
                s7->yaw = 180.0f + sinf((float)fmod(G.time * 1000.0 / 20.0, 360.0) * DEG2RAD) * 3.0f + world_room_yaw(G.w, I.room);
                npc_teleport(s7, dp);           /* (the collider there, the model 0.32 lower: seated on the chair) */
                s7->state = 6;
                s7->frame = 182;
                s7->gravity = 0;
                if (I.npc7_snd && N(6) && N(6)->state == 1) {
                    if (!ch_playing(I.ch[7])) {
                        if (I.ch[7]) I.npc7_snd = 0;
                        else I.ch[7] = snd_play3d(snd_get("Room/Intro/Scientist/Conversation"), s7->pos, 7.0f, 1.0f, 0);
                    }
                }
            }
        } else {
            if (e->state == 0) {
                if (G.pl.room == e->room) setup(e);
            } else
                chamber(e);
        }
    } else if (e->state2 == 0) {
        if (p->kill_timer < 0 && N(3) && N(3)->state == 1) sfx("Room/Intro/Guard/Ulgrin/EscortTerminated");
        e->state2 = 1;
    }
#ifndef __vita__
    /* (tests: the player keeps a metre behind Ulgrin, into the chamber after him) */
    if (getenv("SCP_INTRO_FOLLOW") && e->state2 == 0) {
        Npc *g = N(3);
        vec3 o = off();
        if (e->state3 >= 700 && e->state3 < 905 && g) {
            vec3 b = v3sub(g->pos, v3scale(yaw_dir(g->yaw), 1.0f));
            if (v3dist_xz(p->pos, g->pos) > 1.2f) { p->pos.x = curve_value(b.x, p->pos.x, 10.0f); p->pos.z = curve_value(b.z, p->pos.z, 10.0f); }
        } else if (e->state3 >= 905 && g && g->frame > 482.0f && e->state3 < 910) {
            p->pos.x = curve_value(g->pos.x - 1.0f, p->pos.x, 10.0f);
        } else if (e->state3 >= 910 || (e->state3 == 0 && e->state < 20000)) {
            vec3 t = rp(e->state > 14300 ? 380 : 500, 0, 400);
            p->pos.x = curve_value(t.x, p->pos.x, 30.0f);
            p->pos.z = curve_value(t.z, p->pos.z, 30.0f);
        }
        (void)o;
    }
    if (getenv("SCP_DEBUG_INTRO") && G.frame % 35 == 0) {
        plat_log("intro: state %.0f st2 %.0f st3 %.1f pa '%s'", e->state, e->state2, e->state3, I.pa);
        for (i = 0; i < 11; i++)
            if (N(i))
                plat_log("   npc[%d] st %.0f st2 %.0f st3 %.1f path %d/%d status %d pos %.2f %.2f %.2f frame %.0f spd %.4f", i, N(i)->state, N(i)->state2,
                         N(i)->state3, N(i)->path_i, N(i)->npath, N(i)->path_status, N(i)->pos.x, N(i)->pos.y, N(i)->pos.z, N(i)->frame, N(i)->curr_speed);
    }
#endif
    /* the voices follow their speakers */
    for (i = 0; i < 11; i++)
        if (N(i) && I.ch[i] && i != 6 && i != 7) ch_set_pos(I.ch[i], N(i)->pos);
    if (G.pl.room == e->room && e->state2 == 0) {
        /* no fog in the intro (CameraFogMode 0, CameraRange 15 / 40): black fog from 10 to 14-15 here */
        G.fog_override = 2;
        G.fog_rgb[0] = G.fog_rgb[1] = G.fog_rgb[2] = 0;
        G.fog_dist[0] = 30.0f;
        G.fog_dist[1] = 40.0f;      /* (CameraRange 40: far enough that no darkness is seen) */
#ifndef __vita__
        if (getenv("SCP_INTRO_FOG")) { G.fog_dist[1] = (float)atof(getenv("SCP_INTRO_FOG")); G.fog_dist[0] = G.fog_dist[1] * 0.7f; }
#endif
        /* (AmbientLight 140 there lights the models; the rooms are lightmapped: as Gate A, left as it is) */
        if (e->state >= 10 && I.npc[7] >= 0) { npc_remove(I.npc[7]); I.npc[7] = -1; ch_stop(I.ch[7]); }
    } else if (e->state2 != 0) {
        world_pin_room(G.w, e->room, 0);
        G.no_save = 0;
        G.cam_ovr = 0;
        e->active = 0;
    }
}

void intro_draw(void)
{
    static Model *m2, *labels;
    static int tried;
    ModelLight l;
    mat4 xf;
    vec3 o;
    if (I.room < 0 || !intro_active() || !I.extra || G.w->rooms[I.room].dist > 40.0f) return;
    if (!tried) { tried = 1; m2 = model_get("173_2"); labels = model_get("intro_labels"); }
    o = off();
    xf = m4_entity(o, 0, world_room_yaw(G.w, I.room), 0, 1, 1, 1);
    world_model_light(G.w, v3add(o, v3(-16.0f, 1.5f, -15.0f)), &l);
    if (m2) model_draw(m2, &xf, &l);
    world_model_light(G.w, G.pl.pos, &l);
    if (labels) model_draw(labels, &xf, &l);
}
