/* SCP-294, the coffee machine (Use294 / the "cup" item / Update294): the keyboard panel, the drinks of
 * SCP-294.ini, and what they do to the player (messages, blur, damage, vomiting, a timer to death, explosions). */
#include "scp294.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "decals.h"
#include "game.h"
#include "items.h"
#include "particles.h"
#include "world.h"

/* ---------------------------------------------------------------- SCP-294.ini */

typedef struct {
    char names[160];             /* "Alcohol|Ethanol|..." */
    const char *body;            /* the key = value lines (into g_ini) */
} Drink;

static char *g_ini;
static Drink *g_drinks;
static int g_ndrinks;

static void ini_load(void)
{
    char path[600], *p;
    size_t size;
    if (g_ini) return;
    g_ini = (char *)file_read_all(data_path(path, sizeof(path), "SCP-294.ini"), &size);
    if (!g_ini) return;
    for (p = g_ini; *p; p++) {
        if (*p == '[' && (p == g_ini || p[-1] == '\n')) {
            char *e = strchr(p, ']');
            Drink *d;
            size_t n;
            if (!e) break;
            g_drinks = (Drink *)realloc(g_drinks, sizeof(Drink) * (size_t)(g_ndrinks + 1));
            d = &g_drinks[g_ndrinks++];
            n = (size_t)(e - p - 1);
            if (n >= sizeof(d->names)) n = sizeof(d->names) - 1;
            memcpy(d->names, p + 1, n);
            d->names[n] = 0;
            d->body = e + 1;
            p = e;
        }
    }
}

/* GetINISectionLocation: the drink whose names (split by |) include it, any case */
int scp294_find(const char *drink)
{
    int i;
    ini_load();
    for (i = 0; i < g_ndrinks; i++) {
        const char *s = g_drinks[i].names;
        while (*s) {
            const char *bar = strchr(s, '|');
            size_t n = bar ? (size_t)(bar - s) : strlen(s), k;
            if (n == strlen(drink)) {
                for (k = 0; k < n && tolower((unsigned char)s[k]) == tolower((unsigned char)drink[k]); k++) {}
                if (k == n) return i;
            }
            if (!bar) break;
            s = bar + 1;
        }
    }
    return -1;
}

const char *scp294_name(int sec)
{
    static char buf[64];
    const char *s;
    size_t n;
    if (sec < 0 || sec >= g_ndrinks) return "";
    s = g_drinks[sec].names;
    n = strcspn(s, "|");
    if (n >= sizeof(buf)) n = sizeof(buf) - 1;
    memcpy(buf, s, n);
    buf[n] = 0;
    return buf;
}

/* GetINIString2 */
static const char *ini_get(int sec, const char *key, char *out, size_t size)
{
    const char *l;
    size_t kl = strlen(key);
    out[0] = 0;
    if (sec < 0 || sec >= g_ndrinks) return out;
    for (l = g_drinks[sec].body; *l && *l != '['; ) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        while (len && (*l == ' ' || *l == '\t')) { l++; len--; }
        if (len > kl && !strncmp(l, key, kl)) {
            const char *v = l + kl;
            size_t vl = len - kl;
            while (vl && (*v == ' ' || *v == '\t')) { v++; vl--; }
            if (vl && *v == '=') {
                v++; vl--;
                while (vl && (*v == ' ' || *v == '\t')) { v++; vl--; }
                while (vl && (v[vl - 1] == '\r' || v[vl - 1] == ' ')) vl--;
                if (vl >= size) vl = size - 1;
                memcpy(out, v, vl);
                out[vl] = 0;
                return out;
            }
        }
        if (!e) break;
        l = e + 1;
    }
    return out;
}

static float ini_f(int sec, const char *key, float def)
{
    char v[64];
    ini_get(sec, key, v, sizeof(v));
    if (!v[0]) return def;
    if (!strcmp(v, "true") || !strcmp(v, "True")) return 1.0f;
    if (!strcmp(v, "false") || !strcmp(v, "False")) return 0.0f;
    return (float)atof(v);
}

