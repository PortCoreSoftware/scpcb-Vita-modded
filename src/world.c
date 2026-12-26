#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "game.h"
#include "particles.h"
#include "plat.h"

#define RS (8.0f / 2048.0f)

static void loader_main(void *arg)
{
    World *w = (World *)arg;
    for (;;) {
        int job;
        WTpl *t;
        plat_sem_wait(w->sem);
        if (w->quit) break;
        plat_mutex_lock(w->mx);
        job = w->job;
        plat_mutex_unlock(w->mx);
        if (job < 0) continue;
        t = &w->tpl[job];
        if (room_read(&t->room, w->mt.t[job].name) == 0) {
            int i, n = (int)t->room.hdr.num_textures;
            t->texbuf = (unsigned char **)calloc((size_t)n + 1, sizeof(unsigned char *));
            t->texlen = (size_t *)calloc((size_t)n + 1, sizeof(size_t));
            for (i = 0; i < n; i++) {
                char rel[96], path[600];
                snprintf(rel, sizeof(rel), "tex/%.32s.stx", t->room.tex_names[i]);
                t->texbuf[i] = (unsigned char *)file_read_all(data_path(path, sizeof(path), rel), &t->texlen[i]);
            }
            plat_mutex_lock(w->mx);
            t->state = TS_READ;
        } else {
            plat_mutex_lock(w->mx);
            t->state = TS_FAILED;
        }
        w->job = -1;
        plat_mutex_unlock(w->mx);
    }
}

static float box_dist_xz(const float *mn, const float *mx, vec3 p)
{
    float dx = p.x < mn[0] ? mn[0] - p.x : (p.x > mx[0] ? p.x - mx[0] : 0.0f);
    float dz = p.z < mn[2] ? mn[2] - p.z : (p.z > mx[2] ? p.z - mx[2] : 0.0f);
    return sqrtf(dx * dx + dz * dz);
}

static void room_bounds(World *w, int ri)
{
    WRoom *r = &w->rooms[ri];
    const MapTemplate *t = &w->mt.t[r->tmpl];
    int i;
    r->wmin[0] = r->wmin[2] = 1e30f;
    r->wmax[0] = r->wmax[2] = -1e30f;
    r->wmin[1] = t->bmin[1] + r->off.y;
    r->wmax[1] = t->bmax[1] + r->off.y;
    for (i = 0; i < 4; i++) {
        float x = (i & 1) ? t->bmax[0] : t->bmin[0], z = (i & 2) ? t->bmax[2] : t->bmin[2], wx, wz;
        rot_xz(r->yaw, x, z, &wx, &wz);
        wx += r->off.x;
        wz += r->off.z;
        if (wx < r->wmin[0]) r->wmin[0] = wx;
        if (wx > r->wmax[0]) r->wmax[0] = wx;
        if (wz < r->wmin[2]) r->wmin[2] = wz;
        if (wz > r->wmax[2]) r->wmax[2] = wz;
    }
    r->ci.off = r->off;
    r->ci.yaw = r->yaw;
    memcpy(r->ci.wmin, r->wmin, sizeof(r->wmin));
    memcpy(r->ci.wmax, r->wmax, sizeof(r->wmax));
    if (w->rbox) {
        WRoomBox *b = &w->rbox[ri];
        memcpy(b->mn, r->wmin, sizeof(b->mn));
        memcpy(b->mx, r->wmax, sizeof(b->mx));
        b->cx = r->off.x;
        b->cz = r->off.z;
        b->grid = !w->map->rooms[ri].offgrid;
    }
}

static WDoor *new_door(World *w)
{
    if (w->ndoors == w->cap_doors) {
        w->cap_doors = w->cap_doors ? w->cap_doors * 2 : 256;
        w->doors = (WDoor *)realloc(w->doors, sizeof(WDoor) * (size_t)w->cap_doors);
    }
    memset(&w->doors[w->ndoors], 0, sizeof(WDoor));
    w->doors[w->ndoors].room = -1;
    return &w->doors[w->ndoors++];
}

static void door_buttons(WDoor *d)
{
    int i;
    for (i = 0; i < 2; i++) {
        float lx, lz, yaw, wx, wz;
        if (d->dir == DOOR_BIG) {
            lx = i == 0 ? -432.0f * RS : 432.0f * RS;
            lz = i == 0 ? 192.0f * RS : -192.0f * RS;
            yaw = i == 0 ? 90.0f : 270.0f;
        } else {
            lx = i == 0 ? 0.6f : -0.6f;
            lz = i == 0 ? -0.1f : 0.1f;
            yaw = i == 0 ? 0.0f : 180.0f;
        }
        rot_xz((float)d->angle, lx, lz, &wx, &wz);
        d->btn[i] = v3(d->pos.x + wx, d->pos.y + 0.7f, d->pos.z + wz);
        d->btn_yaw[i] = wrap_angle(yaw + (float)d->angle);
        d->has_btn[i] = !d->nobuttons;
    }
}

int world_add_door(World *w, vec3 pos, int angle, int dir, int room, int open, int keycard, const char *code)
{
    WDoor *d = new_door(w);
    d->pos = pos;
    d->angle = ((angle % 360) + 360) % 360;
    d->dir = dir;
    d->room = room;
    d->open = open;
    d->openstate = open ? 180.0f : 0.0f;
    d->keycard = keycard;
    str_copy(d->code, code ? code : "", sizeof(d->code));
    d->ch = 0;
    door_buttons(d);
    return w->ndoors - 1;
}

