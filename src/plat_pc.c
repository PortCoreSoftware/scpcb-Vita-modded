/* PC platform: SDL2 window with a compatibility GL context. Used for development and for
 * screenshot tests in the build container (Xvfb + llvmpipe). */
#include <SDL2/SDL.h>
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "plat.h"

static SDL_Window *g_win;
static SDL_GLContext g_ctx;
static FILE *g_log;
static char g_data[512] = "data", g_user[512] = "user";
static SDL_AudioDeviceID g_audio;
static AudioCallback g_audio_cb;
static void *g_audio_user;
static SDL_GameController *g_pad;
static int g_mouse_grab;

static void log_open(void)
{
    char p[600], q[600];
    const char *d = getenv("SCP_DATA"), *u = getenv("SCP_USER");
    if (d) snprintf(g_data, sizeof(g_data), "%s", d);
    if (u) snprintf(g_user, sizeof(g_user), "%s", u);
    plat_mkdir(g_user);
    snprintf(p, sizeof(p), "%s/log.txt", g_user);
    snprintf(q, sizeof(q), "%s/log_prev.txt", g_user);
    rename(p, q);
    g_log = fopen(p, "w");
}

void plat_log(const char *fmt, ...)
{
    va_list ap;
    char buf[2048];
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", buf);
    if (g_log) { fprintf(g_log, "%s\n", buf); fflush(g_log); }
}

double plat_refresh_period(void) { return 0.0; }
void plat_log_flush(void) { if (g_log) fflush(g_log); }

void plat_fatal(const char *fmt, ...)
{
    va_list ap;
    char buf[2048];
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    plat_log("FATAL: %s", buf);
    exit(1);
}

int plat_aa(void) { return 2; }

