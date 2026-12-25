/* PS Vita platform: vitaGL (GXM) for graphics, SceCtrl/SceTouch input, SceAudio output. */
#include <malloc.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitasdk.h>
#include <vitaGL.h>

#include "plat.h"

int _newlib_heap_size_user = 150 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 256 * 1024;   /* (it only starts the game's thread: main() below) */

#define DATA_ROOT "ux0:data/scpcb"
#define DATA_ROOT_OLD "ux0:data/scpcb_viewer"  /* (the test builds' folder: renamed to DATA_ROOT at the first start) */

/* The cores (the layout of Grarak's Monster Hunter Tri port): the game on core 0
 * alone, in a thread made there (main() below: the main thread's own core cannot be chosen, and changing a running
 * thread's core was seen not to take); the room loader and the log on core 1; vitaGL's garbage collector on core 2;
 * the sound (the mixer, the decoder) on core 3 when a plugin (CapUnlocker) gives apps the fourth core, else on
 * core 2, and the NPC model reader then on core 2 too. Every thread is made on its core. */
#define CPU_MASK_USER_3 0x00080000
static int g_core3 = -1;              /* the fourth core can be used: probed once */
static int probe_entry(SceSize len, void *argp) { (void)len; (void)argp; return 0; }
static int core3_ok(void)
{
    if (g_core3 < 0) {
        SceUID id = sceKernelCreateThread("scp_probe", probe_entry, 0x60, 0x1000, 0, CPU_MASK_USER_3, NULL);
        g_core3 = id >= 0;
        if (id >= 0) {
            sceKernelStartThread(id, 0, NULL);
            sceKernelWaitThreadEnd(id, NULL, NULL);
            sceKernelDeleteThread(id);
        }
    }
    return g_core3;
}
static int sound_mask(void) { return core3_ok() ? CPU_MASK_USER_3 : SCE_KERNEL_CPU_MASK_USER_2; }

static int g_gl_ready;
static int g_audio_port = -1;
static SceUID g_audio_thread = -1;
static volatile int g_audio_run;
static AudioCallback g_audio_cb;
static void *g_audio_user;
static int g_vsync = 1;

/* The log: plat_log copies the line into a ring and a writer thread on core 1 puts it on the card. Writing and
 * flushing every line from the frame stalled the game whenever the memory card was busy. The writer is woken on every
 * line and does almost no work of its own, so it runs above the loader threads: after a crash the file still ends a
 * few milliseconds before it. A full ring makes the caller wait for room (up to a quarter second) rather than drop
 * lines, since the bench's lines must all arrive. */
#define LOG_RING (256 * 1024)
static char g_lring[LOG_RING];
static volatile unsigned g_lhead, g_ltail;      /* head - tail = bytes queued (head moved by plat_log, tail by the writer) */
static SceUID g_lfd = -1, g_lsem = -1, g_lthread = -1, g_lmx = -1;
static volatile int g_lquit, g_ldirect;

static void log_drain(void)
{
    while (g_ltail != g_lhead) {
        unsigned t = g_ltail, h = g_lhead, at = t % LOG_RING, n = h - t;
        __sync_synchronize();                           /* (the line's bytes are read after its head) */
        if (n > LOG_RING - at) n = LOG_RING - at;      /* to the ring's end; the rest on the next pass */
        if (g_lfd >= 0) sceIoWrite(g_lfd, g_lring + at, n);
        __sync_synchronize();
        g_ltail = t + n;
    }
}

static int log_thread(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    while (!g_lquit) {
        SceUInt timeout = 500000;
        sceKernelWaitSema(g_lsem, 1, &timeout);
        log_drain();
    }
    log_drain();
    return 0;
}

