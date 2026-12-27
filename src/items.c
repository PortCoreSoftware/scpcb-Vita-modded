#include "items.h"
#include "d1499.h"
#include "achv.h"
#include "npcs.h"
#include "scp294.h"
#include "events.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"
#include "hud.h"

ItemTemplate g_itpl[160];
int g_nitpl;
Item g_items[MAX_ITEMS];
int g_nitems;
int g_inv[10];

static int g_inv_open, g_inv_sel, g_inv_move = -1;
static int g_other = -1, g_other_sel, g_other_move = -1;
static float g_nv_timer;
static vec3 g_nv_pos[MAX_NPCS];
static void use_item(int idx);
static int g_doc_shown = -1;
static int g_radio_on = -1, g_nav_on = -1;
static int g_radio_ch, g_radio_sound;

static int g_rch[7];
static float g_rs[9];
static int g_rs3, g_rs4;

static void radio_reset(void)
{
    int i;
    for (i = 0; i < 7; i++) { ch_stop(g_rch[i]); g_rch[i] = 0; }
    memset(g_rs, 0, sizeof(g_rs));
    g_rs3 = g_rs4 = 0;
    g_rs[0] = -1;
}

static void radio_silence(void)
{
    int i;
    for (i = 0; i < 7; i++) ch_stop(g_rch[i]);
    ch_stop(g_radio_sound);
}
static int g_use_item = -1;

static int is(const Item *it, const char *temp) { return !strcmp(g_itpl[it->tmpl].temp, temp); }
static int tis(int tmpl, const char *temp) { return !strcmp(g_itpl[tmpl].temp, temp); }

void items_init(void)
{
    char path[600], *buf, *line;
    size_t size;
    if (g_nitpl) return;
    buf = (char *)file_read_all(data_path(path, sizeof(path), "items.txt"), &size);
    if (!buf) { plat_log("items.txt missing"); return; }
    line = buf;
    while (line && *line && g_nitpl < 160) {
        char *nl = strchr(line, '\n'), f[8][80];
        ItemTemplate *t = &g_itpl[g_nitpl];
        int i;
        if (nl) *nl = 0;
        for (i = 0; i < 8; i++) field_get(line, '|', i, f[i], sizeof(f[i]));
        if (f[0][0]) {
            memset(t, 0, sizeof(*t));
            str_copy(t->name, f[0], sizeof(t->name));
            str_copy(t->temp, f[1], sizeof(t->temp));
            str_copy(t->model, f[2], sizeof(t->model));
            str_copy(t->inv, f[3], sizeof(t->inv));
            str_copy(t->doc, f[4], sizeof(t->doc));
            t->scale = (float)atof(f[5]);
            str_copy(t->tex, f[6], sizeof(t->tex));
            t->sound = atoi(f[7]);
            g_nitpl++;
        }
        line = nl ? nl + 1 : NULL;
    }
    free(buf);
    plat_log("items: %d templates", g_nitpl);
}

static void tmpl_assets(int k)
{
    ItemTemplate *t = &g_itpl[k];
    char rel[96];
    if (t->mdl || !t->model[0]) return;
    snprintf(rel, sizeof(rel), "items/%s", t->model);
    t->mdl = model_get(rel);
    if (t->tex[0]) t->override = tex_get(t->tex);
}

static const Tex *inv_image(int k);
static int box_count(const Item *b);
static void take_out(int idx);

static const Tex *item_image(const Item *it)
{
    static const Tex *clip2;
    if (tis(it->tmpl, "clipboard") && box_count(it) == 0) {
        if (!clip2) clip2 = img_get("gfx/inv/invclipboard2.png", TEXF_CLAMP | TEXF_NOMIP);
        return clip2;
    }
    return inv_image(it->tmpl);
}

static const Tex *inv_image(int k)
{
    ItemTemplate *t = &g_itpl[k];
    if (!t->invimg) {
        char rel[96];
        snprintf(rel, sizeof(rel), "gfx/inv/%s.png", t->inv);
        t->invimg = img_get(rel, TEXF_CLAMP | TEXF_NOMIP);
    }
    return t->invimg;
}

void items_preload(void)
{
    int i;
    for (i = 0; i < g_nitems; i++)
        if (g_items[i].alive) {
            tmpl_assets(g_items[i].tmpl);
            inv_image(g_items[i].tmpl);
        }
}

static unsigned char g_settled[sizeof(g_items) / sizeof(g_items[0])];

void items_reset(void)
{
    memset(g_settled, 0, sizeof(g_settled));
    int i;
    memset(g_items, 0, sizeof(g_items));
    g_nitems = 0;
    for (i = 0; i < 10; i++) g_inv[i] = -1;
    g_inv_open = 0;
    g_inv_sel = 0;
    g_inv_move = -1;
    g_other = g_other_move = -1;
    g_nv_timer = 0;
    g_doc_shown = -1;
    g_radio_on = g_nav_on = -1;
    G.selected_item = -1;
    g_use_item = -1;
    radio_reset();
}

int item_template(const char *name, const char *temp)
{
    int i;
    for (i = 0; i < g_nitpl; i++)
        if ((!name || !name[0] || str_ieq(g_itpl[i].name, name)) && (!temp || !temp[0] || !strcmp(g_itpl[i].temp, temp))) return i;
    return -1;
}

int item_create_tmpl(int tmpl, vec3 pos)
{
    int i;
    Item *it;
    if (tmpl < 0) return -1;
    for (i = 0; i < g_nitems; i++)
        if (!g_items[i].alive) break;
    if (i == g_nitems) {
        if (g_nitems >= MAX_ITEMS) return -1;
        g_nitems++;
    }
    it = &g_items[i];
    memset(it, 0, sizeof(*it));
    it->tmpl = tmpl;
    it->pos = pos;
    it->yaw = (float)Rand(0, 360);
    it->slot = -1;
    it->alive = 1;
    it->room = G.w ? world_room_at(G.w, pos) : -1;

    if (tis(tmpl, "nvgoggles") || tis(tmpl, "finenvgoggles") || tis(tmpl, "radio") || tis(tmpl, "fineradio") ||
        tis(tmpl, "18vradio") || tis(tmpl, "nav") || tis(tmpl, "bat") || tis(tmpl, "18vbat") || tis(tmpl, "killbat"))
        it->state = (float)Rand(100, 1000);
    if (tis(tmpl, "nav") && strstr(g_itpl[tmpl].name, "Ultimate")) it->state = 101;
    if (tis(tmpl, "supernv")) it->state = 1000;
    it->alpha = 1.0f;
    if (tis(tmpl, "clipboard") || tis(tmpl, "wallet")) it->slots = 10;
    return i;
}

const char *item_name(const Item *it)
{
    const char *c = !strcmp(g_itpl[it->tmpl].temp, "cup") ? scp294_cup_name(it) : NULL;
    return c ? c : g_itpl[it->tmpl].name;
}

int item_create(const char *name, const char *temp, vec3 pos)
{
    int k = item_template(name, temp);
    if (k < 0) { plat_log("item \"%s\" (%s) unknown", name ? name : "", temp ? temp : ""); return -1; }
    return item_create_tmpl(k, pos);
}

void items_place_rooms(void)
{
    char path[600], *buf;
    size_t size;
    int ri, n = 0;
    World *w = G.w;
    buf = (char *)file_read_all(data_path(path, sizeof(path), "roomitems.txt"), &size);
    if (!buf) return;
    for (ri = 0; ri < w->nrooms; ri++) {
        const char *l = table_find(buf, world_room_name(w, ri));
        while (l && *l && *l != '\n' && *l != '\r') {
            char item[256], name[96], temp[32];
            float x, y, z, st = -1;
            size_t len = strcspn(l, ";\n\r");
            int k;
            if (len >= sizeof(item)) len = sizeof(item) - 1;
            memcpy(item, l, len);
            item[len] = 0;
            l += len;
            if (*l == ';') l++;
            field_get(item, ',', 0, name, sizeof(name));
            field_get(item, ',', 1, temp, sizeof(temp));
            {
                char fx[32], fy[32], fz[32], fs[32];
                field_get(item, ',', 2, fx, sizeof(fx));
                field_get(item, ',', 3, fy, sizeof(fy));
                field_get(item, ',', 4, fz, sizeof(fz));
                x = (float)atof(fx);
                y = (float)atof(fy);
                z = (float)atof(fz);
                if (field_get(item, ',', 5, fs, sizeof(fs)) && fs[0]) st = (float)atof(fs);
            }
            k = item_create(name, temp, world_room_point(w, ri, x, y, z));
            if (k >= 0) {
                char fn[64], fc[16];
                if (st >= 0) g_items[k].state = st;

                if (!strcmp(temp, "cup") && field_get(item, ',', 6, fn, sizeof(fn)) && fn[0]) {
                    int c, sec = scp294_find(!strncmp(fn, "Cup of ", 7) ? fn + 7 : fn);
                    if (sec >= 0) g_items[k].state2 = (float)(sec + 1);
                    for (c = 0; c < 3; c++)
                        if (field_get(item, ',', 7 + c, fc, sizeof(fc))) g_items[k].rgb[c] = (unsigned char)clampi(atoi(fc), 0, 255);
                    if (field_get(item, ',', 10, fc, sizeof(fc)) && fc[0]) g_items[k].alpha = (float)atof(fc);
                }
                g_items[k].room = ri;
                n++;
            }
        }
    }
    free(buf);
    plat_log("items: %d placed in the facility", n);
}

int item_give(int idx)
{
    int s;
    for (s = 0; s < 10; s++)
        if (g_inv[s] < 0) break;
    if (s == 10) return 0;
    g_inv[s] = idx;
    g_items[idx].picked = 1;
    g_items[idx].slot = s;
    g_itpl[g_items[idx].tmpl].found = 1;
    return 1;
}

void item_remove(int idx)
{
    int s;
    if (idx < 0) return;
    for (s = 0; s < 10; s++)
        if (g_inv[s] == idx) g_inv[s] = -1;
    if (G.selected_item == idx) G.selected_item = -1;
    if (g_doc_shown == idx) g_doc_shown = -1;
    if (g_radio_on == idx) { g_radio_on = -1; radio_silence(); }
    if (g_nav_on == idx) g_nav_on = -1;
    if (g_other == idx) g_other = -1;
    take_out(idx);
    for (s = 0; s < 20; s++)
        if (g_items[idx].sub[s]) { g_items[g_items[idx].sub[s] - 1].in = 0; item_remove(g_items[idx].sub[s] - 1); g_items[idx].sub[s] = 0; }
    g_items[idx].alive = 0;
}

int inv_find(const char *temp)
{
    int s;
    for (s = 0; s < 10; s++)
        if (g_inv[s] >= 0 && is(&g_items[g_inv[s]], temp)) return s;
    return -1;
}

int inv_count(void)
{
    int s, n = 0;
    for (s = 0; s < 10; s++) n += g_inv[s] >= 0;
    return n;
}

int inv_has_name(const char *name)
{
    int s;
    for (s = 0; s < 10; s++)
        if (g_inv[s] >= 0 && str_ieq(g_itpl[g_items[g_inv[s]].tmpl].name, name)) return 1;
    return 0;
}

int inventory_open(void) { return g_inv_open || g_other >= 0; }

/* 1 while Circle has something else to do (put away an item, the radio, the navigator, a document) */
int items_circle_busy(void) { return G.selected_item >= 0 || g_radio_on >= 0 || g_nav_on >= 0 || g_doc_shown >= 0; }
int item_other_open(void) { return g_other >= 0; }
int items_nav_held(void) { return g_nav_on >= 0; }

static int is_box(int tmpl) { return tis(tmpl, "clipboard") || tis(tmpl, "wallet"); }

static int box_count(const Item *b)
{
    int k, n = 0;
    for (k = 0; k < b->slots && k < 20; k++) n += b->sub[k] != 0;
    return n;
}

void item_put_inside(int box, int idx)
{
    Item *b = &g_items[box], *it = &g_items[idx];
    int k;
    for (k = 0; k < b->slots && k < 20; k++)
        if (!b->sub[k]) {
            b->sub[k] = (short)(idx + 1);
            it->in = (short)(box + 1);
            it->picked = 1;
            it->slot = -1;
            g_itpl[it->tmpl].found = 1;
            return;
        }
}

