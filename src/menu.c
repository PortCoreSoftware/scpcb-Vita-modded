#include "audio.h"
#include "menu.h"
#include "achv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game.h"
#include "save.h"

char menu_new_seed[32];
char menu_new_name[32];
int menu_new_intro = 1;
int menu_new_difficulty = 0;
char menu_load_name[64];

static int g_screen = SCREEN_TITLE, g_prev_screen = SCREEN_TITLE;
static int g_sel;
static float g_time, g_flicker;
static SaveInfo g_saves[64];
static int g_nsaves, g_confirm_delete = -1;
static int g_seed_cursor;
static float g_dead_t;
static const char *const g_diff_names[3] = { "Safe", "Euclid", "Keter" };

/* ---------------------------------------------------------------- config */

void config_load(void)
{
    char path[600], line[256];
    int fpsmode = -1;
    FILE *f = fopen(user_path(path, sizeof(path), "config.txt"), "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '='), *nl;
        if (!eq) continue;
        *eq++ = 0;
        nl = strpbrk(eq, "\r\n");
        if (nl) *nl = 0;
        if (!strcmp(line, "music")) G.set.music_vol = clampf((float)atof(eq), 0, 1);
        else if (!strcmp(line, "sound")) G.set.sfx_vol = clampf((float)atof(eq), 0, 1);
        else if (!strcmp(line, "sensitivity")) G.set.sensitivity = clampf((float)atof(eq), 0, 1);
        else if (!strcmp(line, "invert")) G.set.invert_y = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "hud")) G.set.hud = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "intro")) menu_new_intro = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "fps")) G.set.show_fps = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "bright")) G.set.bright = clampi(atoi(eq), 0, 2);
        else if (!strcmp(line, "blur")) G.set.blur = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "dynres")) G.set.dynres = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "aa")) G.set.aa = clampi(atoi(eq), 0, 2);
        else if (!strcmp(line, "fps30")) G.set.fps30 = atoi(eq) == 1 ? 1 : 2;   /* (0 of older builds: Auto) */
        else if (!strcmp(line, "fpsmode")) fpsmode = clampi(atoi(eq), 0, 2);
        else if (!strcmp(line, "viewdist")) G.set.viewdist = atoi(eq) ? 1 : 0;
    }
    fclose(f);
    audio_set_volumes(G.set.sfx_vol, G.set.music_vol);
    if (fpsmode >= 0) G.set.fps30 = fpsmode;          /* (0 60, 1 30, 2 Auto; fps30= of older builds when absent) */
    plat_set_fps_cap(G.set.fps30 == 1);
}

void config_save(void)
{
    char path[600];
    FILE *f = fopen(user_path(path, sizeof(path), "config.txt"), "w");
    if (!f) return;
    fprintf(f, "music=%.2f\nsound=%.2f\nsensitivity=%.2f\ninvert=%d\nhud=%d\nintro=%d\nfps=%d\nbright=%d\nblur=%d\ndynres=%d\naa=%d\nfpsmode=%d\nviewdist=%d\n",
            G.set.music_vol, G.set.sfx_vol, G.set.sensitivity, G.set.invert_y, G.set.hud, menu_new_intro, G.set.show_fps, G.set.bright,
            G.set.blur, G.set.dynres, G.set.aa, G.set.fps30, G.set.viewdist);
    fclose(f);
}

/* ---------------------------------------------------------------- loading screens */

typedef struct {
    char title[64], image[48];
    char text[4][400];
    int ntext;
    int align_x, align_y;        /* 0 left/top, 1 centre, 2 right/bottom */
    int nobg;
} LoadScreen;

static LoadScreen *g_ls;
static int g_nls, g_cur_ls = -1, g_ls_text;

static void ls_load(void)
{
    char path[600], *buf, *p;
    size_t size;
    buf = (char *)file_read_all(data_path(path, sizeof(path), "loadingscreens/loadingscreens.ini"), &size);
    if (!buf) return;
    g_ls = (LoadScreen *)calloc(64, sizeof(LoadScreen));
    p = buf;
    while (p && *p) {
        char *nl = strchr(p, '\n'), *eq;
        if (nl) *nl = 0;
        if (*p == '[' && g_nls < 64) {
            char *e = strchr(p, ']');
            if (e) *e = 0;
            str_copy(g_ls[g_nls].title, p + 1, sizeof(g_ls[0].title));
            g_ls[g_nls].align_x = g_ls[g_nls].align_y = 1;
            g_nls++;
        } else if (g_nls > 0 && (eq = strchr(p, '='))) {
            LoadScreen *l = &g_ls[g_nls - 1];
            char *k = p, *v = eq + 1, *ke = eq;
            while (ke > k && ke[-1] == ' ') ke--;
            *ke = 0;
            while (*v == ' ') v++;
            {
                char *ve = v + strlen(v);
                while (ve > v && (ve[-1] == '\r' || ve[-1] == ' ')) *--ve = 0;
            }
            if (!strcmp(k, "image path")) str_copy(l->image, v, sizeof(l->image));
            else if (!strncmp(k, "text", 4) && l->ntext < 4) str_copy(l->text[l->ntext++], v, sizeof(l->text[0]));
            else if (!strcmp(k, "align x")) l->align_x = !strcmp(v, "left") ? 0 : (!strcmp(v, "right") ? 2 : 1);
            else if (!strcmp(k, "align y")) l->align_y = !strcmp(v, "top") ? 0 : (!strcmp(v, "bottom") ? 2 : 1);
            else if (!strcmp(k, "disablebackground")) l->nobg = !strcmp(v, "true");
        }
        p = nl ? nl + 1 : NULL;
    }
    free(buf);
    plat_log("menu: %d loading screens", g_nls);
}

