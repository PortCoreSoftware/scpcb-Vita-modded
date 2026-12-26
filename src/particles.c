#include "particles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "game.h"
#include "gfx.h"
#include "world.h"

/* Budget for the Vita: every particle is one quad in a single batch per texture, but smoke grows to a couple of
 * metres and overlaps, so fill rate is the real cost. The emitters make 25 a second (the game makes one a frame, ~60 a second)
 * and the ones near the camera fade out instead of covering the screen; see also OVERDRAW_SCREENS. */
#define MAX_PARTICLES 320
#define MAX_EMITTERS 40
#define EMIT_TICKS 2.8f                  /* 25 a second */

static Particle g_p[MAX_PARTICLES];
static Emitter g_em[MAX_EMITTERS];
static int g_next, g_in_smoke, g_count;
static int g_cough_ch = -1;

void particles_reset(void)
{
    int i;
    for (i = 0; i < MAX_EMITTERS; i++)
        if (g_em[i].alive) ch_stop(g_em[i].ch);
    memset(g_p, 0, sizeof(g_p));
    memset(g_em, 0, sizeof(g_em));
    g_next = g_in_smoke = g_count = 0;
}

static vec3 blitz_dir(float pitch, float yaw)
{
    float cp = cosf(pitch * DEG2RAD);
    return v3(-sinf(yaw * DEG2RAD) * cp, -sinf(pitch * DEG2RAD), cosf(yaw * DEG2RAD) * cp);
}

Particle *particle_create(vec3 pos, int image, float size, float gravity, float lifetime)
{
    Particle *p = NULL;
    int i;
    for (i = 0; i < MAX_PARTICLES; i++) {
        int k = (g_next + i) % MAX_PARTICLES;
        if (!g_p[k].alive) { p = &g_p[k]; g_next = (k + 1) % MAX_PARTICLES; break; }
    }
    if (!p) {                                    /* full: the oldest slot goes */
        p = &g_p[g_next];
        g_next = (g_next + 1) % MAX_PARTICLES;
    }
    memset(p, 0, sizeof(*p));
    p->alive = 1;
    p->image = image;
    p->pos = pos;
    p->dir = v3(0, 0, 1);
    p->gravity = gravity * 0.004f;
    p->size = size;
    p->a = 1.0f;
    p->life = lifetime;
    p->roll = Rnd(0.0f, 360.0f);
    return p;
}

void particle_turn(Particle *p, float pitch, float yaw)
{
    if (p) p->dir = blitz_dir(pitch, yaw);
}

static int room_of(vec3 p)
{
    /* CreateEmitter: the room whose centre is within 4 units on both axes (the last one wins) */
    int i, r = -1;
    for (i = 0; i < G.w->nrooms; i++) {
        vec3 o = G.w->rooms[i].off;
        if (fabsf(p.x - o.x) < 4.0f && fabsf(p.z - o.z) < 4.0f) r = i;
    }
    return r;
}

Emitter *emitter_create(int room, float x, float y, float z, int type)
{
    Emitter *e = NULL;
    int i;
    for (i = 0; i < MAX_EMITTERS; i++)
        if (!g_em[i].alive) { e = &g_em[i]; break; }
    if (!e) return NULL;
    memset(e, 0, sizeof(*e));
    e->alive = 1;
    e->room = room;
    e->lpos = v3(x * RS, y * RS, z * RS);
    e->ldir = v3(0, 0, 1);
    e->ch = -1;
    e->size = 0.03f;
    e->gravity = -0.2f;
    e->life = 200.0f;
    e->speed = 0.004f;
    if (type == 1) {
        e->size_change = 0.008f;
        e->rand_angle = 40.0f;
        e->a_change = -0.01f;
        e->min_img = e->max_img = PT_SMOKE2;
    } else {
        e->size_change = 0.005f;
        e->rand_angle = 20.0f;
        e->a_change = -0.008f;
    }
    if (room < 0) e->room = room_of(e->lpos);
    return e;
}

void emitter_angles(Emitter *e, float pitch, float yaw)
{
    /* the local pitch and yaw; the room's turn is added when it emits */
    if (e) e->ldir = v3(pitch, yaw, 0);
}

static vec3 emitter_world(const Emitter *e)
{
    if (e->room < 0) return e->lpos;
    return world_room_point(G.w, e->room, e->lpos.x, e->lpos.y, e->lpos.z);
}

