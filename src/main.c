/* Main loop and game states: title menu, loading, playing, paused, dead; the benchmark run. */
#include "intro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "decals.h"
#include "particles.h"
#include "scp294.h"
#include "achv.h"
#include "mtf.h"
#include "d1499.h"
#include "endings.h"
#include "events.h"
#include "game.h"
#include "hud.h"
#include "items.h"
#include "menu.h"
#include "npcs.h"
#include "save.h"
#include "nav.h"
#include "unzip.h"

#ifndef __vita__
#include "stb_image_write.h"
#endif

enum { ST_MENU, ST_PLAY, ST_PAUSE, ST_DEAD };
static int g_state = ST_MENU;
static int g_w, g_h;
static int g_rw, g_rh;            /* the 3D view's size (smaller in the forest: low_begin) */
static float g_fps, g_ms_frame;

/* ---------------------------------------------------------------- benchmark (ux0:data/scpcb/bench.txt) */

typedef struct {
    int on;
    float title_secs;
    char seed[32];
    float pts[768][4];           /* x, y, z, 1: jump there (another area) */
    int npts, seg;
    int area;                    /* 0 the facility, 4 the tunnels, 5 the forest, 6 the pocket dimension */
    float t;
    double start;
    /* stats */
    float ft[60000];
    int nft;
    int over16, over33, over50;
    float worst;
    int draws_max, tris_max;
    double zone_ms[7], zone_cpu[7];   /* (cpu: the loop's top to the swap; the rest is waiting on the GPU) */
    /* GPU timing: every 8th frame of the tour the GPU is first emptied
     * (after the frame before it), then after this frame's swap waited for again: that wait is the GPU work the CPU
     * did not overlap (the fragment side, mostly), the GPU's own cost of the frame. Those two frames' times leave
     * the averages (the waits are in them). */
    double zone_gpu[7];
    int zone_gpu_n[7], gpu_phase, gpu_zone, skip;
    int last;
    int zone_frames[7];
    /* the heaviest second of the tour (not the forest, always at 3/4 there), and the resolution probe at its end:
     * 3 s there at each step of the adaptive resolution */
    double sec_ms;
    int sec_frames;
    float heavy_ms, heavy_yaw;
    vec3 heavy_pos;
    int probe, probe_frames;
    double probe_ms, probe_t, probe_res[4];
    int fps_auto;
} Bench;

static Bench g_bench;

static void bench_load(void)
{
    char path[600], *buf, *l;
    size_t n;
    if (getenv("SCP_BENCH")) snprintf(path, sizeof(path), "%s", getenv("SCP_BENCH"));
    else user_path(path, sizeof(path), "bench.txt");
    buf = (char *)file_read_all(path, &n);
    if (!buf) return;
    g_bench.title_secs = 0;
    for (l = buf; l && *l;) {
        char *nl = strchr(l, '\n');
        if (nl) *nl = 0;
        if (!strncmp(l, "title=", 6)) g_bench.title_secs = (float)atof(l + 6);
        else if (!strncmp(l, "tour=", 5)) { str_copy(g_bench.seed, l + 5, sizeof(g_bench.seed)); g_bench.on = 1; }
        else if (!strncmp(l, "last=", 5)) g_bench.last = atoi(l + 5);   /* (only the tour's last N points: emulator runs) */
        else if (!strncmp(l, "auto=", 5)) g_bench.fps_auto = atoi(l + 5);   /* (vsync kept, the Auto frame rate at work) */
        {
            char *cr = strchr(g_bench.seed, '\r');
            if (cr) *cr = 0;
        }
        l = nl ? nl + 1 : NULL;
    }
    free(buf);
    if (!g_bench.on && g_bench.title_secs <= 0) return;
    if (!g_bench.seed[0]) str_copy(g_bench.seed, "hello", sizeof(g_bench.seed));
    g_bench.on = 1;
    G.bench = 1;
    /* one run per file: remove it so a normal start is not a benchmark */
    plat_remove(path);
    if (g_bench.fps_auto) {
        plat_log("BENCH start: title %.0f s, tour seed %s, vsync on, the Auto frame rate", g_bench.title_secs, g_bench.seed);
        return;
    }
    plat_log("BENCH start: title %.0f s, tour seed %s, vsync off", g_bench.title_secs, g_bench.seed);
    plat_set_vsync(0);
}

static void tour_pt(const Map *m, int r, int jump)
{
    if (g_bench.npts >= 768) return;
    g_bench.pts[g_bench.npts][0] = m->rooms[r].x;
    g_bench.pts[g_bench.npts][1] = m->rooms[r].y;
    g_bench.pts[g_bench.npts][2] = m->rooms[r].z;
    g_bench.pts[g_bench.npts][3] = (float)jump;
    g_bench.npts++;
}

static void tour_dfs(const Map *m, int r, unsigned char *seen, int jump)
{
    int k;
    seen[r] = 1;
    tour_pt(m, r, jump);
    for (k = 0; k < 4; k++) {
        int n = m->rooms[r].adj[k];
        if (n < 0 || seen[n]) continue;
        tour_dfs(m, n, seen, 0);
        tour_pt(m, r, 0);
    }
}

/* the facility, then the maintenance tunnels, SCP-860-1's forest and the pocket dimension */
static void tour_build(const Map *m)
{
    unsigned char *seen = (unsigned char *)calloc(MAP_MAX_ROOMS, 1);
    int i;
    tour_dfs(m, m->start_room, seen, 0);
    if (m->mt.on && m->mt.first >= 0 && m->mt.tile[m->mt.first] >= 0) tour_dfs(m, m->mt.tile[m->mt.first], seen, 1);
    if (m->fr.on)
        for (i = 0; i < FOREST_GRID * FOREST_GRID; i++)
            if (m->fr.tile[i] >= 0) { tour_dfs(m, m->fr.tile[i], seen, 1); break; }
    if (m->pd_room >= 0) {
        const MapRoom *r = &m->rooms[m->pd_room];
        for (i = 0; i <= 8 && g_bench.npts < 768; i++) {
            float a = (float)i * 45.0f * DEG2RAD, rad = i ? 4.0f : 0.0f;
            g_bench.pts[g_bench.npts][0] = r->x + cosf(a) * rad;
            g_bench.pts[g_bench.npts][1] = r->y;
            g_bench.pts[g_bench.npts][2] = r->z + sinf(a) * rad;
            g_bench.pts[g_bench.npts][3] = i == 0 ? 1.0f : 0.0f;
            g_bench.npts++;
        }
    }
    free(seen);
}

static int tour_area_of(int room)
{
    const Map *m = G.w->map;
    if (room < 0) return 0;
    if (m->mt.on && room >= m->mt.first_room && room < m->mt.first_room + m->mt.nrooms) return 4;
    if (m->fr.on && room >= m->fr.first_room && room < m->fr.first_room + m->fr.nrooms) return 5;
    if (room == m->pd_room) return 6;
    return 0;
}

static int cmpf(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : (x > y ? 1 : 0);
}

/* LightVolume's ceiling here: the camera's range is fog * 1.5, at most 28 (Main.bb), so past 3.1 nothing changes */
#define LIGHT_VOL_MAX 3.0f
static float g_lv_max = LIGHT_VOL_MAX;   /* (PC: SCP_LVMAX) */
static struct { int n, over, over15; float max; } g_lvs;
static void bench_light_volume(float lv)
{
    g_lvs.n++;
    if (lv > 1.05f) g_lvs.over++;
    if (lv > 1.5f) g_lvs.over15++;
    if (lv > g_lvs.max) g_lvs.max = lv;
}

static void bench_report(void)
{
    float *s = g_bench.ft, sum = 0;
    int i, n = g_bench.nft;
    if (n < 2) return;
    for (i = 0; i < n; i++) sum += s[i];
    qsort(s, (size_t)n, sizeof(float), cmpf);
    plat_log("BENCH tour all        frames %d  avg %6.2f ms (%5.1f fps)  p95 %6.2f  p99 %6.2f  worst %6.2f", n, sum / (float)n,
             1000.0f / (sum / (float)n), s[n * 95 / 100], s[n * 99 / 100], s[n - 1]);
    plat_log("BENCH tour frames over 16.7 ms: %d, over 33 ms: %d, over 50 ms: %d  draws<=%d tris<=%d", g_bench.over16, g_bench.over33,
             g_bench.over50, g_bench.draws_max, g_bench.tris_max);
    for (i = 1; i < 7; i++) {
        static const char *const nm[7] = { "", "zone 1 (light)", "zone 2 (heavy)", "zone 3 (entrance)", "tunnels", "forest", "pocket dim." };
        if (g_bench.zone_frames[i])
            plat_log("BENCH tour %-18s frames %d  avg %6.2f ms  cpu %6.2f ms  gpu %6.2f ms (%d timed)", nm[i], g_bench.zone_frames[i],
                     g_bench.zone_ms[i] / g_bench.zone_frames[i], g_bench.zone_cpu[i] / g_bench.zone_frames[i],
                     g_bench.zone_gpu_n[i] ? g_bench.zone_gpu[i] / g_bench.zone_gpu_n[i] : 0.0, g_bench.zone_gpu_n[i]);
    }
    {
        double gs = 0;
        int gn = 0;
        for (i = 0; i < 7; i++) { gs += g_bench.zone_gpu[i]; gn += g_bench.zone_gpu_n[i]; }
        if (gn) plat_log("BENCH tour gpu (every 8th frame timed alone): avg %.2f ms over %d frames", gs / gn, gn);
    }
    if (g_lvs.n) plat_log("BENCH light volume (the view distance's scale): over 1.05 in %.1f%% of frames, over 1.5 in %.1f%%, max %.2f",
                          100.0 * g_lvs.over / g_lvs.n, 100.0 * g_lvs.over15 / g_lvs.n, (double)g_lvs.max);
    plat_log("BENCH memory: textures %.1f MB (%d cached), sounds %.1f MB, gpu free %.1f MB, heap free %.1f MB", (double)g_tex_bytes / 1048576.0,
             tex_cache_entries(), (double)audio_cache_kb() / 1024.0, (double)plat_gpu_free() / 1048576.0, (double)plat_heap_free() / 1048576.0);
}

/* moves the player along the tour; returns 0 when finished */
static int bench_tour_step(float dt)
{
    float *a, *b, dx, dz, len, t;
    if (g_bench.seg + 1 >= g_bench.npts) return 0;
    a = g_bench.pts[g_bench.seg];
    b = g_bench.pts[g_bench.seg + 1];
    if (b[3] > 0.0f) {
        /* off to another area: there at once, loading it first (timed) */
        double t0 = plat_time();
        int r;
        G.pl.pos = v3(b[0], b[1] + 0.32f, b[2]);
        world_stream(G.w, G.pl.pos, 1, NULL);
        r = world_room_at(G.w, G.pl.pos);
        g_bench.area = tour_area_of(r);
        if (g_bench.area == 5) {
            int ie = event_find("room860");
            if (ie >= 0) { g_events[ie].state = 1.0f; g_events[ie].state2 = 1.0f; }
        }
        plat_log("BENCH tour: %s (loaded in %.1f s)", world_room_name(G.w, r), plat_time() - t0);
        g_bench.seg++;
        g_bench.t = 0;
        return 1;
    }
    dx = b[0] - a[0];
    dz = b[2] - a[2];
    len = sqrtf(dx * dx + dz * dz);
    g_bench.t += dt * 4.0f;
    if (len < 0.01f || g_bench.t >= len) {
        g_bench.seg++;
        g_bench.t = 0;
        return 1;
    }
    t = g_bench.t / len;
    G.pl.pos = v3(a[0] + dx * t, a[1] + (b[1] - a[1]) * t + 0.32f, a[2] + dz * t);
    G.pl.yaw = curve_angle(point_yaw(v3(a[0], 0, a[2]), v3(b[0], 0, b[2])), G.pl.yaw, 8.0f);
    G.pl.pitch = 0;
    G.pl.drop_speed = 0;
    return 1;
}

/* ---------------------------------------------------------------- game start / load */

static void unzip_progress(const char *name, int done, int total)
{
    static double last;
    static int fonts_missing = -1;
    char buf[160];
    /* the fonts are in the data too (at a first start they were not there yet): the zip brings them first */
    if (fonts_missing && strstr(name, "font/")) fonts_missing = font_init();
    if (plat_time() - last < 0.1 && done < total) return;
    last = plat_time();
    plat_keep_awake();                   /* (a few minutes without input: no dimming or standby meanwhile) */
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    ui_begin();
    text_draw(FONT_MED, 480, 220, "Unpacking the game data...", COL_WHITE, 1);
    if (!strncmp(name, "scpcb/data/", 11)) name += 11;
    snprintf(buf, sizeof(buf), "%d / %d   %s", done, total, name);
    text_draw(FONT_SMALL, 480, 300, buf, col4(180, 180, 180, 255), 1);
    ui_frame(280, 262, 400, 16, 2, COL_WHITE);
    if (total > 0) ui_rect(284, 266, 392.0f * (float)done / (float)total, 8, COL_WHITE);
    ui_end();
    plat_swap();
}