static void take_out(int idx)
{
    Item *it = &g_items[idx];
    int k;
    if (!it->in) return;
    for (k = 0; k < 20; k++)
        if (g_items[it->in - 1].sub[k] == idx + 1) g_items[it->in - 1].sub[k] = 0;
    it->in = 0;
}

static int item_in_sight(vec3 eye, vec3 pos)
{
    vec3 to = v3sub(v3add(pos, v3(0, 0.05f, 0)), eye);
    float d = v3len(to);
    if (d <= 0.12f) return 1;
    return world_visible(G.w, eye, v3mad(eye, to, (d - 0.12f) / d));
}

void items_update(void)
{
    int i, best = -1;
    float bestd = 1.3f;
    vec3 eye, fwd;
    float pitch, yaw, roll;
    player_camera(&eye, &pitch, &yaw, &roll);
    fwd = m4_dir(m4_entity(v3(0, 0, 0), pitch, yaw, 0, 1, 1, 1), v3(0, 0, 1));
    for (i = 0; i < g_nitems; i++) {
        Item *it = &g_items[i];
        vec3 to;
        float d;
        if (!it->alive || it->picked) continue;
        it->dist = v3dist(it->pos, G.pl.pos);
        /* placed items left in the air are set down on what is under them, once the player is near (the
         * room's collision is loaded by then) */
        if (!g_settled[i] && it->drop_speed == 0.0f && !it->in && it->dist < 6.0f && G.w) {
            float t;
            vec3 a = v3add(it->pos, v3(0, 0.03f, 0)), b = v3add(it->pos, v3(0, -1.0f, 0));
            if (world_pick(G.w, a, b, &t, NULL)) {
                float floor_y = a.y + (b.y - a.y) * t + 0.005f;
                if (floor_y < it->pos.y - 0.04f) it->pos.y = floor_y;
                g_settled[i] = 1;
            }
        }
        if (it->drop_speed != 0.0f) {

            float t;
            vec3 a = it->pos, b = v3add(it->pos, v3(0, it->drop_speed * G.fps_factor - 0.01f, 0));
            if (G.w && world_pick(G.w, v3add(a, v3(0, 0.02f, 0)), b, &t, NULL)) {
                it->pos.y = a.y + 0.02f + (b.y - a.y - 0.02f) * t + 0.005f;
                it->drop_speed = 0;
            } else {
                it->pos = b;
                it->drop_speed = maxf(it->drop_speed - 0.0004f * G.fps_factor, -0.2f);
                if (it->pos.y < -60.0f) it->alive = 0;
            }
        }
        if (it->dist > 2.0f) continue;
        to = v3sub(v3add(it->pos, v3(0, 0.03f, 0)), eye);
        d = v3len(to);
        if (d < bestd && d > 0.01f && v3dot(v3scale(to, 1.0f / d), fwd) > 0.85f - 0.25f * (1.3f - d)) {
            if (item_in_sight(eye, it->pos)) { best = i; bestd = d; }
        }
    }
    G.closest_item = best;
#ifndef __vita__
    if (getenv("SCP_AIM_ITEM")) {

        int fr = 0;
        char tn[32] = "";
        if (sscanf(getenv("SCP_AIM_ITEM"), "%d,%31s", &fr, tn) == 2 && (int)G.frame == fr) {
            int k = -1;
            float kd = 1e9f;
            for (i = 0; i < g_nitems; i++)
                if (g_items[i].alive && !g_items[i].picked && !strcmp(g_itpl[g_items[i].tmpl].temp, tn) && v3dist(g_items[i].pos, eye) < kd) {
                    kd = v3dist(g_items[i].pos, eye);
                    k = i;
                }
            if (k >= 0) {
                vec3 to = v3sub(g_items[k].pos, eye);
                G.pl.yaw = atan2f(-to.x, to.z) / DEG2RAD;
                G.pl.pitch = atan2f(-to.y, sqrtf(to.x * to.x + to.z * to.z)) / DEG2RAD;
                plat_log("aim: item %d, yaw %.1f pitch %.1f", k, G.pl.yaw, G.pl.pitch);
            }
        }
    }
    if (getenv("SCP_DEBUG_PICK") && G.frame % 30 == 0) {

        for (i = 0; i < g_nitems; i++) {
            Item *it = &g_items[i];
            vec3 to;
            float d;
            if (!it->alive || it->picked || it->dist > 2.5f) continue;
            to = v3sub(v3add(it->pos, v3(0, 0.03f, 0)), eye);
            d = v3len(to);
            plat_log("pick: frame %u item %d %s at %.2f %.2f %.2f: %.2f from the eye, dot %.2f (needs %.2f), visible %d; best %d door %d hover %d; eye %.2f %.2f %.2f yaw %.1f pitch %.1f",
                     G.frame, i, g_itpl[it->tmpl].temp, it->pos.x, it->pos.y, it->pos.z, d, v3dot(v3scale(to, 1.0f / d), fwd),
                     0.85f - 0.25f * (1.3f - d), item_in_sight(eye, it->pos), best, G.closest_door,
                     G.screen_hover, eye.x, eye.y, eye.z, yaw, pitch);
        }
    }
#endif
    if (best >= 0 && !G.in_menu && G.pl.kill_timer >= 0 && G.closest_door < 0 && !G.screen_hover) {
        char buf[96];
        snprintf(buf, sizeof(buf), "X  pick up %s", item_name(&g_items[best]));
        hud_prompt(buf);
        hud_hand(2, g_items[best].pos);
        if (G.in.pressed & BTN_CROSS) {
            Item *it = &g_items[best];
            const char *t0 = g_itpl[it->tmpl].temp;
            int can = 1, s;
            if (!strcmp(t0, "1123")) { events_touch_1123(); can = 0; }
            else if (G.wearing_hazmat) { player_msg("You cannot pick up any items while wearing a hazmat suit.", 5); can = 0; }
            else if (!strcmp(t0, "veryfinevest")) { player_msg("The vest is too heavy to pick up.", 6); can = 0; }
            else if (!strncmp(t0, "hazmatsuit", 10) || !strcmp(t0, "vest") || !strcmp(t0, "finevest")) {

                int hz = !strncmp(t0, "hazmatsuit", 10);
                for (s = 0; s < 10 && can; s++) {
                    const char *u;
                    if (g_inv[s] < 0) continue;
                    u = g_itpl[g_items[g_inv[s]].tmpl].temp;
                    if (hz ? !strncmp(u, "hazmatsuit", 10) : (!strcmp(u, "vest") || !strcmp(u, "finevest"))) {
                        player_msg(hz ? "You are not able to wear two hazmat suits at the same time." : "You are not able to wear two vests at the same time.", 5);
                        can = 0;
                    } else if (hz ? (!strcmp(u, "vest") || !strcmp(u, "finevest")) : !strncmp(u, "hazmatsuit", 10)) {
                        player_msg("You are not able to wear a vest and a hazmat suit at the same time.", 5);
                        can = 0;
                    }
                }
            }
            if (!can) ;
            else if (!item_give(best)) player_msg("You cannot carry any more items.", 5);
            else {
                char rel[48];
                const char *t = g_itpl[it->tmpl].temp;
                snprintf(rel, sizeof(rel), "Interact/PickItem%d", clampi(g_itpl[it->tmpl].sound, 0, 3));
                snd_play(snd_get(rel), 1.0f, 0, 0);
                if (!strcmp(t, "killbat")) {

                    G.pl.light_flash = 1.0f;
                    snd_play(snd_get("Room/Intro/Light2"), 1.0f, 0, 0);
                    player_kill("Subject D-9341 found dead inside SCP-914's output booth next to what appears to be an ordinary nine-volt battery. The subject is covered in severe electrical burns, and assumed to be killed via an electrical shock caused by the battery. The battery has been stored for further study.");
                }
                if (!strncmp(t, "firstaid", 8) || !strcmp(t, "finefirstaid") || !strcmp(t, "veryfinefirstaid")) it->state = 0;
                if (!strncmp(t, "hazmatsuit", 10) || !strcmp(t, "vest") || !strcmp(t, "finevest")) use_item(best);
                if (!strcmp(t, "scp148")) achv_give(ACHV_148);
                else if (!strcmp(t, "scp513")) achv_give(ACHV_513);
                else if (!strcmp(t, "scp860")) achv_give(ACHV_860);
                else if (!strcmp(t, "key6")) achv_give(ACHV_OMNI);
                else if (!strcmp(g_itpl[it->tmpl].name, "S-NAV Navigator Ultimate")) achv_give(ACHV_SNAV);
            }
        }
    }
}

void items_draw(void)
{
    int i;
    const float lim2 = (g_cam.fog_far + 1.0f) * (g_cam.fog_far + 1.0f);
    for (i = 0; i < g_nitems; i++) {
        Item *it = &g_items[i];
        ItemTemplate *t;
        ModelLight l;
        mat4 xf;
        float s;
        vec3 d;
        if (!it->alive || it->picked) continue;
        d = v3sub(it->pos, g_cam.eye);
        if (v3dot(d, d) > lim2) continue;
        if (!gfx_sphere_visible(it->pos, 0.5f)) continue;
        t = &g_itpl[it->tmpl];
        tmpl_assets(it->tmpl);
        if (!t->mdl) continue;
        s = t->scale;
        xf = m4_entity(it->pos, 0, it->yaw, 0, s, s, s);
        world_model_light(G.w, it->pos, &l);
        model_draw_tex(t->mdl, &xf, &l, t->override);
        if (!strcmp(t->temp, "cup") && it->alpha != 0.0f) {

            static Model *liquid;
            if (!liquid) liquid = model_get("items/cupliquid");
            if (liquid) {
                if (it->alpha < 0) model_light_flat(&l, 1.0f);
                l.tint[0] = (float)it->rgb[0] / 255.0f;
                l.tint[1] = (float)it->rgb[1] / 255.0f;
                l.tint[2] = (float)it->rgb[2] / 255.0f;
                l.tint[3] = minf(fabsf(it->alpha), 1.0f);
                model_draw(liquid, &xf, &l);
            }
        }
    }
}

static void drop(int idx)
{
    Item *it = &g_items[idx];
    vec3 fwd = yaw_dir(G.pl.yaw);
    int s;
    if (G.wearing_hazmat) { player_msg("You cannot drop any items while wearing a hazmat suit.", 5); return; }
    for (s = 0; s < 10; s++)
        if (g_inv[s] == idx) g_inv[s] = -1;
    if (G.selected_item == idx) G.selected_item = -1;
    if (g_doc_shown == idx) g_doc_shown = -1;
    if (g_radio_on == idx) { g_radio_on = -1; radio_silence(); }
    if (g_nav_on == idx) g_nav_on = -1;
    it->picked = 0;
    it->slot = -1;
    {

        const char *t = g_itpl[it->tmpl].temp;
        int worn = 1;
        if (!strcmp(t, "gasmask") || !strcmp(t, "supergasmask") || !strcmp(t, "gasmask3")) G.wearing_gasmask = 0;
        else if (!strcmp(t, "vest") || !strcmp(t, "finevest")) G.wearing_vest = 0;
        else if (!strcmp(t, "nvgoggles") && G.wearing_nvg == 1) G.wearing_nvg = 0;
        else if (!strcmp(t, "supernv") && G.wearing_nvg == 2) G.wearing_nvg = 0;
        else if (!strcmp(t, "finenvgoggles") && G.wearing_nvg == 3) G.wearing_nvg = 0;
        else if (!strcmp(t, "scp714")) G.wearing_714 = 0;
        else if (!strcmp(t, "scp1499") || !strcmp(t, "super1499")) G.wearing_1499 = 0;
        else if (!strcmp(t, "scp427")) ;
        else worn = 0;
        if (worn) it->state2 = 0;
    }
    it->pos = v3add(G.pl.pos, v3(fwd.x * 0.2f, 0.25f, fwd.z * 0.2f));
    it->drop_speed = -0.001f;
    it->yaw = G.pl.yaw;
    if (g_itpl[it->tmpl].sound != 66) {          /* DropItem: the item's own PickSFX */
        char rel[32];
        snprintf(rel, sizeof(rel), "Interact/PickItem%d", clampi(g_itpl[it->tmpl].sound, 0, 3));
        snd_play(snd_get(rel), 0.8f, 0, 0);
    }
}