static void log_open(void)
{
    sceIoMkdir(DATA_ROOT, 0777);
    sceIoRemove(DATA_ROOT "/log_prev.txt");
    sceIoRename(DATA_ROOT "/log.txt", DATA_ROOT "/log_prev.txt");
    g_lfd = sceIoOpen(DATA_ROOT "/log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    g_lmx = sceKernelCreateMutex("scp_logmx", 0, 0, NULL);
    g_lsem = sceKernelCreateSema("scp_logsem", 0, 0, 0x7fffffff, NULL);
    if (g_lmx >= 0 && g_lsem >= 0)
        g_lthread = sceKernelCreateThread("scp_log", log_thread, 0x4C, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_1, NULL);
    if (g_lthread >= 0 && sceKernelStartThread(g_lthread, 0, NULL) < 0) {
        sceKernelDeleteThread(g_lthread);
        g_lthread = -1;
    }
}

/* everything logged so far is on the card */
void plat_log_flush(void)
{
    int i;
    if (g_lthread < 0) {
        log_drain();
        return;
    }
    for (i = 0; i < 500 && g_ltail != g_lhead; i++) {
        sceKernelSignalSema(g_lsem, 1);
        sceKernelDelayThread(2000);
    }
}

static void log_close(void)
{
    plat_log_flush();
    if (g_lthread >= 0) {
        g_lquit = 1;
        sceKernelSignalSema(g_lsem, 1);
        sceKernelWaitThreadEnd(g_lthread, NULL, NULL);
        sceKernelDeleteThread(g_lthread);
        g_lthread = -1;
    }
    log_drain();
    if (g_lfd >= 0) sceIoClose(g_lfd);
    g_lfd = -1;
}

void plat_log(const char *fmt, ...)
{
    va_list ap;
    char buf[2048];
    int n, i;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    if (n < 0 || g_lfd < 0) return;
    if (n > (int)sizeof(buf) - 2) n = (int)sizeof(buf) - 2;
    buf[n++] = '\n';
    if (g_lthread < 0 || g_ldirect) {           /* no writer thread (or it stopped): straight to the card, as before */
        sceIoWrite(g_lfd, buf, (SceSize)n);
        return;
    }
    sceKernelLockMutex(g_lmx, 1, NULL);
    for (i = 0; i < 125 && LOG_RING - (g_lhead - g_ltail) < (unsigned)n; i++) {
        sceKernelSignalSema(g_lsem, 1);
        sceKernelDelayThread(2000);
    }
    if (LOG_RING - (g_lhead - g_ltail) >= (unsigned)n) {
        unsigned h = g_lhead, at = h % LOG_RING, first = LOG_RING - at;
        if (first >= (unsigned)n)
            memcpy(g_lring + at, buf, (size_t)n);
        else {
            memcpy(g_lring + at, buf, first);
            memcpy(g_lring, buf + first, (size_t)n - first);
        }
        __sync_synchronize();
        g_lhead = h + (unsigned)n;
    } else {
        /* a quarter second and still no room: the writer is not running (a thread can fail
         * to start without a word); from here on every line goes straight to the card */
        g_ldirect = 1;
        sceIoWrite(g_lfd, "log: the writer thread is stuck, writing directly\n", 50);
        sceIoWrite(g_lfd, buf, (SceSize)n);
    }
    sceKernelUnlockMutex(g_lmx, 1);
    sceKernelSignalSema(g_lsem, 1);
}

static int file_exists(const char *p)
{
    SceIoStat st;
    return sceIoGetstat(p, &st) >= 0;
}

static void message_box(const char *text)
{
    SceMsgDialogParam param;
    SceMsgDialogUserMessageParam user;
    SceCommonDialogConfigParam cfg;
    if (!g_gl_ready) { vglInit(0); g_gl_ready = 1; }
    sceCommonDialogConfigParamInit(&cfg);
    sceCommonDialogSetConfigParam(&cfg);
    memset(&user, 0, sizeof(user));
    user.msg = (SceChar8 *)text;
    user.buttonType = SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    sceMsgDialogParamInit(&param);
    _sceCommonDialogSetMagicNumber(&param.commonParam);
    param.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &user;
    if (sceMsgDialogInit(&param) < 0) return;
    while (sceMsgDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        vglSwapBuffers(GL_TRUE);
    }
    sceMsgDialogTerm();
}

void plat_fatal(const char *fmt, ...)
{
    va_list ap;
    char buf[1024];
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    plat_log("FATAL: %s", buf);
    plat_log_flush();
    message_box(buf);
    log_close();
    sceKernelExitProcess(0);
    for (;;) { }
}

static int g_aa = 2, g_fp32;
int plat_aa(void) { return g_aa; }
int plat_fp32(void) { return g_fp32; }

/* the anti-aliasing from the options (config.txt's aa=): the screen's MSAA is chosen when vitaGL starts */
static void read_aa(void)
{
    char buf[1024], *p;
    int n;
    SceUID fd = sceIoOpen(DATA_ROOT "/config.txt", SCE_O_RDONLY, 0);
    if (fd < 0) return;
    n = sceIoRead(fd, buf, sizeof(buf) - 1);
    sceIoClose(fd);
    if (n <= 0) return;
    buf[n] = 0;
    for (p = buf; (p = strstr(p, "aa=")) != NULL; p += 3)
        if (p == buf || p[-1] == '\n') { g_aa = p[3] == '0' ? 0 : (p[3] == '1' ? 1 : 2); break; }
    /* fp32=1: the shaders' colour work in full precision (gfx.c), in case half precision ever looks wrong */
    for (p = buf; (p = strstr(p, "fp32=")) != NULL; p += 5)
        if (p == buf || p[-1] == '\n') { g_fp32 = p[5] == '1'; break; }
}

int plat_init(int *width, int *height)
{
    static const SceGxmMultisampleMode modes[3] = { SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_MULTISAMPLE_2X, SCE_GXM_MULTISAMPLE_4X };
    SceIoStat st;
    int moved = 0;
    /* the test builds kept everything in ux0:data/scpcb_viewer: moved over whole (data, saves, settings) */
    if (sceIoGetstat(DATA_ROOT, &st) < 0 && sceIoGetstat(DATA_ROOT_OLD, &st) >= 0) moved = sceIoRename(DATA_ROOT_OLD, DATA_ROOT) >= 0;
    log_open();
    if (moved) plat_log("the game's folder: " DATA_ROOT_OLD " renamed to " DATA_ROOT);
    read_aa();
    /* CPU 444 MHz, bus 222 MHz, GPU 222 MHz (the owner's chosen settings) */
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    plat_log("clocks: cpu %d MHz, bus %d MHz, gpu %d MHz", scePowerGetArmClockFrequency(),
             scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency());
    /* the writer thread must have written that line by now; if not, it is not running: write directly */
    plat_log_flush();
    if (g_lthread >= 0 && g_ltail != g_lhead) {
        g_ldirect = 1;
        log_drain();
        plat_log("log: the writer thread did not run, writing directly");
    }

    /* the shaders come ready-made in the VPK (app0:shaders/, gfx.c's shader bank); Sony's run-time compiler, installed
     * once by the user, is only needed when the bank is missing or stale */
    if (!file_exists("ur0:/data/libshacccg.suprx") && !file_exists("ur0:/data/external/libshacccg.suprx")) {
        if (file_exists("app0:shaders/room.bin") && file_exists("app0:shaders/sprite.bin"))
            plat_log("no libshacccg.suprx: the shader bank alone");
        else plat_fatal("libshacccg.suprx is not installed.\n\n"
                   "This app needs the runtime shader compiler in ur0:/data/.\n"
                   "Install it once with the ShaRKF00D homebrew, then start this app again.");
    }
    /* the shaders compiled at -O3 with fast math (not fast precision: half-float texture coordinates would swim on
     * the rooms' tiled UVs); a bigger parameter buffer (24 MB, the default 16) so the heavy views (Gate A ~58k
     * triangles, the forest) are not split into partial renders when the GPU's tiling data runs out */
    vglSetupRuntimeShaderCompiler(SHARK_OPT_FAST, GL_TRUE, GL_FALSE, GL_TRUE);
    vglSetParamBufferSize(24 * 1024 * 1024);
    /* 1 MB for vitaGL's immediate-mode pool, leave 16 MB of RAM outside its pools */
    /* Framebuffer render targets get 3 scenes instead of vitaGL's 1 (with one, a scene
     * on a framebuffer waits until the GPU has finished that framebuffer's last one; the 3D view's target and the
     * blur's come back every frame). A little more driver memory each. */
    vglSetupRenderTargetScenesNum(1, 3);
    /* vitaGL's garbage collector (frees GPU memory once the GPU is done with it) on core 2, below the game's
     * priority (it would otherwise run anywhere at the game's own); the cores: at the top of this file */
    vglSetupGarbageCollector(0x10000100 + 8, SCE_KERNEL_CPU_MASK_USER_2);
    plat_log("cores: the game 0, room loader and log 1, vitaGL's collector 2, sound %s", core3_ok() ?
             "3 (the fourth core is open: CapUnlocker), NPC model reader 2" : "2 (no fourth core), NPC model reader 1");
    vglInitExtended(0x100000, 960, 544, 0x1000000, modes[g_aa]);
    {
        SceGxmRenderTargetParams rp;
        uint32_t one = 0, three = 0;
        memset(&rp, 0, sizeof(rp));
        rp.width = 960;
        rp.height = 544;
        rp.multisampleMode = modes[g_aa];
        rp.driverMemBlock = -1;
        rp.scenesPerFrame = 1;
        sceGxmGetRenderTargetMemSize(&rp, &one);
        rp.scenesPerFrame = 3;
        sceGxmGetRenderTargetMemSize(&rp, &three);
        plat_log("framebuffer render targets: 3 scenes a frame (a 960x544 one: %u KB, %u KB with 1)", three / 1024, one / 1024);
    }
    g_gl_ready = 1;
    vglWaitVblankStart(GL_TRUE);
    plat_log("vitaGL started (msaa %s): free VRAM %lu KB, RAM %lu KB, phycont %lu KB", g_aa == 2 ? "4x" : (g_aa ? "2x" : "off"),
             (unsigned long)(vglMemFree(VGL_MEM_VRAM) / 1024), (unsigned long)(vglMemFree(VGL_MEM_RAM) / 1024),
             (unsigned long)(vglMemFree(VGL_MEM_PHYCONT) / 1024));
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    sceAppUtilInit(&(SceAppUtilInitParam){ 0 }, &(SceAppUtilBootParam){ 0 });
    *width = 960;
    *height = 544;
    return 0;
}

void plat_shutdown(void)
{
    plat_audio_stop();
    log_close();
}

static float stick(unsigned char v)
{
    float f = ((float)v - 127.5f) / 127.5f;
    const float dz = 0.22f;
    if (f > -dz && f < dz) return 0.0f;
    f = f > 0 ? (f - dz) / (1.0f - dz) : (f + dz) / (1.0f - dz);
    return f > 1.0f ? 1.0f : (f < -1.0f ? -1.0f : f);
}

void plat_poll(Input *in)
{
    SceCtrlData pad;
    SceTouchData touch;
    unsigned prev = in->held, held = 0;
    int i, had = in->ntouch;
    memset(&pad, 0, sizeof(pad));
    sceCtrlPeekBufferPositive(0, &pad, 1);
    if (pad.buttons & SCE_CTRL_CROSS) held |= BTN_CROSS;
    if (pad.buttons & SCE_CTRL_CIRCLE) held |= BTN_CIRCLE;
    if (pad.buttons & SCE_CTRL_SQUARE) held |= BTN_SQUARE;
    if (pad.buttons & SCE_CTRL_TRIANGLE) held |= BTN_TRIANGLE;
    if (pad.buttons & SCE_CTRL_LTRIGGER) held |= BTN_L;
    if (pad.buttons & SCE_CTRL_RTRIGGER) held |= BTN_R;
    if (pad.buttons & SCE_CTRL_START) held |= BTN_START;
    if (pad.buttons & SCE_CTRL_SELECT) held |= BTN_SELECT;
    if (pad.buttons & SCE_CTRL_UP) held |= BTN_UP;
    if (pad.buttons & SCE_CTRL_DOWN) held |= BTN_DOWN;
    if (pad.buttons & SCE_CTRL_LEFT) held |= BTN_LEFT;
    if (pad.buttons & SCE_CTRL_RIGHT) held |= BTN_RIGHT;
    in->lx = stick(pad.lx);
    in->ly = stick(pad.ly);
    in->rx = stick(pad.rx);
    in->ry = stick(pad.ry);
    in->held = held;
    in->pressed = held & ~prev;
    in->released = prev & ~held;
    in->mdx = in->mdy = 0.0f;
    in->text_key = 0;
    memset(&touch, 0, sizeof(touch));
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1);
    in->ntouch = (int)touch.reportNum > MAX_TOUCH ? MAX_TOUCH : (int)touch.reportNum;
    for (i = 0; i < in->ntouch; i++) {
        in->tx[i] = (float)touch.report[i].x * 960.0f / 1920.0f;
        in->ty[i] = (float)touch.report[i].y * 544.0f / 1088.0f;
    }
    in->touch_down = in->ntouch > 0 && had == 0;
}