static void loading_progress(int done, int total)
{
    loading_draw(total ? 30 + done * 65 / total : 95);
    plat_swap();
}

static void loading_wait(void)
{
    Input in;
    memset(&in, 0, sizeof(in));
    loading_draw(100);
    plat_swap();
    snd_play(snd_get("Horror/Horror8"), 1.0f, 0, 0);
    do {
        plat_poll(&in);
        loading_draw(100);
        plat_swap();
    } while (!in.pressed && !in.touch_down);
}

static void free_game(void)
{
    audio_stop_all();
    music_stop();
    ambient_stop();
    npcs_reset();
    items_reset();
    events_reset();
    nav_free();
    if (G.w) world_destroy(G.w);
    G.w = NULL;
    audio_trim();
}

static void screens_load(void);
static float g_blur_vol;
static int g_blur_have;
static int g_kp_door = -1, g_screen_shown = -1, g_save_spot;

/* the sounds heard all the time, asked for while the world loads so the decoder has them before they are first
 * heard (a sound decoded on first use starts a little late) */
static void preload_sounds(void)
{
    static const char *const k[] = { "Door/Door%s%d", "Door/Door2%s%d", "Door/BigDoor%s%d", "Door/Elevator%s%d" };
    char rel[48];
    int i, n;
    for (i = 0; i < 4; i++)
        for (n = 1; n <= (i == 2 ? 2 : 3); n++) {
            snprintf(rel, sizeof(rel), k[i], "Open", n);
            snd_get(rel);
            snprintf(rel, sizeof(rel), k[i], "Close", n);
            snd_get(rel);
        }
    snd_get("Interact/Button");
    snd_get("Interact/Button2");
    snd_get("Interact/ScannerUse1");
    snd_get("Interact/KeycardUse1");
    snd_get("Interact/KeycardUse2");
    snd_get("Interact/ScannerUse2");
    for (n = 0; n < 4; n++) {
        snprintf(rel, sizeof(rel), "Interact/PickItem%d", n);
        snd_get(rel);
    }
}

/* The pictures the game decodes from PNG / JPEG the first time something needs them (a decal, a particle, a light's
 * glow, the hand, an item's overlay), decoded here at the loading screen instead: each was a hitch in play, the PC
 * measuring 13..33 ms for the bigger ones (several times that on the Vita's CPU). The same paths and flags as their
 * users ask for (the cache keys on the path); the endings', SCP-294's panel and sun.jpg (8 MB between them, rare)
 * stay on demand. They are never freed in any case: this only moves their load. */
static void preload_images(void)
{
    static const struct { const char *path; int flags; } k[] = {
        { "gfx/860_eyes.png", TEXF_CLAMP }, { "gfx/glass.png", TEXF_CLAMP },
        { "gfx/handsymbol.png", TEXF_CLAMP | TEXF_NOMIP }, { "gfx/handsymbol2.png", TEXF_CLAMP | TEXF_NOMIP },
        { "gfx/hud/battery.png", TEXF_CLAMP | TEXF_NOMIP }, { "gfx/hud/gasmask.jpg", TEXF_CLAMP | TEXF_NOMIP },
        { "gfx/hud/infectoverlay.jpg", TEXF_CLAMP | TEXF_NOMIP }, { "gfx/hud/navigator.png", TEXF_CLAMP | TEXF_NOMIP },
        { "gfx/hud/nightvision.jpg", TEXF_CLAMP | TEXF_NOMIP }, { "gfx/hud/radio.png", TEXF_CLAMP | TEXF_NOMIP },
        { "gfx/inv/invclipboard2.png", TEXF_CLAMP | TEXF_NOMIP }, { "gfx/keypadhud.jpg", TEXF_CLAMP | TEXF_NOMIP },
        { "gfx/light1.png", TEXF_CLAMP }, { "gfx/light2.jpg", TEXF_CLAMP }, { "gfx/lightsprite.png", TEXF_CLAMP },
        { "gfx/monitoroverlay.jpg", TEXF_CLAMP }, { "gfx/oldmaneyes.png", TEXF_CLAMP },
        { "gfx/sl_monitors_vita.jpg", TEXF_CLAMP }, { "gfx/tesla.jpg", 0 },
        { "gfx/fog.jpg", TEXF_CLAMP | TEXF_NOMIP }, { "gfx/fognv.jpg", TEXF_CLAMP | TEXF_NOMIP },
        { "gfx/aiface.jpg", TEXF_CLAMP }, { "gfx/agentij.png", TEXF_CLAMP },
    };
    size_t i;
    double t0 = plat_time();
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) img_get(k[i].path, k[i].flags);
    decals_preload();
    particles_preload();
    achv_preload();
    plat_log("pictures decoded ahead: %.0f ms", (plat_time() - t0) * 1000.0);
    /* the models read in play the same way: the placed items' (read the first time each came into view, their
     * inventory pictures the first time the inventory showed them) and the events' props */
    t0 = plat_time();
    items_preload();
    events_preload();
    plat_log("models read ahead: %.0f ms", (plat_time() - t0) * 1000.0);
}

static int begin_world(const char *seed, int intro)
{
    float x, y, z, yaw;
    free_game();
    game_reset();
    g_blur_vol = 0;
    g_blur_have = 0;
    /* nothing left open from the game before (a death at a keypad or a screen) */
    g_kp_door = -1;
    g_screen_shown = -1;
    g_save_spot = 0;
    G.in_menu = 0;
    G.screen_hover = 0;
    G.door_hit = -1;
    G.closest_item = -1;
    preload_sounds();
    snd_pin(snd_get("Horror/Horror8"));
    loading_pick();
    loading_draw(5);
    plat_swap();
    str_copy(G.seed, seed, sizeof(G.seed));
    G.intro = intro;
    G.w = world_create(seed, intro, 18);
    if (!G.w) return -1;
    loading_draw(20);
    plat_swap();
    items_place_rooms();
    decals_reset();
    decals_room_init();
    particles_reset();
    particles_room_init();
    nav_build(G.w);
    screens_load();
    events_create(intro);
    events_start_spot(&x, &y, &z, &yaw);
    player_init(v3(x, y, z), yaw);
    world_stream(G.w, G.pl.pos, 1, loading_progress);
    preload_images();
    events_start_spot(&x, &y, &z, &yaw);
    player_teleport(v3(x, y, z));
    G.time = 0;
    G.selected_item = -1;
    G.closest_door = -1;
    return 0;
}

static int new_game(const char *seed, int intro, int difficulty)
{
    G.set.difficulty = difficulty;
    if (begin_world(seed, intro)) return -1;
    if (!intro) {
        /* (without the intro the leaflet and SCP-173's document are in the inventory) */
        int it = item_create("Class D Orientation Leaflet", "paper", G.pl.pos);
        if (it >= 0) item_give(it);
        it = item_create("Document SCP-173", "paper", G.pl.pos);
        if (it >= 0) item_give(it);
    }
    G.remote_door_on = 1;                /* (RemoteDoorOn: the facility's doors answer remote control) */
    snprintf(G.save_name, sizeof(G.save_name), "%s", seed);
    plat_log("new game \"%s\": seed %s, %s", G.save_name, seed, difficulty == 0 ? "safe" : (difficulty == 1 ? "euclid" : "keter"));
    return 0;
}

static int load_game(const char *name)
{
    SaveInfo info;
    if (save_peek(name, &info)) { plat_log("The save \"%s\" could not be read.", name); return -1; }
    plat_log("loading \"%s\" (seed %s, saved %s)", name, info.seed, info.date);
    if (begin_world(info.seed, info.intro)) return -1;
    G.set.difficulty = info.difficulty;
    str_copy(G.save_name, name, sizeof(G.save_name));
    if (save_apply(name)) player_msg("The save could not be fully restored.", 5);
    world_stream(G.w, G.pl.pos, 1, loading_progress);
    G.pl.drop_speed = 0;
    G.run_has_save = 1;
    return 0;
}

/* ---------------------------------------------------------------- frame */

/* a security camera's view into a 256x256 texture (room205's screen), every third frame; the events draw it */
static void render_feed(void)
{
    static RenderTarget rt;
    static int tried, frame;
    vec3 eye;
    float pitch, yaw, fov;
    if (!events_feed(&eye, &pitch, &yaw, &fov)) { events_feed_set(NULL, 0); return; }
    if (!tried) { tried = 1; gfx_rt_create(&rt, 256); }
    if (!rt.ok) { events_feed_set(NULL, 0); return; }
    events_feed_set(&rt.tex, 0);
    if ((frame++ % 3) != 0) return;
    gfx_rt_bind(&rt);
    events_feed_set(&rt.tex, 1);
    g_cam.fog_near = 0.5f;
    g_cam.fog_far = 7.0f;
    g_cam.fog_color[0] = g_cam.fog_color[1] = g_cam.fog_color[2] = 0.0f;
    g_cam.bright = 2.0f;
    g_cam.ambient = 0.0f;
    gfx_camera(eye, pitch, yaw, 0, fov, 0.05f, 8.0f);
    glViewport(0, 0, rt.size, rt.size);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CW);
    glDisable(GL_BLEND);
    world_draw(G.w, eye);
    npcs_draw();
    events_draw();
    gfx_rt_bind(NULL);
    events_feed_set(&rt.tex, 0);
}

/* the blur (BlurTimer -> BlurVolume, Dreamfilter's UpdateBlur): the previous frame drawn over the new one with
 * BlurVolume as its alpha. On the Vita reading the screen back is a stall, so while it is on the world is drawn
 * into the resolution's texture (low_begin) and blended into an accumulation texture, which then goes on the screen */
static float g_blur_vol;
static int g_blur_on, g_blur_have;
static RenderTarget g_blur_b;

static void blur_begin(void)
{
    static int tried;
    Player *p = &G.pl;
    g_blur_vol = maxf(g_blur_vol, p->blur_near173);     /* (SCP-173 near and looked at: set during the frame) */
    p->blur_near173 = 0.0f;
    g_blur_vol = minf(curve_value(0.0f, g_blur_vol, 20.0f), 0.95f);
    if (p->blur_timer > 0) g_blur_vol = maxf(minf(0.95f, p->blur_timer / 1000.0f), g_blur_vol);
    g_blur_on = g_blur_vol > 0.02f && G.set.blur;
    if (!g_blur_on) { g_blur_have = 0; return; }
    if (!tried) {
        tried = 1;
        if (gfx_rt_create2(&g_blur_b, g_w, g_h)) g_blur_b.ok = 0;
    }
    if (!g_blur_b.ok) g_blur_on = 0;
}

/* With vsync on every frame is on screen for a whole number of display refreshes, but the clock read at the top of
 * the loop jitters around that (16.2 ms, 17.3 ms...), and stepping the game by the jittery time makes smooth motion
 * judder. So the step is snapped to whole refreshes, and what the snapping took or added is carried into the next
 * frames, so the game's time still keeps up with the real time (display-locked stepping). */
static double frame_step(double raw)
{
    static double debt;
    double T = plat_refresh_period(), t, s;
    int n;
    if (T <= 0.0 || raw <= 0.0 || raw > 0.1) { debt = 0.0; return raw; }
    t = raw + debt;
    n = (int)(t / T + 0.5);
    if (n < 1) n = 1;
    s = (double)n * T;
    debt = t - s;
    if (debt > T || debt < -T) { debt = 0.0; return raw; }    /* (lost track: a hitch) */
    return s;
}