static void add_room_doors(World *w)
{
    char path[600];
    size_t size;
    char *buf = (char *)file_read_all(data_path(path, sizeof(path), "roomdoors.txt"), &size);
    int i, added = 0;
    if (!buf) return;
    for (i = 0; i < w->nrooms; i++) {
        const char *l = table_find(buf, w->mt.t[w->rooms[i].tmpl].name);
        int local_idx[48], local_link[48], nlocal = 0, j;
        while (l && *l && *l != '\n' && *l != '\r') {
            float x, y, z, a, bt[8];
            int op, big, key, locked = 0, flags = 0, n = 0, nbt = 0, k, clash = 0;
            char code[16] = "", item[256];
            size_t len = strcspn(l, ";\n\r");
            if (len >= sizeof(item)) len = sizeof(item) - 1;
            memcpy(item, l, len);
            item[len] = 0;
            l += len;
            if (*l == ';') l++;
            if (sscanf(item, "%f,%f,%f,%f,%d,%d,%d,%n", &x, &y, &z, &a, &op, &big, &key, &n) < 7) continue;
            {
                const char *c = item + n;
                size_t cl = strcspn(c, ",");
                if (cl >= sizeof(code)) cl = sizeof(code) - 1;
                memcpy(code, c, cl);
                code[cl] = 0;
                c += cl;
                if (*c == ',') {
                    locked = atoi(c + 1);
                    c = strchr(c + 1, ',');
                    if (c) {
                        flags = atoi(c + 1);
                        c = strchr(c + 1, ',');
                        if (c) nbt = sscanf(c + 1, "%f:%f:%f:%f:%f:%f:%f:%f", &bt[0], &bt[1], &bt[2], &bt[3], &bt[4], &bt[5], &bt[6], &bt[7]);
                    }
                }
            }
            {
                vec3 wp = world_room_point(w, i, x, y, z);
                WDoor *d;
                for (k = 0; k < w->map->ndoors && k < w->ndoors; k++)
                    if (fabsf(w->doors[k].pos.x - wp.x) < 0.5f && fabsf(w->doors[k].pos.z - wp.z) < 0.5f &&
                        fabsf(w->doors[k].pos.y - wp.y) < 0.5f)
                        clash = 1;
                if (nlocal < 48) { local_idx[nlocal] = clash ? -1 : w->ndoors; local_link[nlocal] = (flags >> 8) & 0xFF; nlocal++; }
                if (clash) continue;
                d = new_door(w);
                d->pos = wp;
                d->angle = (((int)lrintf(a) + (int)w->rooms[i].yaw) % 360 + 360) % 360;
                d->dir = big >= 0 && big <= 4 ? big : 0;
                d->nobuttons = (flags & 1) != 0;
                d->cell = (flags & 32) != 0;
                d->one_leaf = !strcmp(world_room_name(w, i), "start") && fabsf(x - 5.0f) < 0.01f && fabsf(z - 1.21875f) < 0.01f;
                d->keycard = key;
                if (!strcmp(code, "@ACC")) str_copy(d->code, w->access_code, sizeof(d->code));
                else if (!strcmp(code, "@AC3")) {

                    int c3 = (atoi(w->access_code) * 3) % 10000;
                    snprintf(d->code, sizeof(d->code), "%d", c3 < 1000 ? c3 + 1000 : c3);
                }
                else str_copy(d->code, code, sizeof(d->code));
                d->locked = locked;
                d->open = op;
                d->openstate = op ? 180.0f : 0.0f;
                d->room = i;
                d->timer = (flags & 4) ? 70.0f * 5.0f : 0.0f;
                d->nowaypoint = (flags & 8) != 0;
                d->mtf_close_off = (flags & 16) != 0;
                door_buttons(d);
                if (nbt == 8) {
                    int b;
                    for (b = 0; b < 2; b++) {
                        if (bt[b * 4 + 3] < 0.0f) { d->has_btn[b] = 0; continue; }
                        float bx, bz;
                        rot_xz((float)d->angle, bt[b * 4], bt[b * 4 + 2], &bx, &bz);
                        d->btn[b] = v3(d->pos.x + bx, d->pos.y + bt[b * 4 + 1], d->pos.z + bz);
                        d->btn_yaw[b] = wrap_angle(bt[b * 4 + 3] + (float)d->angle);
                        d->has_btn[b] = 1;
                    }
                }
                added++;
            }
        }
        for (j = 0; j < nlocal; j++)
            if (local_idx[j] >= 0 && local_link[j] > 0 && local_link[j] - 1 < nlocal && local_idx[local_link[j] - 1] >= 0)
                w->doors[local_idx[j]].linked = local_idx[local_link[j] - 1] + 1;
    }
    free(buf);
    plat_log("world: %d doors inside rooms", added);
}

/* FillRoom "914": the front door's outer button is moved beside the gate (MapSystem.bb: PositionEntity
 * buttons[0], x - 496, 0.7, z - 272; turned 90) */
static void fix_914_button(World *w)
{
    int i, k;
    for (i = 0; i < w->nrooms; i++) {
        vec3 door;
        if (strcmp(world_room_name(w, i), "914")) continue;
        door = world_room_point(w, i, 0, 0, -368.0f * (8.0f / 2048.0f));
        for (k = 0; k < w->ndoors; k++) {
            WDoor *d = &w->doors[k];
            vec3 b;
            if (d->dir == DOOR_914 || fabsf(d->pos.x - door.x) > 0.5f || fabsf(d->pos.z - door.z) > 0.5f) continue;
            b = world_room_point(w, i, -496.0f * (8.0f / 2048.0f), 0.7f, -272.0f * (8.0f / 2048.0f));
            d->btn[0] = b;
            d->btn_yaw[0] = wrap_angle(90.0f + w->rooms[i].yaw);
            d->has_btn[0] = 1;
        }
    }
}

static void load_step_sounds(World *w)
{
    char path[600];
    size_t size;
    char *buf = (char *)file_read_all(data_path(path, sizeof(path), "stepsound.txt"), &size);
    int i;
    if (!buf) return;
    for (i = 0; i < w->mt.count; i++) {
        const char *l = table_find(buf, w->mt.t[i].name);
        int cap = 0;
        WTpl *t = &w->tpl[i];
        while (l && *l && *l != '\n' && *l != '\r') {
            int a, b;
            if (sscanf(l, "%d,%d", &a, &b) == 2) {
                if (t->nmetal + 2 > cap) { cap = cap ? cap * 2 : 16; t->metal = (int *)realloc(t->metal, sizeof(int) * (size_t)cap); }
                t->metal[t->nmetal++] = a;
                t->metal[t->nmetal++] = b;
            }
            l += strcspn(l, ";\n\r");
            if (*l == ';') l++;
        }
    }
    free(buf);
}

World *world_create(const char *seed, int intro, int map_size)
{
    World *w = (World *)calloc(1, sizeof(World));
    int i;
    if (map_templates_load(&w->mt)) { free(w); return NULL; }
    w->map = (Map *)calloc(1, sizeof(Map));
    if (map_generate(w->map, &w->mt, seed, map_size, intro)) {
        plat_log("map generation failed");
    }
    w->tpl = (WTpl *)calloc((size_t)w->mt.count, sizeof(WTpl));
    w->nrooms = w->map->nrooms;
    w->rooms = (WRoom *)calloc(MAP_MAX_ROOMS, sizeof(WRoom));
    w->rbox = (WRoomBox *)calloc(MAP_MAX_ROOMS, sizeof(WRoomBox));
    for (i = 0; i < w->nrooms; i++) {
        const MapRoom *mr = &w->map->rooms[i];
        WRoom *r = &w->rooms[i];
        r->tmpl = mr->tmpl;
        r->off = v3(mr->x, mr->y, mr->z);
        r->yaw = (float)mr->angle;
        room_bounds(w, i);
    }

    {
        int code = 0, i, k = 1;
        for (i = 0; i < 4; i++, k *= 10) code += Rand(1, 9) * k;
        snprintf(w->access_code, sizeof(w->access_code), "%d", code);
    }
    for (i = 0; i < w->map->ndoors; i++) {
        const MapDoor *md = &w->map->doors[i];
        int d = world_add_door(w, v3(md->x, md->y, md->z), md->angle, md->big, md->room, md->open, 0, "");
        w->doors[d].autoclose = md->autoclose;
    }
    add_room_doors(w);
    fix_914_button(w);
    load_step_sounds(w);
    w->load_dist = 14.0f;
    w->keep_dist = 24.0f;
    w->job = -1;
    w->sem = plat_sem_new(0);
    w->mx = plat_mutex_new();
    w->thread = plat_thread_start("roomloader", loader_main, w, 1);
    plat_log("world: %d rooms, %d doors, access code %s", w->nrooms, w->ndoors, w->access_code);
    return w;
}

