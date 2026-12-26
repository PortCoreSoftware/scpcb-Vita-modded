/* Starting, saving and loading a game: the parts every module keeps. */
#include <stdio.h>
#include <string.h>

#include "achv.h"
#include "d1499.h"
#include "events.h"
#include "game.h"
#include "items.h"
#include "npcs.h"
#include "save.h"

void game_reset(void)
{
    G.selected_item = G.closest_door = G.closest_button = G.closest_item = G.door_hit = -1;
    G.in_menu = G.sanity_hold = G.screen_hover = 0;
    G.wearing_gasmask = G.wearing_nvg = G.wearing_hazmat = G.wearing_vest = 0;
    G.wearing_714 = G.wearing_1499 = G.wearing_178 = 0;
    G.contained_106 = G.contained_173_box = G.remote_door_on = G.remote_light_on = 0;
    G.no_save = G.mtf_spawned = G.mtf_cam_seen = 0;
    G.mtf_timer = G.mtf_cam_timer = 0;
    G.cam_ovr = G.is_zombie = G.player_detected = G.nvg_blink = G.fall_pick_off = 0;
    G.forest = 0;
    G.fog_override = 0;
    G.ambient_override = 0;
    G.run_has_save = 0;
}

void game_save_state(Buf *b)
{
    Player *p = &G.pl;
    World *w = G.w;
    int i;
    buf_put(b, "PLR1", 4);
    buf_v3(b, p->pos);
    buf_f32(b, p->yaw);
    buf_f32(b, p->pitch);
    buf_f32(b, p->stamina);
    buf_f32(b, p->injuries);
    buf_f32(b, p->bloodloss);
    buf_f32(b, p->infect);
    buf_f32(b, p->sanity);
    buf_i32(b, p->crouch);
    buf_f32(b, p->blink_effect);
    buf_f32(b, p->blink_effect_timer);
    buf_f32(b, p->stamina_effect);
    buf_f32(b, p->stamina_effect_timer);
    buf_i32(b, G.contained_106);
    buf_i32(b, G.remote_door_on);
    buf_i32(b, G.mtf_spawned);
    buf_f32(b, G.mtf_timer);
    buf_put(b, "DOR1", 4);
    buf_i32(b, w->ndoors);
    for (i = 0; i < w->ndoors; i++) {
        const WDoor *d = &w->doors[i];
        buf_i32(b, d->open | (d->locked << 1) | (d->hidden << 2) | (d->autoclose << 3));
        buf_f32(b, d->openstate);
        buf_i32(b, d->keycard);
        buf_str(b, d->code);
    }
    buf_put(b, "ROM1", 4);
    buf_i32(b, w->nrooms);
    for (i = 0; i < w->nrooms; i++) buf_i32(b, w->rooms[i].hidden | (w->rooms[i].no_coll << 1) | (w->rooms[i].found << 2));
    buf_put(b, "ITM1", 4);
    items_save(b);
    buf_put(b, "NPC1", 4);
    npcs_save(b);
    buf_put(b, "EVT1", 4);
    events_save(b);
    d1499_save(b);
    buf_put(b, "AFF1", 4);
    for (i = 0; i < 6; i++) buf_f32(b, G.scp1025[i]);
    buf_f32(b, G.i427_timer);
    achv_save(b);
    items_save2(b);
    buf_put(b, "LIT1", 4);
    buf_f32(b, G.secondary_light);
    buf_f32(b, G.prev_secondary_light);
}

static int expect(Buf *b, const char *tag)
{
    char t[4];
    buf_get(b, t, 4);
    if (memcmp(t, tag, 4)) { plat_log("save: section %s missing", tag); b->bad = 1; return -1; }
    return 0;
}

int game_load_state(Buf *b)
{
    Player *p = &G.pl;
    World *w = G.w;
    int i, n;
    if (expect(b, "PLR1")) return -1;
    p->pos = rd_v3(b);
    p->yaw = rd_f32(b);
    p->pitch = rd_f32(b);
    p->stamina = rd_f32(b);
    p->injuries = rd_f32(b);
    p->bloodloss = rd_f32(b);
    p->infect = rd_f32(b);
    p->sanity = rd_f32(b);
    p->crouch = rd_i32(b);
    p->crouch_state = (float)p->crouch;
    p->blink_effect = rd_f32(b);
    p->blink_effect_timer = rd_f32(b);
    p->stamina_effect = rd_f32(b);
    p->stamina_effect_timer = rd_f32(b);
    G.contained_106 = rd_i32(b);
    G.remote_door_on = rd_i32(b);
    G.mtf_spawned = rd_i32(b);
    G.mtf_timer = rd_f32(b);
    if (expect(b, "DOR1")) return -1;
    n = rd_i32(b);
    if (n != w->ndoors) plat_log("save: the doors saved (%d) do not match the %d in the map", n, w->ndoors);
    for (i = 0; i < n && !b->bad; i++) {
        int f = rd_i32(b);
        float os = rd_f32(b);
        int key = rd_i32(b);
        char code[16];
        rd_str(b, code, sizeof(code));
        if (i < w->ndoors) {
            WDoor *d = &w->doors[i];
            d->open = f & 1;
            d->locked = (f >> 1) & 1;
            d->hidden = (f >> 2) & 1;
            d->autoclose = (f >> 3) & 1;
            d->openstate = os;
            d->keycard = key;
            str_copy(d->code, code, sizeof(d->code));
        }
    }
    if (expect(b, "ROM1")) return -1;
    n = rd_i32(b);
    for (i = 0; i < n && !b->bad; i++) {
        int f = rd_i32(b);
        if (i < w->nrooms) { w->rooms[i].hidden = f & 1; w->rooms[i].no_coll = (f >> 1) & 1; w->rooms[i].found = (f >> 2) & 1; }
    }
    if (expect(b, "ITM1")) return -1;
    items_load(b);
    if (expect(b, "NPC1")) return -1;
    npcs_load(b);
    if (expect(b, "EVT1")) return -1;
    events_load(b);
    d1499_load(b);
    /* (sections added later: older saves end before them) */
    if (!b->bad && b->pos + 4 <= b->n) {
        char t[4];
        buf_get(b, t, 4);
        if (!memcmp(t, "AFF1", 4)) {
            for (i = 0; i < 6; i++) G.scp1025[i] = rd_f32(b);
            G.i427_timer = rd_f32(b);
        } else
            b->pos -= 4;
    }
    achv_load(b);
    items_load2(b);
    if (!b->bad && b->pos + 4 <= b->n) {
        char t[4];
        buf_get(b, t, 4);
        if (!memcmp(t, "LIT1", 4)) {
            G.secondary_light = rd_f32(b);
            G.prev_secondary_light = rd_f32(b);
        } else
            b->pos -= 4;
    }
    {
        int k, boxed = 0;
        for (k = 0; k < g_nitems; k++) boxed += g_items[k].alive && g_items[k].in;
        plat_log("load: secondary light %.2f, %d item(s) in clipboards / wallets", G.secondary_light, boxed);
    }
    return b->bad ? -1 : 0;
}
