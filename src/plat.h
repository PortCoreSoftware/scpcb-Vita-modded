/* Platform layer: window + GL context, input, time, files, audio output, threads.
 * plat_pc.c (SDL2 + desktop GL) and plat_vita.c (vitaGL + Sce*) implement it. */
#ifndef PLAT_H_
#define PLAT_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __vita__
#include <vitaGL.h>
#else
#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>
#endif

enum {
    BTN_CROSS = 1 << 0, BTN_CIRCLE = 1 << 1, BTN_SQUARE = 1 << 2, BTN_TRIANGLE = 1 << 3,
    BTN_L = 1 << 4, BTN_R = 1 << 5, BTN_START = 1 << 6, BTN_SELECT = 1 << 7,
    BTN_UP = 1 << 8, BTN_DOWN = 1 << 9, BTN_LEFT = 1 << 10, BTN_RIGHT = 1 << 11,
    BTN_L2 = 1 << 12, BTN_R2 = 1 << 13, BTN_L3 = 1 << 14, BTN_R3 = 1 << 15
};

#define MAX_TOUCH 4

typedef struct {
    float lx, ly, rx, ry;        /* sticks, -1 .. 1 (dead zone removed), y down */
    unsigned held, pressed, released;
    int ntouch;                  /* front panel, screen pixels */
    float tx[MAX_TOUCH], ty[MAX_TOUCH];
    int touch_down;              /* a finger went down this frame */
    float mdx, mdy;              /* PC mouse look delta (pixels) */
    int quit;
    int text_key;                /* PC: typed character (seed entry), 8 = backspace, 13 = enter */
} Input;

int plat_init(int *width, int *height);
int plat_is_pstv(void);            /* 1 on a PlayStation TV */
int plat_aa(void);                 /* the anti-aliasing the screen was set up with: 0 off, 1 2x, 2 4x */
void plat_shutdown(void);
void plat_poll(Input *in);
void plat_swap(void);
void plat_gpu_finish(void);
int plat_fp32(void);        /* (Vita: config.txt fp32=1, full-precision shaders; PC: always) */
void scp_pgo_dump(void);   /* (pgo_vita.c: the PGO training build writes its profile) */        /* waits until the GPU has done everything sent so far (bench timing) */
void plat_set_vsync(int on);
void plat_set_fps_cap(int fps30);    /* 1: a frame every second display refresh (a steady 30 fps), 0: every refresh */
int plat_fps_cap(void);              /* in effect (the limit set and vsync on) */
double plat_time(void);
double plat_refresh_period(void);   /* the display's frame period with vsync on, else 0 */
void plat_sleep_ms(int ms);

const char *plat_data_dir(void);   /* baked data (read only) */
const char *plat_user_dir(void);   /* writable: log, config, saves */
void plat_mkdir(const char *path);
int plat_remove(const char *path);
int plat_rename(const char *from, const char *to);
int plat_file_exists(const char *path);
/* lists the files of a directory: calls fn(name, is_dir, user) for each */
int plat_list_dir(const char *path, void (*fn)(const char *name, int is_dir, void *user), void *user);

void plat_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void plat_fatal(const char *fmt, ...) __attribute__((format(printf, 1, 2), noreturn));
void plat_log_flush(void);

/* memory figures for the log (0 when unknown) */
size_t plat_gpu_free(void);
size_t plat_heap_free(void);
unsigned long long plat_disk_free(void);
void plat_keep_awake(void);          /* as a button press would: no dimming or standby (long work without input) */

/* Audio: the mixer callback fills interleaved stereo 16-bit frames at 48 kHz on the audio thread. */
#define AUDIO_RATE 48000
typedef void (*AudioCallback)(int16_t *out, int frames, void *user);
int plat_audio_start(AudioCallback cb, void *user);
void plat_audio_stop(void);

/* threads */
typedef struct PlatThread PlatThread;
typedef struct PlatMutex PlatMutex;
typedef struct PlatSem PlatSem;
PlatThread *plat_thread_start(const char *name, void (*fn)(void *), void *arg, int low_priority);  /* 2: low, on the mixer's core */
void plat_thread_join(PlatThread *t);
PlatMutex *plat_mutex_new(void);
void plat_mutex_lock(PlatMutex *m);
void plat_mutex_unlock(PlatMutex *m);
void plat_mutex_free(PlatMutex *m);
PlatSem *plat_sem_new(int count);
void plat_sem_wait(PlatSem *s);
int plat_sem_trywait(PlatSem *s);
void plat_sem_post(PlatSem *s);
void plat_sem_free(PlatSem *s);

/* current local date and time, for save names */
void plat_local_time(int *year, int *month, int *day, int *hour, int *minute);

#endif