/* ---------------------------------------------------------------- dynamic resolution (Killzone: Mercenary's way)
 * The 3D view is drawn into one 960 x 544 render target (4x MSAA like the screen), in a smaller viewport when the
 * GPU cannot keep up, and stretched to the screen. The steps take the width down first (10% at a time, to half),
 * then the height: the player notices horizontal softening least, and small steps keep each change gentle. Every
 * second the average frame time and the CPU's part of it (the loop's top to the swap) are looked at: above 26 ms
 * (under ~38 fps) down a step (two when far off) on trial; kept if the next second is 3% faster or the frame is
 * still mostly waiting on the GPU, else undone (the game's own work is the limit) and not tried for 30 s (then 60,
 * 120, 240).
 * Up a step when the step above would still be under 22 ms (not for a minute if one brings it straight back down).
 * With the 30 fps limit (Options) down above 36 ms, and up only on trial after 10 s holding 30 (the capped frame
 * time cannot show the GPU's spare time), undone if it does not hold.
 * When the camera has been still for half a second the view goes up toward native, as far as the last measure says
 * still runs at 30 fps: standing still the detail shows and a lower frame rate does not. SCP-860-1's forest starts
 * at 576 x 544 (its tree leaves were ~7 screens of alpha-tested fragments; the old engine's forest ran at 100-150 ms
 * a frame, all GPU; its leaves are trimmed since data part 55), and can go up from there; with Resolution: Full it
 * stays there. Not during a benchmark (fixed: native, the forest at 576 x 544). */
#define DYN_LEVELS 8
static const short g_dyn_w[DYN_LEVELS] = { 960, 864, 768, 672, 576, 480, 480, 480 };
static const short g_dyn_h[DYN_LEVELS] = { 544, 544, 544, 544, 544, 544, 408, 272 };
#define DYN_FOREST 4
static RenderTarget g_dyn_rt;
static int g_dyn_rt_tried, g_low_on;
static int g_dyn_level, g_dyn_from, g_dyn_shown, g_dyn_trial, g_dyn_frames, g_dyn_still_lv = -1, g_dyn_uptrial;
static double g_dyn_acc, g_dyn_work, g_dyn_prev, g_dyn_last, g_dyn_no_down, g_dyn_no_up, g_dyn_up_at, g_dyn_wait = 30.0;
static double g_dyn_ok_since, g_dyn_upwait = 30.0;   /* (the 30 fps limit: since when it holds 30; the up tries' wait) */
static double g_frame_work;             /* the last frame's CPU time: the loop's top to the swap */
static float g_still_t;                 /* how long the camera has not moved */
static vec3 g_still_eye;
static float g_still_yaw, g_still_pitch;

static float dyn_pix(int lv) { return (float)g_dyn_w[lv] * (float)g_dyn_h[lv] / (960.0f * 544.0f); }

/* the camera's movement (render_world) */
static void dyn_camera(vec3 eye, float yaw, float pitch)
{
    float dx = eye.x - g_still_eye.x, dy = eye.y - g_still_eye.y, dz = eye.z - g_still_eye.z;
    if (dx * dx + dy * dy + dz * dz > 0.004f * 0.004f || fabsf(yaw - g_still_yaw) > 0.05f || fabsf(pitch - g_still_pitch) > 0.05f)
        g_still_t = 0.0f;
    else
        g_still_t += G.dt;
    g_still_eye = eye;
    g_still_yaw = yaw;
    g_still_pitch = pitch;
}

static void dyn_reset_window(void)
{
    g_dyn_acc = 0;
    g_dyn_work = 0;
    g_dyn_frames = 0;
}

static void dyn_res_frame(double raw_dt)
{
    static int was_forest;
    double avg, work, now, down_at;
    int forest = G.forest > 0.0f, floor_lv = 0, entered = forest && !was_forest;
    int cap = plat_fps_cap();
    was_forest = forest;
#ifndef __vita__
    if (getenv("SCP_RES")) { g_dyn_shown = clampi(atoi(getenv("SCP_RES")), 0, DYN_LEVELS - 1); return; }   /* (tests: one step) */
#endif
    if (g_bench.probe) {
        static const int lv[4] = { 0, 2, 4, 6 };
        g_dyn_shown = lv[clampi(g_bench.probe - 1, 0, 3)];
        return;
    }
    if (!G.set.dynres || g_bench.on) {
        g_dyn_level = g_dyn_shown = forest ? DYN_FOREST : 0;
        g_dyn_trial = g_dyn_uptrial = 0;
        dyn_reset_window();
        return;
    }
    if (entered && g_dyn_level < DYN_FOREST) {      /* (the forest starts lower; the steps go on from there) */
        g_dyn_level = DYN_FOREST;
        g_dyn_trial = g_dyn_uptrial = 0;
        dyn_reset_window();
    }
    if (raw_dt > 0.1 || raw_dt <= 0) { g_dyn_shown = g_dyn_level; return; }   /* (loading, a stall: not the drawing) */
    if (g_still_t > 0.5f && !g_dyn_trial && !g_dyn_uptrial) {
        if (g_dyn_still_lv < 0) {
            /* the highest step the last measure says still runs at 30 fps (the frame time taken as the pixels') */
            int l = floor_lv;
            while (l < g_dyn_level && g_dyn_last * dyn_pix(l) / dyn_pix(g_dyn_level) > 0.034) l++;
            g_dyn_still_lv = g_dyn_last > 0 ? l : g_dyn_level;
            dyn_reset_window();
        }
        g_dyn_shown = g_dyn_still_lv;
        return;
    }
    if (g_dyn_still_lv >= 0) { g_dyn_still_lv = -1; dyn_reset_window(); }   /* (moving again: the window starts over) */
    g_dyn_shown = g_dyn_level;
    g_dyn_acc += raw_dt;
    g_dyn_work += g_frame_work;
    g_dyn_frames++;
    if (g_dyn_acc < 1.0) return;
    avg = g_dyn_acc / g_dyn_frames;
    work = g_dyn_work / g_dyn_frames;
    dyn_reset_window();
    g_dyn_last = avg;
    now = plat_time();
    down_at = cap ? 0.036 : 0.026;
    if (avg > 0.0345 || !cap || g_dyn_ok_since <= 0.0) g_dyn_ok_since = now;
    if (g_dyn_uptrial) {
        /* (the 30 fps limit) a step up tried: kept if it still holds 30 */
        g_dyn_uptrial = 0;
        if (avg > down_at) {
            g_dyn_level++;
            g_dyn_no_up = now + g_dyn_upwait;
            g_dyn_upwait = g_dyn_upwait < 240.0 ? g_dyn_upwait * 2.0 : 240.0;
            plat_log("resolution: back down to %dx%d (%.1f ms: not 30 fps above)", g_dyn_w[g_dyn_level], g_dyn_h[g_dyn_level], avg * 1000.0);
        } else {
            g_dyn_upwait = 30.0;
            plat_log("resolution: %dx%d holds 30 fps", g_dyn_w[g_dyn_level], g_dyn_h[g_dyn_level]);
        }
        return;
    }
    if (g_dyn_trial) {
        g_dyn_trial = 0;
        if (avg > g_dyn_prev * 0.97 && work > avg * 0.7) {
            g_dyn_level = g_dyn_from;
            g_dyn_no_down = now + g_dyn_wait;
            g_dyn_wait = g_dyn_wait < 240.0 ? g_dyn_wait * 2.0 : 240.0;
            plat_log("resolution: back to %dx%d (%.1f ms -> %.1f ms, cpu %.1f ms: not the GPU)", g_dyn_w[g_dyn_level],
                     g_dyn_h[g_dyn_level], g_dyn_prev * 1000.0, avg * 1000.0, work * 1000.0);
        } else {
            g_dyn_wait = 30.0;
            plat_log("resolution: %dx%d keeps (%.1f ms -> %.1f ms, cpu %.1f ms)", g_dyn_w[g_dyn_level], g_dyn_h[g_dyn_level],
                     g_dyn_prev * 1000.0, avg * 1000.0, work * 1000.0);
        }
        return;
    }
    if (avg > down_at && g_dyn_level < DYN_LEVELS - 1 && now >= g_dyn_no_down) {
        int to = g_dyn_level + 1;
        if (avg * dyn_pix(to) / dyn_pix(g_dyn_level) > down_at + 0.004 && to < DYN_LEVELS - 1) to++;
        if (now - g_dyn_up_at < 12.0) g_dyn_no_up = now + 60.0;
        g_dyn_prev = avg;
        g_dyn_from = g_dyn_level;
        g_dyn_level = to;
        g_dyn_trial = 1;
        plat_log("resolution: down to %dx%d (%.1f ms a frame, cpu %.1f ms)", g_dyn_w[to], g_dyn_h[to], avg * 1000.0, work * 1000.0);
    } else if (!cap && g_dyn_level > floor_lv && now >= g_dyn_no_up && avg * dyn_pix(g_dyn_level - 1) / dyn_pix(g_dyn_level) < 0.022) {
        g_dyn_level--;
        g_dyn_up_at = now;
        plat_log("resolution: up to %dx%d (%.1f ms a frame)", g_dyn_w[g_dyn_level], g_dyn_h[g_dyn_level], avg * 1000.0);
    } else if (cap && g_dyn_level > floor_lv && now >= g_dyn_no_up && now - g_dyn_ok_since >= 10.0) {
        /* with the 30 fps limit the frame time no longer shows the GPU's spare time: after 10 s holding 30, a step
         * up on trial (undone if it does not hold; each failed try waits longer: 30, 60, 120, 240 s) */
        g_dyn_level--;
        g_dyn_up_at = now;
        g_dyn_uptrial = 1;
        plat_log("resolution: trying %dx%d (holding 30 fps)", g_dyn_w[g_dyn_level], g_dyn_h[g_dyn_level]);
    }
}

void main_res_size(int *w, int *h) { *w = g_dyn_w[g_dyn_shown]; *h = g_dyn_h[g_dyn_shown]; }

/* the CPU's part of the frame (smoothed, ms): with the FPS counter, so a slow spot shows which side it is */
static float g_cpu_ms;
float main_cpu_ms(void) { return g_cpu_ms; }

/* the world goes into the resolution's target when it is drawn smaller or the blur needs it as a texture */
static void low_begin(void)
{
    int lv = g_dyn_shown;
    g_low_on = 0;
    if (lv <= 0 && !g_blur_on) return;
    if (!g_dyn_rt_tried) {
        g_dyn_rt_tried = 1;
        if (gfx_rt_create2(&g_dyn_rt, g_w, g_h)) g_dyn_rt.ok = 0;
    }
    if (!g_dyn_rt.ok) { g_blur_on = 0; return; }
    gfx_rt_bind(&g_dyn_rt);
    g_rw = g_dyn_w[lv] * g_w / 960;
    g_rh = g_dyn_h[lv] * g_h / 544;
    if (lv > 0) {
        /* only the viewport's tiles are drawn: the GPU skips the clipped ones (vitaGL's region clip) */
        glScissor(0, 0, g_rw, g_rh);
        glEnable(GL_SCISSOR_TEST);
    }
    g_low_on = 1 + (lv > 0);
}

/* the view's copy to the screen (opaque): with the Fog vignette and the darkness multiplied in, one full-screen
 * pass instead of three (items_overlays_draw then skips them) */
static void low_copy(const Tex *t, float u0, float v0, float u1, float v1)
{
    const Tex *fog = items_fog_tex();
    int a;
#ifndef __vita__
    if (getenv("SCP_NOCOMPOSITE")) fog = NULL;      /* (tests: the three passes, to compare) */
#endif
    a = fog && hud_dark_foldable() ? hud_dark_alpha() : 0;
    if (fog && !gfx_composite(t, u0, v0, u1, v1, fog, col4(255 - a, 255 - a, 255 - a, 255))) {
        items_fog_composited();
        if (a) hud_dark_fold();
        return;
    }
    ui_begin();
    ui_blend_off(1);                  /* (opaque copies: no blending) */
    ui_image_uv(t, 0, 0, 960, 544, u0, v0, u1, v1, COL_WHITE);
    ui_end();
}

/* the view on the screen: stretched (inset half a texel, so the stretch never blends in what is outside the
 * viewport); with the blur, first blended into its accumulation texture (the world's 1 - BlurVolume over the last) */
static void low_end(void)
{
    float u0, v0, u1, v1;
    if (!g_low_on) { g_rw = g_rh = 0; return; }
    u0 = 0.0f;
    v1 = 0.0f;
    u1 = 1.0f;
    v0 = 1.0f;
    if (g_low_on == 2) {
        u0 = 0.5f / (float)g_w;
        v1 = 0.5f / (float)g_h;
        u1 = ((float)g_rw - 0.5f) / (float)g_w;
        v0 = ((float)g_rh - 0.5f) / (float)g_h;
        glDisable(GL_SCISSOR_TEST);
    }
    g_rw = g_rh = 0;
    g_low_on = 0;
    if (g_blur_on) {
        gfx_rt_bind(&g_blur_b);
        glViewport(0, 0, g_w, g_h);
        ui_begin();
        ui_image_uv(&g_dyn_rt.tex, 0, 0, 960, 544, u0, v0, u1, v1, col4(255, 255, 255, g_blur_have ? (int)((1.0f - g_blur_vol) * 255.0f) : 255));
        ui_end();
        g_blur_have = 1;
        gfx_rt_bind(NULL);
        glViewport(0, 0, g_w, g_h);
        low_copy(&g_blur_b.tex, 0, 1, 1, 0);
        return;
    }
    gfx_rt_bind(NULL);
    glViewport(0, 0, g_w, g_h);
    low_copy(&g_dyn_rt.tex, u0, v0, u1, v1);
}