/* (vitaGL's context; glFinish only waits while a scene is open) */
extern SceGxmContext *gxm_context;
void plat_gpu_finish(void) { sceGxmFinish(gxm_context); }

void plat_swap(void) { vglSwapBuffers(GL_FALSE); }
void plat_keep_awake(void) { sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT); }

/* vsync on: a new frame shown every refresh (or every second one with the 30 fps limit: vitaGL's display thread
 * waits that many vblanks, eglSwapInterval) */
static int g_cap30;

void plat_set_vsync(int on)
{
    g_vsync = on;
    vglWaitVblankStart(on ? GL_TRUE : GL_FALSE);
    if (on && g_cap30) eglSwapInterval(0, 2);
}

void plat_set_fps_cap(int fps30)
{
    g_cap30 = fps30 ? 1 : 0;
    if (g_vsync) eglSwapInterval(0, g_cap30 ? 2 : 1);
}

int plat_fps_cap(void) { return g_cap30 && g_vsync; }

double plat_time(void) { return (double)sceKernelGetProcessTimeWide() * 1e-6; }

double plat_refresh_period(void)
{
    static double period;
    if (!g_vsync) return 0.0;
    if (period <= 0.0) {
        float fps = 0.0f;
        period = sceDisplayGetRefreshRate(&fps) >= 0 && fps > 50.0f && fps < 70.0f ? 1.0 / (double)fps : 1.0 / 59.94;
    }
    return period;
}
void plat_sleep_ms(int ms) { sceKernelDelayThread((SceUInt)ms * 1000); }
const char *plat_data_dir(void) { return DATA_ROOT "/data"; }
const char *plat_user_dir(void) { return DATA_ROOT; }
void plat_mkdir(const char *path) { sceIoMkdir(path, 0777); }
int plat_remove(const char *path) { return sceIoRemove(path) < 0 ? -1 : 0; }
int plat_rename(const char *from, const char *to) { sceIoRemove(to); return sceIoRename(from, to) < 0 ? -1 : 0; }
int plat_file_exists(const char *path) { return file_exists(path); }