static void tpl_unload(World *w, int ti)
{
    WTpl *t = &w->tpl[ti];
    int i;
    if (t->texbuf) {

        for (i = 0; i < t->up_next && i < (int)t->room.hdr.num_textures; i++) {
            char name[33];
            memcpy(name, t->room.tex_names[i], 32);
            name[32] = 0;
            if (t->texbuf[i]) tex_release(name);
        }
        t->up_next = 0;
        for (i = 0; i < (int)t->room.hdr.num_textures; i++) free(t->texbuf[i]);
        free(t->texbuf);
        free(t->texlen);
        t->texbuf = NULL;
        t->texlen = NULL;
    }
    room_free(&t->room);
    t->state = TS_NONE;
    for (i = 0; i < w->nrooms; i++)
        if (w->rooms[i].tmpl == ti) w->rooms[i].ci.mesh = NULL;
}

void world_destroy(World *w)
{
    int i;
    if (!w) return;
    w->quit = 1;
    plat_sem_post(w->sem);
    plat_thread_join(w->thread);
    for (i = 0; i < w->mt.count; i++) {
        if (w->tpl[i].state == TS_READY || w->tpl[i].state == TS_READ) tpl_unload(w, i);
        free(w->tpl[i].metal);
    }
    for (i = 0; i < 6; i++) free(w->pcoll[i].tris);
    plat_sem_free(w->sem);
    plat_mutex_free(w->mx);
    free(w->tpl);
    free(w->rooms);
    free(w->rbox);
    free(w->doors);
    free(w->map);
    map_templates_free(&w->mt);
    free(w);
}

#define UPLOAD_BUDGET 0.003

static int finish_upload(World *w, int ti, double budget)
{
    WTpl *t = &w->tpl[ti];
    int i, n = (int)t->room.hdr.num_textures;
    double t0 = plat_time();
    while (t->up_next < n) {
        char name[33];
        i = t->up_next++;
        memcpy(name, t->room.tex_names[i], 32);
        name[32] = 0;
        if (t->texbuf && t->texbuf[i]) tex_get_mem(name, t->texbuf[i], t->texlen[i]);
        if (budget > 0 && plat_time() - t0 > budget) {
            w->frame_upload_ms += (plat_time() - t0) * 1000.0;
            return 0;
        }
    }
    if (budget > 0 && t->up_next == n && n > 0 && plat_time() - t0 > budget * 0.25) {
        t->up_next = n + 1;
        w->frame_upload_ms += (plat_time() - t0) * 1000.0;
        return 0;
    }
    room_upload(&t->room);
    for (i = 0; i < n; i++) {
        char name[33];
        memcpy(name, t->room.tex_names[i], 32);
        name[32] = 0;
        if (t->texbuf && t->texbuf[i]) tex_release(name);
        if (t->texbuf) free(t->texbuf[i]);
    }
    free(t->texbuf);
    free(t->texlen);
    t->texbuf = NULL;
    t->texlen = NULL;
    t->up_next = 0;
    t->room.coll.one_sided = 0;
    for (i = 0; i < w->nrooms; i++)
        if (w->rooms[i].tmpl == ti) w->rooms[i].ci.mesh = &t->room.coll;
    t->state = TS_READY;
    w->frame_upload_ms += (plat_time() - t0) * 1000.0;
    return 1;
}

void world_pin_room(World *w, int ri, int pin)
{
    if (ri >= 0 && ri < w->nrooms) w->tpl[w->rooms[ri].tmpl].pin = pin;
}

int world_room_ready(const World *w, int ri)
{
    return ri >= 0 && ri < w->nrooms && w->tpl[w->rooms[ri].tmpl].state == TS_READY;
}

void world_stream(World *w, vec3 pos, int blocking, void (*progress)(int done, int total))
{
    int i;
    w->frame_upload_ms = 0;
    for (;;) {
        int need = 0, ready = 0, best = -1, busy;
        float bestd = 1e30f;
        for (i = 0; i < w->mt.count; i++) w->tpl[i].nearest = 1e30f;
        for (i = 0; i < w->nrooms; i++) {
            WRoom *r = &w->rooms[i];
            WTpl *t = &w->tpl[r->tmpl];
            r->dist = box_dist_xz(r->wmin, r->wmax, pos);
            {

                float dy = pos.y < r->wmin[1] ? r->wmin[1] - pos.y : (pos.y > r->wmax[1] ? pos.y - r->wmax[1] : 0.0f);
                if (dy > 20.0f) r->dist += dy;
            }
            if (r->dist < t->nearest) t->nearest = r->dist;
        }
        plat_mutex_lock(w->mx);
        busy = w->job >= 0;
        plat_mutex_unlock(w->mx);
        for (i = 0; i < w->mt.count; i++) {
            WTpl *t = &w->tpl[i];
            int st;
            plat_mutex_lock(w->mx);
            st = t->state;
            plat_mutex_unlock(w->mx);
            if (st == TS_READ) {
                double t0 = plat_time();
                int done = finish_upload(w, i, blocking ? 0.0 : UPLOAD_BUDGET);
                slow_op("room upload", w->mt.t[i].name, t0);
                if (!done && !blocking) break;
                st = TS_READY;
                if (!blocking) break;
            }
            if (t->pin && st == TS_NONE) t->nearest = 0.0f;
            if (t->nearest < w->load_dist || t->pin) {
                need++;
                if (st == TS_READY || st == TS_FAILED) ready++;
                if (st == TS_NONE && t->nearest < bestd) { bestd = t->nearest; best = i; }
            } else if (st == TS_READY && t->nearest > w->keep_dist && !t->pin) {
                tpl_unload(w, i);
            }
        }
        w->loads_pending = need - ready;
        if (!busy && best >= 0) {
            plat_mutex_lock(w->mx);
            w->tpl[best].state = TS_QUEUED;
            w->job = best;
            plat_mutex_unlock(w->mx);
            plat_sem_post(w->sem);
        }
        if (progress) progress(ready, need);
        if (!blocking || ready >= need) break;
        plat_sleep_ms(2);
    }
}

int world_room_at(const World *w, vec3 p)
{
    int i, best = -1;
    float bestv = 1e30f;
    if (w->map->mt.on || w->map->fr.on) {
        int t = map_offgrid_room_at(w->map, p.x, p.z);
        if (t >= 0 && fabsf(p.y - w->rooms[t].off.y) < 4.0f) return t;
    }
    for (i = 0; i < w->nrooms; i++) {
        const WRoomBox *r = &w->rbox[i];
        if (p.x >= r->mn[0] && p.x <= r->mx[0] && p.z >= r->mn[2] && p.z <= r->mx[2] && p.y >= r->mn[1] - 0.5f &&
            p.y <= r->mx[1] + 0.5f) {

            float v = (r->mx[0] - r->mn[0]) * (r->mx[2] - r->mn[2]);
            if (r->grid) {
                float cx = r->cx - p.x, cz = r->cz - p.z;
                v = cx * cx + cz * cz;
            }
            if (v < bestv) { bestv = v; best = i; }
        }
    }
    return best;
}