static void render_world(void)
{
    vec3 eye;
    float pitch, yaw, roll, fov;
    int pd = G.pl.room >= 0 && !strcmp(world_room_name(G.w, G.pl.room), "pocketdimension");
    player_camera(&eye, &pitch, &yaw, &roll);
    dyn_camera(eye, yaw, pitch);
    g_cam.fog_near = 0.5f;
    g_cam.fog_far = (G.wearing_nvg && !player_blinking()) ? 8.0f : 6.0f;
    g_cam.fog_color[0] = g_cam.fog_color[1] = g_cam.fog_color[2] = 0.0f;
    if (pd) { g_cam.fog_color[0] = 0.02f; g_cam.fog_color[1] = 0.01f; g_cam.fog_color[2] = 0.0f; }
    if (G.fog_override) { g_cam.fog_color[0] = G.fog_rgb[0]; g_cam.fog_color[1] = G.fog_rgb[1]; g_cam.fog_color[2] = G.fog_rgb[2]; }
    if (G.fog_override == 2) { g_cam.fog_near = G.fog_dist[0]; g_cam.fog_far = G.fog_dist[1]; }
    if (G.forest > 0.0f) {
        /* SCP-860-1's forest: CameraFogRange 0.5, 8; CameraRange 8.5; fog 98, 133, 162 (darkened as 860-2 nears) */
        g_cam.fog_far = 8.0f;
        g_cam.fog_color[0] = minf(98.0f * G.forest / 255.0f, 1.0f);
        g_cam.fog_color[1] = minf(133.0f * G.forest / 255.0f, 1.0f);
        g_cam.fog_color[2] = minf(162.0f * G.forest / 255.0f, 1.0f);
    }
    if (G.light_vol > 0.0f && G.light_vol != 1.0f && G.fog_override != 2 && G.forest <= 0.0f) {
        /* CameraFogRange(Camera, CameraFogNear * LightVolume, CameraFogFar * LightVolume) */
        g_cam.fog_near *= G.light_vol;
        g_cam.fog_far *= G.light_vol;
    }
    g_cam.bright = 2.0f;
    g_cam.ambient = G.wearing_nvg ? 0.25f : (G.set.bright ? 0.05f * (float)G.set.bright : 0.0f);
    if (G.ambient_override > 0) g_cam.ambient = G.ambient_override;
    fov = 2.0f * atanf(tanf(45.0f * DEG2RAD) / ((float)g_w / (float)g_h)) * RAD2DEG;
    fov /= minf(1.0f + G.pl.curr_zoom / 400.0f, 1.1f);
    gfx_camera(eye, pitch, yaw, roll, fov, 0.05f, G.forest > 0.0f ? 8.5f : minf(g_cam.fog_far * 1.5f, 28.0f));
    audio_listener(eye, yaw);
    glViewport(0, 0, g_rw > 0 ? g_rw : g_w, g_rh > 0 ? g_rh : g_h);
    glClearColor(g_cam.fog_color[0], g_cam.fog_color[1], g_cam.fog_color[2], 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CW);
    glDisable(GL_BLEND);
    events_draw_bg();
    /* opaque first, then the alpha-tested, then the blended (the PowerVR order: discards and blending after all
     * the opaque geometry) */
    world_draw_opaque(G.w, eye);
    items_draw();
    npcs_draw();
    world_draw_cutout(G.w);
    decals_draw();
    events_draw();
    world_draw_alpha(G.w, eye);
    particles_draw();
}

/* ---------------------------------------------------------------- keypad (DrawGUI's SelectedDoor keypad) */

static int g_kp_sel;
static char g_kp_in[8], g_kp_msg[24];
static float g_kp_timer;

static void keypad_open(int door)
{
    g_kp_door = door;
    g_kp_sel = 0;
    g_kp_in[0] = 0;
    g_kp_msg[0] = 0;
    G.selected_item = -1;
}

int keypad_is_open(void) { return g_kp_door >= 0; }

static void kp_geom(float *x0, float *y0, float *s)
{
    *s = 500.0f / 462.0f;
    *x0 = 480.0f - 317.0f * *s * 0.5f;
    *y0 = 272.0f - 462.0f * *s * 0.5f;
}

/* key k (0..11): column k % 4, row k / 4; the game's numbering (n+1)+(i*4) */
static void kp_press(int k)
{
    int v = k + 1, len = (int)strlen(g_kp_in);
    WDoor *d;
    snd_play(snd_get("Interact/Button"), 1.0f, 0, 0);
    if (v == 12) { g_kp_in[0] = 0; return; }
    if (v == 8) {
        d = &G.w->doors[g_kp_door];
        if (g_kp_in[0] && !strcmp(g_kp_in, d->code)) {
            snd_play(snd_get("Interact/ScannerUse1"), 1.0f, 0, 0);
            if (!strcmp(d->code, G.w->access_code)) achv_give(ACHV_MAYNARD);
            else if (!strcmp(d->code, "7816")) achv_give(ACHV_HARP);
            d->locked = 0;
            world_door_set(G.w, g_kp_door, !d->open, 1);
            g_kp_door = -1;
            G.in_menu = 0;
        } else {
            snd_play(snd_get("Interact/ScannerUse2"), 1.0f, 0, 0);
            str_copy(g_kp_msg, "ACCESS DENIED", sizeof(g_kp_msg));
            g_kp_timer = 210.0f;
            g_kp_in[0] = 0;
        }
        return;
    }
    if (len >= 4) return;
    g_kp_in[len] = (char)(v == 4 ? '0' : '0' + (v < 4 ? v : (v < 8 ? v - 1 : v - 2)));
    g_kp_in[len + 1] = 0;
}

static void keypad_update(void)
{
    Input *in = &G.in;
    if (g_kp_door < 0) return;
    G.in_menu = 1;
    if (g_kp_msg[0]) {
        g_kp_timer -= G.fps_factor;
        if (g_kp_timer <= 0) { g_kp_msg[0] = 0; g_kp_door = -1; G.in_menu = 0; }
    } else {
        int col = g_kp_sel % 4, row = g_kp_sel / 4;
        static float rep;
        if (in->pressed & BTN_LEFT) col = (col + 3) % 4;
        if (in->pressed & BTN_RIGHT) col = (col + 1) % 4;
        if (in->pressed & BTN_UP) row = (row + 2) % 3;
        if (in->pressed & BTN_DOWN) row = (row + 1) % 3;
        if (fabsf(in->lx) > 0.6f || fabsf(in->ly) > 0.6f) {
            rep -= G.dt;
            if (rep <= 0) {
                if (fabsf(in->lx) > fabsf(in->ly)) col = (col + (in->lx > 0 ? 1 : 3)) % 4;
                else row = (row + (in->ly > 0 ? 1 : 2)) % 3;
                rep = 0.22f;
            }
        } else
            rep = 0;
        g_kp_sel = row * 4 + col;
        if (in->touch_down) {
            float x0, y0, sc;
            int k;
            kp_geom(&x0, &y0, &sc);
            for (k = 0; k < 12; k++) {
                float kx = x0 + (42.0f + 60.0f * (float)(k % 4)) * sc, ky = y0 + (233.0f + 52.5f * (float)(k / 4)) * sc;
                if (in->tx[0] >= kx && in->tx[0] < kx + 55.0f * sc && in->ty[0] >= ky && in->ty[0] < ky + 51.0f * sc) {
                    g_kp_sel = k;
                    kp_press(k);
                }
            }
        }
        if (g_kp_door >= 0 && (in->pressed & BTN_CROSS)) kp_press(g_kp_sel);
        if (in->pressed & BTN_SQUARE) g_kp_in[0] = 0;
        if (in->pressed & (BTN_CIRCLE | BTN_TRIANGLE)) { g_kp_door = -1; G.in_menu = 0; }
    }
    in->pressed &= ~(unsigned)(BTN_CROSS | BTN_CIRCLE | BTN_SQUARE | BTN_TRIANGLE | BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT);
    in->touch_down = 0;
}

static void keypad_draw(void)
{
    float x0, y0, s, kx, ky;
    if (g_kp_door < 0) return;
    kp_geom(&x0, &y0, &s);
    ui_rect(0, 0, 960, 544, col4(0, 0, 0, 120));
    ui_image(img_get("gfx/keypadhud.jpg", TEXF_CLAMP | TEXF_NOMIP), x0, y0, 317.0f * s, 462.0f * s, COL_WHITE);
    if (g_kp_msg[0]) {
        if (fmodf(g_kp_timer, 70.0f) < 35.0f) text_draw(FONT_MED, 480, y0 + 124.0f * s - 12.0f, g_kp_msg, COL_WHITE, 1);
    } else {
        text_draw(FONT_MED, 480, y0 + 70.0f * s - 12.0f, "ACCESS CODE: ", COL_WHITE, 1);
        text_draw(FONT_BIG, 480, y0 + 124.0f * s - 22.0f, g_kp_in, COL_WHITE, 1);
        /* (keys measured on this keypadhud.jpg; the game's numbers fit its 3D keypad) */
        kx = x0 + (42.0f + 60.0f * (float)(g_kp_sel % 4)) * s;
        ky = y0 + (233.0f + 52.5f * (float)(g_kp_sel / 4)) * s;
        ui_rect(kx, ky, 55.0f * s, 51.0f * s, col4(255, 255, 255, 50));
        ui_frame(kx, ky, 55.0f * s, 51.0f * s, 2.0f, col4(255, 220, 60, 255));
    }
    text_draw(FONT_SMALL, 480, 528, BI_CROSS " press   " BI_SQUARE " clear   " BI_CIRCLE " back", col4(200, 200, 200, 255), 1);
}

/* ---------------------------------------------------------------- screens (roomscreens.txt: UpdateScreens) */

typedef struct { int room; vec3 pos; char img[24]; } Screen;
static Screen *g_screens;
static int g_nscreens;

static void screens_load(void)
{
    char path[600], *buf;
    size_t size;
    int ri;
    free(g_screens);
    g_screens = NULL;
    g_nscreens = 0;
    g_screen_shown = -1;
    buf = (char *)file_read_all(data_path(path, sizeof(path), "roomscreens.txt"), &size);
    if (!buf) return;
    for (ri = 0; ri < G.w->nrooms; ri++) {
        const char *l = table_find(buf, world_room_name(G.w, ri));
        while (l && *l && *l != '\n' && *l != '\r') {
            float x, y, z;
            char img[24];
            if (sscanf(l, "%f,%f,%f,%23[^;\r\n]", &x, &y, &z, img) == 4) {
                Screen *sc;
                char *dot = strrchr(img, '.');
                if (dot && !strcmp(dot, ".sc")) strcpy(dot, ".jpg");      /* (the .sc ones are the game's .jpg screens) */
                g_screens = (Screen *)realloc(g_screens, sizeof(Screen) * (size_t)(g_nscreens + 1));
                sc = &g_screens[g_nscreens++];
                sc->room = ri;
                sc->pos = world_room_point(G.w, ri, x, y, z);
                str_copy(sc->img, img, sizeof(sc->img));
            }
            l += strcspn(l, ";\r\n");
            if (*l == ';') l++;
        }
    }
    free(buf);
    plat_log("screens: %d", g_nscreens);
}

static void screens_update(vec3 eye, vec3 fwd)
{
    int i;
    G.screen_hover = 0;
    if (g_screen_shown >= 0) {
        G.in_menu = 1;
        if ((G.in.pressed & (BTN_CROSS | BTN_CIRCLE | BTN_TRIANGLE)) || G.in.touch_down) { g_screen_shown = -1; G.in_menu = 0; }
        G.in.pressed &= ~(unsigned)(BTN_CROSS | BTN_CIRCLE | BTN_TRIANGLE);
        return;
    }
    if (G.in_menu || G.closest_door >= 0 || G.pl.kill_timer < 0) return;
    for (i = 0; i < g_nscreens; i++) {
        const Screen *sc = &g_screens[i];
        vec3 d;
        float len;
        if (sc->room != G.pl.room) continue;
        d = v3sub(sc->pos, eye);
        len = v3len(d);
        if (len > 1.2f || len < 0.01f || v3dot(v3scale(d, 1.0f / len), fwd) < 0.9f) continue;
        G.screen_hover = 1;
        hud_prompt("X  look at the screen");
        if (G.in.pressed & BTN_CROSS) {
            g_screen_shown = i;
            snd_play(snd_get("Interact/Button"), 1.0f, 0, 0);
            G.in.pressed &= ~(unsigned)BTN_CROSS;
        }
        return;
    }
}