static int wear_toggle(int *flag, int value, const char *on, const char *off)
{
    if (*flag) { *flag = 0; player_msg(off, 5); return 0; }
    *flag = value;
    player_msg(on, 5);
    return 1;
}

static int can_use(int hazmat_ok, int mask_ok)
{
    if (!hazmat_ok && G.wearing_hazmat) { player_msg("You can't use that item while wearing a hazmat suit.", 5); return 0; }
    if (!mask_ok && (G.wearing_gasmask || G.wearing_1499)) { player_msg("You can't use that item while wearing a gas mask.", 5); return 0; }
    return 1;
}

static void nostalgia(int lo)
{
    char rel[40];
    snprintf(rel, sizeof(rel), "SCP/1162/NostalgiaCancer%d", Rand(lo, lo + 4));
    snd_play(snd_get(rel), 1.0f, 0, 0);
}

static void use_item(int idx)
{
    Item *it = &g_items[idx];
    const char *t = g_itpl[it->tmpl].temp;
    Player *p = &G.pl;
    if (!strcmp(t, "paper") || !strcmp(t, "oldpaper") || !strcmp(t, "ticket") || !strcmp(t, "badge")) {
        if (g_itpl[it->tmpl].doc[0]) { g_doc_shown = idx; g_inv_open = 0; }
        if (it->state == 0) {

            if (!strcmp(t, "ticket")) { player_msg("\"Hey, I remember this movie!\"", 10); nostalgia(1); it->state = 1; }
            else if (!strcmp(t, "badge")) {
                nostalgia(6);
                if (!strcmp(g_itpl[it->tmpl].name, "Old Badge")) player_msg("\"Huh? This guy looks just like me!\"", 10);
                it->state = 1;
            } else if (!strcmp(g_itpl[it->tmpl].name, "Disciplinary Hearing DH-S-4137-17092")) {
                p->blur_timer = 1000;
                player_msg("\"Why does this seem so familiar?\"", 10);
                nostalgia(6);
                it->state = 1;
            }
        }
        return;
    }
    if (!strncmp(t, "key", 3) || !strcmp(t, "misc") || !strcmp(t, "hand") || !strcmp(t, "hand2") || !strcmp(t, "scp860") ||
        !strcmp(t, "coin") || !strcmp(t, "25ct") || !strcmp(t, "scp148") || !strcmp(t, "scp148ingot")) {
        G.selected_item = idx;
        g_inv_open = 0;
        if (!strcmp(t, "key")) {
            if (it->state == 0) { nostalgia(6); player_msg("\"Isn't this the key to that old shack? The one where I... No, it can't be.\"", 10); }
            it->state = 1;
            G.selected_item = -1;
        }
        if (!strcmp(t, "coin")) {
            if (it->state == 0) nostalgia(1);
            it->state = 1;
        }
        return;
    }
    if (!strcmp(t, "gasmask") || !strcmp(t, "supergasmask") || !strcmp(t, "gasmask3")) {
        if (G.wearing_1499) { player_msg("You need to take off SCP-1499 in order to put on the gas mask.", 5); return; }
        if (G.wearing_hazmat) { player_msg("You need to take off the hazmat suit in order to put on the gas mask.", 5); return; }
        wear_toggle(&G.wearing_gasmask, !strcmp(t, "gasmask") ? 1 : (!strcmp(t, "supergasmask") ? 2 : 3),
                    !strcmp(t, "gasmask") ? "You put on the gas mask." : "You put on the gas mask and you can breathe easier.",
                    "You removed the gas mask.");
        it->state2 = G.wearing_gasmask ? 1.0f : 0.0f;
        return;
    }
    if (!strcmp(t, "nvgoggles") || !strcmp(t, "supernv") || !strcmp(t, "finenvgoggles")) {
        if (G.wearing_1499) { player_msg("You need to take off SCP-1499 in order to put on the goggles.", 5); return; }
        if (G.wearing_hazmat) { player_msg("You need to take off the hazmat suit in order to put on the goggles.", 5); return; }
        if (G.wearing_nvg) { G.wearing_nvg = 0; player_msg("You removed the goggles.", 5); it->state2 = 0; }
        else {

            G.wearing_nvg = !strcmp(t, "nvgoggles") ? 1 : (!strcmp(t, "supernv") ? 2 : 3);
            it->state2 = 1;
            player_msg("You put on the goggles.", 5);
        }
        return;
    }
    if (!strcmp(t, "vest") || !strcmp(t, "finevest") || !strncmp(t, "hazmatsuit", 10)) {

        if (!strncmp(t, "hazmatsuit", 10) && G.wearing_vest) { player_msg("You are not able to wear a vest and a hazmat suit at the same time.", 5); return; }
        if (strncmp(t, "hazmatsuit", 10) && G.wearing_hazmat) { player_msg("You are not able to wear a vest and a hazmat suit at the same time.", 5); return; }
        g_use_item = idx;
        g_inv_open = 0;
        return;
    }
    if (!strcmp(t, "scp714")) {
        if (G.wearing_714) { G.wearing_714 = 0; it->state2 = 0; player_msg("You removed the ring.", 5); }
        else { G.wearing_714 = 1; it->state2 = 1; player_msg("You put on the ring.", 5); achv_give(ACHV_714); }
        return;
    }
    if (!strcmp(t, "scp1499") || !strcmp(t, "super1499")) {
        char rel[32];
        if (G.wearing_hazmat) { player_msg("You are not able to wear SCP-1499 and a hazmat suit at the same time.", 5); return; }
        snprintf(rel, sizeof(rel), "Interact/PickItem%d", clampi(g_itpl[it->tmpl].sound, 0, 3));
        snd_play(snd_get(rel), 1.0f, 0, 0);
        if (G.wearing_1499) { G.wearing_1499 = 0; it->state2 = 0; }
        else {
            int k;
            G.wearing_1499 = !strcmp(t, "scp1499") ? 1 : 2;
            it->state2 = 1;

            G.wearing_gasmask = 0;
            G.wearing_nvg = 0;
            for (k = 0; k < g_nitems; k++) {
                const char *u = g_itpl[g_items[k].tmpl].temp;
                if (g_items[k].alive && (strstr(u, "gasmask") || strstr(u, "nvgoggles") || !strcmp(u, "supernv"))) g_items[k].state2 = 0;
            }
            g_inv_open = 0;
            achv_give(ACHV_1499);
            d1499_enter();
        }
        return;
    }
    if (!strcmp(t, "scp427")) {
        if (it->state2 > 0) { it->state2 = 0; player_msg("You closed the locket.", 5); }
        else { it->state2 = 1; player_msg("You opened the locket.", 5); achv_give(ACHV_427); }
        return;
    }
    if (!strcmp(t, "firstaid") || !strcmp(t, "finefirstaid") || !strcmp(t, "firstaid2")) {
        if (p->injuries <= 0 && p->bloodloss <= 0) { player_msg("You do not need to use a first aid kit right now.", 5); return; }
        if (!can_use(0, 1)) return;

        g_use_item = idx;
        it->state = 0;
        g_inv_open = 0;
        return;
    }
    if (!strcmp(t, "veryfinefirstaid")) {

        if (!can_use(0, 0)) return;
        switch (Rand(1, 5)) {
        case 1: p->injuries = 3.5f; player_msg("You started bleeding heavily.", 7); break;
        case 2: p->injuries = 0; p->bloodloss = 0; player_msg("Your wounds are healing up rapidly.", 7); break;
        case 3:
            p->injuries = maxf(0.0f, p->injuries - Rnd(0.5f, 3.5f));
            p->bloodloss = maxf(0.0f, p->bloodloss - Rnd(10, 100));
            player_msg("You feel much better.", 7);
            break;
        case 4: p->blur_timer = 10000; p->bloodloss = 0; player_msg("You feel nauseated.", 7); break;
        default: {
            const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
            p->blink_timer = -10;
            if (!strcmp(rn, "dimension1499") || !strcmp(rn, "gatea") || (!strcmp(rn, "exit1") && p->pos.y > 1040.0f * RS) || G.w->map->pd_room < 0) {
                p->injuries = 2.5f;
                player_msg("You started bleeding heavily.", 7);
            } else {
                g_inv_open = 0;
                item_remove(idx);
                pocket_enter_bottle();
                player_msg("For some inexplicable reason, you find yourself inside the pocket dimension.", 8);
                return;
            }
        }
        }
        item_remove(idx);
        return;
    }
    if (!strcmp(t, "eyedrops") || !strcmp(t, "fineeyedrops") || !strcmp(t, "supereyedrops")) {
        if (!can_use(0, 0)) return;
        if (!G.wearing_714) {
            if (!strcmp(t, "eyedrops")) { p->blink_effect = 0.6f; p->blink_effect_timer = (float)Rand(20, 30); p->blur_timer = 200; }
            else if (!strcmp(t, "fineeyedrops")) { p->blink_effect = 0.4f; p->blink_effect_timer = (float)Rand(30, 40); p->bloodloss = maxf(p->bloodloss - 1.0f, 0); p->blur_timer = 200; }
            else { p->blink_effect = 0.0f; p->blink_effect_timer = 60.0f; p->eye_stuck = 10000; }
        }
        if (!strcmp(t, "supereyedrops")) p->blur_timer = 1000;
        item_remove(idx);
        return;
    }
    if (!strcmp(t, "scp500") || !strcmp(t, "pill")) {
        if (!can_use(0, 0)) return;
        if (!strcmp(t, "scp500")) {
            player_msg(p->infect > 0 ? "You swallowed the pill. Your nausea is fading." : "You swallowed the pill.", 7);
            player_cure();
            achv_give(ACHV_500);
        } else
            player_msg("You swallowed the pill.", 7);
        item_remove(idx);
        return;
    }
    if (!strcmp(t, "scp500death")) {
        if (!can_use(0, 0)) return;
        player_msg("You swallowed the pill.", 7);
        if (G.i427_timer < 70.0f * 360.0f) G.i427_timer = 70.0f * 360.0f;
        item_remove(idx);
        return;
    }
    if (!strcmp(t, "syringe") || !strcmp(t, "finesyringe") || !strcmp(t, "veryfinesyringe")) {
        if (!can_use(0, 1)) return;
        if (!strcmp(t, "syringe")) {
            p->heal_timer = 30;
            p->stamina_effect = 0.5f;
            p->stamina_effect_timer = 20;
            player_msg("You injected yourself with the syringe and feel a slight adrenaline rush.", 5);
        } else if (!strcmp(t, "finesyringe")) {
            p->heal_timer = Rnd(20, 40);
            p->stamina_effect = Rnd(0.5f, 0.8f);
            p->stamina_effect_timer = Rnd(20, 30);
            player_msg("You injected yourself with the syringe and feel an adrenaline rush.", 5);
        } else {
            switch (Rand(1, 3)) {
            case 1:
                p->heal_timer = Rnd(40, 60);
                p->stamina_effect = 0.1f;
                p->stamina_effect_timer = 30;
                player_msg("You injected yourself with the syringe and feel a huge adrenaline rush.", 8);
                break;
            case 2:
                p->superman = 1;
                player_msg("You injected yourself with the syringe and feel a humongous adrenaline rush.", 8);
                break;
            default:
                p->vomit_timer = 30;
                player_msg("You injected yourself with the syringe and feel a pain in your stomach.", 8);
            }
        }
        item_remove(idx);
        return;
    }
    if (!strcmp(t, "420")) {
        if (!can_use(0, 0)) return;
        if (G.wearing_714) player_msg("\"DUDE WTF THIS SHIT DOESN'T EVEN WORK\"", 5);
        else {
            player_msg("\"MAN DATS SUM GOOD ASS SHIT\"", 5);
            achv_give(ACHV_420);
            p->injuries = maxf(p->injuries - 0.5f, 0);
            p->blur_timer = 500;
            music_play("420J", 0.8f);
        }
        item_remove(idx);
        return;
    }
    if (!strcmp(t, "420s")) {
        if (!can_use(0, 0)) return;
        if (G.wearing_714) player_msg("\"DUDE WTF THIS SHIT DOESN'T EVEN WORK\"", 6);
        else {
            player_msg("\"UH WHERE... WHAT WAS I DOING AGAIN... MAN I NEED TO TAKE A NAP...\"", 5);
            G.pl.kill_timer = 0;
            p->death_msg[0] = 0;
            str_copy(p->death_msg, "Subject D-9341 found in a comatose state in [DATA REDACTED]. The subject was holding what appears to be a cigarette while smiling widely. Chemical analysis of the cigarette has been inconclusive, although it seems to contain a high concentration of an unidentified chemical whose molecular structure is remarkably similar to that of tetrahydrocannabinol.", sizeof(p->death_msg));
            p->blink_timer = -10;
            player_kill(NULL);
        }
        item_remove(idx);
        return;
    }
    if (!strcmp(t, "cigarette")) {

        static const char *const m[6] = { "\"I don't have anything to light it with. Umm, what about that... Nevermind.\"", "You are unable to get lit.",
                                           "\"I quit that a long time ago.\"", "\"Even if I wanted one, I have nothing to light it with.\"",
                                           "\"Could really go for one now... Wish I had a lighter.\"", "\"Don't plan on starting, even at a time like this.\"" };
        int r;
        if (!can_use(0, 0)) return;
        if (it->state != 0) { player_msg("You are unable to get lit.", 5); return; }
        r = Rand(0, 5);
        player_msg(m[r], 5);
        it->state = 1;
        if (r == 2 || r == 5) item_remove(idx);
        return;
    }
    if (!strcmp(t, "radio") || !strcmp(t, "fineradio") || !strcmp(t, "veryfineradio") || !strcmp(t, "18vradio")) {
        g_radio_on = g_radio_on == idx ? -1 : idx;
        if (g_radio_on >= 0) player_msg("Press Left and Right on the D-pad to cycle between various channels.", 5);
        else { radio_silence(); g_radio_sound = 0; }
        g_inv_open = 0;
        return;
    }
    if (!strcmp(t, "nav")) {
        g_nav_on = g_nav_on == idx ? -1 : idx;
        g_inv_open = 0;
        return;
    }
    if (!strcmp(t, "bat") || !strcmp(t, "18vbat") || !strcmp(t, "killbat")) {
        player_msg("Move the battery onto a device (" BI_TRIANGLE " in the inventory) to put it in.", 5);
        return;
    }
    if (!strcmp(t, "scp513")) {
        int k, have = 0;
        snd_play(snd_get("SCP/513/Bell1"), 1.0f, 0, 0);
        G.pl.sound_volume = maxf(G.pl.sound_volume, 6.0f);

        for (k = 0; k < g_nnpcs; k++)
            if (g_npcs[k].alive && g_npcs[k].type == NPC_5131) have = 1;
        if (!have) {
            k = npc_create(NPC_5131, v3(0, -100, 0), 0);
            if (k >= 0) { g_npcs[k].idle = 1; g_npcs[k].hidden = 1; g_npcs[k].path[0] = -1; }
        }
        return;
    }
    if (!strcmp(t, "scp1025")) {

        it->state = (float)Rand(0, 5);
        achv_give(ACHV_1025);
        if (!G.wearing_714) G.scp1025[(int)it->state] = maxf(1.0f, G.scp1025[(int)it->state]);
        g_doc_shown = idx;
        g_inv_open = 0;
        return;
    }
    if (!strcmp(t, "cup")) {
        if (!can_use(0, 0)) return;
        scp294_drink(idx);
        return;
    }
    if (it->slots > 0) {

        g_other = idx;
        g_other_sel = 0;
        g_other_move = -1;
        g_inv_open = 0;
        return;
    }
    player_msg("Nothing happens.", 3);
}