const char *world_room_name(const World *w, int ri)
{
    if (ri < 0 || ri >= w->nrooms) return "";
    return w->mt.t[w->rooms[ri].tmpl].name;
}

int world_find_room(const World *w, const char *name)
{
    int i;
    for (i = 0; i < w->nrooms; i++)
        if (!strcmp(w->mt.t[w->rooms[i].tmpl].name, name)) return i;
    return -1;
}

vec3 world_room_point(const World *w, int ri, float lx, float ly, float lz)
{
    const WRoom *r = &w->rooms[ri];
    float wx, wz;
    rot_xz(r->yaw, lx, lz, &wx, &wz);
    return v3(r->off.x + wx, r->off.y + ly, r->off.z + wz);
}

vec3 world_room_point_rs(const World *w, int ri, float x, float y, float z) { return world_room_point(w, ri, x * RS, y * RS, z * RS); }
float world_room_yaw(const World *w, int ri) { return ri >= 0 && ri < w->nrooms ? w->rooms[ri].yaw : 0.0f; }

static const float k_leaf[6][2] = {
    { 1.0f / 160.0f, 1.0f / 160.0f },
    { 1.0f / 144.0f, -1.0f / 144.0f },
    { 1.0f / 170.0f, 1.0f / 240.0f },
    { 1.0f / 324.0f, 1.0f / 324.0f },
    { 1.0f / 159.6f, 0.0f },
    { 0.0f, 0.0f },
};

static void leaf_xf(const WDoor *d, int leaf, mat4 *out)
{
    float off = k_leaf[d->dir % 6][leaf] * RAD2DEG * (1.0f - cosf(d->openstate * DEG2RAD)), zoff = 0;
    float yaw = (float)d->angle + ((leaf == 1 && d->dir != DOOR_BIG) ? 180.0f : 0.0f);
    if (leaf == 1 && d->stuck > 0) { off = d->stuck; zoff = 5.0f * RS; }
    *out = m4_mul(m4_mul(m4_translate(d->pos.x, d->pos.y, d->pos.z), m4_yaw(yaw)), m4_translate(off, 0, zoff));
}

static Model *g_door_mdl[8];
static const char *const g_door_names[8] = { "door01", "doorframe", "contdoorleft", "contdoorright", "heavydoor1", "heavydoor2", "elevatordoor", NULL };
static Model *g_btn_mdl[4];

static void door_models(void)
{
    static int done;
    int i;
    static const char *const bn[4] = { "button", "buttonkeycard", "buttoncode", "buttonscanner" };
    if (done) return;
    done = 1;
    for (i = 0; i < 7; i++) g_door_mdl[i] = model_get(g_door_names[i]);
    for (i = 0; i < 4; i++) g_btn_mdl[i] = model_get(bn[i]);
}

static Model *leaf_model(const WDoor *d, int leaf)
{
    if ((d->cell || d->one_leaf) && leaf == 1) return NULL;
    switch (d->dir) {
    case DOOR_ELEVATOR: return g_door_mdl[6] ? g_door_mdl[6] : g_door_mdl[0];
    case DOOR_BIG: return g_door_mdl[2 + leaf];
    case DOOR_HEAVY: return g_door_mdl[4 + leaf];
    case DOOR_914: return leaf == 0 ? g_door_mdl[0] : NULL;
    default: return g_door_mdl[0];
    }
}

static void door_boxes(World *w, const WDoor *d)
{
    int leaf;
    (void)w;
    for (leaf = 0; leaf < 2; leaf++) {
        const Model *m = leaf_model(d, leaf);
        mat4 xf;
        vec3 c, h;
        if (!m) continue;
        leaf_xf(d, leaf, &xf);
        c = m4_point(xf, v3((m->bmin[0] + m->bmax[0]) * 0.5f, (m->bmin[1] + m->bmax[1]) * 0.5f, (m->bmin[2] + m->bmax[2]) * 0.5f));
        h = v3((m->bmax[0] - m->bmin[0]) * 0.5f, (m->bmax[1] - m->bmin[1]) * 0.5f, maxf((m->bmax[2] - m->bmin[2]) * 0.5f, 0.04f));
        coll_soup_add_box(c, h, (float)d->angle + ((leaf == 1 && d->dir != DOOR_BIG) ? 180.0f : 0.0f));
    }
}

static void play_door_sound(World *w, WDoor *d, int open)
{
    char rel[64];
    int k;
    (void)w;
    switch (d->dir) {
    case DOOR_BIG: k = Rand(1, 2); snprintf(rel, sizeof(rel), "Door/BigDoor%s%d", open ? "Open" : "Close", k); break;
    case DOOR_HEAVY: k = Rand(1, 3); snprintf(rel, sizeof(rel), "Door/Door2%s%d", open ? "Open" : "Close", k); break;
    case DOOR_ELEVATOR: k = Rand(1, 3); snprintf(rel, sizeof(rel), "Door/Elevator%s%d", open ? "Open" : "Close", k); break;
    default: k = Rand(1, 3); snprintf(rel, sizeof(rel), "Door/Door%s%d", open ? "Open" : "Close", k); break;
    }
    d->ch = snd_play3d(snd_get(rel), v3add(d->pos, v3(0, 1.0f, 0)), 10.0f, 1.0f, 0);
}

void world_door_set(World *w, int di, int open, int sound)
{
    WDoor *d;
    if (di < 0 || di >= w->ndoors) return;
    d = &w->doors[di];
    if (d->open == open) return;
    d->open = open;
    if (open && d->timer > 0) d->timerstate = d->timer;
    if (sound) play_door_sound(w, d, open);
    if (d->linked > 0 && d->linked - 1 != di) {
        WDoor *l = &w->doors[d->linked - 1];
        if (l->open != open) { l->open = open; if (open && l->timer > 0) l->timerstate = l->timer; }
    }
}

void world_open_all_doors(World *w)
{
    int i;
    for (i = 0; i < w->ndoors; i++) { w->doors[i].open = 1; w->doors[i].openstate = 180.0f; }
}

void world_gather(World *w, const float qmin[3], const float qmax[3], int doors);