static void screens_draw(void)
{
    char rel[48];
    const Tex *t;
    float w, h = 500.0f;
    if (g_screen_shown < 0) return;
    snprintf(rel, sizeof(rel), "gfx/screens/%s", g_screens[g_screen_shown].img);
    t = img_get(rel, TEXF_CLAMP);
    if (!t) return;
    w = (float)t->w * h / (float)(t->h ? t->h : 1);
    if (w > 940.0f) { h *= 940.0f / w; w = 940.0f; }
    ui_image(t, 480.0f - w / 2, 272.0f - h / 2, w, h, COL_WHITE);
}

/* Euclid's save spots: a room screen being looked at (or shown), a security monitor close in front */
static int save_spot_near(void) { return g_save_spot; }

static void update_doors_input(void)
{
    vec3 eye, fwd;
    float pitch, yaw, roll;
    int which = 0;
    player_camera(&eye, &pitch, &yaw, &roll);
    fwd = m4_dir(m4_entity(v3(0, 0, 0), pitch, yaw, 0, 1, 1, 1), v3(0, 0, 1));
    G.door_hit = -1;
    G.closest_door = G.in_menu ? -1 : world_door_button(G.w, eye, fwd, 0.9f, &which);
#ifndef __vita__
    {
        /* (tests: SCP_AIM_AT="frame,x,y,z,tx,ty,tz": stand at x,y,z then and look at tx,ty,tz) */
        if (getenv("SCP_AIM_AT")) {
            int fr = -1;
            float x, y, z, tx, ty, tz;
            if (sscanf(getenv("SCP_AIM_AT"), "%d,%f,%f,%f,%f,%f,%f", &fr, &x, &y, &z, &tx, &ty, &tz) == 7 && fr == (int)G.frame) {
                vec3 to;
                player_teleport(v3(x, y, z));
                to = v3sub(v3(tx, ty, tz), v3(x, y + 0.6f, z));
                G.pl.yaw = atan2f(-to.x, to.z) / DEG2RAD;
                G.pl.pitch = atan2f(-to.y, sqrtf(to.x * to.x + to.z * to.z)) / DEG2RAD;
            }
        }
        /* (tests: SCP_PRESS="frame,door;frame,door": that door's button is pressed then) */
        const char *pr = getenv("SCP_PRESS");
        while (pr && *pr) {
            int fr, di;
            if (sscanf(pr, "%d,%d", &fr, &di) == 2 && fr == (int)G.frame && di >= 0 && di < G.w->ndoors) {
                G.closest_door = di;
                G.in.pressed |= BTN_CROSS;
                plat_log("press: door %d (locked %d elevator %d)", di, G.w->doors[di].locked, G.w->doors[di].is_elevator);
            }
            pr = strchr(pr, ';');
            if (pr) pr++;
        }
    }
#endif
    screens_update(eye, fwd);
    {
        int was = g_save_spot;
        g_save_spot = G.screen_hover || g_screen_shown >= 0 || events_save_monitor_near(eye, fwd);
        if (G.set.difficulty == 1 && g_save_spot && !was && G.pl.msg_timer <= 0) player_msg("Press SELECT to save.", 4);
    }
#ifndef __vita__
    if (getenv("SCP_HAND_TEST")) {
        /* (a point 30 degrees to the right of the view and below: the hand should be right of and under the centre) */
        float a = yaw - 30.0f;
        hud_hand(2, v3(eye.x - sinf(a * DEG2RAD), eye.y - 0.4f, eye.z + cosf(a * DEG2RAD)));
    }
#endif
    if (G.closest_door >= 0 && G.closest_item >= 0) {
        /* (a button behind the player gives way to an item in front) */
        vec3 to = v3norm(v3sub(G.w->doors[G.closest_door].btn[clampi(which, 0, 1)], eye));
        if (v3dot(to, fwd) < 0.82f) G.closest_door = -1;
    }
    if (G.closest_door < 0 || G.pl.kill_timer < 0) return;
    hud_prompt("X  press the button");
    hud_hand(1, G.w->doors[G.closest_door].btn[clampi(which, 0, 1)]);
    if (G.in.pressed & BTN_CROSS) {
        WDoor *d = &G.w->doors[G.closest_door];
        G.door_hit = G.closest_door;
        if (d->locked && d->is_elevator) {
            /* an elevator's door (UseDoor: IsElevatorDoor 1 called, 3 here, 2 on its way) */
            if (d->is_elevator == 1) player_msg("You called the elevator.", 5);
            else if (d->is_elevator == 3) player_msg("The elevator is already on this floor.", 5);
            else if (strcmp(G.pl.msg, "You called the elevator.")) {
                if (!strcmp(G.pl.msg, "You already called the elevator.") || G.pl.msg_timer < 70.0f * 3.0f) {
                    static const char *const m[4] = { "Stop spamming the button.", "Pressing it harder does not make the elevator come faster.",
                                                      "If you continue pressing this button I will generate a Memory Access Violation.", "You already called the elevator." };
                    int r = Rand(1, 10);
                    player_msg(m[r <= 3 ? r - 1 : 3], 7);
                }
            } else
                player_msg("You already called the elevator.", 7);
            return;
        }
        if (d->keycard > 0) {
            int lvl = -1;
            if (G.selected_item >= 0) {
                const char *t = g_itpl[g_items[G.selected_item].tmpl].temp;
                if (!strncmp(t, "key", 3) && t[3] >= '1' && t[3] <= '6') lvl = t[3] - '0';
            }
            if (G.selected_item < 0 || lvl < 0) { player_msg("A keycard is required to operate this door.", 7); return; }
            G.selected_item = -1;
            if (lvl >= d->keycard) {
                if (d->locked) { snd_play(snd_get("Interact/KeycardUse2"), 1, 0, 0); player_msg("The keycard was inserted into the slot but nothing happened.", 7); return; }
                snd_play(snd_get("Interact/KeycardUse1"), 1, 0, 0);
                player_msg("The keycard was inserted into the slot.", 7);
            } else {
                char buf[128];
                snd_play(snd_get("Interact/KeycardUse2"), 1, 0, 0);
                if (d->locked) player_msg("The keycard was inserted into the slot but nothing happened.", 7);
                else { snprintf(buf, sizeof(buf), "A keycard with security clearance %d or higher is required to operate this door.", d->keycard); player_msg(buf, 7); }
                return;
            }
        } else if (d->keycard < 0) {
            int ok = 0;
            if (G.selected_item >= 0) {
                const char *t = g_itpl[g_items[G.selected_item].tmpl].temp;
                ok = (!strcmp(t, "hand") && d->keycard == -1) || (!strcmp(t, "hand2") && d->keycard == -2);
            }
            G.selected_item = -1;
            if (!ok) {
                snd_play(snd_get("Interact/ScannerUse2"), 1, 0, 0);
                player_msg("You placed your palm onto the scanner. The scanner reads: \"DNA does not match known sample. Access denied.\"", 10);
                return;
            }
            snd_play(snd_get("Interact/ScannerUse1"), 1, 0, 0);
            player_msg("You place the palm of the hand onto the scanner. The scanner reads: \"DNA verified. Access granted.\"", 10);
        } else if (d->code[0]) {
            /* the keypad (open doors close with the button) */
            if (!d->open) { snd_play(snd_get("Interact/Button"), 1, 0, 0); keypad_open(G.closest_door); return; }
            snd_play(snd_get("Interact/Button"), 1, 0, 0);
        } else {
            if (d->locked) {
                snd_play(snd_get("Interact/Button2"), 1, 0, 0);
                player_msg(d->open ? "You pushed the button but nothing happened." : "The door appears to be locked.", 5);
                return;
            }
            snd_play(snd_get("Interact/Button"), 1, 0, 0);
        }
        world_door_set(G.w, G.closest_door, !d->open, 1);
    }
}

#ifndef __vita__
/* (tests: SCP_MONKEY=seed: random buttons and sticks, held for a while, to shake out crashes in every menu and
 * item; never START / SELECT so it stays in the game) */
static void monkey_input(Input *in)
{
    static unsigned rng = 0, held = 0, prev = 0;
    static float lx, ly, rx, ry;
    static int hold;
    if (!rng) rng = (unsigned)atoi(getenv("SCP_MONKEY")) * 2654435761u + 1u;
#define MR() (rng = rng * 1103515245u + 12345u, (rng >> 16) & 0x7fff)
    if (hold-- <= 0) {
        static const unsigned btn[] = { BTN_CROSS, BTN_CIRCLE, BTN_SQUARE, BTN_TRIANGLE, BTN_L, BTN_R, BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT };
        held = 0;
        if (MR() % 3) held |= btn[MR() % 10];
        if (MR() % 4 == 0) held |= btn[MR() % 10];
        lx = (float)((int)(MR() % 201) - 100) / 100.0f;
        ly = (float)((int)(MR() % 201) - 100) / 100.0f;
        rx = (float)((int)(MR() % 201) - 100) / 150.0f;
        ry = (float)((int)(MR() % 201) - 100) / 300.0f;
        hold = 2 + (int)(MR() % 30);
    }
#undef MR
    in->held = held;
    in->pressed = held & ~prev;
    in->released = prev & ~held;
    prev = held;
    in->lx = lx; in->ly = ly; in->rx = rx; in->ry = ry;
}
#endif

/* Where a frame's CPU time went, for the bench's hitch lines: phase marks through play_frame (plat_time, cheap), logged
 * with "BENCH hitch" when the frame's work passes g_hitch_ms (the Vita 40 ms; the PC SCP_HITCH=ms) */
enum { PH_DOORS, PH_MOVE, PH_STREAM, PH_NPCS, PH_EVENTS, PH_FX, PH_AUDIO, PH_FEED, PH_WORLD, PH_HUD, PH_N };
static const char *g_ph_name[PH_N] = { "doors", "move", "stream", "npcs", "events", "fx", "audio", "feed", "world", "hud" };
static double g_ph[PH_N], g_ph_t;
static float g_hitch_ms = 40.0f;
#define PH_MARK(i) do { double t_ = plat_time(); g_ph[i] = t_ - g_ph_t; g_ph_t = t_; } while (0)

float g_slow_ms = 10.0f;
void slow_op(const char *what, const char *name, double t0)
{
    double ms = (plat_time() - t0) * 1000.0;
    if (G.bench && ms >= g_slow_ms) plat_log("BENCH slow load %.1f ms: %s %s", ms, what, name ? name : "");
}

/* The frame rate limit "Auto" (G.set.fps30 == 2, the default): 60 while the frames fit one refresh, a steady 30
 * (each frame two refreshes) while they don't, instead of frames mixing one and two refreshes (uneven motion, the
 * "dips"). Down: 10% of the last 90 frames took two refreshes or more. Up: three timings in a row of a whole frame
 * under 14.5 ms (the CPU's part plus what the GPU still had to do, timed alone: the GPU emptied the frame before,
 * as the bench times it), one every 120 frames (4 s at 30) while the CPU's part is under 12 ms, once the hold
 * (8 s, doubled up to 64 s each time 60 lasted under 10 s) has passed. The bench keeps 60 (its numbers comparable). */
static struct { int cap30, miss, n, ok, phase, frames; double wait, hold, up; } g_fa;

static void fps_auto_frame(double raw)
{
    double T = plat_refresh_period();
    if (G.set.fps30 != 2) { g_fa.cap30 = 0; return; }     /* (60 or 30 chosen: the menu set the cap) */
    if ((g_bench.on && !g_bench.fps_auto) || T <= 0.0 || g_state != ST_PLAY) return;   /* (paused: as it was) */
    if (g_fa.cap30) { g_fa.hold -= raw; return; }
    g_fa.up += raw;
    g_fa.n++;
    if (raw > T * 1.5) g_fa.miss++;
    if (g_fa.n < 90) return;
    if (g_fa.miss >= 9) {
        /* (back down within 10 s of going up: wait twice as long before the next try) */
        g_fa.wait = g_fa.up < 10.0 && g_fa.wait > 0.0 ? minf((float)g_fa.wait * 2.0f, 64.0f) : 8.0;
        g_fa.hold = g_fa.wait;
        g_fa.cap30 = 1;
        g_fa.ok = g_fa.frames = g_fa.phase = 0;
        plat_set_fps_cap(1);
        plat_log("frame rate: steady 30 (%d of 90 frames past a refresh; next try in %.0f s)", g_fa.miss, g_fa.wait);
    }
    g_fa.n = g_fa.miss = 0;
}