void loading_pick(void)
{
    if (!g_ls) ls_load();
    if (!g_nls) return;
    g_cur_ls = (int)(plat_time() * 1000.0) % g_nls;
    g_ls_text = g_ls[g_cur_ls].ntext ? (int)(plat_time() * 777.0) % g_ls[g_cur_ls].ntext : 0;
}

/* RowText centred: each line of the wrapped text around cx */
static void text_centred(int font, float cx, float y, float w, const char *s)
{
    char line[256];
    while (*s) {
        int n = 0, last = 0;
        while (s[n] && n < (int)sizeof(line) - 1) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (text_width(font, line) > w && last) { n = last; break; }
            if (s[n] == ' ') last = n;
            n++;
        }
        line[n] = 0;
        text_draw(font, cx + 1, y + 1, line, col4(0, 0, 0, 255), 1);
        text_draw(font, cx, y, line, COL_WHITE, 1);
        y += text_height(font) + 2;
        s += n;
        if (*s == ' ') s++;
    }
}

void loading_draw(int percent)
{
    char buf[64];
    static const Tex *seg;
    const float k = 544.0f / 1024.0f / 0.75f;
    int i;
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    static int top;
    if (percent <= 5) { top = 0; snd_get("Horror/Horror8"); }
    if (percent < top) percent = top;
    top = percent;
    ui_begin();
    if (!seg) seg = img_get("gfx/BlinkMeter.png", TEXF_NOMIP | TEXF_CLAMP);
    if (g_cur_ls >= 0 && g_cur_ls < g_nls) {
        const LoadScreen *l = &g_ls[g_cur_ls];
        char rel[96];
        const Tex *img;
        float w, h, x, y;
        if (!l->nobg) ui_image(img_get("loadingscreens/loadingback.jpg", TEXF_NOMIP | TEXF_CLAMP), 0, 0, 960, 544, COL_WHITE);
        snprintf(rel, sizeof(rel), "loadingscreens/%s", l->image);
        str_lower(rel + 15);
        img = img_get(rel, TEXF_NOMIP | TEXF_CLAMP);
        w = (float)img->w * k;
        h = (float)img->h * k;
        x = l->align_x == 0 ? 0 : (l->align_x == 2 ? 960 - w : (960 - w) / 2);
        y = l->align_y == 0 ? 0 : (l->align_y == 2 ? 544 - h : (544 - h) / 2);
        ui_image(img, x, y, w, h, COL_WHITE);
        text_centred(FONT_MENU, 480, 352 - text_height(FONT_MENU) * 0.5f, 900, l->title);
        if (l->ntext) g_ls_text = clampi(percent * l->ntext / 101, 0, l->ntext - 1);
        if (l->ntext) text_centred(FONT_MSG, 480, 392, 400, l->text[g_ls_text]);
    }
    ui_frame(330, 202, 304, 20, 1, COL_WHITE);
    for (i = 0; i < 30 * percent / 100; i++) ui_image(seg, 333 + 10.0f * (float)i, 205, 8, 14, COL_WHITE);
    snprintf(buf, sizeof(buf), "LOADING - %d %%", percent);
    text_centred(FONT_MSG, 480, 172 - 7, 400, buf);
    if (percent >= 100) text_centred(FONT_MSG, 480, 500, 600, "PRESS ANY KEY TO CONTINUE");
    ui_end();
}

/* ---------------------------------------------------------------- widgets */

/* the touch screen: a finger that went down this frame inside the box */
static int tapped(float x, float y, float w, float h)
{
    float tx, ty;
    if (!G.in.touch_down || G.in.ntouch <= 0) return 0;
    tx = G.in.tx[0];
    ty = G.in.ty[0];
    ui_to_local(&tx, &ty);
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}

/* returns 1 when it is tapped */
static int button(float x, float y, float w, float h, const char *text, int selected)
{
    static const Tex *white, *black;
    if (!white) {
        white = img_get("gfx/menu/menuwhite.jpg", TEXF_CLAMP);
        black = img_get("gfx/menu/menublack.jpg", TEXF_CLAMP);
    }
    ui_image_uv(white, x, y, w, h, 0, 0, w / 256.0f, h / 256.0f, COL_WHITE);
    ui_image_uv(black, x + 3, y + 3, w - 6, h - 6, 0, 0, (w - 6) / 256.0f, (h - 6) / 256.0f, selected ? col4(90, 90, 90, 255) : COL_WHITE);
    {
        const int f = text_width(FONT_MENU, text) <= w - 8 ? FONT_MENU : text_width(FONT_MED, text) <= w - 8 ? FONT_MED : (text_width(FONT_MSG, text) <= w - 4 ? FONT_MSG : FONT_TINY);    /* (narrow buttons) */
        text_draw(f, x + w / 2, y + h / 2 - text_height(f) * 0.5f - 1, text, selected ? col4(255, 255, 255, 255) : col4(200, 200, 200, 255), 1);
    }
    if (!tapped(x, y, w, h)) return 0;
    snd_play(snd_get("Interact/Button"), 1.0f, 0, 0);
    return 1;
}

/* a "Back" button for the touch screen (Circle does the same) */
static int back_button(float x, float y) { return button(x, y, 110, 36, "Back", 0); }