void world_update_doors(World *w, float dt, vec3 *player, int *door_hit_player)
{
    float f = dt * 70.0f;
    int i;
    if (door_hit_player) *door_hit_player = 0;
    for (i = 0; i < w->ndoors; i++) {
        WDoor *d = &w->doors[i];
        float rate;
        if (player) d->dist = fabsf(player->x - d->pos.x) + fabsf(player->z - d->pos.z);
        switch (d->dir) {
        case DOOR_BIG: rate = 0.8f; break;
        case DOOR_914: rate = 1.4f; break;
        default: rate = 2.0f * (float)(d->fastopen + 1); break;
        }
        if (d->open) {
            if (d->openstate < 180.0f) d->openstate = minf(180.0f, d->openstate + f * rate);
            else {
                d->fastopen = 0;
                if (d->timerstate > 0) {
                    d->timerstate = maxf(0.0f, d->timerstate - f);
                    if (d->timerstate + f > 110.0f && d->timerstate <= 110.0f)
                        snd_play3d(snd_get("Room/LockroomSiren"), d->pos, 8.0f, 1.0f, 0);
                    if (d->timerstate <= 0.0f) world_door_set(w, i, 0, 1);
                }
            }
        } else if (d->openstate > 0.0f) {
            d->openstate = maxf(0.0f, d->openstate - f * rate);

            if (player && d->openstate > 0.0f) {
                float along, across, lx, lz;
                rot_xz(-(float)d->angle, player->x - d->pos.x, player->z - d->pos.z, &lx, &lz);
                along = lx;
                across = lz;
                if (fabsf(across) < 0.15f && fabsf(along) < 0.7f * (float)(d->dir * 2 + 1) && player->y - d->pos.y < 2.5f) {
                    float target = 0.15f * (across >= 0 ? 1.0f : -1.0f), nl = curve_value(target, across, 5.0f), wx, wz;
                    rot_xz((float)d->angle, along, nl, &wx, &wz);
                    {
                        /* (pushed out of the doorway with the walls solid, not placed through them) */
                        vec3 to = v3(d->pos.x + wx, player->y, d->pos.z + wz), mv = v3sub(to, *player);
                        float qmin[3] = { minf(player->x, to.x) - 0.3f, player->y - 0.45f, minf(player->z, to.z) - 0.3f };
                        float qmax[3] = { maxf(player->x, to.x) + 0.3f, player->y + 0.45f, maxf(player->z, to.z) + 0.3f };
                        world_gather(w, qmin, qmax, 0);
                        *player = coll_slide(*player, 0.15f, 0.30f, mv, NULL);
                    }
                    if (door_hit_player) *door_hit_player = 1;
                }
            }
        }
    }
}

int world_door_near(World *w, vec3 p, float maxd)
{
    int i, best = -1;
    float bd2 = maxd * maxd;

    for (i = 0; i < w->ndoors; i++) {
        const vec3 q = w->doors[i].pos;
        float dx = p.x - q.x, dz, dy, d2;
        dx *= dx;
        if (dx >= bd2) continue;
        dz = p.z - q.z;
        dz *= dz;
        if (dx + dz >= bd2) continue;
        dy = p.y - q.y;
        d2 = dx + dz + dy * dy;
        if (d2 < bd2) { bd2 = d2; best = i; }
    }
    return best;
}

/* as UpdateDoors: within 0.7 on the floor plan and in reach, whichever way the player faces; a button in front
 * wins over one behind */
int world_door_button(World *w, vec3 eye, vec3 fwd, float maxd, int *which)
{
    int i, b, best = -1;
    float bests = 1e9f;
    for (i = 0; i < w->ndoors; i++) {
        WDoor *d = &w->doors[i];
        if (d->hidden) continue;
        if (!(d->openstate >= 180.0f || d->openstate <= 0.0f)) continue;
        for (b = 0; b < 2; b++) {
            vec3 to, dir;
            float dist, flat, score;
            if (!d->has_btn[b]) continue;
            to = v3sub(d->btn[b], eye);
            dist = v3len(to);
            flat = sqrtf(to.x * to.x + to.z * to.z);
            if (dist > maxd + 0.1f || flat > 0.8f || dist < 0.01f) continue;
            dir = v3scale(to, 1.0f / dist);
            score = flat + (v3dot(dir, fwd) < 0.82f ? 10.0f : 0.0f);
            if (score >= bests) continue;
            /* a button set a little into a wall or a door frame: look at points further out from it too */
            if (!(flat < 0.5f && dist < 0.7f && v3dot(dir, fwd) >= 0.82f && -to.x * sinf(d->btn_yaw[b] * DEG2RAD) + to.z * cosf(d->btn_yaw[b] * DEG2RAD) > 0.05f) &&
                !world_visible(w, eye, v3sub(d->btn[b], v3scale(dir, 0.06f))) &&
                !world_visible(w, eye, v3sub(d->btn[b], v3scale(dir, 0.12f))) &&
                !world_visible(w, eye, v3sub(d->btn[b], v3scale(dir, 0.18f))))
                continue;
            best = i;
            bests = score;
            if (which) *which = b;
        }
    }
    return best;
}

void world_gather(World *w, const float qmin[3], const float qmax[3], int doors)
{
    int i;
    coll_soup_clear();
    for (i = 0; i < w->nrooms; i++) {
        const WRoom *r = &w->rooms[i];
        if (!r->ci.mesh || r->hidden || r->no_coll) continue;
        if (qmax[0] < r->wmin[0] || qmin[0] > r->wmax[0] || qmax[2] < r->wmin[2] || qmin[2] > r->wmax[2]) continue;
        coll_soup_add_inst(&r->ci, qmin, qmax, i);
    }
    if (doors) {
        for (i = 0; i < w->ndoors; i++) {
            const WDoor *d = &w->doors[i];
            if (d->hidden || d->openstate >= 179.0f) continue;
            if (d->pos.x < qmin[0] - 2.5f || d->pos.x > qmax[0] + 2.5f || d->pos.z < qmin[2] - 2.5f || d->pos.z > qmax[2] + 2.5f) continue;
            if (d->pos.y > qmax[1] + 0.5f || d->pos.y + 3.0f < qmin[1]) continue;
            door_boxes(w, d);
        }
    }
    for (i = 0; i < 8; i++) {
        const float r = w->xbox[i].on ? maxf(w->xbox[i].h.x, w->xbox[i].h.z) * 1.5f : 0.0f;
        vec3 c = w->xbox[i].c;
        if (!w->xbox[i].on || c.x + r < qmin[0] || c.x - r > qmax[0] || c.z + r < qmin[2] || c.z - r > qmax[2]) continue;
        if (c.y - w->xbox[i].h.y > qmax[1] || c.y + w->xbox[i].h.y < qmin[1]) continue;
        coll_soup_add_box(c, w->xbox[i].h, w->xbox[i].yaw);
    }
    for (i = 0; i < 6; i++) {
        const float *t;
        int k;
        if (!w->pcoll[i].on || qmax[0] < w->pcoll[i].bmin[0] || qmin[0] > w->pcoll[i].bmax[0] || qmax[1] < w->pcoll[i].bmin[1] ||
            qmin[1] > w->pcoll[i].bmax[1] || qmax[2] < w->pcoll[i].bmin[2] || qmin[2] > w->pcoll[i].bmax[2])
            continue;
        for (k = 0, t = w->pcoll[i].tris; k < w->pcoll[i].ntris; k++, t += 9) {
            if (maxf(t[0], maxf(t[3], t[6])) < qmin[0] || minf(t[0], minf(t[3], t[6])) > qmax[0] ||
                maxf(t[2], maxf(t[5], t[8])) < qmin[2] || minf(t[2], minf(t[5], t[8])) > qmax[2] ||
                maxf(t[1], maxf(t[4], t[7])) < qmin[1] || minf(t[1], minf(t[4], t[7])) > qmax[1])
                continue;
            coll_soup_add_tri(v3(t[0], t[1], t[2]), v3(t[3], t[4], t[5]), v3(t[6], t[7], t[8]));
        }
    }
    if (w->xgather) w->xgather(qmin, qmax);
}

