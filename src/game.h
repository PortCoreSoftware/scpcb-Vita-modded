/* Game state shared by the gameplay modules (the Blitz globals of Main.bb, gathered in one place). */
#ifndef GAME_H_
#define GAME_H_

#include "audio.h"
#include "gfx.h"
#include "plat.h"
#include "util.h"
#include "world.h"

#define RS (8.0f / 2048.0f)      /* RoomScale */
#ifndef SCP_VERSION
#define SCP_VERSION "test"           /* (Makefile.vita VERSION=: the release's number) */
#endif
#ifndef SCP_BUILD
#define SCP_BUILD 0
#endif
#define SCP_STR2(x) #x
#define SCP_STR(x) SCP_STR2(x)
#define SCP_BUILD_STR SCP_STR(SCP_BUILD)
#define MAX_INV 10

typedef struct {
    /* collider (centre of the 0.15 x 0.30 ellipsoid) and view */
    vec3 pos;
    float yaw, pitch, roll;
    float drop_speed;
    float curr_speed;
    float shake;                 /* head bob phase */
    int crouch;
    float crouch_state;
    float stamina, stamina_effect, stamina_effect_timer;
    float blink_timer;           /* counts down from blink_freq; <0: eyes closed */
    float blink_freq, blink_effect, blink_effect_timer;
    float eye_irritation, eye_stuck;
    float dark;                  /* darkA: how dark the screen is (the blink, low sanity, stuck eyes ...) */
    float injuries, bloodloss;
    float heal_timer;
    float sanity;
    float infect;                /* SCP-008 */
    float kill_timer;            /* <0: dying / dead */
    float fall_timer;
    int dead;
    char death_msg[512];
    float camera_shake;
    float curr_zoom;
    float blur_timer;
    float blur_near173;          /* this frame's BlurVolume floor from SCP-173 in view (update_173, read by the blur) */
    float light_flash;
    float vomit_timer;
    float heartbeat_volume, heartbeat_rate, heartbeat_timer;
    float sound_volume;          /* PlayerSoundVolume: how loud the player is (NPC hearing) */
    float force_move;            /* ForceMove: > 0 walks the player on at this fraction of the speed */
    float force_angle;
    int unable_to_move;
    int playable;
    int noclip;
    int room;                    /* PlayerRoom */
    int prev_room;
    int step_metal;
    int curr_step_sfx;           /* 0 normal, 1 pocket dimension, 2 forest, 3 ... */
    float superman_timer;
    int superman;
    int godmode;
    int breath_ch;
    float msg_timer;
    char msg[256];
    float on_ground;
} Player;

typedef struct {
    float sfx_vol, music_vol;
    float sensitivity;
    int invert_y;
    int hud;
    int intro;
    int difficulty;              /* 0 safe, 1 euclid, 2 keter */
    int bright;
    int show_fps;
    int blur;                    /* the blur effect (two screen-sized render targets while it is on) */
    int dynres;                  /* adaptive resolution: the 3D view narrows (then shortens) while the GPU cannot keep up */
    int aa;                      /* anti-aliasing: 0 off, 1 2x, 2 4x MSAA (the Vita reads it at start: plat_aa) */
    int fps30;                   /* frame rate limit: 0 60, 1 a steady 30 (each frame two refreshes), 2 Auto (fps_auto_frame) */
    int viewdist;                /* 1: LightVolume from the lights (lit places seen farther, as on the PC), 0: fog at 6 */
} Settings;

void main_res_size(int *w, int *h);   /* the size the 3D view is drawn at (the adaptive resolution) */
float main_cpu_ms(void);              /* the CPU's part of a frame, smoothed (the rest waits on the GPU / display) */

typedef struct {
    World *w;
    Player pl;
    Settings set;
    Input in;
    char seed[32];
    char save_name[64];
    int intro;                   /* this game started with the intro */
    float dt;                    /* seconds this frame */
    float fps_factor;            /* 70 * dt (Blitz FPSfactor) */
    double time;                 /* play time, seconds */
    int frame;
    int paused;
    int in_menu;                 /* inventory or another overlay has the controls */
    int bench;                   /* benchmark run */
    /* things the gameplay modules expose to each other */
    int selected_item;           /* item index or -1 */
    int closest_door, closest_button;
    int door_hit;                /* the door whose button was pressed this frame (-1): the elevators */
    int sanity_hold;             /* (RestoreSanity = False: SCP-895 is being looked at this frame) */
    float secondary_light;       /* SecondaryLightOn (1 on): off, the whole facility is darker (room2ccont's lever,
                                  * room049's generator below) */
    float prev_secondary_light;  /* PrevSecondaryLightOn: kept while away (the pocket dimension, the forest, 1123) */
    int closest_item;
    int screen_hover;            /* a room screen is under the crosshair */
    int wearing_gasmask, wearing_nvg, wearing_hazmat, wearing_vest, wearing_714, wearing_1499, wearing_178;
    int contained_106, contained_173_box;
    int remote_door_on;          /* RemoteDoorOn */
    int no_save;                 /* CanSave = False (SCP-1123's scene) */
    int remote_light_on;
    int mtf_spawned;
    float mtf_timer;
    float mtf_cam_timer;         /* MTF_CameraCheckTimer: the MTF look through the security cameras */
    int mtf_cam_seen;            /* MTF_CameraCheckDetected */
    int cam_ovr;                 /* the intro's camera (waking up): eye and angles instead of the player's */
    vec3 cam_eye;
    float cam_pitch, cam_yaw, cam_roll;
    int is_zombie;               /* IsZombie: room049's ending (no inventory, crouching, running or walking) */
    int player_detected;         /* PlayerDetected: the cameras showed them where the player is (30 s) */
    int access_code;
    int nvg_blink;
    float fog_far_target;
    float light_level;           /* darkness (blackout) */
    float forest;                /* >0: in SCP-860-1's forest (its fog, darkened by this) */
    int fall_pick_off;           /* PlayerFallingPickDistance 0 (set by an event for the next frame): the player falls
                                  * even with no floor under him (the pocket dimension, the storage's depths, 1499) */
    int fog_override;            /* events: fog_rgb this frame (2: and fog_dist) */
    float fog_rgb[3];
    float fog_dist[2];
    float ambient_override;      /* >0: the ambient light this frame (the surface) */
    float scp1025[6];            /* SCP1025state: the diseases the book gave (cold, chickenpox, lung cancer,
                                    appendicitis, asthma, cardiac arrest) */
    float i427_timer;            /* I_427\Timer: how long the locket has been open (70ths); 6 min on: no way back */
    float light_vol;             /* LightVolume: the fog range scale (follows temp_light_vol; things that darken
                                    set it lower, it eases back by itself) */
    float temp_light_vol;        /* TempLightVolume: from the lights round the player, >= 1 (world_light_volume) */
    float deaf_timer;            /* DeafTimer: new sounds play silent meanwhile (SCP-066's Beethoven) */
    int run_has_save;            /* this run saved or was loaded: the death screen may load it */
} Game;

extern Game G;

void game_reset(void);            /* game.c: nothing carried over from the last run */

/* player.c */
void player_init(vec3 pos, float yaw);
void player_update(void);
void player_camera(vec3 *eye, float *pitch, float *yaw, float *roll);
void player_kill(const char *msg);
void player_cure(void);          /* SCP-500: the injuries, the blood loss, SCP-008, SCP-1025's diseases, SCP-294's poison */
void player_msg(const char *text, float secs);
void player_teleport(vec3 pos);
int player_blinking(void);       /* eyes closed this frame */
float player_eye_height(void);

#endif