/* "<" and ">" around an option's value: -1 / 1 when one is tapped */
static int arrows(float x0, float x1, float y, int selected)
{
    Col c = selected ? COL_WHITE : col4(110, 110, 110, 255);
    text_draw(FONT_MED, x0, y, "<", c, 1);
    text_draw(FONT_MED, x1, y, ">", c, 1);
    if (tapped(x0 - 24, y - 8, 48, 40)) return -1;
    if (tapped(x1 - 24, y - 8, 48, 40)) return 1;
    return 0;
}

static void hint(const char *t) { text_draw(FONT_SMALL, 480, 518, t, col4(170, 170, 170, 255), 1); }

static int nav(int n)
{
    unsigned p = G.in.pressed;
    static float rep;
    float ly = G.in.ly;
    if (p & BTN_UP) g_sel = (g_sel + n - 1) % n;
    if (p & BTN_DOWN) g_sel = (g_sel + 1) % n;
    if (fabsf(ly) > 0.6f) {
        rep -= G.dt;
        if (rep <= 0) { g_sel = (g_sel + n + (ly > 0 ? 1 : -1)) % n; rep = 0.22f; }
    } else
        rep = 0;
    /* touch: buttons are 52 px tall from y = 170 */
    return (p & BTN_CROSS) != 0;
}

static int lr(void)
{
    unsigned p = G.in.pressed;
    if (p & BTN_LEFT) return -1;
    if (p & BTN_RIGHT) return 1;
    return 0;
}

static void background(void)
{
    static const Tex *back, *b173, *text;
    if (!back) {
        back = img_get("gfx/menu/back.jpg", TEXF_CLAMP | TEXF_NOMIP);
        b173 = img_get("gfx/menu/173back.jpg", TEXF_CLAMP | TEXF_NOMIP);
        text = img_get("gfx/menu/scptext.jpg", TEXF_CLAMP | TEXF_NOMIP);
    }
    ui_image(back, 0, 0, 960, 544, COL_WHITE);
    g_flicker -= G.dt;
    if (g_flicker < 0) g_flicker = Rnd(0.05f, 3.0f);
    ui_blend_add(1);
    if (g_flicker > 0.12f) ui_image(b173, 960 - (float)b173->w * 0.8f, 544 - (float)b173->h * 0.8f, (float)b173->w * 0.8f,
                                    (float)b173->h * 0.8f, COL_WHITE);
    ui_image(text, 480 - (float)text->w * 0.354f, 533 - (float)text->h * 0.708f, (float)text->w * 0.708f, (float)text->h * 0.708f, COL_WHITE);
    ui_blend_add(0);
}

#define SC (544.0f / 1024.0f)

static void frame(float x, float y, float w, float h)
{
    const Tex *white = img_get("gfx/menu/menuwhite.jpg", TEXF_CLAMP), *black = img_get("gfx/menu/menublack.jpg", TEXF_CLAMP);
    ui_image_uv(white, x, y, w, h, 0, 0, w / 256.0f, h / 256.0f, COL_WHITE);
    ui_image_uv(black, x + 2, y + 2, w - 4, h - 4, 0, 0, (w - 4) / 256.0f, (h - 4) / 256.0f, COL_WHITE);
}

static int tick(float x, float y, int on)
{
    frame(x, y, 20 * SC + 4, 20 * SC + 4);
    if (on) ui_rect(x + 4, y + 4, 20 * SC - 4, 20 * SC - 4, col4(200, 200, 200, 255));
    return tapped(x - 8, y - 8, 30, 30);
}

static int header(const char *title)
{
    frame(159 * SC, 286 * SC, 400 * SC, 70 * SC);
    text_draw(FONT_MENU, 359 * SC, 321 * SC - text_height(FONT_MENU) * 0.5f, title, COL_WHITE, 1);
    return button(579 * SC, 286 * SC, 160 * SC, 70 * SC, "BACK", 0);
}

static Col pick(int on) { return on ? COL_WHITE : col4(150, 150, 150, 255); }

/* ---------------------------------------------------------------- screens */

void menu_init(void)
{
    loading_pick();
    map_random_seed(menu_new_seed, 10);
    str_copy(menu_new_name, "untitled", sizeof(menu_new_name));
}

void menu_open(int screen)
{
    g_prev_screen = g_screen;
    g_screen = screen;
    g_sel = 0;
    g_confirm_delete = -1;
    g_dead_t = 0;
    if (screen == SCREEN_LOAD) g_nsaves = save_list(g_saves, 64);
    if (screen == SCREEN_NEW) { map_random_seed(menu_new_seed, 10); g_seed_cursor = 0; }
}

int menu_screen(void) { return g_screen; }