static void combine(int from, int onto)
{
    Item *a = &g_items[from], *b = &g_items[onto];
    const char *ta = g_itpl[a->tmpl].temp, *tb = g_itpl[b->tmpl].temp;
    int bat = !strcmp(ta, "bat") || !strcmp(ta, "18vbat") || !strcmp(ta, "killbat");
    if (is_box(b->tmpl)) {

        static const char *const ok[] = { "paper", "key1", "key2", "key3", "key4", "key5", "key6", "misc", "oldpaper", "badge",
                                          "ticket", "25ct", "coin", "key", "scp860", NULL };
        const char *na = g_itpl[a->tmpl].name;
        int k, fits = 0, clip = !strcmp(tb, "clipboard"), card = !strcmp(na, "Playing Card") || !strcmp(na, "Mastercard");
        char msg[128];
        for (k = 0; ok[k]; k++) fits |= !strcmp(ta, ok[k]);
        if (fits && clip) fits = card || (strcmp(ta, "misc") && strcmp(ta, "25ct") && strcmp(ta, "coin") && strcmp(ta, "key") && strcmp(ta, "scp860"));
        else if (fits) fits = card || (strcmp(ta, "misc") && strcmp(ta, "paper") && strcmp(ta, "oldpaper"));
        if (!fits) { player_msg("You cannot combine these two items.", 5); return; }
        if (box_count(b) >= b->slots) {
            player_msg(clip ? "The paperclip is not strong enough to hold any more items." : "The wallet is full.", 5);
            return;
        }
        for (k = 0; k < 10; k++)
            if (g_inv[k] == from) g_inv[k] = -1;
        if (G.selected_item == from) G.selected_item = -1;
        item_put_inside(onto, from);
        {
            char rel[32];
            snprintf(rel, sizeof(rel), "Interact/PickItem%d", clampi(g_itpl[a->tmpl].sound, 0, 3));
            snd_play(snd_get(rel), 1.0f, 0, 0);
        }
        if (!clip) snprintf(msg, sizeof(msg), "You put %s into the wallet.", na);
        else if (!strcmp(ta, "paper") || !strcmp(ta, "oldpaper")) snprintf(msg, sizeof(msg), "This document was added to the clipboard.");
        else if (!strcmp(ta, "badge")) snprintf(msg, sizeof(msg), "%s was added to the clipboard.", na);
        else snprintf(msg, sizeof(msg), "The %s was added to the clipboard.", na);
        player_msg(msg, 5);
        return;
    }
    if (bat) {
        if (!strcmp(tb, "nvgoggles") || !strcmp(tb, "finenvgoggles")) {
            b->state = Rnd(1000, 1000);
            player_msg("You replaced the goggles' battery.", 5);
        } else if (!strcmp(tb, "supernv")) {
            player_msg("There seems to be no place for batteries in these night vision goggles.", 5);
            return;
        } else if (!strncmp(tb, "radio", 5) || !strcmp(tb, "fineradio") || !strcmp(tb, "18vradio")) {
            if (!strcmp(tb, "18vradio") != !strcmp(ta, "18vbat")) { player_msg("The battery does not fit inside this radio.", 5); return; }
            b->state = 100;
            player_msg("You replaced the radio's battery.", 5);
        } else if (!strcmp(tb, "veryfineradio")) {
            player_msg("There seems to be no place for batteries in this radio.", 5);
            return;
        } else if (!strcmp(tb, "nav")) {
            if (b->state > 100) { player_msg("There seems to be no place for batteries in this navigator.", 5); return; }
            b->state = 100;
            player_msg("You replaced the navigator's battery.", 5);
        } else {
            player_msg("You cannot combine these two items.", 5);
            return;
        }
        if (!strcmp(ta, "killbat")) {
            player_kill("Subject D-9341 found dead inside SCP-914's output booth next to what appears to be an ordinary nine-volt battery. The subject is covered in severe electrical burns, and assumed to be killed via an electrical shock caused by the battery. The battery has been stored for further study.");
        }
        item_remove(from);
        return;
    }
    player_msg("You cannot combine these two items.", 5);
}

static void other_slot_xy(int s, int n, float *x, float *y)
{
    int rows = (n + 4) / 5;
    *x = 288.0f + (float)(s % 5) * 80.0f;
    *y = 272.0f - ((float)rows * 90.0f - 26.0f) * 0.5f + (float)(s / 5) * 90.0f;
}

static void other_update(void)
{
    const Input *in = &G.in;
    Item *b = &g_items[g_other];
    int n = b->slots, idx;
    G.in_menu = 1;
    if (!b->alive || !b->picked || b->in || n <= 0) { g_other = -1; G.in_menu = 0; return; }
    if (in->pressed & BTN_LEFT) g_other_sel = (g_other_sel + n - 1) % n;
    if (in->pressed & BTN_RIGHT) g_other_sel = (g_other_sel + 1) % n;
    if (in->pressed & BTN_UP) g_other_sel = (g_other_sel + n - 5) % n;
    if (in->pressed & BTN_DOWN) g_other_sel = (g_other_sel + 5) % n;
    {
        static float rep;
        if (fabsf(in->lx) > 0.6f || fabsf(in->ly) > 0.6f) {
            rep -= G.dt;
            if (rep <= 0) {
                if (fabsf(in->lx) > fabsf(in->ly)) g_other_sel = (g_other_sel + (in->lx > 0 ? 1 : n - 1)) % n;
                else g_other_sel = (g_other_sel + (in->ly > 0 ? 5 : n - 5)) % n;
                rep = 0.22f;
            }
        } else
            rep = 0;
    }
    if (in->touch_down) {
        int s;
        for (s = 0; s < n; s++) {
            float x, y;
            other_slot_xy(s, n, &x, &y);
            if (in->tx[0] >= x && in->tx[0] < x + 64 && in->ty[0] >= y && in->ty[0] < y + 64) g_other_sel = s;
        }
    }
    idx = b->sub[g_other_sel] - 1;
    if ((in->pressed & (BTN_CROSS | BTN_TRIANGLE)) && g_other_move >= 0) {

        if (g_other_move != g_other_sel) {
            if (idx < 0) { b->sub[g_other_sel] = b->sub[g_other_move]; b->sub[g_other_move] = 0; }
            else player_msg("You cannot combine these two items.", 5);
        }
        g_other_move = -1;
    } else if ((in->pressed & BTN_TRIANGLE) && idx >= 0)
        g_other_move = g_other_sel;
    else if ((in->pressed & BTN_CROSS) && idx >= 0) {
        char rel[32];
        snprintf(rel, sizeof(rel), "Interact/PickItem%d", clampi(g_itpl[g_items[idx].tmpl].sound, 0, 3));
        snd_play(snd_get(rel), 1.0f, 0, 0);
        g_other = -1;
        G.in.pressed &= ~(unsigned)(BTN_CROSS | BTN_TRIANGLE);
        use_item(idx);
    } else if ((in->pressed & BTN_SQUARE) && idx >= 0) {
        take_out(idx);
        drop(idx);
        g_other = -1;
        G.in.pressed &= ~(unsigned)BTN_SQUARE;
    } else if (in->pressed & BTN_CIRCLE) {
        if (g_other_move >= 0) g_other_move = -1;
        else g_other = -1;
    }
}

static void other_draw(void)
{
    const Item *b = &g_items[g_other];
    int s, n = b->slots, idx;
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 110));
    for (s = 0; s < n; s++) {
        float x, y;
        other_slot_xy(s, n, &x, &y);
        ui_rect(x, y, 64, 64, col4(0, 0, 0, 200));
        ui_frame(x, y, 64, 64, s == g_other_sel ? 3.0f : 1.0f, s == g_other_move ? col4(255, 200, 0, 255) : (s == g_other_sel ? col4(255, 0, 0, 255) : COL_WHITE));
        if (b->sub[s]) ui_image(inv_image(g_items[b->sub[s] - 1].tmpl), x + 2, y + 2, 60, 60, COL_WHITE);
    }
    text_draw(FONT_MED, 480, 40, item_name(b), col4(200, 200, 200, 255), 1);
    idx = b->sub[g_other_sel] - 1;
    if (idx >= 0) {
        float x, y;
        other_slot_xy(g_other_sel, n, &x, &y);
        text_draw(FONT_SMALL, x + 32.0f, y + 70.0f, item_name(&g_items[idx]), COL_WHITE, 1);
    }
    text_draw(FONT_SMALL, 480, 500, g_other_move >= 0 ? BI_CROSS " / " BI_TRIANGLE " place   " BI_CIRCLE " cancel" : BI_CROSS " use / read   " BI_TRIANGLE " move   " BI_SQUARE " drop   " BI_CIRCLE " close",
              col4(200, 200, 200, 255), 1);
}

