/* Baked rooms: data/rooms/NAME.scr ("SCRZ" + zlib of an "SCPR" v3 file), lightmaps in data/lm. */
#ifndef ROOM_H_
#define ROOM_H_

#include <stddef.h>
#include <stdint.h>

#include "coll.h"
#include "gfx.h"

#define ROOM_FORMAT_VERSION 3

#define BATCH_ALPHA      1u      /* blended, double sided (glass) */
#define BATCH_NOLIGHTMAP 2u      /* lit by vertex colours only (stored at half, like the lightmaps' x2) */
#define BATCH_PROP       4u      /* placed prop (desk lamp, monitor, ...) */
#define BATCH_CUTOUT     8u      /* alpha tested (leaves) */
/* parts drawn with their own transform on top of the room's while g_room_parts.on (the pocket dimension's
 * breathing first room, part 9, and its eight tunnels, parts 1..8) */
#define BATCH_PART_SHIFT 16
#define BATCH_PART_MASK  (0xfu << BATCH_PART_SHIFT)

typedef struct {
    char magic[4];               /* "SCPR" */
    uint32_t version;
    uint32_t num_textures, num_lightmaps, num_batches, num_vertices, num_indices;
    uint32_t num_coll_verts, num_coll_tris;
    uint32_t grid_w, grid_h, num_grid_refs;
    float grid_min_x, grid_min_z, grid_cell;
    uint32_t flags;
    float bbox_min[3], bbox_max[3];
    float spawn[3];
    float spawn_yaw;
    uint32_t num_lights, num_waypoints;
    uint32_t reserved[4];
} RoomHeader;                    /* 128 bytes */

typedef struct {
    uint16_t tex;
    int16_t lm;                  /* -1: none */
    uint32_t flags;
    uint32_t first_index, index_count;
    uint32_t base_vertex;        /* indices are relative to this vertex */
    uint32_t vertex_span;
    float bmin[3], bmax[3];
} RoomBatch;                     /* 48 bytes */

typedef struct {
    float pos[3];
    float uv0[2], uv1[2];
    uint8_t color[4];
} RoomVertex;                    /* 32 bytes */

typedef struct {
    float pos[3];
    float range;
    float color[3];
    float pad;
} RoomLight;                     /* 32 bytes */

#define ROOM_MAX_LM 16

typedef struct {
    char id[32];
    void *blob;                  /* the parts kept after upload (collision, lights, batches) */
    RoomHeader hdr;
    const char (*tex_names)[32];
    const char (*lm_names)[32];
    const RoomBatch *batches;
    const RoomVertex *verts;     /* only until room_upload */
    const uint16_t *indices;     /* only until room_upload */
    const RoomLight *lights;
    const float *waypoints;
    CollMesh coll;
    /* GPU side */
    GLuint vbo, ibo;
    const Tex **tex;
    const Tex **bump;            /* per texture, NULL: no bump map (the .stx files in data/bmp) */
    GLuint light_vbo;            /* per vertex tangent space light direction; 0: nothing in the room is bumped */
    Tex lm[ROOM_MAX_LM];
    unsigned char *lm_px[ROOM_MAX_LM];
    int lm_w[ROOM_MAX_LM], lm_h[ROOM_MAX_LM], lm_c[ROOM_MAX_LM];
    int uploaded;
    size_t gpu_bytes;
    int has_alpha, has_cutout;
    int has_parts;
} Room;

typedef struct {
    int on;
    mat4 xf[16];                 /* per part, in the room's own space */
} RoomParts;
extern RoomParts g_room_parts;

/* reading + decoding (any thread) */
int room_read(Room *r, const char *id);
/* GPU upload (main thread); frees the vertex data afterwards */
int room_upload(Room *r);
void room_free(Room *r);

typedef struct {
    int draws, tris;
    int room_draws, room_tris;   /* (of which the room meshes) */
    int cut_draws, cut_tris;     /* (of which alpha tested) */
    double cut_frags, opq_frags; /* PC (SCP_OVERDRAW): fragments rasterized, depth test off */
} DrawStats;
extern DrawStats g_draw_stats;
extern int g_room_overdraw;      /* PC: measure the fragments of each pass (occlusion queries) */

/* pass: 0 opaque, 2 alpha tested (cutout), 1 blended. (PowerVR: everything opaque first, then the discards,
 * then the blending) */
void room_draw(const Room *r, vec3 off, float yaw, int pass, float cull_dist);
/* the room's local box placed in the world */
void room_world_box(const Room *r, vec3 off, float yaw, float wmin[3], float wmax[3]);

#endif