int plat_list_dir(const char *path, void (*fn)(const char *, int, void *), void *user)
{
    SceIoDirent e;
    SceUID d = sceIoDopen(path);
    if (d < 0) return -1;
    memset(&e, 0, sizeof(e));
    while (sceIoDread(d, &e) > 0) {
        if (e.d_name[0] != '.') fn(e.d_name, SCE_S_ISDIR(e.d_stat.st_mode), user);
        memset(&e, 0, sizeof(e));
    }
    sceIoDclose(d);
    return 0;
}

size_t plat_gpu_free(void) { return vglMemFree(VGL_MEM_VRAM); }

size_t plat_heap_free(void)
{
    struct mallinfo mi = mallinfo();
    size_t total = (size_t)_newlib_heap_size_user;
    return total > (size_t)mi.uordblks ? total - (size_t)mi.uordblks : 0;
}

unsigned long long plat_disk_free(void)
{
    uint64_t max_size = 0, free_size = 0;
    if (sceAppMgrGetDevInfo("ux0:", &max_size, &free_size) < 0) return 0;
    return (unsigned long long)free_size;
}

#define AUDIO_GRAIN 512

static int audio_thread(SceSize args, void *argp)
{
    static int16_t buf[2][AUDIO_GRAIN * 2];
    int k = 0;
    (void)args;
    (void)argp;
    while (g_audio_run) {
        if (g_audio_cb) g_audio_cb(buf[k], AUDIO_GRAIN, g_audio_user);
        else memset(buf[k], 0, sizeof(buf[k]));
        sceAudioOutOutput(g_audio_port, buf[k]);
        k ^= 1;
    }
    return 0;
}