int plat_init(int *width, int *height)
{
    const char *ws = getenv("SCP_WINDOW");
    int w = 960, h = 544;
    log_open();
    if (ws) sscanf(ws, "%dx%d", &w, &h);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) plat_fatal("SDL_Init: %s", SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    g_win = SDL_CreateWindow("SCP - Containment Breach (Vita port, PC build)", SDL_WINDOWPOS_CENTERED,
                             SDL_WINDOWPOS_CENTERED, w, h, SDL_WINDOW_OPENGL);
    if (!g_win) plat_fatal("SDL_CreateWindow: %s", SDL_GetError());
    g_ctx = SDL_GL_CreateContext(g_win);
    if (!g_ctx) plat_fatal("SDL_GL_CreateContext: %s", SDL_GetError());
    SDL_GL_SetSwapInterval(getenv("SCP_NOVSYNC") ? 0 : 1);
    plat_log("GL: %s / %s", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    *width = w;
    *height = h;
    if (!getenv("SCP_NOGRAB")) { SDL_SetRelativeMouseMode(SDL_TRUE); g_mouse_grab = 1; }
    return 0;
}

void plat_shutdown(void)
{
    plat_audio_stop();
    if (g_ctx) SDL_GL_DeleteContext(g_ctx);
    if (g_win) SDL_DestroyWindow(g_win);
    SDL_Quit();
    if (g_log) fclose(g_log);
    g_log = NULL;
}

static float axis(int v)
{
    float f = (float)v / 32767.0f;
    if (f > -0.2f && f < 0.2f) return 0.0f;
    return f > 1.0f ? 1.0f : (f < -1.0f ? -1.0f : f);
}

void plat_poll(Input *in)
{
    SDL_Event e;
    unsigned prev = in->held, held = 0;
    const Uint8 *k;
    in->mdx = in->mdy = 0.0f;
    in->text_key = 0;
    in->touch_down = 0;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) in->quit = 1;
        else if (e.type == SDL_MOUSEMOTION && g_mouse_grab) { in->mdx += (float)e.motion.xrel; in->mdy += (float)e.motion.yrel; }
        else if (e.type == SDL_KEYDOWN) {
            SDL_Keycode c = e.key.keysym.sym;
            if (c == SDLK_BACKSPACE) in->text_key = 8;
            else if (c == SDLK_RETURN) in->text_key = 13;
            else if (c == SDLK_F10) { g_mouse_grab = !g_mouse_grab; SDL_SetRelativeMouseMode(g_mouse_grab ? SDL_TRUE : SDL_FALSE); }
        } else if (e.type == SDL_TEXTINPUT) in->text_key = (unsigned char)e.text.text[0];
        else if (e.type == SDL_CONTROLLERDEVICEADDED && !g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which);
        else if (e.type == SDL_MOUSEBUTTONDOWN && !g_mouse_grab) {
            in->touch_down = 1;
        }
    }
    k = SDL_GetKeyboardState(NULL);
    in->lx = (float)(k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A]);
    in->ly = (float)(k[SDL_SCANCODE_S] - k[SDL_SCANCODE_W]);
    in->rx = (float)(k[SDL_SCANCODE_RIGHT] - k[SDL_SCANCODE_LEFT]);
    in->ry = (float)(k[SDL_SCANCODE_DOWN] - k[SDL_SCANCODE_UP]);
    if (k[SDL_SCANCODE_E] || k[SDL_SCANCODE_RETURN]) held |= BTN_CROSS;
    if (k[SDL_SCANCODE_ESCAPE] || k[SDL_SCANCODE_BACKSPACE]) held |= BTN_CIRCLE;
    if (k[SDL_SCANCODE_TAB]) held |= BTN_TRIANGLE;
    if (k[SDL_SCANCODE_SPACE]) held |= BTN_SQUARE;
    if (k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_C]) held |= BTN_L;
    if (k[SDL_SCANCODE_LSHIFT]) held |= BTN_R;
    if (k[SDL_SCANCODE_P] || k[SDL_SCANCODE_F1]) held |= BTN_START;
    if (k[SDL_SCANCODE_M]) held |= BTN_SELECT;
    if (k[SDL_SCANCODE_I]) held |= BTN_UP;
    if (k[SDL_SCANCODE_K]) held |= BTN_DOWN;
    if (k[SDL_SCANCODE_J]) held |= BTN_LEFT;
    if (k[SDL_SCANCODE_L]) held |= BTN_RIGHT;
    if (g_pad) {
        static const int map[][2] = {
            { SDL_CONTROLLER_BUTTON_A, BTN_CROSS }, { SDL_CONTROLLER_BUTTON_B, BTN_CIRCLE },
            { SDL_CONTROLLER_BUTTON_X, BTN_SQUARE }, { SDL_CONTROLLER_BUTTON_Y, BTN_TRIANGLE },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, BTN_L }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, BTN_R },
            { SDL_CONTROLLER_BUTTON_START, BTN_START }, { SDL_CONTROLLER_BUTTON_BACK, BTN_SELECT },
            { SDL_CONTROLLER_BUTTON_DPAD_UP, BTN_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, BTN_DOWN },
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, BTN_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, BTN_RIGHT },
        };
        size_t i;
        float v;
        for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
            if (SDL_GameControllerGetButton(g_pad, (SDL_GameControllerButton)map[i][0])) held |= (unsigned)map[i][1];
        if ((v = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX))) != 0.0f) in->lx = v;
        if ((v = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY))) != 0.0f) in->ly = v;
        if ((v = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX))) != 0.0f) in->rx = v;
        if ((v = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY))) != 0.0f) in->ry = v;
    }
    in->held = held;
    in->pressed = held & ~prev;
    in->released = prev & ~held;
    in->ntouch = 0;
    if (!g_mouse_grab) {
        int mx, my;
        if (SDL_GetMouseState(&mx, &my) & SDL_BUTTON(1)) { in->ntouch = 1; in->tx[0] = (float)mx; in->ty[0] = (float)my; }
    }
}

static int g_cap30, g_vsync_on = 1;
void plat_set_fps_cap(int fps30) { g_cap30 = fps30; }
int plat_fps_cap(void) { return g_cap30 && g_vsync_on && !getenv("SCP_NOVSYNC"); }

void plat_gpu_finish(void) { glFinish(); }
int plat_fp32(void) { return 1; }

void plat_swap(void)
{
    static double last;
    SDL_GL_SwapWindow(g_win);
    if (g_cap30 && g_vsync_on && !getenv("SCP_NOVSYNC")) {
        /* (the Vita shows each frame for two refreshes; here: no sooner than 1/30 s after the last) */
        double now = plat_time(), wait = last + 1.0 / 30.0 - now;
        if (wait > 0.0 && wait < 0.05) { SDL_Delay((Uint32)(wait * 1000.0)); now = plat_time(); }
        last = now;
    }
}
void plat_set_vsync(int on) { g_vsync_on = on; SDL_GL_SetSwapInterval(on ? 1 : 0); }