static void use_from_inventory(int idx)
{
    const char *t = g_itpl[g_items[idx].tmpl].temp;
    int snd = g_itpl[g_items[idx].tmpl].sound;
    if (G.wearing_hazmat && strncmp(t, "hazmatsuit", 10)) {
        player_msg("You cannot use any items while wearing a hazmat suit.", 5);
        return;
    }
    /* Main.bb: using an item always closes the inventory; the press must not also act on the world */
    g_inv_open = 0;
    g_inv_move = -1;
    G.in.pressed &= ~(unsigned)(BTN_CROSS | BTN_TRIANGLE | BTN_SQUARE);
    if (snd != 66 && strcmp(t, "scp1499") && strcmp(t, "super1499") && !(G.wearing_hazmat && strncmp(t, "hazmatsuit", 10))) {
        char rel[32];
        snprintf(rel, sizeof(rel), "Interact/PickItem%d", clampi(snd, 0, 3));
        snd_play(snd_get(rel), 1.0f, 0, 0);
    }
    use_item(idx);
}

/* dropping from the inventory: worn clothing is taken off by using it first; dropping closes the inventory */
static void inv_drop(int idx)
{
    const char *t = g_itpl[g_items[idx].tmpl].temp;
    if (g_items[idx].state2 > 0 && (strstr(t, "vest") || strstr(t, "hazmat") || strstr(t, "1499"))) {
        player_msg("Press " BI_CROSS " on this item to take it off.", 5);
        return;
    }
    drop(idx);
    g_inv_open = 0;
    g_inv_move = -1;
}

static int g_drag = -1, g_drag_moved, g_tap_slot = -1;
static float g_drag_x0, g_drag_y0, g_drag_x, g_drag_y;
static double g_tap_time;

static int slot_at(float tx, float ty)
{
    int s;
    for (s = 0; s < 10; s++) {
        float x = 235.0f + (float)(s % 5) * 105.0f, y = 202.0f + (float)(s / 5) * 140.0f;
        if (tx >= x && tx < x + 70 && ty >= y && ty < y + 70) return s;
    }
    return -1;
}

static void inventory_touch(void)
{
    const Input *in = &G.in;
    if (in->pressed) g_drag = -1;
    if (in->touch_down) {
        int s = slot_at(in->tx[0], in->ty[0]);
        if (s >= 0) {
            g_inv_sel = s;
            g_inv_move = -1;
            if (g_inv[s] >= 0) {
                g_drag = s;
                g_drag_moved = 0;
                g_drag_x0 = g_drag_x = in->tx[0];
                g_drag_y0 = g_drag_y = in->ty[0];
            }
        } else if (in->tx[0] < 200 || in->tx[0] > 760 || in->ty[0] < 160 || in->ty[0] > 450) {
            g_inv_open = 0;
            g_inv_move = -1;
        }
        return;
    }
    if (g_drag < 0) return;
    if (in->ntouch > 0) {
        int s;
        g_drag_x = in->tx[0];
        g_drag_y = in->ty[0];
        if (fabsf(g_drag_x - g_drag_x0) > 14.0f || fabsf(g_drag_y - g_drag_y0) > 14.0f) g_drag_moved = 1;
        s = slot_at(g_drag_x, g_drag_y);
        if (s >= 0) g_inv_sel = s;
        return;
    }
    {

        int a = g_drag, b = slot_at(g_drag_x, g_drag_y), idx = g_inv[a];
        g_drag = -1;
        if (idx < 0) return;
        if (!g_drag_moved) {

            if (g_tap_slot == a && G.time - g_tap_time < 0.45) { g_tap_slot = -1; use_from_inventory(idx); }
            else { g_tap_slot = a; g_tap_time = G.time; }
            return;
        }
        g_tap_slot = -1;
        if (b >= 0) {
            if (b == a) return;
            if (g_inv[b] >= 0) combine(idx, g_inv[b]);
            else { g_inv[b] = idx; g_inv[a] = -1; }
        } else if (g_drag_x < 200 || g_drag_x > 760 || g_drag_y < 160 || g_drag_y > 450) {
            inv_drop(idx);
        }
    }
}

void inventory_update(void)
{
    const Input *in = &G.in;
    Player *p = &G.pl;

    if (g_use_item >= 0) {
        Item *it = &g_items[g_use_item];
        const char *t = g_itpl[it->tmpl].temp;
        int vest = !strcmp(t, "vest") || !strcmp(t, "finevest"), hazmat = !strncmp(t, "hazmatsuit", 10);
        if (!it->alive || !it->picked) { g_use_item = -1; return; }
        p->curr_speed = curve_value(0, p->curr_speed, 5.0f);
        if (in->pressed & BTN_CIRCLE) { g_use_item = -1; return; }
        if (vest || hazmat) {

            it->state = minf(it->state + G.fps_factor / (hazmat ? 4.0f : (!strcmp(t, "finevest") ? 2.5f : 2.0f)), 100.0f);
            if (it->state >= 100.0f) {
                char rel[32];
                it->state = 0;
                g_use_item = -1;
                if (vest && G.wearing_vest) { player_msg("You removed the vest.", 5); G.wearing_vest = 0; drop(it - g_items); return; }
                if (hazmat && G.wearing_hazmat) { player_msg("You removed the hazmat suit.", 5); G.wearing_hazmat = 0; drop(it - g_items); return; }
                snprintf(rel, sizeof(rel), "Interact/PickItem%d", clampi(g_itpl[it->tmpl].sound, 0, 3));
                snd_play(snd_get(rel), 1.0f, 0, 0);
                it->state2 = 1;
                if (vest) {
                    G.wearing_vest = !strcmp(t, "vest") ? 1 : 2;
                    player_msg(G.wearing_vest == 1 ? "You put on the vest and feel slightly encumbered." : "You put on the vest and feel heavily encumbered.", 5);
                } else {
                    int k;
                    G.wearing_hazmat = t[10] == '2' ? 2 : (t[10] == '3' ? 3 : 1);
                    G.wearing_gasmask = 0;
                    G.wearing_nvg = 0;
                    for (k = 0; k < g_nitems; k++) {
                        const char *u = g_itpl[g_items[k].tmpl].temp;
                        if (g_items[k].alive && (strstr(u, "gasmask") || strstr(u, "nvgoggles") || !strcmp(u, "supernv"))) g_items[k].state2 = 0;
                    }
                    player_msg("You put on the hazmat suit.", 5);
                }
            }
            return;
        }
        p->crouch = 1;
        it->state = minf(it->state + G.fps_factor / 5.0f, 100.0f);
        if (it->state >= 100.0f) {
            if (!strcmp(t, "finefirstaid")) {
                p->bloodloss = 0;
                p->injuries = maxf(0, p->injuries - 2.0f);
                player_msg(p->injuries == 0 ? "You bandaged the wounds and took a painkiller. You feel fine." :
                           (p->injuries > 1.0f ? "You bandaged the wounds and took a painkiller, but you were not able to stop the bleeding." :
                                                 "You bandaged the wounds and took a painkiller, but you still feel sore."), 5);
            } else {
                p->bloodloss = maxf(0, p->bloodloss - (float)Rand(10, 20));
                if (p->injuries >= 2.5f) {
                    player_msg("The wounds were way too severe to staunch the bleeding completely.", 5);
                    p->injuries = maxf(2.5f, p->injuries - Rnd(0.3f, 0.7f));
                } else if (p->injuries > 1.0f) {
                    p->injuries = maxf(0.5f, p->injuries - Rnd(0.5f, 1.0f));
                    player_msg(p->injuries > 1.0f ? "You bandaged the wounds but were unable to staunch the bleeding completely." : "You managed to stop the bleeding.", 5);
                } else {
                    player_msg(p->injuries > 0.5f ? "You took a painkiller, easing the pain slightly." : "You took a painkiller, but it still hurts to walk.", 5);
                    p->injuries = 0.5f;
                }
                if (!strcmp(t, "firstaid2")) {

                    switch (Rand(1, 6)) {
                    case 1: p->superman = 1; player_msg("You have becomed overwhelmedwithadrenalineholyshitWOOOOOO~!", 5); break;
                    case 2: G.set.invert_y = !G.set.invert_y; player_msg("You suddenly find it very difficult to turn your head.", 5); break;
                    case 3: p->blur_timer = 5000; player_msg("You feel nauseated.", 5); break;
                    case 4: p->blink_effect = 0.6f; p->blink_effect_timer = (float)Rand(20, 30); break;
                    case 5: p->bloodloss = 0; p->injuries = 0; player_msg("You bandaged the wounds. The bleeding stopped completely and you feel fine.", 5); break;
                    default: player_msg("You bandaged the wounds and blood started pouring heavily through the bandages.", 5); p->injuries = 3.5f;
                    }
                }
            }
            item_remove(g_use_item);
            g_use_item = -1;
        }
        return;
    }
    if (g_doc_shown >= 0) {
        if ((in->pressed & (BTN_CIRCLE | BTN_CROSS | BTN_TRIANGLE)) || in->touch_down) g_doc_shown = -1;
        G.in_menu = g_doc_shown >= 0;
        return;
    }
    if (g_other >= 0) {
        other_update();
        if (g_other < 0 && g_doc_shown < 0) G.in_menu = 0;
        return;
    }
    if (!g_inv_open) {
        g_drag = -1;
        if ((in->pressed & BTN_TRIANGLE) && p->kill_timer >= 0 && p->playable && !G.is_zombie) {
            g_inv_open = 1;
            g_inv_move = -1;
            G.selected_item = -1;
            g_nav_on = -1;
            if (g_radio_on >= 0) { g_radio_on = -1; radio_silence(); g_radio_sound = 0; }
        }
        else if (in->pressed & BTN_CIRCLE) {
            if (G.selected_item >= 0) G.selected_item = -1;
            else if (g_radio_on >= 0) { g_radio_on = -1; radio_silence(); }
            else if (g_nav_on >= 0) g_nav_on = -1;
        }
        G.in_menu = 0;

        if (g_radio_on >= 0 && (in->pressed & (BTN_RIGHT | BTN_LEFT)) && strcmp(g_itpl[g_items[g_radio_on].tmpl].temp, "veryfineradio")) {

            int prev = g_radio_ch;
            g_radio_ch = (g_radio_ch + ((in->pressed & BTN_RIGHT) ? 1 : 4)) % 5;
            if (g_radio_ch != prev) {
                snd_play(snd_get("Radio/squelch"), 1.0f, 0, 0);
                ch_set_vol(g_rch[prev], 0.0f);
                if (prev == 4) ch_set_vol(g_rch[6], 0.0f);
                ch_set_vol(g_rch[g_radio_ch], 0.8f);
                if (g_radio_ch == 4) ch_set_vol(g_rch[6], 0.8f);
            }
        }
        return;
    }
    G.in_menu = 1;
    if (in->pressed & BTN_LEFT) g_inv_sel = (g_inv_sel + 9) % 10;
    if (in->pressed & BTN_RIGHT) g_inv_sel = (g_inv_sel + 1) % 10;
    if (in->pressed & (BTN_UP | BTN_DOWN)) g_inv_sel = (g_inv_sel + 5) % 10;
    {
        static float rep;
        if (fabsf(in->lx) > 0.6f || fabsf(in->ly) > 0.6f) {
            rep -= G.dt;
            if (rep <= 0) {
                if (fabsf(in->lx) > fabsf(in->ly)) g_inv_sel = (g_inv_sel + (in->lx > 0 ? 1 : 9)) % 10;
                else g_inv_sel = (g_inv_sel + 5) % 10;
                rep = 0.22f;
            }
        } else
            rep = 0;
    }
    inventory_touch();
    if (in->pressed & BTN_CROSS) {
        if (g_inv_move >= 0) {

            int a = g_inv_move, b = g_inv_sel;
            if (a != b) {
                if (g_inv[b] >= 0) combine(g_inv[a], g_inv[b]);
                else { g_inv[b] = g_inv[a]; g_inv[a] = -1; }
            }
            g_inv_move = -1;
        } else if (g_inv[g_inv_sel] >= 0)
            use_from_inventory(g_inv[g_inv_sel]);
    }
    if ((in->pressed & BTN_TRIANGLE) && g_inv_open) {
        if (g_inv_move < 0 && g_inv[g_inv_sel] >= 0) g_inv_move = g_inv_sel;
        else if (g_inv_move >= 0) {
            int a = g_inv_move, b = g_inv_sel;
            if (a != b && g_inv[b] >= 0) combine(g_inv[a], g_inv[b]);
            else if (a != b) { g_inv[b] = g_inv[a]; g_inv[a] = -1; }
            g_inv_move = -1;
        }
    }
    if ((in->pressed & BTN_SQUARE) && g_inv[g_inv_sel] >= 0) { inv_drop(g_inv[g_inv_sel]); G.in.pressed &= ~(unsigned)BTN_SQUARE; }
    if (in->pressed & BTN_CIRCLE) { g_inv_open = 0; g_inv_move = -1; }
    if (!g_inv_open) G.in_menu = 0;
}