static int global_screen(void)
{
    char buf[96];
    int i, n = 0;
    for (i = 0; i < ACHV_COUNT; i++) n += achv_global(i) != 0;
    ui_image(img_get("gfx/menu/back.jpg", TEXF_CLAMP | TEXF_NOMIP), 0, 0, 960, 544, COL_WHITE);
    frame(40, 20, 880, 500);
    snprintf(buf, sizeof(buf), "ACHIEVEMENTS  %d/%d", n, ACHV_COUNT);
    text_draw(FONT_MED, 480, 40, buf, COL_WHITE, 1);
    g_sel = clampi(g_sel, 0, ACHV_COUNT - 1);
    if (G.in.pressed & BTN_LEFT) g_sel = (g_sel + ACHV_COUNT - 1) % ACHV_COUNT;
    if (G.in.pressed & BTN_RIGHT) g_sel = (g_sel + 1) % ACHV_COUNT;
    if ((G.in.pressed & BTN_UP) && g_sel >= 10) g_sel -= 10;
    if ((G.in.pressed & BTN_DOWN) && g_sel + 10 < ACHV_COUNT) g_sel += 10;
    for (i = 0; i < ACHV_COUNT; i++) {
        float x = 93.0f + 79.0f * (float)(i % 10), y = 80.0f + 74.0f * (float)(i / 10);
        if (tapped(x, y, 64, 64)) g_sel = i;
        achv_global_icon(i, x, y, 64);
        if (i == g_sel) ui_frame(x - 3, y - 3, 70, 70, 2, col4(255, 0, 0, 255));
    }
    i = achv_global(g_sel);
    text_draw(FONT_MED, 480, 385, i ? achv_name(g_sel) : "???", COL_WHITE, 1);
    if (i) text_draw(FONT_SMALL, 480, 415, achv_desc(g_sel), COL_WHITE, 1);
    snprintf(buf, sizeof(buf), "Safe %s   Euclid %s   Keter %s", i & 1 ? "YES" : "-", i & 2 ? "YES" : "-", i & 4 ? "YES" : "-");
    text_draw(FONT_SMALL, 480, 445, buf, col4(200, 200, 200, 255), 1);
    if (button(420, 470, 120, 40, "BACK", 0) || (G.in.pressed & BTN_CIRCLE)) menu_open(SCREEN_TITLE);
    return MENU_NONE;
}

static int title_screen(void)
{
    static const char *const items[5] = { "NEW GAME", "LOAD GAME", "OPTIONS", "ACHIEVEMENTS", "QUIT" };
    static const char *const quotes[] = {
        "DON'T BLINK", "Secure. Contain. Protect.", "Sometimes we would have had time to scream.", "NIL", "NO",
        "black white black white black white gray", "Stone does not care", "9341", "It controls the doors",
        "It has taken over everything", "The spiral is growing" };
    static const Tex *back, *b173, *logo;
    static float quote_t = 4.0f, qx, qy;
    static int quote;
    const float s = 544.0f / 1024.0f, k = s / 0.75f;    /* MenuScale; the data's pictures are 0.75 of the PC's */
    int i, act = MENU_NONE, tap = 0;
    if (!back) {
        back = img_get("gfx/menu/back.jpg", TEXF_CLAMP | TEXF_NOMIP);
        b173 = img_get("gfx/menu/173back.jpg", TEXF_CLAMP | TEXF_NOMIP);
        logo = img_get("gfx/menu/scptext.jpg", TEXF_CLAMP | TEXF_NOMIP);
    }
    ui_image(back, 0, 0, 960, 544, COL_WHITE);
    g_flicker -= G.dt;
    if (g_flicker < 0) g_flicker = Rnd(0.05f, 3.0f);
    if (g_flicker > 0.12f) ui_image(b173, 960 - (float)b173->w * k, 544 - (float)b173->h * k, (float)b173->w * k, (float)b173->h * k, COL_WHITE);
    quote_t -= G.dt;
    if (quote_t < 0) {
        quote_t = Rnd(10.0f, 12.0f);
        quote = Rand(0, (int)(sizeof(quotes) / sizeof(quotes[0])) - 1);
        qx = Rnd(700, 1000) * s;
        qy = Rnd(100, 600) * s;
    }
    if (qx > 0 && quote_t < 0.4f) text_draw(FONT_MSG, qx + (float)Rand(-3, 3), qy + (float)Rand(-3, 3), quotes[quote], col4(50, 50, 50, 255), 1);
    ui_blend_add(1);
    ui_image(logo, 480 - (float)logo->w * k * 0.5f, 544 - 20.0f * s - (float)logo->h * k, (float)logo->w * k, (float)logo->h * k, COL_WHITE);
    ui_blend_add(0);
    ui_image_uv(img_get("gfx/menu/menuwhite.jpg", TEXF_CLAMP), 985 * s, 407 * s, 960 - 1240 * s + 300, 7 * s,
                0, 5 / 256.0f, 1.0f, (5 + 7 * s) / 256.0f, COL_WHITE);
    for (i = 0; i < 5; i++)
        if (button(159 * s, (286 + 100 * i) * s, 400 * s, 70 * s, items[i], g_sel == i)) { g_sel = i; tap = 1; }
    if (nav(5) || tap) {
        if (g_sel == 0) menu_open(SCREEN_NEW);
        else if (g_sel == 1) menu_open(SCREEN_LOAD);
        else if (g_sel == 2) menu_open(SCREEN_OPTIONS);
        else if (g_sel == 3) menu_open(SCREEN_GACHV);
        else act = MENU_EXIT_APP;
    }
    text_draw(FONT_MSG, 950, 526, "v1.3.11", col4(150, 150, 150, 255), 2);
    return act;
}