/* "SFX\SCP\294\slurp.ogg" -> "SCP/294/slurp"; a bare "slurp.ogg" is in SFX/SCP/294 */
static void play_ini_sound(const char *v)
{
    char rel[96], *d;
    const char *s = v;
    if (!v[0]) return;
    if (!strncmp(s, "SFX\\", 4) || !strncmp(s, "SFX/", 4)) s += 4;
    else {
        snprintf(rel, sizeof(rel), "SCP/294/%s", s);
        s = NULL;
    }
    if (s) snprintf(rel, sizeof(rel), "%s", s);
    for (d = rel; *d; d++) if (*d == '\\') *d = '/';
    d = strrchr(rel, '.');
    if (d) *d = 0;
    snd_play(snd_get(rel), 1.0f, 0, 0);
}

/* ---------------------------------------------------------------- the ailments (Update294), death timer, explosion */

static float g_shake_timer, g_death_timer, g_explosion;
static int g_vomit, g_vomit_ch = -1, g_regurgitate;
static float g_prev_inj, g_prev_blood;

void scp294_reset(void)
{
    g_shake_timer = g_death_timer = g_explosion = 0;
    g_vomit = 0;
    g_regurgitate = 0;
}

void scp294_tick(void)
{
    Player *p = &G.pl;
    float f = G.fps_factor;
    int ms = (int)fmod(G.time * 1000.0, 1e7);
    if (g_shake_timer > 0) { g_shake_timer -= f / 70.0f; p->camera_shake = 2; }
    if (p->vomit_timer > 0) {
        p->vomit_timer -= f / 70.0f;
        if ((ms % 1600) < Rand(200, 400)) {
            if (p->blur_timer == 0) p->blur_timer = Rnd(10, 20) * 70.0f;
            p->camera_shake = Rnd(0, 2);
        }
        if (Rand(1, 50) == 50 && (ms % 4000) < 200) {
            char rel[40];
            snprintf(rel, sizeof(rel), "Character/D9341/Cough%d", Rand(1, 3));
            snd_play(snd_get(rel), 1.0f, 0, 0);
        }
        if (p->vomit_timer < 10 && Rnd(0, 500.0f * p->vomit_timer) < 2 && !ch_playing(g_vomit_ch) && !g_regurgitate) {
            char rel[40];
            snprintf(rel, sizeof(rel), "SCP/294/Retch%d", Rand(1, 2));
            g_vomit_ch = snd_play(snd_get(rel), 1.0f, 0, 0);
            g_regurgitate = 1;
        } else
            g_regurgitate = 0;
        if (p->vomit_timer <= 0) p->vomit_timer = -0.01f;
    } else if (p->vomit_timer < 0) {
        p->vomit_timer -= f / 70.0f;
        if (p->vomit_timer > -5) {
            if ((ms % 400) < 50) p->camera_shake = 4;
            p->unable_to_move = 1;
        }
        if (!g_vomit) {
            Decal *d;
            p->blur_timer = 40 * 70;
            g_vomit_ch = snd_play(snd_get("SCP/294/Vomit"), 1.0f, 0, 0);
            g_prev_inj = p->injuries;
            g_prev_blood = p->bloodloss;
            p->injuries = 1.5f;
            p->bloodloss = 70;
            p->eye_irritation = 9 * 70;
            d = decal_floor(5, p->pos, 0.6f, 0.001f);
            if (d) { d->size_change = 0.001f; d->max_size = 0.6f; d->alpha = 1.0f; d->col[0] = 0; d->col[1] = (unsigned char)Rand(200, 255); d->col[2] = 0; d->lit = 1; }
            g_vomit = 1;
        }
        p->pitch = minf(p->pitch + maxf(1.0f + p->vomit_timer / 10.0f, 0.0f) * f * 0.5f, 70.0f);    /* the head goes down */
        if (p->vomit_timer < -15) {
            p->vomit_timer = 0;
            if (p->kill_timer >= 0) snd_play(snd_get("Character/D9341/breath0"), 1.0f, 0, 0);
            p->injuries = g_prev_inj;
            p->bloodloss = g_prev_blood;
            g_vomit = 0;
        }
    }
    if (g_death_timer > 0) {
        g_death_timer -= f;
        if (g_death_timer < 1) g_death_timer = -1;
    } else if (g_death_timer < 0 && p->kill_timer >= 0)
        player_kill(NULL);
    if (g_explosion > 0) {
        float before = g_explosion;
        g_explosion += f;
        if (g_explosion < 140.0f) {
            if (before < 5.0f) {
                snd_play(snd_get("Ending/GateB/Nuke1"), 1.0f, 0, 0);
                p->camera_shake = 10;
                g_explosion = 5.0f;
            }
            p->camera_shake = curve_value(g_explosion / 60.0f, p->camera_shake, 50.0f);
        } else {
            int i;
            p->camera_shake = minf(g_explosion / 20.0f, 20.0f);
            if (before < 140.0f) {
                p->blink_timer = 1.0f;
                snd_play(snd_get("Ending/GateB/Nuke2"), 1.0f, 0, 0);
                for (i = 0; i < 16; i++) {
                    Particle *q = particle_create(v3(p->pos.x + Rnd(-0.5f, 0.5f), p->pos.y - Rnd(0.2f, 1.5f), p->pos.z + Rnd(-0.5f, 0.5f)), PT_SMOKE, Rnd(0.2f, 0.6f), 0.0f, 350);
                    particle_turn(q, -90, 0);
                    q->speed = Rnd(0.05f, 0.07f);
                }
            }
            p->light_flash = minf((g_explosion - 140.0f) / 10.0f, 5.0f);
            if (g_explosion > 160.0f && p->kill_timer >= 0) player_kill(NULL);
            if (g_explosion > 500.0f) g_explosion = 0;
        }
    }
}

