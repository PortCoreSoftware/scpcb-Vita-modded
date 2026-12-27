/* Achievements: Data/achievementstrings.ini built in; the 64 px icons in one 512 x 512 DXT1 atlas
 * (tex/achievements.stx: icon i at column i % 8, row i / 8; the locked one at 37). */
#include "achv.h"

#include <stdio.h>
#include <string.h>

#include "game.h"
#include "gfx.h"
#include "plat.h"
#include "util.h"

static const char *const k_achv[ACHV_COUNT][2] = {
    { "Biohazard", "Encountered the Zombie Plague." },
    { "Scribe", "Encountered the Bad Composition." },
    { "Curtains Down", "Encountered the Possessive Mask." },
    { "Doctor, Doctor", "Found the cure" },
    { "Anti-Meme", "Recontained SCP-055" },
    { "Deductive Reasoning", "Encountered the Old AI." },
    { "Don't Look At Me", "Encountered the Shy Guy." },
    { "A Decayed March", "Encountered the Old Man." },
    { "Dirty Metal", "Acquired the \"Telekill Alloy\"." },
    { "Femme Fatale", "Encountered the Shadow Lamps." },
    { "OUT OF RANGE", "Obtained a liquid from the Coffee Machine." },
    { "The Corner of Your Eye...", "Encountered the Peripheral Jumper." },
    { "\"Reggae, man.\"", "Smoked some good ass shit." },
    { "Light of Life", "Found and equipped the \"Lovecraftian Locket\"." },
    { "A Taste of Immortality", "Swallowed a sample of Panacea." },
    { "If You Ring It, He Will Come", "Encountered an Old Cowbell." },
    { "Mental Exhaustion", "Found a Jaded Ring." },
    { "\"by researcher james, age 11\"", "Encountered the Butt Ghost." },
    { "Blue Hue", "Found a Blue Key." },
    { "Interference", "Encountered an Old Coffin." },
    { "Refinery", "Encountered the Clockworks Machine." },
    { "Show Yourself", "Encountered the Creatures with Many Voices." },
    { "Rapid Eye Movement", "Encountered the Sleep Killers." },
    { "Recursive Spacial Phenomenon", "Encountered a Recursive Room." },
    { "\"Potential Bioweapon\"", "Read the Encyclopedia of Common Diseases." },
    { "The Architect", "Encountered the Builder Bear." },
    { "The Final Solution", "Encountered the Atrocity Skull." },
    { "The Containment Breach", "Entered Doctor Maynard's office." },
    { "World-Ending Scenario", "Entered Doctor Harp's office." },
    { "Technical Accomplishments", "Acquired the S-NAV Navigator Ultimate." },
    { "Unlimited Access", "Acquired an Omni-level Keycard." },
    { "Fair Play", "Didn't use console commands." },
    { "Shell Shocked", "Lured the Old Man through a Tesla gate." },
    { "No Man's Land", "Escaped the Old Man's Pocket Dimension." },
    { "Pieces of the Past", "Encountered the Hole In The Wall." },
    { "Screams Of The Present", "Wore a GP-5 Gas Mask." },
    { "Survival In a Nightmare", "Beat the game on Keter difficulty." },
};

static unsigned char g_have[ACHV_COUNT];

/* the pop-ups (AchievementMsg): slide in from the right, 7 s, slide out; the newest at the bottom */
#define MAX_POP 6
static struct { int id, on, order; float x, t; } g_pop[MAX_POP];
static int g_order;

void achv_reset(void)
{
    memset(g_have, 0, sizeof(g_have));
    memset(g_pop, 0, sizeof(g_pop));
}

int achv_has(int id) { return id >= 0 && id < ACHV_COUNT && g_have[id]; }
const char *achv_name(int id) { return id >= 0 && id < ACHV_COUNT ? k_achv[id][0] : ""; }
const char *achv_desc(int id) { return id >= 0 && id < ACHV_COUNT ? k_achv[id][1] : ""; }

int achv_count(void)
{
    int i, n = 0;
    for (i = 0; i < ACHV_COUNT; i++) n += g_have[i];
    return n;
}

static int g_global[ACHV_COUNT], g_global_read;

static void global_read(void)
{
    char path[600];
    FILE *f;
    int i;
    if (g_global_read) return;
    g_global_read = 1;
    f = fopen(user_path(path, sizeof(path), "achievements.txt"), "r");
    if (!f) return;
    for (i = 0; i < ACHV_COUNT; i++)
        if (fscanf(f, "%d", &g_global[i]) != 1) break;
    fclose(f);
}

int achv_global(int id)
{
    global_read();
    return id >= 0 && id < ACHV_COUNT ? g_global[id] : 0;
}

static void global_add(int id)
{
    char path[600];
    FILE *f;
    int i, bit = 1 << clampi(G.set.difficulty, 0, 2);
    global_read();
    if (g_global[id] & bit) return;
    g_global[id] |= bit;
    f = fopen(user_path(path, sizeof(path), "achievements.txt"), "w");
    if (!f) return;
    for (i = 0; i < ACHV_COUNT; i++) fprintf(f, "%d\n", g_global[i]);
    fclose(f);
}