int plat_audio_start(AudioCallback cb, void *user)
{
    g_audio_cb = cb;
    g_audio_user = user;
    g_audio_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, AUDIO_GRAIN, AUDIO_RATE, SCE_AUDIO_OUT_MODE_STEREO);
    if (g_audio_port < 0) { plat_log("audio: sceAudioOutOpenPort %08x", g_audio_port); return -1; }
    {
        int vol[2] = { SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB };
        sceAudioOutSetVolume(g_audio_port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
    }
    g_audio_run = 1;
    /* the sound's core (3, else 2), high priority: the mixer must never starve */
    g_audio_thread = sceKernelCreateThread("audio", audio_thread, 0x40, 0x10000, 0, sound_mask(), NULL);
    if (g_audio_thread < 0) { g_audio_run = 0; return -1; }
    sceKernelStartThread(g_audio_thread, 0, NULL);
    return 0;
}

void plat_audio_stop(void)
{
    if (g_audio_thread >= 0) {
        g_audio_run = 0;
        sceKernelWaitThreadEnd(g_audio_thread, NULL, NULL);
        sceKernelDeleteThread(g_audio_thread);
        g_audio_thread = -1;
    }
    if (g_audio_port >= 0) sceAudioOutReleasePort(g_audio_port);
    g_audio_port = -1;
}