double plat_time(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

void plat_sleep_ms(int ms) { SDL_Delay((Uint32)ms); }
const char *plat_data_dir(void) { const char *d = getenv("SCP_DATA"); return d ? d : g_data; }
const char *plat_user_dir(void) { const char *u = getenv("SCP_USER"); return u ? u : g_user; }
void plat_mkdir(const char *path) { mkdir(path, 0755); }
int plat_remove(const char *path) { return remove(path); }
int plat_rename(const char *from, const char *to) { return rename(from, to); }

int plat_file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

int plat_list_dir(const char *path, void (*fn)(const char *, int, void *), void *user)
{
    DIR *d = opendir(path);
    struct dirent *e;
    if (!d) return -1;
    while ((e = readdir(d))) {
        char p[1024];
        struct stat st;
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof(p), "%s/%s", path, e->d_name);
        fn(e->d_name, stat(p, &st) == 0 && S_ISDIR(st.st_mode), user);
    }
    closedir(d);
    return 0;
}

size_t plat_gpu_free(void) { return 0; }
size_t plat_heap_free(void) { return 0; }
unsigned long long plat_disk_free(void) { return 0; }
void plat_keep_awake(void) {}

static void sdl_audio(void *user, Uint8 *stream, int len)
{
    static FILE *dump;
    static int tried;
    (void)user;
    if (g_audio_cb) g_audio_cb((int16_t *)stream, len / 4, g_audio_user);
    else memset(stream, 0, (size_t)len);
    /* (tests: SCP_AUDIO_DUMP=file gets the mix, raw 48 kHz stereo 16-bit) */
    if (!tried) { tried = 1; if (getenv("SCP_AUDIO_DUMP")) dump = fopen(getenv("SCP_AUDIO_DUMP"), "wb"); }
    if (dump) fwrite(stream, 1, (size_t)len, dump);
}

int plat_audio_start(AudioCallback cb, void *user)
{
    SDL_AudioSpec want, have;
    if (getenv("SCP_NOAUDIO")) return -1;
    memset(&want, 0, sizeof(want));
    want.freq = AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = sdl_audio;
    g_audio_cb = cb;
    g_audio_user = user;
    g_audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_audio) { plat_log("audio: %s", SDL_GetError()); return -1; }
    SDL_PauseAudioDevice(g_audio, 0);
    return 0;
}

void plat_audio_stop(void)
{
    if (g_audio) SDL_CloseAudioDevice(g_audio);
    g_audio = 0;
}

struct PlatThread { pthread_t t; void (*fn)(void *); void *arg; };
struct PlatMutex { pthread_mutex_t m; };
struct PlatSem { sem_t s; };

static void *thread_main(void *p)
{
    PlatThread *t = (PlatThread *)p;
    t->fn(t->arg);
    return NULL;
}

PlatThread *plat_thread_start(const char *name, void (*fn)(void *), void *arg, int low_priority)
{
    PlatThread *t = (PlatThread *)calloc(1, sizeof(*t));
    (void)name;
    (void)low_priority;
    t->fn = fn;
    t->arg = arg;
    if (pthread_create(&t->t, NULL, thread_main, t)) { free(t); return NULL; }
    return t;
}

void plat_thread_join(PlatThread *t) { if (t) { pthread_join(t->t, NULL); free(t); } }
PlatMutex *plat_mutex_new(void) { PlatMutex *m = (PlatMutex *)calloc(1, sizeof(*m)); pthread_mutex_init(&m->m, NULL); return m; }
void plat_mutex_lock(PlatMutex *m) { pthread_mutex_lock(&m->m); }
void plat_mutex_unlock(PlatMutex *m) { pthread_mutex_unlock(&m->m); }
void plat_mutex_free(PlatMutex *m) { if (m) { pthread_mutex_destroy(&m->m); free(m); } }
PlatSem *plat_sem_new(int count) { PlatSem *s = (PlatSem *)calloc(1, sizeof(*s)); sem_init(&s->s, 0, (unsigned)count); return s; }
void plat_sem_wait(PlatSem *s) { while (sem_wait(&s->s) && errno == EINTR) { } }
int plat_sem_trywait(PlatSem *s) { return sem_trywait(&s->s) == 0; }
void plat_sem_post(PlatSem *s) { sem_post(&s->s); }
void plat_sem_free(PlatSem *s) { if (s) { sem_destroy(&s->s); free(s); } }

void plat_local_time(int *year, int *month, int *day, int *hour, int *minute)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    *year = tm->tm_year + 1900;
    *month = tm->tm_mon + 1;
    *day = tm->tm_mday;
    *hour = tm->tm_hour;
    *minute = tm->tm_min;
}

int plat_is_pstv(void) { return 0; }