/* drinking a cup: state2 = the drink + 1 (0: a cup from a room, named "cup") */
void scp294_drink(int idx)
{
    Item *it = &g_items[idx];
    Player *p = &G.pl;
    int sec = it->state2 >= 1.0f ? (int)it->state2 - 1 : scp294_find("cup");
    float x2 = it->state + 1.0f;
    char v[512];
    ini_load();
    if (ini_get(sec, "message", v, sizeof(v))[0]) player_msg(v, 6);
    if (ini_f(sec, "lethal", 0) != 0 || ini_f(sec, "deathtimer", 0) != 0) {
        ini_get(sec, "deathmessage", p->death_msg, sizeof(p->death_msg));
        if (ini_f(sec, "lethal", 0) != 0) player_kill(NULL);
    }
    p->blur_timer = ini_f(sec, "blur", 0) * 70.0f;
    if (p->vomit_timer == 0) p->vomit_timer = ini_f(sec, "vomit", 0);
    g_shake_timer = ini_f(sec, "camerashake", 0);
    p->injuries = maxf(p->injuries + ini_f(sec, "damage", 0), 0.0f);
    p->bloodloss = maxf(p->bloodloss + ini_f(sec, "blood loss", 0), 0.0f);
    play_ini_sound(ini_get(sec, "sound", v, sizeof(v)));
    g_death_timer = ini_f(sec, "deathtimer", 0) * 70.0f;
    if (ini_f(sec, "stomachache", 0) != 0) G.scp1025[3] = 1;
    p->blink_effect = ini_f(sec, "blink effect", 1.0f) * x2;
    p->blink_effect_timer = ini_f(sec, "blink effect timer", 1.0f) * x2;
    p->stamina_effect = ini_f(sec, "stamina effect", 1.0f) * x2;
    p->stamina_effect_timer = ini_f(sec, "stamina effect timer", 1.0f) * x2;
    if (ini_get(sec, "refusemessage", v, sizeof(v))[0]) player_msg(v, 6);
    else {
        int k = item_template("Empty Cup", "emptycup");
        if (k >= 0) { it->tmpl = k; it->state2 = 0; }
        else item_remove(idx);
    }
}