static void emit(Emitter *e, vec3 wp)
{
    float pitch = e->ldir.x, yaw = e->ldir.y + (e->room >= 0 ? world_room_yaw(G.w, e->room) : 0.0f);
    float dp = Rnd(-e->rand_angle, e->rand_angle), dy = Rnd(-e->rand_angle, e->rand_angle);
    float sp = sinf(pitch * DEG2RAD), cp = cosf(pitch * DEG2RAD), sy = sinf(yaw * DEG2RAD), cy = cosf(yaw * DEG2RAD);
    /* Ry(yaw) Rx(pitch) times the local turn Ry(dy) Rx(dp) applied to (0, 0, 1) */
    vec3 c0 = v3(cy, 0, sy), c1 = v3(-sy * sp, cp, cy * sp), c2 = v3(-sy * cp, -sp, cy * cp);
    float lx = -sinf(dy * DEG2RAD) * cosf(dp * DEG2RAD), ly = -sinf(dp * DEG2RAD), lz = cosf(dy * DEG2RAD) * cosf(dp * DEG2RAD);
    Particle *p = particle_create(wp, Rand(e->min_img, e->max_img), e->size, e->gravity, e->life);
    p->speed = e->speed;
    p->dir = v3add(v3add(v3scale(c0, lx), v3scale(c1, ly)), v3scale(c2, lz));
    p->size_change = e->size_change;
    p->a_change = e->a_change;
    if (e->quiet) {
        if (!e->shade) {
            /* (the light where it comes out, as decals are lit) */
            ModelLight l;
            float b;
            int k, j;
            world_model_light(G.w, wp, &l);
            for (k = 0, b = 0; k < 3; k++) {
                float c = l.amb[k];
                for (j = 0; j < l.n; j++) c += maxf(l.dir[j][1], 0.2f) * l.col[j][k];
                b += c / 3.0f;
            }
            e->shade = (unsigned char)(clampf(b, 0.12f, 1.0f) * 255.0f);
        }
        p->shade = e->shade;
    }
}

/* the FillRoom emitters */
void particles_room_init(void)
{
    int ri, i, x, z;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        const char *n = world_room_name(G.w, ri);
        Emitter *e;
        if (!strcmp(n, "lockroom")) {
            /* the decontamination vents (Disable is never checked: they hiss all the time) */
            static const float k[2][2] = { { -175, 656 }, { -655, 240 } };
            for (i = 0; i < 2; i++) {
                e = emitter_create(ri, k[i][0], 370, k[i][1], 0);
                if (!e) continue;
                emitter_angles(e, 90, 0);
                e->rand_angle = 20; e->speed = 0.05f; e->size_change = 0.007f; e->a_change = -0.006f; e->gravity = -0.24f;
            }
        } else if (!strcmp(n, "room2pit")) {
            i = 0;
            for (x = -1; x <= 1; x += 2)
                for (z = -1; z <= 1; z++, i++) {
                    e = emitter_create(ri, 202.0f * (float)x, 8, 256.0f * (float)z, 0);
                    if (!e) continue;
                    emitter_angles(e, 0, i < 3 ? -90.0f : 90.0f);
                    e->rand_angle = 30; e->speed = 0.0045f; e->size_change = 0.007f; e->a_change = -0.016f;
                }
        } else if (!strcmp(n, "room3pit") || !strcmp(n, "room2cpit")) {
            for (x = (!strcmp(n, "room3pit") ? -1 : 1); x <= 1; x += 2) {
                e = emitter_create(ri, 512.0f * (float)x, -76, -688, 0);
                if (!e) continue;
                emitter_angles(e, -90, 0);
                e->rand_angle = 55; e->speed = 0.0005f; e->a_change = -0.015f; e->size_change = 0.007f;
            }
        } else if (!strcmp(n, "room035")) {
            /* the chamber's gas valves (Objects[5], [6]): off until the lever opens them */
            for (i = 0; i < 2; i++) {
                e = emitter_create(ri, -272, 424, 624.0f - (float)i * 512.0f, 0);
                if (!e) continue;
                emitter_angles(e, 90, 0);
                e->rand_angle = 15; e->speed = 0.05f; e->size_change = 0.007f; e->a_change = -0.006f; e->gravity = -0.24f;
                e->disabled = 1;
            }
        } else if (!strcmp(n, "start")) {
            /* CreateDevilEmitter(3384, 510, 2400, r, 1, 4): ParticleEffect[1], smoke2 rising 0.02..0.025 a tick from a
             * vent, 0.4 wide and growing ((s + 0.01) * 1.01 a tick), fading over 30..45 ticks; silent, harmless */
            e = emitter_create(ri, 3384, 510, 2400, 1);
            if (!e) continue;
            emitter_angles(e, -90, 0);
            e->rand_angle = 0; e->speed = 0.0225f; e->gravity = 0; e->size = 0.4f; e->size_change = 0.017f;
            e->a_change = -1.0f / 37.0f; e->life = 45.0f; e->quiet = 1;
        } else if (!strcmp(n, "room3storage")) {
            e = emitter_create(ri, 5218, -5584, -600, 0);
            if (!e) continue;
            emitter_angles(e, 20, -100);
            e->rand_angle = 15; e->speed = 0.03f; e->size_change = 0.01f; e->a_change = -0.006f; e->gravity = -0.2f;
        }
    }
}