void world_set_prop_coll(World *w, int slot, const char *rel, vec3 pos, float yaw)
{
    float *v;
    uint32_t *ix;
    int nv, ni, k, q;
    if (slot < 0 || slot >= 6) return;
    free(w->pcoll[slot].tris);
    memset(&w->pcoll[slot], 0, sizeof(w->pcoll[slot]));
    if (!rel) return;
    ni = model_read_tris(rel, &v, &ix, &nv);
    if (ni < 3) { free(v); free(ix); return; }
    w->pcoll[slot].tris = (float *)malloc(sizeof(float) * 3 * (size_t)ni);
    w->pcoll[slot].ntris = ni / 3;
    for (q = 0; q < 3; q++) { w->pcoll[slot].bmin[q] = 1e30f; w->pcoll[slot].bmax[q] = -1e30f; }
    for (k = 0; k < ni; k++) {
        const float *p = &v[ix[k] * 3];
        float *o = &w->pcoll[slot].tris[k * 3], wx, wz;
        rot_xz(yaw, p[0], p[2], &wx, &wz);
        o[0] = pos.x + wx;
        o[1] = pos.y + p[1];
        o[2] = pos.z + wz;
        for (q = 0; q < 3; q++) {
            if (o[q] < w->pcoll[slot].bmin[q]) w->pcoll[slot].bmin[q] = o[q];
            if (o[q] > w->pcoll[slot].bmax[q]) w->pcoll[slot].bmax[q] = o[q];
        }
    }
    w->pcoll[slot].on = 1;
    free(v);
    free(ix);
}

void world_move_prop_coll(World *w, int slot, float dy)
{
    int k;
    if (slot < 0 || slot >= 6 || !w->pcoll[slot].on || dy == 0.0f) return;
    for (k = 0; k < w->pcoll[slot].ntris * 3; k++) w->pcoll[slot].tris[k * 3 + 1] += dy;
    w->pcoll[slot].bmin[1] += dy;
    w->pcoll[slot].bmax[1] += dy;
}

void world_set_box(World *w, int slot, int on, vec3 c, vec3 half, float yaw)
{
    if (slot < 0 || slot >= 8) return;
    w->xbox[slot].on = on;
    w->xbox[slot].c = c;
    w->xbox[slot].h = half;
    w->xbox[slot].yaw = yaw;
}

vec3 world_move(World *w, vec3 pos, float rx, float ry, vec3 vel, CollResult *res)
{
    float qmin[3], qmax[3], m = 0.1f;
    qmin[0] = minf(pos.x, pos.x + vel.x) - rx - m;
    qmax[0] = maxf(pos.x, pos.x + vel.x) + rx + m;
    qmin[1] = minf(pos.y, pos.y + vel.y) - ry - m;
    qmax[1] = maxf(pos.y, pos.y + vel.y) + ry + m;
    qmin[2] = minf(pos.z, pos.z + vel.z) - rx - m;
    qmax[2] = maxf(pos.z, pos.z + vel.z) + rx + m;
    world_gather(w, qmin, qmax, 1);
    return coll_slide(pos, rx, ry, vel, res);
}

int world_pick(World *w, vec3 a, vec3 b, float *t, vec3 *n)
{
    float qmin[3] = { minf(a.x, b.x) - 0.05f, minf(a.y, b.y) - 0.05f, minf(a.z, b.z) - 0.05f };
    float qmax[3] = { maxf(a.x, b.x) + 0.05f, maxf(a.y, b.y) + 0.05f, maxf(a.z, b.z) + 0.05f };
    world_gather(w, qmin, qmax, 1);
    return coll_ray(a, b, t, n);
}

int world_visible(World *w, vec3 a, vec3 b)
{
    vec3 d = v3sub(b, a);
    int n = (int)(v3len(d) * 0.5f) + 1, i;
    if (n > 48) n = 48;
    for (i = 0; i < n; i++) {
        vec3 p = v3mad(a, d, (float)i / (float)n), q = i + 1 == n ? b : v3mad(a, d, (float)(i + 1) / (float)n);
        float qmin[3] = { minf(p.x, q.x) - 0.05f, minf(p.y, q.y) - 0.05f, minf(p.z, q.z) - 0.05f };
        float qmax[3] = { maxf(p.x, q.x) + 0.05f, maxf(p.y, q.y) + 0.05f, maxf(p.z, q.z) + 0.05f };
        world_gather(w, qmin, qmax, 1);
        if (coll_ray_any(p, q)) return 0;
    }
    return 1;
}

int world_floor_metal(World *w, vec3 pos)
{
    float t;
    int h, ri, tri, k;
    const WTpl *tp;
    if (!world_pick(w, pos, v3sub(pos, v3(0, 1.0f, 0)), &t, NULL)) return 0;
    h = g_coll_ray_hit;
    if (h < 0) return 0;
    ri = g_soup.tag[h];
    tri = g_soup.tri[h];
    if (ri < 0 || ri >= w->nrooms) return 0;
    tp = &w->tpl[w->rooms[ri].tmpl];
    for (k = 0; k + 1 < tp->nmetal; k += 2)
        if (tri >= tp->metal[k] && tri < tp->metal[k] + tp->metal[k + 1]) return 1;
    return 0;
}

float world_light_volume(World *w, vec3 pos)
{
    float sum = 0.0f;
    int i, j;
    for (i = 0; i < w->nrooms; i++) {
        const WRoom *r = &w->rooms[i];
        const WTpl *t = &w->tpl[r->tmpl];
        if (t->state != TS_READY || r->hidden || r->dist > 15.0f) continue;
        for (j = 0; j < (int)t->room.hdr.num_lights; j++) {
            const RoomLight *L = &t->room.lights[j];
            float in = (L->color[0] + L->color[1] + L->color[2]) * (1.0f / 3.0f), d;
            d = v3dist(world_room_point(w, i, L->pos[0], L->pos[1], L->pos[2]), pos);
            if (d < 15.0f) sum += in * in * (15.0f - d) * (1.0f / 15.0f);
        }
    }
    return maxf(sum / 4.5f, 1.0f);
}