const char *scp294_cup_name(const Item *it)
{
    static char buf[80];
    if (it->state2 < 1.0f) return NULL;
    ini_load();
    snprintf(buf, sizeof(buf), "Cup of %s", scp294_name((int)it->state2 - 1));
    return buf;
}

/* ---------------------------------------------------------------- the panel (Use294) */

static int g_open, g_sel, g_ch = -1;
static char g_input[24];
static vec3 g_cup_pos;
static float *g_coins;

static const char *const k_rows[5] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL>", "ZXCVBNM- <", "          " };

void scp294_open(vec3 cup_pos, float *coins)
{
    g_open = 1;
    g_sel = 11;
    g_input[0] = 0;
    g_cup_pos = cup_pos;
    g_coins = coins;
    ini_load();
}

int scp294_active(void) { return g_open; }

static void geom(float *x0, float *y0, float *s)
{
    *s = minf(960.0f / 1048.0f, 544.0f / 654.0f);
    *x0 = 480.0f - 1048.0f * *s * 0.5f;
    *y0 = 272.0f - 654.0f * *s * 0.5f;
}

static void dispense(void)
{
    char d[24], *s = d, v[160];
    int sec, i;
    for (i = 0; g_input[i]; i++) d[i] = (char)tolower((unsigned char)g_input[i]);
    d[i] = 0;
    while (*s == ' ') s++;
    for (i = (int)strlen(s) - 1; i >= 0 && s[i] == ' '; i--) s[i] = 0;
    if (!strncmp(s, "cup of ", 7)) s += 7;
    else if (!strncmp(s, "a cup of ", 9)) s += 9;
    sec = s[0] ? scp294_find(s) : -1;
    if (sec >= 0) {
        int k;
        ini_get(sec, "dispensesound", v, sizeof(v));
        if (v[0]) {
            char rel[192], *p;
            const char *q = !strncmp(v, "SFX\\", 4) || !strncmp(v, "SFX/", 4) ? v + 4 : v;
            snprintf(rel, sizeof(rel), "%s", q);
            for (p = rel; *p; p++) if (*p == '\\') *p = '/';
            p = strrchr(rel, '.');
            if (p) *p = 0;
            g_ch = snd_play(snd_get(rel), 1.0f, 0, 0);
        } else
            g_ch = snd_play(snd_get("SCP/294/dispense1"), 1.0f, 0, 0);
        if (ini_f(sec, "explosion", 0) != 0) {
            g_explosion = 135;
            ini_get(sec, "deathmessage", G.pl.death_msg, sizeof(G.pl.death_msg));
        }
        k = item_create("Cup", "cup", g_cup_pos);
        if (k >= 0) {
            /* the liquid: color = r, g, b; alpha (glow: negative, drawn unlit) */
            int r = 0, g = 0, b = 0;
            Item *it = &g_items[k];
            it->state2 = (float)(sec + 1);
            sscanf(ini_get(sec, "color", v, sizeof(v)), "%d , %d , %d", &r, &g, &b);
            it->rgb[0] = (unsigned char)clampi(r, 0, 255);
            it->rgb[1] = (unsigned char)clampi(g, 0, 255);
            it->rgb[2] = (unsigned char)clampi(b, 0, 255);
            it->alpha = ini_f(sec, "alpha", 1.0f);
            if (ini_f(sec, "glow", 0) != 0) it->alpha = -it->alpha;
        }
        str_copy(g_input, "DISPENSING...", sizeof(g_input));
    } else {
        str_copy(g_input, "OUT OF RANGE", sizeof(g_input));
        g_ch = snd_play(snd_get("SCP/294/outofrange"), 1.0f, 0, 0);
    }
}

static void press(int k)
{
    int row = k / 10, col = k % 10, len = (int)strlen(g_input);
    char c = k_rows[row][col];
    snd_play(snd_get("Interact/Button"), 1.0f, 0, 0);
    if (!strcmp(g_input, "OUT OF RANGE")) { g_input[0] = 0; len = 0; }
    if (c == '>') { if (g_input[0]) dispense(); return; }
    if (c == '<') { if (len) g_input[len - 1] = 0; return; }
    if (len < 15) { g_input[len] = c; g_input[len + 1] = 0; }
}