static const Tex *ptex(int image)
{
    static const Tex *t[9];
    static int tried[9];
    static const char *const k_names[9] = { "gfx/smoke.png", "gfx/flash.jpg", "gfx/dust.jpg", "gfx/dust.jpg", "gfx/sun.jpg",
                                            "gfx/bloodsprite.png", "gfx/smoke2.png", "gfx/spark.jpg", "gfx/particle.png" };
    if (image < 0 || image > 8) return NULL;
    if (!tried[image]) { tried[image] = 1; t[image] = img_get(k_names[image], TEXF_CLAMP); }
    return t[image];
}

/* the particles' pictures now (the loading screen), but sun.jpg (4 MB, the surface only) */
void particles_preload(void)
{
    int i;
    for (i = 0; i <= 8; i++)
        if (i != 4) ptex(i);
    img_get("gfx/devilspark.png", TEXF_CLAMP);
}

void particles_sparks(vec3 at, float floor_y)
{
    /* ParticleEffect[0]: 6 a tick for 6 ticks (made at once here), offset +-0.1, velocity +-0.0375, gravity 0.001,
     * life 20..30, size 0.03125 x 0.7..1, colours $0000FF -> $6565FF, aligned to the fall (+45) */
    int i;
    for (i = 0; i < 36; i++) {
        Particle *p = particle_create(v3(at.x + Rnd(-0.1f, 0.1f), at.y + Rnd(-0.1f, 0.1f), at.z + Rnd(-0.1f, 0.1f)), PT_SPARK,
                                      0.03125f * Rnd(0.7f, 1.0f), 0.0f, 1000.0f);
        p->spark = 1;
        p->vel = v3(Rnd(-0.0375f, 0.0375f), Rnd(-0.0375f, 0.0375f), Rnd(-0.0375f, 0.0375f));
        p->max_age = (float)Rand(20, 30);
        p->age = -(float)(i / 6);            /* (the emitter's six ticks) */
        p->floor_y = floor_y;                /* (SetTemplateFloor 0, 0.5: they bounce) */
    }
}

void particles_update(void)
{
    float f = G.fps_factor;
    int i, in_smoke = 0;
    vec3 eye;
    float pp, yy, rr;
    if (f <= 0) return;
    player_camera(&eye, &pp, &yy, &rr);
    for (i = 0; i < MAX_EMITTERS; i++) {
        Emitter *e = &g_em[i];
        vec3 wp;
        if (!e->alive || e->disabled) continue;
        if (e->room < 0 || (G.pl.room != e->room && G.w->rooms[e->room].dist >= 8.0f)) {
            if (ch_playing(e->ch)) { ch_stop(e->ch); e->ch = -1; }
            continue;
        }
        wp = emitter_world(e);
        e->acc += f;
        while (e->acc >= EMIT_TICKS) { e->acc -= EMIT_TICKS; emit(e, wp); }
        if (e->quiet) continue;
        if (!ch_playing(e->ch)) e->ch = snd_play3d(snd_get("General/Hiss"), wp, 10.0f, 1.0f, 0);
        else ch_set_pos(e->ch, wp);
        if (!in_smoke && !G.wearing_gasmask && !G.wearing_hazmat) {
            float dx = eye.x - wp.x, dz = eye.z - wp.z;
            if (dx * dx + dz * dz < 0.8f * 0.8f && fabsf(eye.y - wp.y) < 5.0f) in_smoke = 1;
        }
    }
    g_in_smoke = in_smoke;
    if (in_smoke) {
        Player *p = &G.pl;
        if (p->eye_irritation > 70.0f * 6.0f) p->blur_timer = maxf(p->blur_timer, (p->eye_irritation - 70.0f * 6.0f) / (70.0f * 24.0f) * 1000.0f);
        if (p->eye_irritation > 70.0f * 24.0f && p->kill_timer >= 0)
            player_kill("Subject D-9341 found dead in [DATA REDACTED]. Cause of death: Suffocation due to decontamination gas.");
        if (p->kill_timer >= 0 && Rand(1, 150) == 1 && !ch_playing(g_cough_ch)) {
            char rel[48];
            snprintf(rel, sizeof(rel), "Character/D9341/Cough%d", Rand(1, 3));
            g_cough_ch = snd_play(snd_get(rel), 1.0f, 0, 0);
        }
        p->eye_irritation += f * 4.0f;
    }
    g_count = 0;
    for (i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &g_p[i];
        if (!p->alive) continue;
        if (p->spark) {
            p->age += f;
            if (p->age < 0) continue;
            if (p->age > p->max_age) { p->alive = 0; continue; }
            p->vel.y -= 0.001f * f;
            p->pos = v3add(p->pos, v3scale(p->vel, f));
            if (p->pos.y < p->floor_y && p->vel.y < 0) p->vel.y *= -0.5f;
            p->roll = 90.0f - atan2f(p->vel.x, p->vel.y) * RAD2DEG;   /* (the offset 45 counts twice in Devil) */
            g_count++;
            continue;
        }
        p->pos = v3add(p->pos, v3scale(p->dir, p->speed * f));
        if (p->gravity != 0) p->yspeed -= p->gravity * f;
        p->pos.y += p->yspeed * f;
        if (p->a_change != 0) p->a = clampf(p->a + p->a_change * f, 0.0f, 1.0f);
        if (p->size_change != 0) p->size += p->size_change * f;
        p->life -= f;
        if (p->life <= 0 || p->size < 0.00001f || p->a <= 0) { p->alive = 0; continue; }
        g_count++;
    }
}