static int new_screen(void)
{
    int i, d = lr();
    char buf[96];
    static const char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    const float x = 160 * SC, y = 376 * SC;
    int back;
    background();
    ui_transform(1.45f, 133.0f, -211.0f);
    back = header("NEW GAME");
    frame(x, y, 580 * SC, 330 * SC);
    text_draw(FONT_MSG, x + 20 * SC, y + 30 * SC, "Map seed:", pick(g_sel == 0), 0);
    frame(x + 150 * SC, y + 20 * SC, 260 * SC, 36 * SC);
    text_draw(FONT_MSG, x + 160 * SC, y + 30 * SC, menu_new_seed, COL_WHITE, 0);
    if (tapped(x, y + 10 * SC, 420 * SC, 50 * SC)) g_sel = 0;
    text_draw(FONT_MSG, x + 20 * SC, y + 90 * SC, "Enable intro sequence:", pick(g_sel == 1), 0);
    if (tick(x + 340 * SC, y + 90 * SC, menu_new_intro)) { g_sel = 1; menu_new_intro = !menu_new_intro; }
    text_draw(FONT_MSG, x + 20 * SC, y + 140 * SC, "Difficulty:", pick(g_sel == 2), 0);
    for (i = 0; i < 3; i++) {
        float ty = y + (180 + 34 * i) * SC;
        if (tick(x + 20 * SC, ty, menu_new_difficulty == i)) { g_sel = 2; menu_new_difficulty = i; }
        text_draw(FONT_MSG, x + 60 * SC, ty, g_diff_names[i], i == 0 ? col4(120, 150, 50, 255) : (i == 1 ? col4(200, 200, 0, 255) : col4(200, 0, 0, 255)), 0);
    }
    frame(x + 150 * SC, y + 165 * SC, 410 * SC, 150 * SC);
    if (g_sel == 0) {
        float cx = x + 160 * SC + text_width(FONT_MSG, "M") * (float)g_seed_cursor;
        ui_rect(cx, y + 50 * SC, text_width(FONT_MSG, "M"), 2, COL_WHITE);
        if (d) g_seed_cursor = clampi(g_seed_cursor + d, 0, 14);
        if (G.in.pressed & (BTN_R)) {
            int len = (int)strlen(menu_new_seed), k;
            const char *c;
            while (len <= g_seed_cursor && len < 15) { menu_new_seed[len++] = '0'; menu_new_seed[len] = 0; }
            c = strchr(chars, menu_new_seed[g_seed_cursor]);
            k = c ? (int)(c - chars) : 0;
            menu_new_seed[g_seed_cursor] = chars[(k + 1) % (int)(sizeof(chars) - 1)];
        }
        if (G.in.pressed & BTN_L) {
            int len = (int)strlen(menu_new_seed);
            if (g_seed_cursor < len && len > 1) { memmove(menu_new_seed + g_seed_cursor, menu_new_seed + g_seed_cursor + 1, (size_t)(len - g_seed_cursor)); }
        }
        if (G.in.pressed & BTN_TRIANGLE) map_random_seed(menu_new_seed, 10);
        if (G.in.text_key >= 32 && G.in.text_key < 127) {
            int len = (int)strlen(menu_new_seed);
            if (len < 15) { menu_new_seed[len] = (char)G.in.text_key; menu_new_seed[len + 1] = 0; }
        } else if (G.in.text_key == 8) {
            int len = (int)strlen(menu_new_seed);
            if (len) menu_new_seed[len - 1] = 0;
        }
    }
    if (g_sel == 1 && d) menu_new_intro = !menu_new_intro;
    if (g_sel == 2 && d) menu_new_difficulty = (menu_new_difficulty + 3 + d) % 3;
    {
        static const char *const desc[3] = {
            "The game can be saved any time. However, as in the case of SCP Objects, a Safe classification does not mean that handling it does not pose a threat.",
            "In Euclid difficulty, saving is only allowed at specific locations marked by lit up computer screens. Euclid-class objects are inherently unpredictable, so that reliable containment is not always possible.",
            "Keter means that the game is deleted when you die. Keter-class objects are highly hazardous and difficult to contain." };
        text_draw_wrap(FONT_TINY, x + 160 * SC, y + 172 * SC, 395 * SC, desc[menu_new_difficulty], col4(200, 200, 200, 255), 0);
    }
    {
        int start = 0;
        for (i = 0; i < 1; i++) start = button(x + 420 * SC, y + 350 * SC, 160 * SC, 70 * SC, "START", g_sel == 3);
        if (start) g_sel = 3;
        nav(4);
        ui_transform(1.0f, 0, 0);
        hint("Up/Down select   Left/Right change   " BI_R " next character   " BI_L " delete   " BI_TRIANGLE " random seed   " BI_CIRCLE " back");
        if ((G.in.pressed & BTN_CIRCLE) || back) { menu_open(SCREEN_TITLE); return MENU_NONE; }
        if (g_sel == 3 && ((G.in.pressed & BTN_CROSS) || start)) {
            if (!menu_new_seed[0]) map_random_seed(menu_new_seed, 10);
            config_save();
            return MENU_NEW_GAME;
        }
    }
    return MENU_NONE;
}

/* where the load page goes back to: the pause menu it was opened from, or the title */
static int load_back(void) { return G.w && g_prev_screen == SCREEN_PAUSE ? SCREEN_PAUSE : SCREEN_TITLE; }