void scp294_update(void)
{
    Input *in = &G.in;
    static float rep;
    if (!g_open) return;
    G.in_menu = 1;
    if (ch_playing(g_ch)) {
        /* dispensing: the panel waits for the sound */
        in->pressed = 0;
        in->touch_down = 0;
        return;
    }
    if (!strcmp(g_input, "DISPENSING...")) {
        g_open = 0;
        G.in_menu = 0;
        if (g_coins) *g_coins = 0;
        return;
    }
    {
        int col = g_sel % 10, row = g_sel / 10;
        if (in->pressed & BTN_LEFT) col = (col + 9) % 10;
        if (in->pressed & BTN_RIGHT) col = (col + 1) % 10;
        if (in->pressed & BTN_UP) row = (row + 4) % 5;
        if (in->pressed & BTN_DOWN) row = (row + 1) % 5;
        if (fabsf(in->lx) > 0.6f || fabsf(in->ly) > 0.6f) {
            rep -= G.dt;
            if (rep <= 0) {
                if (fabsf(in->lx) > fabsf(in->ly)) col = (col + (in->lx > 0 ? 1 : 9)) % 10;
                else row = (row + (in->ly > 0 ? 1 : 4)) % 5;
                rep = 0.18f;
            }
        } else
            rep = 0;
        g_sel = row * 10 + col;
    }
    if (in->touch_down) {
        float x0, y0, s;
        int c, r;
        geom(&x0, &y0, &s);
        c = (int)floorf((in->tx[0] - x0 - 228.0f * s) / (35.5f * s));
        r = (int)floorf((in->ty[0] - y0 - 342.0f * s) / (36.5f * s));
        if (r >= 0 && r < 5 && c >= 0 && c < 10) { g_sel = r * 10 + c; press(g_sel); }
    }
    if (in->pressed & BTN_CROSS) press(g_sel);
    if (in->pressed & BTN_SQUARE) { int len = (int)strlen(g_input); if (len && strcmp(g_input, "OUT OF RANGE")) g_input[len - 1] = 0; else g_input[0] = 0; }
    if (in->pressed & BTN_START) { if (g_input[0] && strcmp(g_input, "OUT OF RANGE")) dispense(); }
    if (in->pressed & (BTN_CIRCLE | BTN_TRIANGLE)) { g_open = 0; G.in_menu = 0; }
    in->pressed &= ~(unsigned)(BTN_CROSS | BTN_CIRCLE | BTN_SQUARE | BTN_TRIANGLE | BTN_START | BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT);
    in->touch_down = 0;
}

void scp294_draw(void)
{
    float x0, y0, s, kx, ky;
    if (!g_open) return;
    geom(&x0, &y0, &s);
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 150));
    ui_image(img_get("gfx/294panel.jpg", TEXF_CLAMP | TEXF_NOMIP), x0, y0, 1048.0f * s, 654.0f * s, COL_WHITE);
    text_draw(FONT_MED, x0 + 907.0f * s, y0 + 185.0f * s - 10.0f, g_input, COL_WHITE, 1);
    if (!ch_playing(g_ch)) {
        kx = x0 + (228.0f + 35.5f * (float)(g_sel % 10)) * s;
        ky = y0 + (342.0f + 36.5f * (float)(g_sel / 10)) * s;
        ui_rect(kx, ky, 35.5f * s, 36.5f * s, col4(255, 255, 255, 50));
        ui_frame(kx, ky, 35.5f * s, 36.5f * s, 2.0f, col4(255, 220, 60, 255));
    }
    text_draw(FONT_SMALL, 480, 528, BI_CROSS " press   " BI_SQUARE " delete   " BI_START " dispense   " BI_CIRCLE " back", col4(200, 200, 200, 255), 1);
}

void scp294_cure(void) { g_death_timer = 0; }
void scp294_explode(void) { g_explosion = 135; }
