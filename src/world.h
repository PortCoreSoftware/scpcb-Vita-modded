/* The facility at run time: placed rooms (streamed in and out), doors, collision, lights. */
#ifndef WORLD_H_
#define WORLD_H_

#include "coll.h"
#include "map.h"
#include "model.h"
#include "room.h"

enum { TS_NONE, TS_QUEUED, TS_READING, TS_READ, TS_READY, TS_FAILED };

typedef struct {
    int state;
    Room room;
    float nearest;
    int pin;                     /* events keep it loaded */
    unsigned char **texbuf;      /* texture files read by the loader, per texture name */
    size_t *texlen;
    int up_next;                 /* textures uploaded so far (finish_upload spreads a room over frames) */
    int *metal;                  /* stepsound runs: first, count pairs (coll triangles) */
    int nmetal;
} WTpl;

typedef struct {
    int tmpl;
    vec3 off;
    float yaw;
    float wmin[3], wmax[3];
    CollInst ci;
    float dist;
    int hidden;                  /* not drawn / no collision (events) */
    int no_coll;
    int found;                   /* the player has been in it (the ending's statistics) */
    unsigned light_vis;          /* its lights' glows in sight (EntityVisible, refreshed every 8 frames), bit per light */
} WRoom;

enum { DOOR_NORMAL = 0, DOOR_BIG = 1, DOOR_HEAVY = 2, DOOR_ELEVATOR = 3, DOOR_914 = 4, DOOR_WOODEN = 5 };

typedef struct {
    vec3 pos;
    int angle;
    int dir;                     /* type (Blitz d\dir) */
    int open;
    float openstate;             /* 0 closed .. 180 open */
    int locked;
    int keycard;                 /* 0 none, 1..6 level, <0 hand scanner */
    char code[8];
    int autoclose;
    float timer, timerstate;     /* d\timer: closes again after this many ticks */
    int fastopen;
    int nobuttons;
    vec3 btn[2];                 /* world positions */
    float btn_yaw[2];
    int has_btn[2];
    int room;
    int linked;                  /* index + 1 */
    int ch;                      /* sound channel */
    float dist;
    int cell;
    int one_leaf;
    int mtf_close_off;
    int nowaypoint;
    int hidden;
    int is_elevator;
    float stuck;                 /* > 0: leaf 2 is wrecked, stuck this far open (room2gw's broken door) */
} WDoor;

typedef struct World World;
typedef struct {                 /* the rooms' boxes packed together, for world_room_at (asked a few times a frame:
                                  * striding through the big WRooms missed the cache on every room) */
    float mn[3], mx[3], cx, cz;
    int grid;
} WRoomBox;

struct World {
    Map *map;
    MapTemplates mt;
    WTpl *tpl;
    WRoom *rooms;
    WRoomBox *rbox;
    int nrooms;
    WDoor *doors;
    int ndoors, cap_doors;
    char access_code[8];         /* the code of the doors marked @ACC */
    float load_dist, keep_dist;
    int loads_pending;
    double frame_upload_ms;
    /* loader thread */
    struct PlatThread *thread;
    struct PlatSem *sem;
    struct PlatMutex *mx;
    volatile int quit;
    int job;                     /* template being read, -1 */
    /* solid boxes the events add (props such as room860's wooden doors) */
    struct { int on; vec3 c, h; float yaw; } xbox[8];
    /* static props' collisions (the medibay's beds and trolleys): world space triangles */
    struct { int on; float *tris; int ntris; float bmin[3], bmax[3]; } pcoll[6];
    /* more collision triangles (SCP-1499's ground and buildings), added to every query while set */
    void (*xgather)(const float qmin[3], const float qmax[3]);
    int lights_off;              /* SecondaryLightOn <= 0.5: no light sprites (set by the game each frame) */
};

World *world_create(const char *seed, int intro, int map_size);
void world_destroy(World *w);

/* loads rooms near pos, unloads far ones; blocking: wait until everything near is ready */
void world_stream(World *w, vec3 pos, int blocking, void (*progress)(int done, int total));
void world_pin_room(World *w, int ri, int pin);
int world_room_ready(const World *w, int ri);

int world_room_at(const World *w, vec3 pos);          /* the room whose box holds pos (-1: none) */
const char *world_room_name(const World *w, int ri);
int world_find_room(const World *w, const char *name);
vec3 world_room_point(const World *w, int ri, float lx, float ly, float lz);  /* local (world units) -> world */
vec3 world_room_point_rs(const World *w, int ri, float x, float y, float z);  /* local (room units) -> world */
float world_room_yaw(const World *w, int ri);

/* collision */
void world_gather(World *w, const float qmin[3], const float qmax[3], int doors);
vec3 world_move(World *w, vec3 pos, float rx, float ry, vec3 vel, CollResult *res);
int world_pick(World *w, vec3 a, vec3 b, float *t, vec3 *n);
int world_visible(World *w, vec3 a, vec3 b);          /* nothing solid in between */
int world_floor_metal(World *w, vec3 pos);            /* footstep material under pos */

/* doors */
void world_update_doors(World *w, float dt, vec3 *player, int *door_hit_player);
void world_door_set(World *w, int di, int open, int sound);
int world_door_button(World *w, vec3 eye, vec3 fwd, float maxd, int *which);
int world_door_near(World *w, vec3 p, float maxd);
int world_add_door(World *w, vec3 pos, int angle, int dir, int room, int open, int keycard, const char *code);
void world_open_all_doors(World *w);
/* a prop's collision mesh (models/<rel>.scm) placed at pos turned by yaw; slot 0..5, rel NULL: off */
void world_set_prop_coll(World *w, int slot, const char *rel, vec3 pos, float yaw);
void world_move_prop_coll(World *w, int slot, float dy);       /* (a moving one: room106's cell) */
/* an event's solid box (centre, half size, yaw); slot 0..7 */
void world_set_box(World *w, int slot, int on, vec3 c, vec3 half, float yaw);

/* rendering */
void world_draw(World *w, vec3 eye);              /* the three below in a row */
void world_draw_opaque(World *w, vec3 eye);       /* rooms (opaque), doors */
void world_draw_cutout(World *w);                 /* alpha-tested room surfaces (the rooms opaque found in view) */
void world_draw_alpha(World *w, vec3 eye);        /* blended room surfaces, the lights' glow */
void world_draw_doors(World *w);
void world_model_light(World *w, vec3 pos, ModelLight *l);
float world_light_volume(World *w, vec3 pos);   /* TempLightVolume: >= 1, more in bright places */

#endif