/* after the swap: Auto's timing while at 30 (two GPU waits, 4 s apart at least, only while the CPU's part is short) */
static void fps_auto_after_swap(double frame_start, double work)
{
    if (!g_fa.cap30 || G.set.fps30 != 2 || (g_bench.on && !g_bench.fps_auto) || g_state != ST_PLAY) { g_fa.phase = 0; return; }
    if (g_fa.phase == 1) {
        double whole;
        plat_gpu_finish();
        whole = plat_time() - frame_start;
        g_fa.phase = 0;
        g_fa.frames = 0;
        g_fa.ok = whole < 0.0145 ? g_fa.ok + 1 : 0;
        if (g_fa.ok >= 3) {
            g_fa.cap30 = 0;
            g_fa.up = 0.0;
            g_fa.n = g_fa.miss = 0;
            plat_set_fps_cap(0);
            plat_log("frame rate: 60 (whole frames %.1f ms)", whole * 1000.0);
        }
    } else if (g_fa.hold <= 0.0 && ++g_fa.frames >= 120 && work < 0.012) {
        plat_gpu_finish();             /* (the GPU emptied: the next frame is timed alone) */
        g_fa.phase = 1;
    }
}

static void hitch_log(double work)
{
    char b[256];
    int i, n = 0;
    if (!g_bench.on || work * 1000.0 < g_hitch_ms || g_state != ST_PLAY) return;
    for (i = 0; i < PH_N && n < (int)sizeof(b) - 24; i++)
        if (g_ph[i] * 1000.0 >= 0.5) n += snprintf(b + n, sizeof(b) - (size_t)n, " %s %.1f", g_ph_name[i], g_ph[i] * 1000.0);
    b[n] = 0;
    plat_log("BENCH hitch %.1f ms (%s):%s", work * 1000.0, G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "-", b);
}

/* the difficulty's saveType: Safe anywhere, Euclid at the screens and monitors, Keter only as it quits; never in
 * the intro, at Gate A or up Gate B's elevator. 1: saved on Keter, the game is to be left */
static int do_save(void)
{
    const char *rn = G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "";
    /* (the intro room only counts while the intro runs: its large bounds must not block saving later) */
    int here = !(intro_active() && !strcmp(rn, "173")) && strcmp(rn, "gatea") &&
               !(!strcmp(rn, "exit1") && G.pl.pos.y - G.w->rooms[G.pl.room].off.y > 1040.0f * RS);
    if (G.set.difficulty == 2) {
        if (!here || G.no_save) player_msg("You cannot save in this location.", 4);
        else if (save_game(G.save_name) == 0) return 1;
        else player_msg("The game could not be saved (is the memory card full?).", 5);
    } else if (!here) player_msg("You cannot save in this location.", 4);
    else if (G.no_save) player_msg("You cannot save at this moment.", 4);
    else if (G.set.difficulty == 1 && !save_spot_near()) player_msg("Saving is only permitted on clickable monitors scattered throughout the facility.", 5);
    else if (save_game(G.save_name) == 0) {
        G.run_has_save = 1;
        player_msg("Game progress saved.", 4);
        snd_play(snd_get(G.set.difficulty == 1 ? "General/Save2" : "General/Save1"), 1.0f, 0, 0);
    } else
        player_msg("The game could not be saved (is the memory card full?).", 5);
    return 0;
}

static void play_frame(void)
{
    int hit;
    memset(g_ph, 0, sizeof(g_ph));
    g_ph_t = plat_time();
    if (G.in.pressed & BTN_START && !inventory_open()) {
        g_state = ST_PAUSE;
        menu_open(SCREEN_PAUSE);
        audio_pause(1);
        return;
    }
    world_update_doors(G.w, G.dt, &G.pl.pos, &hit);
    /* SELECT saves; Circle only closes and puts away, so saving never unequips anything */
    int quick_save = (G.in.pressed & BTN_SELECT) && !G.in_menu && !inventory_open() && !keypad_is_open() && !scp294_active() &&
                     G.pl.kill_timer >= 0 && G.pl.playable;
    inventory_update();
    keypad_update();
    scp294_update();
    PH_MARK(PH_DOORS);
    if (g_bench.on) bench_tour_step(G.dt);
    else player_update();
    PH_MARK(PH_MOVE);
#ifndef __vita__
    g_room_overdraw = getenv("SCP_OVERDRAW") ? atoi(getenv("SCP_OVERDRAW")) : 0;   /* (2: the alpha-tested fragments kept, not rasterized) */
    if (getenv("SCP_FREEZE")) {
        /* (debug: hold the warped camera still, in the air too) */
        static int held;
        static vec3 at;
        if (!held && G.frame > 2) { held = 1; at = G.pl.pos; }
        if (held) { G.pl.pos = at; G.pl.drop_speed = 0; }
    }
#endif
    G.pl.room = world_room_at(G.w, G.pl.pos);
    if (d1499_active()) G.pl.room = d1499_room();         /* (out on its ground, away from the church too) */
    world_stream(G.w, G.pl.pos, 0, NULL);
    PH_MARK(PH_STREAM);
    if (!g_bench.on) {
        update_doors_input();
        items_update();
    }
    /* LightVolume follows TempLightVolume (the lights round the player, 1 in most places, more in the lit offices
     * and halls: the view reaches farther there, as on the PC); SCP-066 / room2storage set it lower during the frame.
     * Options > View distance (config.txt viewdist=1); off (the default) keeps it at 1: the fog at 6 everywhere. */
    G.temp_light_vol = G.set.viewdist ? minf(world_light_volume(G.w, G.pl.pos), g_lv_max) : 1.0f;
    G.light_vol = curve_value(G.temp_light_vol, G.light_vol > 0.0f ? G.light_vol : 1.0f, 50.0f);
    if (g_bench.on) bench_light_volume(G.light_vol);
    if (G.deaf_timer > 0) G.deaf_timer = maxf(G.deaf_timer - G.fps_factor, 0.0f);
    audio_deaf(G.deaf_timer > 0);
    PH_MARK(PH_MOVE);
    npcs_update();
    PH_MARK(PH_NPCS);
    if (quick_save && !G.in_menu) {
        if (G.set.difficulty == 2) player_msg("Use Save & Quit in the pause menu.", 4);
        else do_save();
    }
    events_update();
    PH_MARK(PH_EVENTS);
    /* (darkA: SCP-294's panel, the S-NAV in the hand, a screen looked at) */
    if (scp294_active()) G.pl.dark = 1.0f;
    if (!G.wearing_nvg) G.pl.dark = maxf((1.0f - G.secondary_light) * 0.9f, G.pl.dark);
    G.w->lights_off = G.secondary_light <= 0.5f;
    if (items_nav_held() || g_screen_shown >= 0) G.pl.dark = maxf(G.pl.dark, 0.5f);
    decals_update();
    particles_update();
    PH_MARK(PH_FX);
    audio_update(G.dt);
    PH_MARK(PH_AUDIO);
    memset(&g_draw_stats, 0, sizeof(g_draw_stats));
    render_feed();
    PH_MARK(PH_FEED);
    blur_begin();
    low_begin();
    render_world();
    low_end();
    PH_MARK(PH_WORLD);
    ui_begin();
    items_overlays_draw();
    events_hud();
    ui_end();
    hud_draw(g_fps);
    ui_begin();
    inventory_draw();
    keypad_draw();
    scp294_draw();
    screens_draw();
    achv_popups_draw(G.dt);
    ui_end();
    PH_MARK(PH_HUD);
    if (G.pl.kill_timer < -360.0f || G.pl.dead == 2) {
        if (G.pl.dead == 2) {
            free_game();
            g_state = ST_MENU;
            menu_open(SCREEN_TITLE);
            if (endings_menu_breath) { endings_menu_breath = 0; snd_play(snd_get("Ending/MenuBreath"), 1.0f, 0, 0); }
            return;
        }
        g_state = ST_DEAD;
        menu_open(SCREEN_DEAD);
        if (G.set.difficulty == 2) save_delete(G.save_name);
    }
}