void inventory_draw(void)
{
    int s;
    char buf[96];
    if (g_other >= 0) { other_draw(); return; }
    if (!g_inv_open) return;
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 110));
    const Tex *white = img_get("gfx/menu/menuwhite.jpg", TEXF_CLAMP), *black = img_get("gfx/menu/menublack.jpg", TEXF_CLAMP);
    for (s = 0; s < 10; s++) {
        float x = 235.0f + (float)(s % 5) * 105.0f, y = 202.0f + (float)(s / 5) * 140.0f;
        int idx = g_inv[s];

        if (idx >= 0 && g_items[idx].state2 > 0 && (is(&g_items[idx], "gasmask") || is(&g_items[idx], "supergasmask") || is(&g_items[idx], "gasmask3") || !strncmp(g_itpl[g_items[idx].tmpl].temp, "nvg", 3) ||
                                   is(&g_items[idx], "supernv") || is(&g_items[idx], "finenvgoggles") || is(&g_items[idx], "vest") || is(&g_items[idx], "finevest") ||
                                   !strncmp(g_itpl[g_items[idx].tmpl].temp, "hazmat", 6) || is(&g_items[idx], "scp714") || is(&g_items[idx], "scp1499") || is(&g_items[idx], "super1499") || is(&g_items[idx], "scp427"))) ui_rect(x - 3, y - 3, 76, 76, col4(200, 200, 200, 255));
        if (s == g_inv_sel) ui_rect(x - 2, y - 2, 74, 74, col4(255, 0, 0, 255));
        ui_image_uv(white, x, y, 70, 70, 0, 0, 70 / 256.0f, 70 / 256.0f, COL_WHITE);
        ui_image_uv(black, x + 3, y + 3, 64, 64, 0, 0, 64 / 256.0f, 64 / 256.0f, COL_WHITE);
        if (s == g_inv_move) ui_frame(x, y, 70, 70, 3, col4(255, 200, 0, 255));
        if (idx >= 0 && !(s == g_drag && g_drag_moved)) ui_image(item_image(&g_items[idx]), x + 3, y + 3, 64, 64, COL_WHITE);
    }
    if (g_drag >= 0 && g_drag_moved && g_inv[g_drag] >= 0)
        ui_image(item_image(&g_items[g_inv[g_drag]]), g_drag_x - 32, g_drag_y - 32, 64, 64, COL_WHITE);
    if (g_inv[g_inv_sel] >= 0) {
        const Item *it = &g_items[g_inv[g_inv_sel]];

        text_draw(FONT_SMALL, 270.0f + (float)(g_inv_sel % 5) * 105.0f, 292.0f + (float)(g_inv_sel / 5) * 140.0f, item_name(it), COL_WHITE, 1);
        if (it->state > 0 && (strstr(g_itpl[it->tmpl].temp, "nv") || strstr(g_itpl[it->tmpl].temp, "radio") || !strcmp(g_itpl[it->tmpl].temp, "nav"))) {
            snprintf(buf, sizeof(buf), "battery %d%%", (int)minf(100.0f, it->state / (strstr(g_itpl[it->tmpl].temp, "nv") ? 10.0f : 1.0f)));
            text_draw(FONT_SMALL, 480, 160, buf, col4(200, 200, 200, 255), 1);
        }
    }
    text_draw(FONT_SMALL, 480, 470, g_inv_move >= 0 ? BI_CROSS " / " BI_TRIANGLE " place or combine   " BI_CIRCLE " cancel" : BI_CROSS " use / read   " BI_TRIANGLE " move / combine   " BI_SQUARE " drop   " BI_CIRCLE " close",
              col4(200, 200, 200, 255), 1);
}

static void ui_line(float x0, float y0, float x1, float y1, Col c)
{
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    ui_image_rot(NULL, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, len + 1.0f, 1.5f, atan2f(dy, dx) * RAD2DEG, c);
}

static void ui_ring(float cx, float cy, float r, Col c)
{
    int k;
    for (k = 0; k < 24; k++) {
        float a0 = (float)k * 15.0f * DEG2RAD, a1 = (float)(k + 1) * 15.0f * DEG2RAD;
        ui_line(cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r, c);
    }
}

static void nav_hline(float x0, float x1, float y, const float *win, Col c)
{
    if (y < win[1] || y > win[3]) return;
    x0 = maxf(x0, win[0]); x1 = minf(x1, win[2]);
    if (x1 > x0) ui_rect(x0, y, x1 - x0, 1.5f, c);
}

static void nav_vline(float x, float y0, float y1, const float *win, Col c)
{
    if (x < win[0] || x > win[2]) return;
    y0 = maxf(y0, win[1]); y1 = minf(y1, win[3]);
    if (y1 > y0) ui_rect(x, y0, 1.5f, y1 - y0, c);
}

static void draw_navigator(Item *it)
{
    static const Tex *bg;
    World *w = G.w;
    Map *m = w->map;
    const char *nm = g_itpl[it->tmpl].name, *rn = G.pl.room >= 0 ? world_room_name(w, G.pl.room) : "";
    const int ult = !strcmp(nm, "S-NAV Navigator Ultimate"), all = ult || !strcmp(nm, "S-NAV 310 Navigator"), red = !strcmp(nm, "S-NAV Navigator");
    const float bx = 960.0f - 434.0f + 20.0f, by = 544.0f - 509.0f * 0.9f, cx = bx + 217.0f, cy = by + 169.5f;
    const float win[4] = { bx + 80.0f, by + 70.0f, bx + 350.0f, by + 300.0f };
    const Col ink = red ? col4(100, 0, 0, 255) : col4(30, 30, 30, 255), alarm = col4(200, 0, 0, 255);
    long ms = (long)(G.time * 1000.0);
    float coffin = events_coffin_dist();
    int works = strcmp(rn, "pocketdimension") && strcmp(rn, "dimension1499") && G.forest <= 0.0f;
    if (!bg) bg = img_get("gfx/hud/navigator.png", TEXF_CLAMP | TEXF_NOMIP);
    if (it->state <= 100.0f) it->state = maxf(0.0f, it->state - G.fps_factor * 0.005f);
    ui_image(bg, bx, by, 434.0f, 509.0f, COL_WHITE);
    if (!works) {
        if (ms % 1000 > 300) {
            text_draw(FONT_SMALL, cx, cy + 128.0f - 80.0f, "ERROR 06", alarm, 1);
            text_draw(FONT_SMALL, cx, cy + 128.0f - 60.0f, "LOCATION UNKNOWN", alarm, 1);
        }
        return;
    }
    if (it->state <= 0.0f || (Rnd(0.0f, coffin + 15.0f) <= 1.0f && !strcmp(rn, "coffin"))) return;
    if (G.pl.room >= 0 && !m->rooms[G.pl.room].offgrid) {
        int pcx = m->rooms[G.pl.room].cx, pcz = m->rooms[G.pl.room].cz, x2, z2;
        float ox = cx - 12.0f + fmodf(fmodf(G.pl.pos.x + 4.0f, 8.0f) + 8.0f, 8.0f) * 3.0f;
        float oy = cy + 12.0f - fmodf(fmodf(G.pl.pos.z + 4.0f, 8.0f) + 8.0f, 8.0f) * 3.0f;
        for (x2 = maxi(0, pcx - 6); x2 <= mini(m->size, pcx + 6); x2++)
            for (z2 = maxi(0, pcz - 6); z2 <= mini(m->size, pcz + 6); z2++) {
                int ri = m->cell_room[x2][z2];
                float dx, dy;
                if (!(coffin > 16.0f || Rnd(0.0f, 16.0f) < coffin)) continue;
                if (!m->temp[x2][z2] || (!all && (ri < 0 || !w->rooms[ri].found))) continue;
                dx = ox + (float)(pcx - x2) * 24.0f;
                dy = oy - (float)(pcz - z2) * 24.0f;
                if (x2 + 1 > m->size || !m->temp[x2 + 1][z2]) nav_vline(dx - 12.0f, dy - 12.0f, dy + 12.0f, win, ink);
                if (x2 - 1 < 0 || !m->temp[x2 - 1][z2]) nav_vline(dx + 11.0f, dy - 12.0f, dy + 12.0f, win, ink);
                if (z2 - 1 < 0 || !m->temp[x2][z2 - 1]) nav_hline(dx - 12.0f, dx + 12.0f, dy - 12.0f, win, ink);
                if (z2 + 1 > m->size || !m->temp[x2][z2 + 1]) nav_hline(dx - 12.0f, dx + 12.0f, dy + 11.0f, win, ink);
            }
    }
    ui_frame(win[0], win[1], 270.0f, 230.0f, 1.0f, ink);
    if (ms % 1000 > 300) {
        float yv = (G.pl.yaw - 90.0f) * DEG2RAD, a = 140.0f * DEG2RAD;
        float x1 = cx + cosf(yv) * 6.0f, y1 = cy - sinf(yv) * 6.0f, x2 = cx + cosf(yv - a) * 5.0f, y2 = cy - sinf(yv - a) * 5.0f;
        float x3 = cx + cosf(yv + a) * 5.0f, y3 = cy - sinf(yv + a) * 5.0f;
        if (!all) text_draw(FONT_SMALL, cx - 287.0f / 2.0f + 10.0f, cy - 128.0f + 10.0f, "MAP DATABASE OFFLINE", ink, 0);
        ui_line(x1, y1, x2, y2, ink);
        ui_line(x1, y1, x3, y3, ink);
        ui_line(x2, y2, x3, y3, ink);
    }
    if (ult && ms % 600 < 400) {

        static const struct { int type; const char *name; } k[4] = { { NPC_173, "SCP-173" }, { NPC_106, "SCP-106" }, { NPC_096, "SCP-096" }, { NPC_049, "SCP-049" } };
        int i, j, found = 0;
        const Col c = col4(100, 0, 0, 255);
        for (j = 0; j < 4; j++)
            for (i = 0; i < g_nnpcs; i++) {
                const Npc *n = &g_npcs[i];
                float d;
                if (!n->alive || n->type != k[j].type) continue;
                if (n->type == NPC_049 && n->hidden) break;
                d = v3dist(n->pos, G.pl.pos);
                if (n->type == NPC_173) d = ceilf(d / 8.0f) * 8.0f;
                if (d < 32.0f) {
                    ui_ring(cx, cy - 7.0f, d * (n->type == NPC_173 ? 3.0f : 1.5f), c);
                    text_draw(FONT_SMALL, cx - 287.0f / 2.0f + 10.0f, cy - 128.0f + 30.0f + 20.0f * (float)found, k[j].name, c, 0);
                    found++;
                }
                break;
            }
        if (!strcmp(rn, "coffin") && coffin < 8.0f) {
            ui_ring(cx, cy - 7.0f, Rnd(4.0f, 8.0f) * 1.5f, c);
            text_draw(FONT_SMALL, cx - 287.0f / 2.0f + 10.0f, cy - 128.0f + 30.0f + 20.0f * (float)found, "SCP-895", c, 0);
        }
    }
    if (it->state <= 100.0f) {
        float xt = cx - 287.0f / 2.0f + 196.0f, yt = cy - 128.0f + 10.0f;
        int i;
        ui_frame(xt, yt, 80.0f, 20.0f, 1.0f, ink);
        for (i = 1; i <= (int)ceilf(it->state / 10.0f); i++) ui_rect(xt + (float)i * 8.0f - 6.0f, yt + 4.0f, 6.0f, 12.0f, ink);
    }
}

static void rplay(int k, const char *rel, int loop)
{
    ch_stop(g_rch[k]);
    g_rch[k] = snd_play(snd_get(rel), k == g_radio_ch || (k == 6 && g_radio_ch == 4) || k == 5 ? 0.8f : 0.0f, 0, loop);
}