struct PlatThread { SceUID id; void (*fn)(void *); void *arg; };
struct PlatMutex { SceUID id; };
struct PlatSem { SceUID id; };

static int thread_entry(SceSize args, void *argp)
{
    PlatThread *t = *(PlatThread **)argp;
    (void)args;
    t->fn(t->arg);
    return 0;
}

PlatThread *plat_thread_start(const char *name, void (*fn)(void *), void *arg, int low_priority)
{
    PlatThread *t = (PlatThread *)calloc(1, sizeof(*t));
    t->fn = fn;
    t->arg = arg;
    /* workers on core 1 so the game (core 0) and the sound keep theirs; low_priority 2: on the sound's core under
     * the mixer (the sound decoder: the mixer leaves most of that core idle); the NPC model reader on core 2 when the
     * sound has core 3 (core 2 then has only vitaGL's collector) */
    int mask = low_priority == 2 ? sound_mask() : SCE_KERNEL_CPU_MASK_USER_1;
    if (low_priority != 2 && !strcmp(name, "modelread") && core3_ok()) mask = SCE_KERNEL_CPU_MASK_USER_2;
    t->id = sceKernelCreateThread(name, thread_entry, low_priority ? 0x60 : 0x50, 0x40000, 0, mask, NULL);
    if (t->id < 0) { free(t); return NULL; }
    sceKernelStartThread(t->id, sizeof(t), &t);
    return t;
}

void plat_thread_join(PlatThread *t)
{
    if (!t) return;
    sceKernelWaitThreadEnd(t->id, NULL, NULL);
    sceKernelDeleteThread(t->id);
    free(t);
}

PlatMutex *plat_mutex_new(void)
{
    PlatMutex *m = (PlatMutex *)calloc(1, sizeof(*m));
    m->id = sceKernelCreateMutex("mtx", SCE_KERNEL_MUTEX_ATTR_RECURSIVE, 0, NULL);
    return m;
}
void plat_mutex_lock(PlatMutex *m) { sceKernelLockMutex(m->id, 1, NULL); }
void plat_mutex_unlock(PlatMutex *m) { sceKernelUnlockMutex(m->id, 1); }
void plat_mutex_free(PlatMutex *m) { if (m) { sceKernelDeleteMutex(m->id); free(m); } }

PlatSem *plat_sem_new(int count)
{
    PlatSem *s = (PlatSem *)calloc(1, sizeof(*s));
    s->id = sceKernelCreateSema("sem", 0, count, 0x7fffffff, NULL);
    return s;
}
void plat_sem_wait(PlatSem *s) { sceKernelWaitSema(s->id, 1, NULL); }
int plat_sem_trywait(PlatSem *s) { return sceKernelPollSema(s->id, 1) >= 0; }
void plat_sem_post(PlatSem *s) { sceKernelSignalSema(s->id, 1); }
void plat_sem_free(PlatSem *s) { if (s) { sceKernelDeleteSema(s->id); free(s); } }

void plat_local_time(int *year, int *month, int *day, int *hour, int *minute)
{
    SceDateTime t;
    memset(&t, 0, sizeof(t));
    sceRtcGetCurrentClockLocalTime(&t);
    *year = t.year;
    *month = t.month;
    *day = t.day;
    *hour = t.hour;
    *minute = t.minute;
}

/* main(): the game (main.c's, scp_main on the Vita) runs in a thread made on core 0, 1 MB of stack as the main
 * thread had; this one only waits for it */
int scp_main(int argc, char **argv);
static int g_argc, g_ret;
static char **g_argv;
static int game_entry(SceSize len, void *argp)
{
    (void)len;
    (void)argp;
    g_ret = scp_main(g_argc, g_argv);
    return 0;
}

int main(int argc, char **argv)
{
    SceUID t;
    g_argc = argc;
    g_argv = argv;
    t = sceKernelCreateThread("scp_game", game_entry, 0x10000100, 1024 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) return scp_main(argc, argv);   /* (as before: here) */
    sceKernelWaitThreadEnd(t, NULL, NULL);
    sceKernelDeleteThread(t);
    sceKernelExitProcess(g_ret);
    return g_ret;
}

int sceKernelGetModel(void);

int plat_is_pstv(void) { return sceKernelGetModel() == 0x20000; }   /* (SCE_KERNEL_MODEL_VITATV) */