static int load_screen(void)
{
    int i, page, pages, act = MENU_NONE, load = 0, back;
    char buf[160];
    const float x = 160 * SC, y = 376 * SC;
    background();
    ui_transform(1.45f, 133.0f, -211.0f);
    back = header("LOAD GAME");
    frame(x, y, 580 * SC, g_nsaves ? 500 * SC : 296 * SC);
    if ((G.in.pressed & BTN_CIRCLE && g_confirm_delete < 0) || back) { menu_open(load_back()); return MENU_NONE; }
    if (!g_nsaves) {
        text_draw(FONT_MSG, x + 20 * SC, y + 20 * SC, "No saved games.", COL_WHITE, 0);
        return MENU_NONE;
    }
    if (g_confirm_delete < 0) nav(g_nsaves);
    page = g_sel / 5;
    pages = (g_nsaves + 4) / 5;
    for (i = page * 5; i < g_nsaves && i < page * 5 + 5; i++) {
        const SaveInfo *s = &g_saves[i];
        float ry = y + (20 + 80 * (i % 5)) * SC;
        int mins = (int)(s->playtime / 60.0f);
        frame(x + 20 * SC, ry, 540 * SC, 70 * SC);
        text_draw(FONT_SMALL, x + 40 * SC, ry + 8 * SC, s->name, pick(i == g_sel), 0);
        snprintf(buf, sizeof(buf), "%s  %dh %02dm  %s", s->date, mins / 60, mins % 60, g_diff_names[clampi(s->difficulty, 0, 2)]);
        text_draw(FONT_SMALL, x + 40 * SC, ry + 40 * SC, buf, pick(i == g_sel), 0);
        if (button(x + 300 * SC, ry + 8 * SC, 100 * SC, 30 * SC, "Load", i == g_sel) && g_confirm_delete < 0) { g_sel = i; load = 1; }
        if (button(x + 420 * SC, ry + 8 * SC, 100 * SC, 30 * SC, "Delete", 0) && g_confirm_delete < 0) { g_sel = i; g_confirm_delete = i; return MENU_NONE; }
    }
    if (button(x, y + 510 * SC, 50 * SC, 55 * SC, "<", 0) && page > 0) g_sel = (page - 1) * 5;
    frame(x + 50 * SC, y + 510 * SC, 480 * SC, 55 * SC);
    snprintf(buf, sizeof(buf), "Page %d/%d", page + 1, pages);
    text_draw(FONT_MSG, x + 290 * SC, y + 525 * SC, buf, COL_WHITE, 1);
    if (button(x + 530 * SC, y + 510 * SC, 50 * SC, 55 * SC, ">", 0) && page + 1 < pages) g_sel = (page + 1) * 5;
    if (g_confirm_delete >= 0) {
        const float bx = 240 * SC, by = 476 * SC;
        int yes, no;
        frame(bx, by, 420 * SC, 200 * SC);
        text_draw_wrap(FONT_SMALL, bx + 20 * SC, by + 20 * SC, 380 * SC, "Are you sure you want to delete this save?", COL_WHITE, 0);
        yes = button(bx + 50 * SC, by + 150 * SC, 100 * SC, 30 * SC, "Yes", 0);
        no = button(bx + 250 * SC, by + 150 * SC, 100 * SC, 30 * SC, "No", 0);
        if ((G.in.pressed & BTN_CROSS) || yes) {
            save_delete(g_saves[g_confirm_delete].name);
            g_nsaves = save_list(g_saves, 64);
            g_confirm_delete = -1;
            g_sel = 0;
        } else if ((G.in.pressed & BTN_CIRCLE) || no)
            g_confirm_delete = -1;
        return MENU_NONE;
    }
    if ((G.in.pressed & BTN_CROSS) || load) { str_copy(menu_load_name, g_saves[g_sel].name, sizeof(menu_load_name)); act = MENU_LOAD_GAME; }
    if (G.in.pressed & BTN_TRIANGLE) g_confirm_delete = g_sel;
    return act;
}

static int options_screen(int in_game)
{
    static const char *const tabs[4] = { "GRAPHICS", "AUDIO", "CONTROLS", "ADVANCED" };
    static const int rows[4][5] = { { 8, 7, 10, 6, -1 }, { 0, 1, -1 }, { 2, 3, -1 }, { 4, 5, 9, -1 } };
    static const char *const labels[11] = { "Music volume", "Sound volume", "Mouse sensitivity", "Invert mouse Y", "Show HUD",
        "Show FPS", "Blur effect", "Adaptive resolution", "Anti-aliasing", "Framelimit", "Full view distance" };
    static int tab, row;
    int d = lr(), i, n = 0, back;
    const float x = 160 * SC, y = 376 * SC;
    if (!in_game) background();
    else ui_rect(0, 0, 960, 544, col4(0, 0, 0, 160));
    ui_transform(1.45f, 133.0f, -211.0f);
    back = header("OPTIONS");
    frame(x, y, 580 * SC, 60 * SC);
    for (i = 0; i < 4; i++)
        if (button(x + (8 + 142 * i) * SC, y + 12 * SC, 138 * SC, 36 * SC, tabs[i], tab == i)) { tab = i; row = 0; }
    if (G.in.pressed & BTN_L) { tab = (tab + 3) % 4; row = 0; }
    if (G.in.pressed & BTN_R) { tab = (tab + 1) % 4; row = 0; }
    while (rows[tab][n] >= 0) n++;
    if (G.in.pressed & BTN_UP) row = (row + n - 1) % n;
    if (G.in.pressed & BTN_DOWN) row = (row + 1) % n;
    row = clampi(row, 0, n - 1);
    g_sel = rows[tab][row];
    frame(x, y + 70 * SC, 580 * SC, 330 * SC);
    for (i = 0; i < n; i++) {
        const int o = rows[tab][i];
        const float ry = y + (95 + 60 * i) * SC, cx = x + 310 * SC;
        char val[32];
        text_draw(FONT_MSG, x + 20 * SC, ry, labels[o], pick(i == row), 0);
        if (o == 3 || o == 4 || o == 5 || o == 6 || o == 7 || o == 10) {
            int on = o == 3 ? G.set.invert_y : o == 4 ? G.set.hud : o == 5 ? G.set.show_fps : o == 6 ? G.set.blur : o == 7 ? G.set.dynres : G.set.viewdist;
            if (tick(cx, ry, on)) { row = i; g_sel = o; d = 1; }
            if (i == row && (G.in.pressed & BTN_CROSS)) d = 1;
        } else {
            if (o <= 2) snprintf(val, sizeof(val), "%.0f%%", (o == 0 ? G.set.music_vol : o == 1 ? G.set.sfx_vol : G.set.sensitivity) * 100.0f);
            else if (o == 8) snprintf(val, sizeof(val), "%s%s", G.set.aa == 0 ? "Off" : G.set.aa == 1 ? "2x" : "4x", G.set.aa != plat_aa() ? " (restart)" : "");
            else snprintf(val, sizeof(val), "%s", G.set.fps30 == 2 ? "Auto" : G.set.fps30 ? "30" : "60");
            if (button(cx, ry - 2, 40 * SC, 30 * SC, "<", 0)) { row = i; g_sel = o; d = -1; }
            text_draw(FONT_MSG, cx + 140 * SC, ry, val, COL_WHITE, 1);
            if (button(cx + 240 * SC, ry - 2, 40 * SC, 30 * SC, ">", 0)) { row = i; g_sel = o; d = 1; }
        }
    }
    if (d) {
        switch (g_sel) {
        case 0: G.set.music_vol = clampf(G.set.music_vol + 0.1f * (float)d, 0, 1); break;
        case 1: G.set.sfx_vol = clampf(G.set.sfx_vol + 0.1f * (float)d, 0, 1); break;
        case 2: G.set.sensitivity = clampf(G.set.sensitivity + 0.1f * (float)d, 0, 1); break;
        case 3: G.set.invert_y = !G.set.invert_y; break;
        case 4: G.set.hud = !G.set.hud; break;
        case 5: G.set.show_fps = !G.set.show_fps; break;
        case 6: G.set.blur = !G.set.blur; break;
        case 7: G.set.dynres = !G.set.dynres; break;
        case 8: G.set.aa = (G.set.aa + 3 + d) % 3; break;
        case 9: G.set.fps30 = (G.set.fps30 + 3 + d) % 3; plat_set_fps_cap(G.set.fps30 == 1); break;   /* (Auto: from 60) */
        case 10: G.set.viewdist = !G.set.viewdist; break;
        }
        audio_set_volumes(G.set.sfx_vol, G.set.music_vol);
    }
    if ((G.in.pressed & BTN_CIRCLE) || back) {
        config_save();
        menu_open(in_game ? SCREEN_PAUSE : SCREEN_TITLE);
    }
    return MENU_NONE;
}