static void radio_update_draw(Item *it)
{
    static const Tex *bg;
    static const char *const names[5] = { "USER TRACK PLAYER - NOT ENABLED", "WARNING - CONTAINMENT BREACH", "SCP Foundation On-Site Radio",
                                           "EMERGENCY CHANNEL - RESERVED FOR COMMUNICATION IN THE EVENT OF A CONTAINMENT BREACH", "" };
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    int vfine = !strcmp(g_itpl[it->tmpl].temp, "veryfineradio"), k;
    float f = G.fps_factor;
    char buf[64];

    const float sc = 0.85f, bx = 960.0f - 252.0f * sc - 4.0f, by = 544.0f - 590.0f * sc, lx = bx + 66.0f * sc, ly = by + 419.0f * sc;
    if (!bg) bg = img_get("gfx/hud/radio.png", TEXF_CLAMP | TEXF_NOMIP);
    ui_image(bg, bx, by, 252.0f * sc, 590.0f * sc, COL_WHITE);
    if (it->state <= 100.0f && !vfine) it->state = maxf(0, it->state - f * 0.004f);
    if (it->state <= 0 && !vfine) {
        radio_silence();
        return;
    }
    if (!strcmp(rn, "pocketdimension") || events_coffin_dist() < 4.0f) {

        for (k = 0; k < 7; k++) if (k != 5) ch_set_vol(g_rch[k], 0.0f);
        if (!ch_playing(g_rch[5])) rplay(5, "Radio/static", 0);
    } else {
        ch_stop(g_rch[5]);
        if (!vfine) {

            ch_set_vol(g_rch[g_radio_ch], 0.8f);
            if (g_radio_ch == 4) ch_set_vol(g_rch[6], 0.8f);
        }
        if (vfine) {

            const char *code = G.w->access_code;
            int digit;
            if (!ch_playing(g_rch[0])) { g_rch[0] = snd_play(snd_get("Radio/static"), 0.8f, 0, 0); }
            g_rs[6] += f;
            digit = code[(int)g_rs[8]] ? code[(int)g_rs[8]] - '0' : 0;
            if (g_rs[6] - f <= g_rs[7] * 50.0f && g_rs[6] > g_rs[7] * 50.0f) {
                snd_play(snd_get("Radio/Buzz"), 1.0f, 0, 0);
                g_rs[7] += 1.0f;
                if (g_rs[7] >= (float)digit) {
                    g_rs[7] = 0;
                    g_rs[6] = -100.0f;
                    g_rs[8] += 1.0f;
                    if (g_rs[8] >= 4.0f) { g_rs[8] = 0; g_rs[6] = -200.0f; }
                }
            }
        } else switch (g_radio_ch) {
        case 0:
            if (!ch_playing(g_rch[0])) rplay(0, "Radio/static", 0);
            break;
        case 1:
            if (!ch_playing(g_rch[1])) {
                if (g_rs[1] >= 5.0f) { rplay(1, "Radio/RadioAlarm2", 0); g_rs[1] = 0; }
                else { g_rs[1] += 1.0f; rplay(1, "Radio/RadioAlarm", 0); }
            }
            break;
        case 2:
            if (!ch_playing(g_rch[2])) {
                g_rs[2] += 1.0f;
                if (g_rs[2] >= 17.0f) g_rs[2] = 1.0f;
                if (((int)g_rs[2] & 1) == 0) snprintf(buf, sizeof(buf), "Radio/scpradio%d", (int)g_rs[2] / 2);
                else snprintf(buf, sizeof(buf), "Radio/scpradio0");
                rplay(2, buf, 0);
            }
            break;
        case 3:
            if (!ch_playing(g_rch[3])) rplay(3, "Radio/static", 0);
            if (G.mtf_timer > 0) {
                g_rs[3] += (float)maxi(Rand(-10, 1), 0);
                for (k = 0; k < 7; k++)
                    if ((int)g_rs[3] == (k == 0 ? 40 : 400 * k) && !(g_rs3 & (1 << k))) {
                        snprintf(buf, sizeof(buf), "Character/MTF/Random%d", k + 1);
                        rplay(3, buf, 0);
                        g_rs[3] += 1.0f;
                        g_rs3 |= 1 << k;
                    }
            }
            break;
        default:
            if (!ch_playing(g_rch[6])) rplay(6, "Radio/static", 0);
            if (!ch_playing(g_rch[4])) {
                if (!G.remote_door_on && !(g_rs4 & 1024)) {
                    rplay(4, "Radio/Chatter3", 0);
                    g_rs4 |= 1024;
                } else {
                    static const struct { int at; const char *rel; } seq[10] = {
                        { 10, "Radio/OhGod" }, { 100, "Radio/Chatter2" }, { 158, "Radio/franklin1" }, { 200, "Radio/Chatter4" },
                        { 260, "SCP/035/RadioHelp1" }, { 300, "Radio/Chatter1" }, { 350, "Radio/franklin2" }, { 400, "SCP/035/RadioHelp2" },
                        { 450, "Radio/franklin3" }, { 600, "Radio/franklin4" } };
                    g_rs[4] += (float)maxi(Rand(-10, 1), 0);
                    for (k = 0; k < 10; k++)
                        if ((int)g_rs[4] == seq[k].at && !(g_rs4 & (1 << k))) {
                            if (k == 0 && G.contained_106) break;
                            if (k == 2 && G.mtf_timer != 0) break;
                            rplay(4, seq[k].rel, 0);
                            g_rs[4] += 1.0f;
                            g_rs4 |= 1 << k;
                            break;
                        }
                }
            }
            break;
        }
    }
    {

        const Col ink = col4(30, 30, 30, 255);
        char txt[160], win[16];
        int len, end, st;
        if (it->state <= 100.0f)
            for (k = 0; k < 5; k++)
                if (ceilf(it->state / 20.0f) > 4 - k) ui_rect(lx, ly + 8.0f * sc * (float)k, (43.0f - (float)k * 6.0f) * sc, 4.0f * sc, ink);
        text_draw(FONT_SMALL, lx + 60.0f * sc, ly - 4.0f, "CHN", ink, 0);
        snprintf(buf, sizeof(buf), "%d", vfine ? Rand(0, 9) : g_radio_ch + 1);
        text_draw(FONT_DIGI, lx + 97.0f * sc, ly + 2.0f * sc, buf, ink, 1);
        if (vfine) {
            int n = Rand(5, 30);
            for (k = 0; k < n && k < (int)sizeof(txt) - 1; k++) txt[k] = (char)Rand(33, 126);
            txt[k] = 0;
        } else
            snprintf(txt, sizeof(txt), "        %s          ", names[g_radio_ch]);
        len = (int)strlen(txt);
        if (len > 10 && (names[g_radio_ch][0] || vfine)) {
            end = (int)((long)(G.time * 1000.0 / 300.0) % len);
            st = maxi(0, end - 10);
            memcpy(win, txt + st, (size_t)(end - st));
            win[end - st] = 0;
            text_draw(FONT_SMALL, lx + 32.0f * sc, ly + 33.0f * sc - 6.0f, win, ink, 0);
        }
    }
}

static const char *nv_name(int i)
{
    static char buf[24];
    const Npc *n = &g_npcs[i];
    int k, before = 0;
    switch (n->type) {
    case NPC_173: return "SCP-173";
    case NPC_106: return "SCP-106";
    case NPC_096: return "SCP-096";
    case NPC_049: return "SCP-049";
    case NPC_066: return "SCP-066";
    case NPC_5131: return "SCP-513-1";
    case NPC_1048A: return "SCP-1048-A";
    case NPC_GUARD: case NPC_MTF: case NPC_CLASSD: case NPC_0492: case NPC_008: case NPC_CLERK: case NPC_OFFICER: return "Human";
    case NPC_TENTACLE: case NPC_860: case NPC_1499: return "Unidentified";
    case NPC_939: case NPC_966:
        for (k = 0; k < i; k++) before += g_npcs[k].alive && g_npcs[k].type == n->type;
        if (n->type == NPC_939) snprintf(buf, sizeof(buf), "SCP-939-%d", before == 0 ? 53 : (before == 1 ? 89 : 96));
        else if (before > 98) return "SCP-966";
        else snprintf(buf, sizeof(buf), "SCP-966-%d", before + 1);
        return buf;
    default: return NULL;
    }
}

static void nvg_draw(const Tex *nvg)
{
    static const Tex *bat;
    Player *p = &G.pl;
    const int mode = G.wearing_nvg;
    int k = inv_find(mode == 1 ? "nvgoggles" : (mode == 2 ? "supernv" : "finenvgoggles")), battery = 2, power = 0, blink = 0, i;
    Item *it = k >= 0 ? &g_items[g_inv[k]] : NULL;
    if (!it) { G.wearing_nvg = 0; return; }
    if (!bat) bat = img_get("gfx/hud/battery.png", TEXF_CLAMP | TEXF_NOMIP);
    if (mode < 3) {
        if (!G.in_menu) it->state -= G.fps_factor * 0.02f * (float)mode;
        power = (int)it->state;
        if (it->state <= 0.0f) {
            it->state = 0;
            battery = 0;
            player_msg("The batteries in these night vision goggles died.", 5);
            p->blink_timer = -1.0f;
        } else if (it->state <= 100.0f)
            battery = 1;
    }
    if (!battery) { G.nvg_blink = 1; ui_rect(0, 0, 960, 544, col4(0, 0, 0, 255)); return; }
    ui_blend_mul(1);
    ui_image(nvg, 0, 0, 960, 544, mode == 2 ? col4(0, 100, 255, 255) : (mode == 3 ? col4(255, 0, 0, 255) : col4(0, 255, 0, 255)));
    ui_blend_mul(0);
    if (!(p->blink_timer < -16.0f || p->blink_timer > -6.0f)) return;
    if (mode == 2) {
        float py = battery == 1 ? 40.0f : 0.0f, eye_y = p->pos.y, cyaw, cpitch, rl;
        vec3 eye;
        char buf[24];
        if (!G.in_menu) g_nv_timer -= G.fps_factor;
        if (g_nv_timer <= 0.0f) {
            for (i = 0; i < g_nnpcs; i++) g_nv_pos[i] = g_npcs[i].pos;
            blink = 1;
            if (g_nv_timer <= -10.0f) g_nv_timer = 600.0f;
        }
        text_draw(FONT_MED, 480, (20.0f + py) * 0.71f, "REFRESHING DATA IN", COL_WHITE, 1);
        snprintf(buf, sizeof(buf), "%.1f", maxf(g_nv_timer / 60.0f, 0.0f));
        text_draw(FONT_MED, 480, (60.0f + py) * 0.71f, buf, COL_WHITE, 1);
        text_draw(FONT_MED, 480, (100.0f + py) * 0.71f, "SECONDS", COL_WHITE, 1);
        player_camera(&eye, &cpitch, &cyaw, &rl);
        (void)eye_y;
        for (i = 0; i < g_nnpcs && !blink; i++) {
            const char *nm;
            float d, yv, pv, xv, yv2, dxz;
            vec3 v;
            if (!g_npcs[i].alive || g_npcs[i].hidden || !(nm = nv_name(i))) continue;
            v = v3sub(g_nv_pos[i], p->pos);
            d = v3len(v);
            if (d >= 23.5f) continue;

            yv = wrap_angle(cyaw - point_yaw(p->pos, g_nv_pos[i]));
            if (yv > 90.0f && yv <= 180.0f) xv = yv / 90.0f;
            else if (yv > 180.0f && yv < 270.0f) xv = -270.0f / yv;
            else xv = sinf(yv * DEG2RAD);
            dxz = sqrtf(v.x * v.x + v.z * v.z);
            pv = wrap_angle(cpitch + atan2f(v.y, dxz) * RAD2DEG);
            if (pv > 90.0f && pv <= 180.0f) yv2 = pv / 90.0f;
            else if (pv > 180.0f && pv < 270.0f) yv2 = -270.0f / pv;
            else yv2 = sinf(pv * DEG2RAD);
            snprintf(buf, sizeof(buf), "%.1f m", d);
            text_draw(FONT_MED, 480.0f + xv * 480.0f, 272.0f - yv2 * 272.0f, nm, COL_WHITE, 1);
            text_draw(FONT_MED, 480.0f + xv * 480.0f, 272.0f - yv2 * 272.0f + 21.0f, buf, COL_WHITE, 1);
        }
    }
    if (mode == 1 || mode == 2) {
        const Col dim = mode == 2 ? col4(0, 0, 55, 255) : col4(0, 55, 0, 255), lit = mode == 2 ? col4(0, 0, 255, 255) : col4(0, 255, 0, 255);
        for (k = 0; k <= 10; k++) ui_rect(45, 272.0f - (float)(k * 20), 54, 10, dim);
        for (k = 0; k <= (power + 50) / 100 && k <= 10; k++) ui_rect(45, 272.0f - (float)(k * 20), 54, 10, lit);
        ui_image_uv(bat, 40, 272 + 30, 64, 64, mode == 2 ? 0.5f : 0.0f, 0, mode == 2 ? 1.0f : 0.5f, 1, COL_WHITE);
    }
    if (blink) { G.nvg_blink = 1; ui_rect(0, 0, 960, 544, col4(0, 0, 0, 255)); }
}