typedef struct { float d; int i; } PSort;

static int psort_far_first(const void *a, const void *b)
{
    float x = ((const PSort *)a)->d, y = ((const PSort *)b)->d;
    return x < y ? 1 : (x > y ? -1 : 0);
}

/* Drawn back to front, with an overdraw budget: each sprite's share of the screen is about (width / (distance *
 * 1.4))^2; once the sum passes OVERDRAW_SCREENS the nearer ones (the most expensive, and already fading) are
 * left out. Steam that the camera walks through costs a few screens of fill instead of dozens. */
#define OVERDRAW_SCREENS 6.0f

void particles_draw(void)
{
    static PSort order[MAX_PARTICLES];
    int n = 0, i, mode = -1;
    float cover = 0.0f;
    vec3 eye;
    float pp, yy, rr;
    if (!g_count) return;
    player_camera(&eye, &pp, &yy, &rr);
    for (i = 0; i < MAX_PARTICLES; i++) {
        float w, d;
        if (!g_p[i].alive) continue;
        w = g_p[i].size * 2.0f;
        d = v3dist(g_p[i].pos, eye);
        if (d > g_cam.fog_far + w || !gfx_sphere_visible(g_p[i].pos, w * 0.71f)) continue;
        order[n].d = d;
        order[n].i = i;
        n++;
    }
    qsort(order, (size_t)n, sizeof(order[0]), psort_far_first);
    for (i = 0; i < n; i++) {
        Particle *p = &g_p[order[i].i];
        /* images 0, 5, 6 alpha blended, the rest additive (EntityFX 1+8: full bright, no fog) */
        int m = (p->image == PT_SMOKE || p->image == PT_BLOOD || p->image == PT_SMOKE2) ? 0 : 1;
        float d = order[i].d, w = p->size * 2.0f, a = p->a, c;
        if (d < w) a *= clampf((d - w * 0.25f) / (w * 0.75f), 0.0f, 1.0f);    /* a sprite around the eye */
        if (a < 0.02f) continue;
        c = w / maxf(d * 1.4f, 0.05f);
        cover += minf(c * c, 1.0f);
        if (cover > OVERDRAW_SCREENS) break;
        if (m != mode) {
            if (mode >= 0) spr_end();
            spr_begin(m);
            spr_nofog();
            mode = m;
        }
        if (p->spark) {
            float k = clampf(p->age / p->max_age, 0.0f, 1.0f);
            if (p->age < 0) continue;
            static const Tex *st;
            if (!st) st = img_get("gfx/devilspark.png", TEXF_CLAMP);
            spr_billboard(st, p->pos, w, p->roll, col4((int)(101.0f * k), (int)(101.0f * k), 255, (unsigned char)((1.0f - k) * 255.0f)));
        } else if (p->image == PT_SMOKE) spr_billboard(ptex(p->image), p->pos, w, p->roll, col4(150, 150, 150, (unsigned char)(minf(a * 1.4f, 1.0f) * 170.0f)));
        else if (p->shade) spr_billboard(ptex(p->image), p->pos, w, p->roll, col4(p->shade, p->shade, p->shade, (unsigned char)(a * 255.0f)));
        else spr_billboard(ptex(p->image), p->pos, w, p->roll, col4(255, 255, 255, (unsigned char)(a * 255.0f)));
    }
    if (mode >= 0) spr_end();
}

int particles_in_smoke(void) { return g_in_smoke; }
int particles_count(void) { return g_count; }

void particles_room_enable(int room, int on)
{
    int i;
    for (i = 0; i < MAX_EMITTERS; i++)
        if (g_em[i].alive && g_em[i].room == room) {
            g_em[i].disabled = !on;
            if (!on && ch_playing(g_em[i].ch)) { ch_stop(g_em[i].ch); g_em[i].ch = -1; }
        }
}