#define MS (544.0f / 1024.0f)
#define PANEL_X (480.0f - 300.0f * MS + 132.0f * MS)
#define PANEL_Y (272.0f - 300.0f * MS + 122.0f * MS)

/* the panel, its title and the three lines about the game */
static void menu_panel(const char *title)
{
    static const Tex *bg;
    char buf[160];
    const float x = PANEL_X, y = PANEL_Y;
    if (!bg) bg = img_get("gfx/menu/pausemenu.jpg", TEXF_CLAMP | TEXF_NOMIP);
    ui_image(bg, 480.0f - 300.0f * MS, 272.0f - 300.0f * MS, 600.0f * MS, 600.0f * MS, COL_WHITE);
    text_draw(FONT_MENU, x, y - 77.0f * MS - text_height(FONT_MENU) * 0.5f, title, COL_WHITE, 0);
    snprintf(buf, sizeof(buf), "Difficulty: %s", g_diff_names[clampi(G.set.difficulty, 0, 2)]);
    text_draw(FONT_MSG, x, y - 4, buf, COL_WHITE, 0);
    snprintf(buf, sizeof(buf), "Save: %s", G.save_name);
    text_draw(FONT_MSG, x, y + 9, buf, COL_WHITE, 0);
    snprintf(buf, sizeof(buf), "Map seed: %s", G.seed);
    text_draw(FONT_MSG, x, y + 22, buf, COL_WHITE, 0);
}

static int pause_screen(void)
{
    const char *items[5] = { "Resume", "Load Game", "Achievements", "Options", "Quit to Menu" };
    int i, act = MENU_NONE, tap = 0;
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 120));
    ui_transform(1.65f, 480.0f * -0.65f, 272.0f * -0.65f);
    menu_panel("PAUSED");
    if (G.set.difficulty == 2) items[1] = "Save & Quit";       /* (Keter: SAVEONQUIT) */
    for (i = 0; i < 5; i++)
        if (button(PANEL_X, PANEL_Y + (75.0f + 75.0f * (float)i) * MS, 390 * MS, 60 * MS, items[i], g_sel == i)) { g_sel = i; tap = 1; }
    if (nav(5) || tap) {
        switch (g_sel) {
        case 0: act = MENU_RESUME; break;
        case 1: if (G.set.difficulty == 2) act = MENU_SAVE; else menu_open(SCREEN_LOAD); break;
        case 2: menu_open(SCREEN_ACHV); break;
        case 3: menu_open(SCREEN_OPTIONS); break;
        default: act = MENU_QUIT_TO_TITLE; break;
        }
    }
    if (G.in.pressed & (BTN_CIRCLE | BTN_START)) act = MENU_RESUME;
    return act;
}

/* the pause menu's achievements: all 37 icons at once (the game pages 12 at a time), the selected one's
 * name and description below */