const Tex *items_fog_tex(void)
{
    static const Tex *fog[2];
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    int hide = !strcmp(rn, "173") || !strcmp(rn, "gatea") || G.pl.superman ||
               (!strcmp(rn, "exit1") && G.pl.pos.y > G.w->rooms[G.pl.room].off.y + 1040.0f * RS);
    if (!fog[0]) { fog[0] = img_get("gfx/fog.jpg", TEXF_CLAMP | TEXF_NOMIP); fog[1] = img_get("gfx/fognv.jpg", TEXF_CLAMP | TEXF_NOMIP); }
    return hide ? NULL : fog[G.wearing_nvg ? 1 : 0];
}

static int g_fog_composited;
void items_fog_composited(void) { g_fog_composited = 1; }

void items_overlays_draw(void)
{
    static const Tex *gasmask, *nvg;
    if (!gasmask) {
        gasmask = img_get("gfx/hud/gasmask.jpg", TEXF_CLAMP | TEXF_NOMIP);
        nvg = img_get("gfx/hud/nightvision.jpg", TEXF_CLAMP | TEXF_NOMIP);
    }
    {
        const Tex *f = items_fog_tex();
        if (f && !g_fog_composited) {

            int a = hud_dark_foldable() ? hud_dark_alpha() : 0;
            ui_blend_mul(1);
            ui_image(f, 0, 0, 960, 544, a ? col4(255 - a, 255 - a, 255 - a, 255) : COL_WHITE);
            ui_blend_mul(0);
            if (a) hud_dark_fold();
        }
        g_fog_composited = 0;
    }
    if (G.wearing_gasmask || G.wearing_hazmat || G.wearing_1499) {
        ui_blend_mul(1);
        ui_image(gasmask, 0, 0, 960, 544, COL_WHITE);
        ui_blend_mul(0);
    }
    G.nvg_blink = 0;
    if (G.wearing_nvg) nvg_draw(nvg);
    hud_view_dark();
    if (g_use_item >= 0 && g_items[g_use_item].alive) {

        static const Tex *seg;
        const Item *it = &g_items[g_use_item];
        int i, n = (int)(298.0f * (it->state / 100.0f) / 10.0f);
        if (!seg) seg = img_get("gfx/BlinkMeter.png", TEXF_NOMIP | TEXF_CLAMP);
        ui_image(inv_image(it->tmpl), 480 - 32, 272 - 32, 64, 64, COL_WHITE);
        ui_frame(480 - 150, 272 + 80, 304, 20, 1.0f, COL_WHITE);
        for (i = 1; i <= n; i++) ui_image(seg, 480 - 150 + 3 + 10.0f * (float)(i - 1), 272 + 83, 8, 14, COL_WHITE);
    }
    if (G.selected_item >= 0 && g_items[G.selected_item].alive) {
        ui_image(inv_image(g_items[G.selected_item].tmpl), 480 - 32, 272 - 32, 64, 64, COL_WHITE);
    }
    if (g_nav_on >= 0 && g_items[g_nav_on].alive) draw_navigator(&g_items[g_nav_on]);
    if (g_radio_on >= 0 && g_items[g_radio_on].alive) radio_update_draw(&g_items[g_radio_on]);
    if (g_doc_shown >= 0 && g_items[g_doc_shown].alive) {
        const ItemTemplate *t = &g_itpl[g_items[g_doc_shown].tmpl];
        char rel[96];
        const Tex *d;
        float h = 520, w;
        if (!strcmp(t->temp, "scp1025")) snprintf(rel, sizeof(rel), "gfx/docs/1025/%d.jpg", (int)g_items[g_doc_shown].state % 6);
        else if (!strcmp(t->name, "Drawing") && g_items[g_doc_shown].state >= 1.0f)
            snprintf(rel, sizeof(rel), "gfx/docs/1048_%d.jpg", clampi((int)g_items[g_doc_shown].state, 1, 20));
        else snprintf(rel, sizeof(rel), "gfx/docs/%s.jpg", t->doc);
        d = img_get(rel, TEXF_CLAMP | TEXF_NOMIP);
        w = (float)d->w * h / (float)(d->h ? d->h : 1);
        if (w > 940) { h *= 940 / w; w = 940; }
        ui_image(d, 480 - w / 2, 272 - h / 2, w, h, COL_WHITE);
        {

            float sx = w / 581.0f, x0 = 480 - w / 2, y0 = 272 - h / 2;
            char code[8];
            if (!strcmp(t->doc, "bn")) {
                text_draw(FONT_JOURNAL, x0 + 277.0f * sx, y0 + 469.0f * sx - 18.0f, G.w->access_code, col4(0, 0, 0, 255), 1);
            } else if (!strcmp(t->doc, "doc372")) {
                int c3 = (atoi(G.w->access_code) * 3) % 10000;
                snprintf(code, sizeof(code), "%d", c3 < 1000 ? c3 + 1000 : c3);
                text_draw(FONT_JOURNAL, x0 + 383.0f * sx, y0 + 734.0f * sx - 18.0f, code, col4(37, 45, 137, 255), 1);
            }
        }
    }
}

void items_save(Buf *b)
{
    int i;
    buf_i32(b, g_nitems);
    for (i = 0; i < g_nitems; i++) {
        const Item *it = &g_items[i];
        buf_i32(b, it->alive);
        if (!it->alive) continue;
        buf_str(b, g_itpl[it->tmpl].name);
        buf_str(b, g_itpl[it->tmpl].temp);
        buf_v3(b, it->pos);
        buf_f32(b, it->yaw);
        {
            int s, slot = -1;
            for (s = 0; s < 10; s++)
                if (g_inv[s] == i) slot = s;
            buf_i32(b, it->picked);
            buf_i32(b, slot);
        }
        buf_f32(b, it->state);
        buf_f32(b, it->state2);
    }
    buf_i32(b, G.selected_item);
    buf_i32(b, G.wearing_gasmask);
    buf_i32(b, G.wearing_nvg);
    buf_i32(b, G.wearing_hazmat);
    buf_i32(b, G.wearing_vest);
    buf_i32(b, G.wearing_714);
    buf_i32(b, G.wearing_1499);
}

void items_load(Buf *b)
{
    int i, n = rd_i32(b);
    items_reset();
    for (i = 0; i < n && i < MAX_ITEMS && !b->bad; i++) {
        char name[64], temp[24];
        Item *it = &g_items[i];
        int k;
        it->alive = rd_i32(b);
        g_nitems = i + 1;
        if (!it->alive) continue;
        rd_str(b, name, sizeof(name));
        rd_str(b, temp, sizeof(temp));
        k = item_template(name, temp);
        it->tmpl = k < 0 ? 0 : k;
        it->pos = rd_v3(b);
        it->yaw = rd_f32(b);
        it->picked = rd_i32(b);
        it->slot = rd_i32(b);
        it->state = rd_f32(b);
        it->state2 = rd_f32(b);
        it->alpha = 1.0f;
        if (k >= 0 && (tis(k, "clipboard") || tis(k, "wallet"))) it->slots = 10;
        if (k < 0) it->alive = 0;
        if (it->alive && it->picked && it->slot >= 0 && it->slot < 10) {
            int s = it->slot;
            if (g_inv[s] >= 0)
                for (s = 0; s < 9 && g_inv[s] >= 0; s++) {}
            g_inv[s] = i;
        }
    }
    G.selected_item = rd_i32(b);
    if (G.selected_item >= g_nitems) G.selected_item = -1;
    G.wearing_gasmask = rd_i32(b);
    G.wearing_nvg = rd_i32(b);
    G.wearing_hazmat = rd_i32(b);
    G.wearing_vest = rd_i32(b);
    G.wearing_714 = rd_i32(b);
    G.wearing_1499 = rd_i32(b);
}

void items_save2(Buf *b)
{
    int i, n = 0;
    buf_put(b, "ITM2", 4);
    for (i = 0; i < g_nitems; i++) n += g_items[i].alive;
    buf_i32(b, n);
    for (i = 0; i < g_nitems; i++) {
        const Item *it = &g_items[i];
        int k;
        if (!it->alive) continue;
        buf_i32(b, i);
        buf_i32(b, it->rgb[0] | (it->rgb[1] << 8) | (it->rgb[2] << 16));
        buf_f32(b, it->alpha);
        buf_i32(b, it->slots);
        for (k = 0; k < it->slots && k < 20; k++) buf_i32(b, it->sub[k]);
    }
}

void items_load2(Buf *b)
{
    int i, n;
    char t[4];
    if (b->bad || b->pos + 4 > b->n) return;
    buf_get(b, t, 4);
    if (memcmp(t, "ITM2", 4)) { b->pos -= 4; return; }
    n = rd_i32(b);
    for (i = 0; i < n && !b->bad; i++) {
        int idx = rd_i32(b), c = rd_i32(b), k, slots;
        float a = rd_f32(b);
        Item tmp, *it = idx >= 0 && idx < g_nitems ? &g_items[idx] : &tmp;
        slots = rd_i32(b);
        it->rgb[0] = (unsigned char)(c & 255);
        it->rgb[1] = (unsigned char)((c >> 8) & 255);
        it->rgb[2] = (unsigned char)((c >> 16) & 255);
        it->alpha = a;
        it->slots = clampi(slots, 0, 20);
        for (k = 0; k < slots && !b->bad; k++) {
            int s = rd_i32(b);
            if (k < 20) it->sub[k] = (short)(s > 0 && s <= g_nitems ? s : 0);
        }
    }

    for (i = 0; i < g_nitems; i++) {
        int k;
        if (!g_items[i].alive) continue;
        for (k = 0; k < g_items[i].slots; k++)
            if (g_items[i].sub[k]) g_items[g_items[i].sub[k] - 1].in = (short)(i + 1);
    }
}

#ifndef __vita__

void items_debug_give(const char *spec)
{

    char one[100], name[64], temp[32];
    const char *c = getenv("SCP_COMBINE");
    int k = -1, a, b;
    while (*spec) {
        size_t n = strcspn(spec, ";");
        if (n >= sizeof(one)) n = sizeof(one) - 1;
        memcpy(one, spec, n);
        one[n] = 0;
        spec += n;
        if (*spec == ';') spec++;
        if (sscanf(one, "%63[^,],%31s", name, temp) != 2) continue;
        k = item_create(name, temp, G.pl.pos);
        if (k >= 0) item_give(k);
    }
    while (c && sscanf(c, "%d,%d", &a, &b) == 2) {
        if (a >= 0 && a < 10 && b >= 0 && b < 10 && g_inv[a] >= 0 && g_inv[b] >= 0) combine(g_inv[a], g_inv[b]);
        c = strchr(c, ';');
        if (c) c++;
    }
    if (k >= 0 && g_items[k].alive && !getenv("SCP_GIVE_NOUSE")) use_item(k);
}
#endif

void items_radio_mtf(struct Sound *s)
{
    Item *it;
    if (!s || g_radio_on < 0 || g_radio_ch != 3) return;
    it = &g_items[g_radio_on];
    if (it->state <= 0 || !strcmp(g_itpl[it->tmpl].temp, "veryfineradio")) return;
    if (s == snd_get("Character/MTF/Beep") && ch_playing(g_rch[3])) return;
    ch_stop(g_rch[3]);
    g_rch[3] = snd_play(s, 0.8f, 0, 0);
}