#ifdef __vita__
#define main scp_main            /* (plat_vita.c's main runs the game in a thread made on core 0) */
#endif
int main(int argc, char **argv)
{
    double last;
    (void)argc;
    (void)argv;
    plat_init(&g_w, &g_h);
    plat_log("SCP - Containment Breach for PS Vita, build " SCP_BUILD_STR);
    gfx_init(g_w, g_h);
    font_init();
    if (unzip_pending(unzip_progress) > 0) font_init();   /* (any font still missing) */
    {
        char dp[600];
        if (!plat_file_exists(data_path(dp, sizeof(dp), "rooms.txt")))
            plat_fatal("The game's data was not found.\n\nCopy scpcb-Vita-data.zip, as it is, to ux0:data/ (or unpack it "
                       "into ux0:data/ on a computer), then start the game again.\n\n(looked for %s/rooms.txt)",
                       plat_data_dir());
    }
    audio_init();
    memset(&G, 0, sizeof(G));
    G.set.sfx_vol = 1.0f;
    G.set.music_vol = 0.6f;
    G.set.sensitivity = 0.5f;
    G.set.hud = 1;
    G.set.blur = 1;
    G.set.dynres = 1;
    G.set.aa = plat_aa();
    G.set.fps30 = 2;                     /* (Auto: 60, or a steady 30 when 60 does not hold) */
    G.set.viewdist = 0;                  /* (fog at 6; 1: the lights' LightVolume, as on the PC: up to twice the draws
                                            in the lit heavy containment, so a choice, not the default, until the
                                            Vita's numbers are in) */
    config_load();
    items_init();
    menu_init();
    bench_load();
#ifndef __vita__
    if (getenv("SCP_LVMAX")) g_lv_max = (float)atof(getenv("SCP_LVMAX"));
#endif
    if (getenv("SCP_SEED")) {
#ifndef __vita__
        if (getenv("SCP_LOAD")) load_game(getenv("SCP_LOAD"));
        else
#endif
        new_game(getenv("SCP_SEED"), getenv("SCP_INTRO") != NULL, getenv("SCP_DIFF") ? atoi(getenv("SCP_DIFF")) : 0);
        g_state = ST_PLAY;
#ifndef __vita__
        if (getenv("SCP_LVSCAN")) {
            /* (tests: TempLightVolume at every room's centre, every room loaded) */
            int i;
            G.w->load_dist = G.w->keep_dist = 1e6f;
            world_stream(G.w, G.pl.pos, 1, NULL);
            for (i = 0; i < G.w->nrooms; i++) {
                vec3 c = v3add(G.w->rooms[i].off, v3(0, 0.5f, 0));
                int k;
                for (k = 0; k < G.w->nrooms; k++) G.w->rooms[k].dist = 0.0f;   /* (world_light_volume reads them) */
                plat_log("lvscan %.2f %s at %.0f %.0f", (double)world_light_volume(G.w, c), world_room_name(G.w, i), c.x, c.z);
                if (getenv("SCP_LVROOM") && !strcmp(getenv("SCP_LVROOM"), world_room_name(G.w, i))) {
                    const WTpl *t = &G.w->tpl[G.w->rooms[i].tmpl];
                    for (k = 0; k < (int)t->room.hdr.num_lights; k++)
                        plat_log("  light %d: %.2f %.2f %.2f range %.2f at %.2f %.2f %.2f", k, t->room.lights[k].color[0], t->room.lights[k].color[1],
                                 t->room.lights[k].color[2], t->room.lights[k].range, t->room.lights[k].pos[0], t->room.lights[k].pos[1], t->room.lights[k].pos[2]);
                }
            }
            plat_shutdown();
            return 0;
        }
        if (getenv("SCP_VISTEST")) {
            /* (tests: world_visible, in pieces, against the one-box world_pick on lines between waypoints) */
            int k, same = 0, diff = 0, n = atoi(getenv("SCP_VISTEST"));
            double ta = 0, tb = 0, t0;
            unsigned rs = 12345;
            G.w->load_dist = G.w->keep_dist = 1e6f;     /* (every room in) */
            world_stream(G.w, G.pl.pos, 1, NULL);
            for (k = 0; k < n; k++) {
                int i, j, a, b;
                vec3 p, q;
                rs = rs * 1103515245u + 12345u; i = (int)((rs >> 8) % (unsigned)nav_count());
                rs = rs * 1103515245u + 12345u; j = (int)((rs >> 8) % (unsigned)nav_count());
                p = v3add(nav_pos(i), v3(0, 0.4f, 0));
                q = v3add(nav_pos(j), v3(0, 0.3f, 0));
                if (v3dist(p, q) > 30.0f) { k--; continue; }
                t0 = plat_time(); a = !world_pick(G.w, p, q, NULL, NULL); ta += plat_time() - t0;
                t0 = plat_time(); b = world_visible(G.w, p, q); tb += plat_time() - t0;
                if (a == b) same++; else { diff++; if (diff < 10) { int of; world_pick(G.w, p, q, NULL, NULL); of = g_soup.overflow; plat_log("vistest differs: %.2f %.2f %.2f -> %.2f %.2f %.2f: box %d pieces %d (box soup %d tris, overflow %d)", p.x, p.y, p.z, q.x, q.y, q.z, a, b, g_soup.ntris, of); } }
            }
            plat_log("vistest: %d lines, %d same, %d differ; one box %.3f ms, pieces %.3f ms each", n, same, diff, ta * 1000.0 / n, tb * 1000.0 / n);
            plat_shutdown();
            return 0;
        }
        if (getenv("SCP_WARP")) events_debug_warp(getenv("SCP_WARP"));
        if (getenv("SCP_PICK")) {
            /* (tests: the floor under x,z: a line of picks along x) */
            float px = 0, pz = 0, k;
            sscanf(getenv("SCP_PICK"), "%f,%f", &px, &pz);
            world_stream(G.w, v3(px, 0.3f, pz), 1, NULL);
            for (k = -0.6f; k <= 0.61f; k += 0.1f) {
                float t = -1;
                int hit = world_pick(G.w, v3(px + k, 3.0f, pz), v3(px + k, -3.0f, pz), &t, NULL);
                plat_log("pick %.2f %.2f: %s %.3f", px + k, pz, hit ? "floor at" : "nothing", hit ? 3.0f - 6.0f * t : 0.0f);
            }
        }
        if (getenv("SCP_NVG")) G.wearing_nvg = 1;
        if (getenv("SCP_GOD")) G.pl.godmode = 1;
        if (getenv("SCP_INFECT")) G.pl.infect = (float)atof(getenv("SCP_INFECT"));
        if (getenv("SCP_SANITY")) G.pl.sanity = (float)atof(getenv("SCP_SANITY"));
        if (getenv("SCP_LIGHTS_OFF")) G.secondary_light = 0.0f;
        if (getenv("SCP_CREDITS")) endings_debug_credits((float)atof(getenv("SCP_CREDITS")));
        if (getenv("SCP_OPENDOORS")) world_open_all_doors(G.w);
        if (getenv("SCP_TOUCH1123")) events_touch_1123();
        if (getenv("SCP_294")) scp294_open(G.pl.pos, NULL);
        if (getenv("SCP_KEYPAD")) { keypad_open(0); str_copy(g_kp_in, getenv("SCP_KEYPAD"), sizeof(g_kp_in)); g_kp_sel = 6; }
        if (getenv("SCP_ACHV")) {
            /* "n,n,...": earn these; "menu" too: open the pause menu's page */
            const char *s = getenv("SCP_ACHV");
            while (*s) { if (*s >= '0' && *s <= '9') { achv_give(atoi(s)); while (*s >= '0' && *s <= '9') s++; } else s++; }
            if (strstr(getenv("SCP_ACHV"), "menu")) { g_state = ST_PAUSE; menu_open(SCREEN_ACHV); }
        }
        if (getenv("SCP_OPTIONS")) { g_state = ST_PAUSE; menu_open(SCREEN_OPTIONS); }   /* (tests: the options page) */
        if (getenv("SCP_PAUSE")) { g_state = ST_PAUSE; menu_open(SCREEN_PAUSE); }       /* (tests: the pause menu) */
        if (getenv("SCP_YAW")) G.pl.yaw = (float)atof(getenv("SCP_YAW"));
        if (getenv("SCP_SL_LEVER") && event_find("room2sl") >= 0) g_events[event_find("room2sl")].state3 = (float)atof(getenv("SCP_SL_LEVER"));
        if (getenv("SCP_GIVE")) items_debug_give(getenv("SCP_GIVE"));
        if (getenv("SCP_LOOK_ITEM")) {
            /* stand 0.8 from the nearest item with that tempname, looking down at it */
            int i, best = -1;
            float bd = 1e9f;
            for (i = 0; i < g_nitems; i++)
                if (g_items[i].alive && !g_items[i].picked && !strcmp(g_itpl[g_items[i].tmpl].temp, getenv("SCP_LOOK_ITEM")) && v3dist(g_items[i].pos, G.pl.pos) < bd) {
                    bd = v3dist(g_items[i].pos, G.pl.pos);
                    best = i;
                }
            if (best >= 0) {
                vec3 ip = g_items[best].pos;
                player_teleport(v3(ip.x, ip.y + 0.6f, ip.z - 0.7f));
                G.pl.yaw = 0;
                G.pl.pitch = 35;
                plat_log("look: item %d at %.2f %.2f %.2f", best, ip.x, ip.y, ip.z);
            }
        }
        if (getenv("SCP_ROOM106") && event_find("room106") >= 0) {
            /* transmission,magnets,state,state3 */
            Event *e = &g_events[event_find("room106")];
            float a = 0, b = 0, c = 0, d = 0;
            sscanf(getenv("SCP_ROOM106"), "%f,%f,%f,%f", &a, &b, &c, &d);
            e->timer = a; e->state2 = b; e->state = c; e->state3 = d;
        }
        if (getenv("SCP_NO173") && g_n173 >= 0) g_npcs[g_n173].idle = 3;
        if (getenv("SCP_MTF")) {
            /* a squad this far ahead of the player */
            vec3 f = yaw_dir(G.pl.yaw);
            float d = (float)atof(getenv("SCP_MTF"));
            mtf_spawn(v3(G.pl.pos.x + f.x * d, G.pl.pos.y + 0.2f, G.pl.pos.z + f.z * d));
        }
        if (getenv("SCP_049")) {
            /* SCP-049 this far ahead, active */
            vec3 f = yaw_dir(G.pl.yaw);
            float d = (float)atof(getenv("SCP_049"));
            int k = npc_create(NPC_049, v3(G.pl.pos.x + f.x * d, G.pl.pos.y + 0.2f, G.pl.pos.z + f.z * d), G.pl.yaw + 180.0f);
            if (k >= 0) g_npcs[k].state = 2;
        }
        if (getenv("SCP_SPAWN")) {
            /* "type,dist[,frame[,state]]": an NPC this far ahead facing the player, frozen (event 0) unless a state is given */
            int type = 0;
            float d = 2.0f, fr = -1.0f, st = -1.0f;
            vec3 f = yaw_dir(G.pl.yaw);
            int k;
            sscanf(getenv("SCP_SPAWN"), "%d,%f,%f,%f", &type, &d, &fr, &st);
            k = npc_create(type, v3(G.pl.pos.x + f.x * d, G.pl.pos.y + 0.2f, G.pl.pos.z + f.z * d), G.pl.yaw + 180.0f);
            if (k >= 0) { g_npcs[k].event = 0; g_npcs[k].hidden = 0; g_npcs[k].angle = g_npcs[k].yaw; if (fr >= 0) g_npcs[k].frame = fr; if (type == NPC_106) g_npcs[k].idle = 1; if (st >= 0) { g_npcs[k].event = -1; g_npcs[k].state = st; } }
        }
        if (getenv("SCP_106") && g_n106 >= 0) {
            /* SCP-106 comes up at the player now */
            g_npcs[g_n106].state = -0.1f;
            g_npcs[g_n106].idle = 0;
            g_npcs[g_n106].pos = v3(G.pl.pos.x, G.pl.pos.y - 30.0f, G.pl.pos.z);
        }
        if (getenv("SCP_1025")) G.scp1025[clampi(atoi(getenv("SCP_1025")), 0, 5)] = 1.0f;
        if (getenv("SCP_427")) G.i427_timer = (float)atof(getenv("SCP_427")) * 70.0f;
        if (getenv("SCP_1499")) {
            /* "1": put SCP-1499 on; "lx,lz,yaw": and stand there (world units from the church's centre) */
            float lx, lz, yaw, pitch = 0;
            G.wearing_1499 = 1;
            d1499_enter();
            if (sscanf(getenv("SCP_1499"), "%f,%f,%f,%f", &lx, &lz, &yaw, &pitch) >= 3 && d1499_room() >= 0) {
                player_teleport(world_room_point(G.w, d1499_room(), lx, 0.5f, lz));
                G.pl.yaw = yaw;
                G.pl.pitch = pitch;
            }
        }
#endif
    } else
        music_play("Menu", 0.6f);
    last = plat_time();
    g_bench.start = last;
#ifndef __vita__
    if (getenv("SCP_HITCH")) g_hitch_ms = (float)atof(getenv("SCP_HITCH"));
    if (getenv("SCP_SLOWOP")) g_slow_ms = (float)atof(getenv("SCP_SLOWOP"));
    { extern int G_slow_flags; G_slow_flags = getenv("SCP_SLOWFLAGS") != NULL; }
#endif
    while (!G.in.quit) {
        double now = plat_time();
        fps_auto_frame(now - last);
        G.dt = (float)frame_step(now - last);
        if (g_state == ST_PLAY) dyn_res_frame(now - last);
#ifndef __vita__
        if (getenv("SCP_TIMESCALE")) G.dt *= (float)atof(getenv("SCP_TIMESCALE"));
        if (getenv("SCP_FIXED_DT")) G.dt = 1.0f / 70.0f;      /* (tests: one tick a frame) */
        if (getenv("SCP_DT")) G.dt = (float)atof(getenv("SCP_DT"));   /* (tests: a fixed frame time, e.g. a slow Vita frame) */
#endif
        if (G.dt > 0.1f) G.dt = 0.1f;
        if (G.dt < 0.0001f) G.dt = 0.0001f;
        last = now;
        G.fps_factor = G.dt * 70.0f;
        G.frame++;
#ifndef __vita__
        if (getenv("SCP_SAVE_AT") && G.frame == atoi(getenv("SCP_SAVE_AT")) && g_state == ST_PLAY) plat_log("debug save: %d", save_game("dbg"));
        if (getenv("SCP_BLUR") && g_state == ST_PLAY) G.pl.blur_timer = (float)atof(getenv("SCP_BLUR"));   /* (tests: the blur held) */
        if (getenv("SCP_PLAY") && g_state == ST_PLAY) {
            /* (a sound played at frame 30, its channel looked at every 100 frames) */
            static int ch;
            if (G.frame == 30) ch = snd_play(snd_get(getenv("SCP_PLAY")), 1.0f, 0, 0);
            if (G.frame > 30 && G.frame % 100 == 0) plat_log("play %s: channel %d playing %d", getenv("SCP_PLAY"), ch, ch_playing(ch));
        }
        /* (a second world in the same run: the caches across free_game) */
        if (getenv("SCP_RELOAD_AT") && G.frame == atoi(getenv("SCP_RELOAD_AT")) && g_state == ST_PLAY) plat_log("debug load: %d", load_game("dbg"));
        if (getenv("SCP_NEWGAME_AT") && G.frame == atoi(getenv("SCP_NEWGAME_AT")) && g_state == ST_PLAY) {
            plat_log("debug new game: %d", new_game("second", 0, 0));
            if (getenv("SCP_WARP2")) events_debug_warp(getenv("SCP_WARP2"));
        }
#endif
        g_ms_frame = g_ms_frame * 0.95f + G.dt * 1000.0f * 0.05f;
        g_cpu_ms = g_cpu_ms * 0.95f + (float)(g_frame_work * 1000.0) * 0.05f;
        g_fps = 1000.0f / maxf(g_ms_frame, 0.1f);
        plat_poll(&G.in);
#ifndef __vita__
        if (getenv("SCP_MONKEY") && g_state == ST_PLAY) monkey_input(&G.in);
        {
            /* (tests: SCP_TAP="frame,x,y;...": a finger down on the touch screen then; SCP_BTN="frame,mask;...") */
            static unsigned tf;
            const char *t = getenv("SCP_TAP");
            int fr;
            float x, y;
            unsigned m;
            tf++;
            while (t && *t) {
                if (sscanf(t, "%d,%f,%f", &fr, &x, &y) == 3 && (unsigned)fr == tf) {
                    G.in.ntouch = 1; G.in.tx[0] = x; G.in.ty[0] = y; G.in.touch_down = 1;
                    plat_log("tap %.0f %.0f at frame %u", (double)x, (double)y, tf);
                }
                t = strchr(t, ';');
                if (t) t++;
            }
            t = getenv("SCP_BTN");
            while (t && *t) {
                if (sscanf(t, "%d,%u", &fr, &m) == 2 && (unsigned)fr == tf) { G.in.pressed |= m; G.in.held |= m; }
                t = strchr(t, ';');
                if (t) t++;
            }
        }
#endif
        switch (g_state) {
        case ST_MENU: {
            int act;
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            act = menu_frame(G.dt);
            if (g_bench.on && now - g_bench.start > g_bench.title_secs) {
                plat_log("BENCH title screen for %.0f s", g_bench.title_secs);
                act = MENU_NEW_GAME;
                str_copy(menu_new_seed, g_bench.seed, sizeof(menu_new_seed));
                menu_new_intro = 0;
            }
            if (act == MENU_NEW_GAME) {
                double t_new = plat_time();
                music_stop();
                if (new_game(menu_new_seed, menu_new_intro, menu_new_difficulty) == 0) {
                    loading_wait();
                    g_state = ST_PLAY;
                    if (g_bench.on) plat_log("BENCH new game loaded in %.1f s", plat_time() - t_new);
                    if (g_bench.on) {
                        G.pl.godmode = 1;
                        tour_build(G.w->map);
#ifndef __vita__
                        if (getenv("SCP_TOUR_LAST")) g_bench.seg = maxi(0, g_bench.npts - atoi(getenv("SCP_TOUR_LAST")));
#endif
                        if (g_bench.last > 0) g_bench.seg = maxi(0, g_bench.npts - g_bench.last);
                        world_open_all_doors(G.w);
                        plat_log("BENCH tour start: seed %s, %d points", G.seed, g_bench.npts);
                    }
                }
            } else if (act == MENU_LOAD_GAME) {
                music_stop();
                if (load_game(menu_load_name) == 0) { loading_wait(); g_state = ST_PLAY; }
            } else if (act == MENU_EXIT_APP)
                G.in.quit = 1;
            break;
        }
        case ST_PLAY:
            G.time += G.dt;
            play_frame();
            if (g_bench.on && g_state == ST_PLAY) {
                float ms = G.dt * 1000.0f;
                int z = g_bench.area ? g_bench.area : (G.pl.room >= 0 ? clampi(G.w->map->rooms[G.pl.room].zone, 0, 3) : 0);
                if (g_bench.probe) z = 0;                /* (the probe's frames are not the tour's) */
                g_bench.gpu_zone = z;
                if (g_bench.skip) {                      /* (a GPU wait of the timing is in this frame's time) */
                    g_bench.skip--;
                    goto bench_stats_done;
                }
                if (!g_bench.probe && g_bench.nft < 60000) g_bench.ft[g_bench.nft++] = ms;
                if (ms > 16.7f && !g_bench.probe) g_bench.over16++;
                if (ms > 33.3f && !g_bench.probe) g_bench.over33++;
                if (ms > 50.0f && !g_bench.probe) g_bench.over50++;
                if (ms > 60.0f) plat_log("BENCH slow frame %.1f ms at %.1f %.1f (%s) upload %.1f ms", ms, G.pl.pos.x, G.pl.pos.z,
                                         world_room_name(G.w, G.pl.room), G.w->frame_upload_ms);
                if (g_draw_stats.draws > g_bench.draws_max) g_bench.draws_max = g_draw_stats.draws;
                if (g_draw_stats.tris > g_bench.tris_max) g_bench.tris_max = g_draw_stats.tris;
                if (!g_bench.probe) {
                    g_bench.zone_ms[z] += ms;
                    g_bench.zone_cpu[z] += g_frame_work * 1000.0;
                    g_bench.zone_frames[z]++;
                }
                if (!g_bench.probe && ms < 100.0f && g_bench.area != 5 && G.forest <= 0.0f) {
                    g_bench.sec_ms += ms;
                    g_bench.sec_frames++;
                    if (g_bench.sec_ms >= 1000.0) {
                        float avg = (float)(g_bench.sec_ms / g_bench.sec_frames);
                        if (avg > g_bench.heavy_ms) { g_bench.heavy_ms = avg; g_bench.heavy_pos = G.pl.pos; g_bench.heavy_yaw = G.pl.yaw; }
                        g_bench.sec_ms = 0;
                        g_bench.sec_frames = 0;
                    }
                }
            bench_stats_done:
                if (g_bench.seg + 1 >= g_bench.npts && !g_bench.probe && g_bench.heavy_ms > 0.0f) {
                    /* the resolution probe: at the heaviest spot, 3 s at 960, 768 and 576 x 544 and 480 x 408 (the first 0.5 s not counted) */
                    g_bench.probe = 1;
                    g_bench.probe_t = 0;
                    g_bench.probe_ms = 0;
                    g_bench.probe_frames = 0;
                    G.pl.pos = g_bench.heavy_pos;
                    world_stream(G.w, G.pl.pos, 1, NULL);
                    plat_log("BENCH res probe at %.1f %.1f (%s), %.1f ms a frame there in the tour", G.pl.pos.x, G.pl.pos.z,
                             world_room_name(G.w, world_room_at(G.w, G.pl.pos)), g_bench.heavy_ms);
                } else if (g_bench.probe && g_bench.probe <= 4) {
                    G.pl.pos = g_bench.heavy_pos;
                    G.pl.yaw = g_bench.heavy_yaw;
                    g_bench.probe_t += G.dt;
                    if (g_bench.probe_t > 0.5 && ms < 100.0f) { g_bench.probe_ms += ms; g_bench.probe_frames++; }
                    if (g_bench.probe_t >= 3.5) {
                        g_bench.probe_res[g_bench.probe - 1] = g_bench.probe_frames ? g_bench.probe_ms / g_bench.probe_frames : 0.0;
                        g_bench.probe++;
                        g_bench.probe_t = 0;
                        g_bench.probe_ms = 0;
                        g_bench.probe_frames = 0;
                        if (g_bench.probe > 4)
                            plat_log("BENCH res probe: 960x544 %.1f ms, 768x544 %.1f ms, 576x544 %.1f ms, 480x408 %.1f ms", g_bench.probe_res[0],
                                     g_bench.probe_res[1], g_bench.probe_res[2], g_bench.probe_res[3]);
                    }
                }
                if (g_bench.seg + 1 >= g_bench.npts && (g_bench.probe > 4 || g_bench.heavy_ms <= 0.0f)) {
                    double t0 = plat_time();
                    int r;
                    g_bench.probe = 0;
                    bench_report();
                    r = save_game("benchtest");
                    plat_log("BENCH save: %s, %.0f ms", r ? "failed" : "ok", (plat_time() - t0) * 1000.0);
                    save_delete("benchtest");
                    plat_log("BENCH done");
#ifdef __vita__
                    scp_pgo_dump();          /* (the PGO training build's counters; nothing in a normal build) */
#endif
                    G.in.quit = 1;
                }
            }
            break;
        case ST_PAUSE: {
            int act;
            memset(&g_draw_stats, 0, sizeof(g_draw_stats));
            render_world();
            act = menu_frame(G.dt);
            if (act == MENU_RESUME) { g_state = ST_PLAY; audio_pause(0); }
            else if (act == MENU_SAVE) {
                int quit = do_save();
                if (quit) {
                    /* Keter: Save & Quit */
                    free_game();
                    g_state = ST_MENU;
                    menu_open(SCREEN_TITLE);
                    music_play("Menu", 0.6f);
                } else
                    g_state = ST_PLAY;
                audio_pause(0);
            } else if (act == MENU_QUIT_TO_TITLE) {
                free_game();
                g_state = ST_MENU;
                menu_open(SCREEN_TITLE);
                music_play("Menu", 0.6f);
                audio_pause(0);
            } else if (act == MENU_LOAD_GAME) {
                audio_pause(0);
                if (load_game(menu_load_name) == 0) { loading_wait(); g_state = ST_PLAY; }
            }
            break;
        }
        case ST_DEAD: {
            int act;
            memset(&g_draw_stats, 0, sizeof(g_draw_stats));
            render_world();
            act = menu_frame(G.dt);
            if (act == MENU_RETRY) {
                char seed[32];
                str_copy(seed, G.seed, sizeof(seed));    /* (begin_world writes G.seed) */
                if (G.run_has_save && save_exists(G.save_name) && load_game(G.save_name) == 0) g_state = ST_PLAY;
                else if (new_game(seed, G.intro, G.set.difficulty) == 0) g_state = ST_PLAY;
            } else if (act == MENU_QUIT_TO_TITLE) {
                free_game();
                g_state = ST_MENU;
                menu_open(SCREEN_TITLE);
                music_play("Menu", 0.6f);
            }
            break;
        }
        }
#ifndef __vita__
        if (getenv("SCP_SHOT_AT")) {
            /* SCP_SHOT_AT: frame numbers (a,b,c); SCP_SHOT: file name (with %d: the frame) */
            const char *at = getenv("SCP_SHOT_AT");
            int last_shot = 0, hit = 0;
            while (*at) {
                int f = atoi(at);
                if (f == G.frame) hit = 1;
                last_shot = f;
                at += strcspn(at, ",");
                if (*at) at++;
            }
            if (hit) {
                char fn[256];
                unsigned char *px = (unsigned char *)malloc((size_t)g_w * (size_t)g_h * 4);
                snprintf(fn, sizeof(fn), getenv("SCP_SHOT"), G.frame);
                plat_log("shot rooms: %d draws, %d tris (alpha tested %d draws, %d tris)", g_draw_stats.room_draws, g_draw_stats.room_tris, g_draw_stats.cut_draws, g_draw_stats.cut_tris);
                if (g_room_overdraw)
                    plat_log("shot overdraw: opaque %.2f screens, alpha tested %.2f screens", g_draw_stats.opq_frags / ((double)g_w * g_h), g_draw_stats.cut_frags / ((double)g_w * g_h));
                plat_log("shot %s: %d draws, %d tris, at %.2f %.2f %.2f yaw %.0f room %s particles %d light volume %.2f", fn, g_draw_stats.draws, g_draw_stats.tris, G.pl.pos.x, G.pl.pos.y, G.pl.pos.z, G.pl.yaw, G.w && G.pl.room >= 0 ? world_room_name(G.w, G.pl.room) : "-", particles_count(), (double)G.light_vol);
                {
                    int ei;
                    for (ei = 0; ei < g_nevents; ei++)
                        if (g_events[ei].room == G.pl.room)
                            plat_log("  event %s active %d state %.2f %.2f %.2f timer %.2f npc0 %d", g_events[ei].name, g_events[ei].active, g_events[ei].state, g_events[ei].state2, g_events[ei].state3, g_events[ei].timer, g_events[ei].npc[0]);
                    if (getenv("SCP_SHOT_NPCS"))
                        for (ei = 0; ei < g_nnpcs; ei++)
                            if (g_npcs[ei].alive && v3dist(g_npcs[ei].pos, G.pl.pos) < 20.0f)
                                plat_log("  npc %d type %d at %.2f %.2f %.2f yaw %.0f state %.1f frame %.0f hidden %d dead %d", ei, g_npcs[ei].type, g_npcs[ei].pos.x, g_npcs[ei].pos.y, g_npcs[ei].pos.z, g_npcs[ei].yaw, g_npcs[ei].state, g_npcs[ei].frame, g_npcs[ei].hidden, g_npcs[ei].is_dead);
                }
                glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_UNSIGNED_BYTE, px);
                stbi_flip_vertically_on_write(1);
                stbi_write_png(fn, g_w, g_h, 4, px, g_w * 4);
                free(px);
                if (getenv("SCP_QUIT_AFTER_SHOT") && G.frame == last_shot) G.in.quit = 1;
            }
        }
#endif
        g_frame_work = plat_time() - now;
        hitch_log(g_frame_work);
        plat_swap();
        fps_auto_after_swap(now, g_frame_work);
        if (g_bench.on && g_state == ST_PLAY && !g_bench.probe) {
            if (g_bench.gpu_phase) {             /* the timed frame: what the GPU still had to do after the CPU's part */
                plat_gpu_finish();
                g_bench.zone_gpu[g_bench.gpu_zone] += (plat_time() - (now + g_frame_work)) * 1000.0;
                g_bench.zone_gpu_n[g_bench.gpu_zone]++;
                g_bench.gpu_phase = 0;
                g_bench.skip = 1;
            } else if ((G.frame & 7) == 7) {     /* the GPU emptied first: the next frame is timed alone */
                plat_gpu_finish();
                g_bench.gpu_phase = 1;
                g_bench.skip = 1;
            }
        }
    }
    free_game();
    anim_async_shutdown();
    audio_shutdown();
    plat_shutdown();
    return 0;
}