static int achv_screen(void)
{
    static const Tex *bg;
    char buf[64];
    int i, cols = 10;
    unsigned p = G.in.pressed;
    if (!bg) bg = img_get("gfx/menu/pausemenu.jpg", TEXF_CLAMP | TEXF_NOMIP);
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 170));
    text_draw(FONT_BIG, 480, 60, "ACHIEVEMENTS", COL_WHITE, 1);
    snprintf(buf, sizeof(buf), "%d / %d unlocked", achv_count(), ACHV_COUNT);
    text_draw(FONT_SMALL, 480, 112, buf, col4(200, 200, 200, 255), 1);
    if (p & BTN_LEFT) g_sel = (g_sel + ACHV_COUNT - 1) % ACHV_COUNT;
    if (p & BTN_RIGHT) g_sel = (g_sel + 1) % ACHV_COUNT;
    if (p & BTN_UP) g_sel = g_sel - cols >= 0 ? g_sel - cols : g_sel;
    if (p & BTN_DOWN) g_sel = g_sel + cols < ACHV_COUNT ? g_sel + cols : g_sel;
    for (i = 0; i < ACHV_COUNT; i++) {
        float x = 480.0f - (float)cols * 76.0f / 2.0f + 6.0f + (float)(i % cols) * 76.0f, y = 146.0f + (float)(i / cols) * 76.0f;
        achv_icon(i, x, y, 64);
        if (tapped(x - 6, y - 6, 76, 76)) g_sel = i;
        if (i == g_sel) ui_frame(x - 4, y - 4, 72, 72, 3, col4(255, 255, 255, 255));
    }
    text_draw(FONT_MED, 480, 456, achv_name(g_sel), achv_has(g_sel) ? COL_WHITE : col4(130, 130, 130, 255), 1);
    text_draw(FONT_SMALL, 480, 486, achv_desc(g_sel), achv_has(g_sel) ? col4(200, 200, 200, 255) : col4(110, 110, 110, 255), 1);
    if ((p & (BTN_CIRCLE | BTN_CROSS)) || back_button(40, 40)) { menu_open(SCREEN_PAUSE); g_sel = 2; }
    hint("D-pad choose   " BI_CIRCLE " back   (or tap)");
    (void)bg;
    return MENU_NONE;
}

static int dead_screen(void)
{
    int act = MENU_NONE, tap = 0, d = lr();
    const int keter = G.set.difficulty == 2;
    const int load = !keter && G.run_has_save && save_exists(G.save_name);
    char buf[160];
    float fade;
    g_dead_t += G.dt;
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 255));
    ui_transform(1.65f, 480.0f * -0.65f, 272.0f * -0.65f);
    menu_panel("YOU DIED");
    if (G.pl.death_msg[0]) text_draw_wrap(FONT_MSG, PANEL_X, PANEL_Y + 10 + 264 * MS, 390 * MS, G.pl.death_msg, COL_WHITE, 0);
    if (keter) g_sel = 1;
    if (!keter && button(PANEL_X, PANEL_Y + 10 + 104 * MS, 390 * MS, 60 * MS, load ? "Load Game" : "Restart", g_sel == 0)) { g_sel = 0; tap = 1; }
    if (button(PANEL_X, PANEL_Y + 10 + 184 * MS, 390 * MS, 60 * MS, "Quit to Menu", g_sel == 1)) { g_sel = 1; tap = 1; }
    ui_transform(1.0f, 0, 0);
    /* the panel fades in, and takes no input until it has (a press meant for the game does not skip it) */
    fade = 1.0f - g_dead_t / 0.8f;
    if (fade > 0) {
        ui_rect(0, 0, 960, 544, col4(0, 0, 0, (int)(minf(fade, 1.0f) * 255.0f)));
        return MENU_NONE;
    }
    if (d && !keter) g_sel = d < 0 ? 0 : 1;
    if (nav(2) || tap) act = (g_sel == 0 && !keter) ? MENU_RETRY : MENU_QUIT_TO_TITLE;
    return act;
}

int menu_frame(float dt)
{
    int act = MENU_NONE;
    g_time += dt;
    ui_begin();
    if (G.in.pressed & (BTN_CROSS | BTN_CIRCLE)) snd_play(snd_get("Interact/Button"), 1.0f, 0, 0);
    switch (g_screen) {
    case SCREEN_TITLE: act = title_screen(); break;
    case SCREEN_NEW: act = new_screen(); break;
    case SCREEN_LOAD:
        if (G.w && g_prev_screen == SCREEN_PAUSE && (G.in.pressed & BTN_CIRCLE)) { menu_open(SCREEN_PAUSE); break; }
        act = load_screen();
        break;
    case SCREEN_OPTIONS: act = options_screen(G.w != NULL && g_prev_screen == SCREEN_PAUSE); break;
    case SCREEN_PAUSE: act = pause_screen(); break;
    case SCREEN_DEAD: act = dead_screen(); break;
    case SCREEN_ACHV: act = achv_screen(); break;
    case SCREEN_GACHV: act = global_screen(); break;
    }
    {
        const char *h = NULL;
        switch (g_screen) {
        case SCREEN_TITLE: h = BI_CROSS " select"; break;
        case SCREEN_LOAD: h = g_confirm_delete >= 0 ? BI_CROSS " yes   " BI_CIRCLE " no" : BI_CROSS " load   " BI_TRIANGLE " delete   " BI_CIRCLE " back"; break;
        case SCREEN_OPTIONS: h = "D-pad change   " BI_CIRCLE " back"; break;
        case SCREEN_PAUSE: h = BI_CROSS " select   " BI_CIRCLE " resume"; break;
        case SCREEN_DEAD: h = BI_CROSS " select"; break;
        }
        ui_transform(1.0f, 0, 0);
        if (h) text_draw(FONT_SMALL, 12, 518, h, col4(190, 190, 190, 255), 0);
    }
    ui_end();
    return act;
}