void achv_global_icon(int id, float x, float y, float size)
{
    int had = g_have[id];
    g_have[id] = achv_global(id) != 0;
    achv_icon(id, x, y, size);
    g_have[id] = had;
}

void achv_give(int id)
{
    int i, slot = 0;
    if (id < 0 || id >= ACHV_COUNT || g_have[id]) return;
    g_have[id] = 1;
    global_add(id);
    plat_log("achievement: %s", k_achv[id][0]);
    for (i = 0; i < MAX_POP; i++) {
        if (!g_pop[i].on) { slot = i; break; }
        if (g_pop[i].order < g_pop[slot].order) slot = i;      /* (full: the oldest goes) */
    }
    g_pop[slot].on = 1;
    g_pop[slot].id = id;
    g_pop[slot].x = 0;
    g_pop[slot].t = 0.001f;
    g_pop[slot].order = ++g_order;
}

static const Tex *g_achv_atlas;
void achv_preload(void) { if (!g_achv_atlas) g_achv_atlas = tex_get("achievements"); }   /* (at the loading screen) */

void achv_icon(int id, float x, float y, float size)
{
#define atlas g_achv_atlas
    int k = (id >= 0 && id < ACHV_COUNT && g_have[id]) ? id : 37;
    float u = (float)(k % 8) / 8.0f, v = (float)(k / 8) / 8.0f;
    if (!atlas) atlas = tex_get("achievements");
    ui_rect(x, y, size, size, col4(0, 0, 0, 255));
    ui_image_uv(atlas, x, y, size, size, u, v, u + 0.125f, v + 0.125f, COL_WHITE);
    ui_frame(x, y, size, size, 1, col4(50, 50, 50, 255));
#undef atlas
}

void achv_popups_draw(float dt)
{
    const float k = 1.5f * 544.0f / 768.0f, w = (float)(int)(264 * k), h = (float)(int)(84 * k), f = dt * 70.0f;
    const Tex *white = img_get("gfx/menu/menuwhite.jpg", TEXF_CLAMP), *black = img_get("gfx/menu/menublack.jpg", TEXF_CLAMP);
    int i, j;
    for (i = 0; i < MAX_POP; i++) {
        float x, y, ix, iy;
        char buf[96];
        if (!g_pop[i].on) continue;
        y = 0.0f;
        for (j = 0; j < MAX_POP; j++)
            if (j != i && g_pop[j].on && g_pop[j].order > g_pop[i].order) y += h;
        x = 960.0f + g_pop[i].x;
        ui_image_uv(white, x, y, w, h, 0, 0, w / 256.0f, h / 256.0f, COL_WHITE);
        ui_image_uv(black, x + 2, y + 2, w - 4, h - 4, 0, 0, (w - 4) / 256.0f, (h - 4) / 256.0f, COL_WHITE);
        ix = x + 10 * k;
        iy = y + 10 * k;
        ui_rect(ix, iy, 64 * k, 64 * k, col4(0, 0, 0, 255));
        achv_icon(g_pop[i].id, ix, iy, 64 * k);
        ui_frame(ix, iy, 64 * k, 64 * k, 1, col4(50, 50, 50, 255));
        snprintf(buf, sizeof(buf), "Achievement Unlocked - %s", k_achv[g_pop[i].id][0]);
        text_draw_wrap(FONT_SMALL, x + 84 * k, iy, w - 94 * k, buf, COL_WHITE, 0);
        if (g_pop[i].t > 0 && g_pop[i].t < 70.0f * 7.0f) {
            g_pop[i].t += f;
            g_pop[i].x = maxf(g_pop[i].x - 4.0f * f, -w);
        } else if (g_pop[i].t >= 70.0f * 7.0f)
            g_pop[i].t = -1;
        else if (g_pop[i].x < 0)
            g_pop[i].x = minf(g_pop[i].x + 4.0f * f, 0.0f);
        else
            g_pop[i].on = 0;
    }
}

void achv_save(Buf *b)
{
    buf_put(b, "ACH1", 4);
    buf_i32(b, ACHV_COUNT);
    buf_put(b, g_have, ACHV_COUNT);
}

void achv_load(Buf *b)
{
    char t[4];
    int n;
    achv_reset();
    if (b->bad || b->pos + 4 > b->n) return;
    buf_get(b, t, 4);
    if (memcmp(t, "ACH1", 4)) { b->pos -= 4; return; }
    n = rd_i32(b);
    if (n < 0 || n > 256) { b->bad = 1; return; }
    {
        unsigned char tmp[256];
        buf_get(b, tmp, (size_t)n);
        memcpy(g_have, tmp, (size_t)(n < ACHV_COUNT ? n : ACHV_COUNT));
    }
}