void world_model_light(World *w, vec3 pos, ModelLight *l)
{
    int i, j;
    float best[2] = { 0, 0 };
    model_light_flat(l, 0.45f);
    for (i = 0; i < w->nrooms; i++) {
        const WRoom *r = &w->rooms[i];
        const WTpl *t = &w->tpl[r->tmpl];
        if (t->state != TS_READY || r->dist > 6.0f) continue;
        for (j = 0; j < (int)t->room.hdr.num_lights; j++) {
            const RoomLight *L = &t->room.lights[j];
            vec3 lp = world_room_point(w, i, L->pos[0], L->pos[1], L->pos[2]), d = v3sub(lp, pos);
            float dist = v3len(d), s = 1.0f - dist / 6.0f;
            int k;
            if (s <= 0) continue;
            k = s > best[0] ? 0 : (s > best[1] ? 1 : -1);
            if (k < 0) continue;
            if (k == 0 && l->n > 0) {
                memcpy(l->dir[1], l->dir[0], sizeof(l->dir[0]));
                memcpy(l->col[1], l->col[0], sizeof(l->col[0]));
                best[1] = best[0];
            }
            d = v3scale(d, 1.0f / (dist > 0.001f ? dist : 1));
            l->dir[k][0] = d.x;
            l->dir[k][1] = d.y;
            l->dir[k][2] = d.z;
            l->col[k][0] = L->color[0] * s * 0.9f;
            l->col[k][1] = L->color[1] * s * 0.9f;
            l->col[k][2] = L->color[2] * s * 0.9f;
            best[k] = s;
            if (l->n < 2) l->n = l->n + 1 > k + 1 ? l->n + 1 : k + 1;
        }
    }
}

void world_draw_doors(World *w)
{
    int i, leaf;
    const float lim = g_cam.fog_far + 2.0f;
    door_models();
    for (i = 0; i < w->ndoors; i++) {
        WDoor *d = &w->doors[i];
        ModelLight l;
        mat4 xf;
        if (d->hidden) continue;
        for (leaf = 0; leaf < 2; leaf++) {
            int bt = d->code[0] ? 2 : (d->keycard > 0 ? 1 : (d->keycard < 0 ? 3 : 0));
            if (!d->has_btn[leaf] || !g_btn_mdl[bt] || v3dist(d->btn[leaf], g_cam.eye) > lim) continue;
            if (!gfx_sphere_visible(d->btn[leaf], 0.3f)) continue;
            world_model_light(w, d->btn[leaf], &l);
            xf = m4_mul(m4_translate(d->btn[leaf].x, d->btn[leaf].y, d->btn[leaf].z), m4_yaw(d->btn_yaw[leaf]));
            model_draw(g_btn_mdl[bt], &xf, &l);
        }
        if (v3dist(d->pos, g_cam.eye) > lim) continue;
        if (!gfx_sphere_visible(v3add(d->pos, v3(0, 1.2f, 0)), 2.0f)) continue;
        world_model_light(w, v3add(d->pos, v3(0, 1.2f, 0)), &l);
        for (leaf = 0; leaf < 2; leaf++) {
            Model *m = leaf_model(d, leaf);
            if (!m) continue;
            leaf_xf(d, leaf, &xf);
            if (d->cell) model_draw_tex(m, &xf, &l, tex_get("door02"));
            else model_draw(m, &xf, &l);
        }
        if (d->dir != DOOR_BIG && d->dir != DOOR_914 && g_door_mdl[1]) {
            xf = m4_mul(m4_translate(d->pos.x, d->pos.y, d->pos.z), m4_yaw((float)d->angle));
            model_draw(g_door_mdl[1], &xf, &l);
        }
    }
}

static int uses_light_cones(const World *w, int ri)
{
    const char *n = world_room_name(w, ri);
    return !strcmp(n, "tunnel") || !strcmp(n, "room049") || !strcmp(n, "room513") || !strcmp(n, "room966");
}

static struct { int room, light; float t; vec3 p; } g_spark[6];
static int g_steady_lights;
static float g_spark_odds = 400.0f;

static void light_spark(World *w, int ri, int li, vec3 p)
{
    int k;
    char rel[32];
    for (k = 0; k < 6; k++)
        if (g_spark[k].t <= 0.0f || (g_spark[k].room == ri && g_spark[k].light == li)) break;
    if (k == 6) return;
    g_spark[k].room = ri;
    g_spark[k].light = li;
    g_spark[k].t = 0.001f;
    g_spark[k].p = p;
    particles_sparks(p, w->rooms[ri].off.y);
    snprintf(rel, sizeof(rel), "Room/Intro/Light%d", Rand(1, 3));
    snd_play3d(snd_get(rel), p, 10.0f, 1.0f, 0);
}

static void draw_sparks(void)
{
    static const Tex *t;
    int k, any = 0;
    for (k = 0; k < 6; k++) {
        vec3 c, q[4];
        if (g_spark[k].t <= 0.0f) continue;
        g_spark[k].t += G.fps_factor;
        if (g_spark[k].t >= 10.0f) { g_spark[k].t = 0.0f; continue; }
        if (!t) t = img_get("gfx/particle.png", TEXF_CLAMP);
        if (!any) { spr_begin(1); any = 1; }

        c = v3add(g_spark[k].p, v3(0, 0.05f, 0));
        q[0] = v3(c.x - 1.0f, c.y, c.z - 1.0f);
        q[1] = v3(c.x + 1.0f, c.y, c.z - 1.0f);
        q[2] = v3(c.x + 1.0f, c.y, c.z + 1.0f);
        q[3] = v3(c.x - 1.0f, c.y, c.z + 1.0f);
        spr_quad(t, q, COL_WHITE);
    }
    if (any) spr_end();
}

static void draw_light_cones(World *w, vec3 eye, float lim)
{
    static Model *cone;
    static int tried;
    int i, j;
#ifndef __vita__
    if (!tried && getenv("SCP_SPARKS")) g_spark_odds = (float)atof(getenv("SCP_SPARKS"));
#endif
    for (i = 0; i < w->nrooms; i++) {
        const WRoom *r = &w->rooms[i];
        const WTpl *t = &w->tpl[r->tmpl];
        if (t->state != TS_READY || r->hidden || box_dist_xz(r->wmin, r->wmax, eye) > lim || !uses_light_cones(w, i)) continue;
        if (!tried) { tried = 1; cone = model_get("lightcone"); }
        if (!cone) return;
        for (j = 0; j < (int)t->room.hdr.num_lights && j < 32; j++) {
            const RoomLight *L = &t->room.lights[j];
            vec3 p = world_room_point(w, i, L->pos[0], L->pos[1], L->pos[2]);
            ModelLight ml;
            mat4 xf;
            unsigned h = (unsigned)(i * 2654435761u) ^ (unsigned)(j * 40503u);
            int flick = (int)(h % 10u) + 1;
            float rnd, sc;
            if (!(r->light_vis & (1u << j)) || v3dist(p, eye) > lim || !gfx_sphere_visible(v3sub(p, v3(0, 0.4f, 0)), 0.8f)) continue;
            rnd = (flick < 5 || g_steady_lights) ? Rnd(0.38f, 0.42f) : (flick < 10 ? Rnd(0.35f, 0.45f) : Rnd(0.3f, 0.5f));
            sc = (0.005f + maxf((-0.4f + rnd) * 0.025f, 0.0f)) / 0.01f;
            model_light_flat(&ml, 1.0f);
            ml.tint[0] = clampf(L->color[0], 0, 1);
            ml.tint[1] = clampf(L->color[1], 0, 1);
            ml.tint[2] = clampf(L->color[2], 0, 1);
            ml.tint[3] = 0.15f;
            xf = m4_entity(p, 0, world_room_yaw(w, i), 0, sc, sc, sc);
            g_model_additive = 1;
            model_draw(cone, &xf, &ml);
            g_model_additive = 0;
            if (flick > 4 && G.fps_factor > 0.0f && Rnd(0.0f, g_spark_odds) < G.fps_factor) light_spark(w, i, j, p);
        }
    }
    draw_sparks();
}

static void draw_light_sprites(World *w, vec3 eye)
{
    static const Tex *small, *glow;
    static unsigned tick;
    int i, j, pass;
    const float lim = minf(g_cam.fog_far + 1.0f, 8.5f);
    if (w->lights_off) return;
    if (!small) { small = img_get("gfx/light1.png", TEXF_CLAMP); glow = img_get("gfx/lightsprite.png", TEXF_CLAMP); }
    g_steady_lights = G.pl.room >= 0 && !strcmp(world_room_name(w, G.pl.room), "173");
    tick++;
    draw_light_cones(w, eye, lim);
    spr_begin(1);
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) spr_depth(0);
        for (i = 0; i < w->nrooms; i++) {
            WRoom *r = &w->rooms[i];
            const WTpl *t = &w->tpl[r->tmpl];
            if (t->state != TS_READY || r->hidden || box_dist_xz(r->wmin, r->wmax, eye) > lim) continue;
            for (j = 0; j < (int)t->room.hdr.num_lights; j++) {
                const RoomLight *L = &t->room.lights[j];
                vec3 p = world_room_point(w, i, L->pos[0], L->pos[1], L->pos[2]);
                float d = v3dist(p, eye), a;
                unsigned bit = j < 32 ? 1u << j : 0u, h;
                int flick;
                if (d > lim || !gfx_sphere_visible(p, 0.5f)) continue;
                if (pass == 0) { spr_billboard(small, p, 0.26f, 0.0f, COL_WHITE); continue; }
                if (!bit) continue;
                if ((tick + (unsigned)(i * 7 + j)) % 8u == 0u) {

                    vec3 v = v3sub(p, eye);
                    vec3 q = d > 0.2f ? v3sub(p, v3scale(v, 0.15f / d)) : p;
                    if (world_visible(w, eye, q)) r->light_vis |= bit;
                    else r->light_vis &= ~bit;
                }
#ifndef __vita__
                if (getenv("SCP_DEBUG_LIGHTS") && tick % 30 == 0) {
                    float tt = -1;
                    world_pick(w, eye, p, &tt, NULL);
                    plat_log("light %d.%d at %.2f %.2f %.2f dist %.2f vis %d col %.2f %.2f %.2f (hit at %.3f of the way) eye %.2f %.2f %.2f", i, j, p.x, p.y, p.z, d, (r->light_vis & bit) != 0, L->color[0], L->color[1], L->color[2], tt, eye.x, eye.y, eye.z);
                }
#endif
                if (!(r->light_vis & bit)) continue;
                a = 1.0f - clampf((d + 0.5f) / 7.5f, 0.0f, 1.0f);
                if (a <= 0.0f) continue;
                h = (unsigned)(i * 2654435761u) ^ (unsigned)(j * 40503u);
                flick = (int)(h % 10u) + 1;
                {
                    float s = (flick < 5 || g_steady_lights) ? Rnd(0.38f, 0.42f) : (flick < 10 ? Rnd(0.35f, 0.45f) : Rnd(0.3f, 0.5f));
                    Col c = col4((int)(clampf(L->color[0], 0, 1) * 255.0f), (int)(clampf(L->color[1], 0, 1) * 255.0f),
                                 (int)(clampf(L->color[2], 0, 1) * 255.0f), (int)(a * 255.0f));
                    spr_billboard(glow, p, s * 2.0f, (float)(h % 360u), c);
                }
            }
        }
    }
    spr_end();
}

static int g_vis_rooms[256], g_nvis_rooms;

void world_draw_opaque(World *w, vec3 eye)
{
    int i;
    const float lim = g_cam.fog_far + 0.5f;
    g_nvis_rooms = 0;
    for (i = 0; i < w->nrooms; i++) {
        WRoom *r = &w->rooms[i];
        WTpl *t = &w->tpl[r->tmpl];
        if (t->state != TS_READY || r->hidden) continue;
        if (box_dist_xz(r->wmin, r->wmax, eye) > lim) continue;
        if (!gfx_box_visible(r->wmin, r->wmax)) continue;
        room_draw(&t->room, r->off, r->yaw, 0, lim);
        if (g_nvis_rooms < (int)(sizeof(g_vis_rooms) / sizeof(g_vis_rooms[0]))) g_vis_rooms[g_nvis_rooms++] = i;
    }
    world_draw_doors(w);
}

void world_draw_cutout(World *w)
{
    int k, n = 0, order[256];
    float d[256];
    const float lim = g_cam.fog_far + 0.5f;

    for (k = 0; k < g_nvis_rooms; k++) {
        WRoom *r = &w->rooms[g_vis_rooms[k]];
        WTpl *t = &w->tpl[r->tmpl];
        int j;
        if (t->state != TS_READY || !t->room.has_cutout) continue;
        for (j = n; j > 0 && d[j - 1] > r->dist; j--) { d[j] = d[j - 1]; order[j] = order[j - 1]; }
        d[j] = r->dist;
        order[j] = g_vis_rooms[k];
        n++;
    }
    for (k = 0; k < n; k++) {
        WRoom *r = &w->rooms[order[k]];
        room_draw(&w->tpl[r->tmpl].room, r->off, r->yaw, 2, lim);
    }
}

void world_draw_alpha(World *w, vec3 eye)
{
    int i;
    const float lim = g_cam.fog_far + 0.5f;
    for (i = 0; i < w->nrooms; i++) {
        WRoom *r = &w->rooms[i];
        WTpl *t = &w->tpl[r->tmpl];
        if (t->state != TS_READY || r->hidden || !t->room.has_alpha) continue;
        if (box_dist_xz(r->wmin, r->wmax, eye) > lim) continue;
        room_draw(&t->room, r->off, r->yaw, 1, lim);
    }
    draw_light_sprites(w, eye);
}

void world_draw(World *w, vec3 eye)
{
    world_draw_opaque(w, eye);
    world_draw_cutout(w);
    world_draw_alpha(w, eye);
}
