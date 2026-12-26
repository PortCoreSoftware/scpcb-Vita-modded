/* Models: static meshes (.scm "SCPM" v1/v2) and skinned, animated meshes (.sca "SCPA" v2). */
#ifndef MODEL_H_
#define MODEL_H_

#include "gfx.h"

#define MODEL_MAX_SURF 16
void anim_set_neck(const float *rot, vec3 bind);
#define SKIN_PAL 48             /* palette in the .sca v2 batches */
/* the shader's bone uniforms: 4 vec4 rows each (3 used). Not 3: on the Vita's GPU a palette with a 48-byte stride
 * reads every odd entry as garbage (its 48-byte loads need 32-byte alignment) */
#define SKIN_MAX 50

typedef struct {
    char tex[32];
    const Tex *t;
    uint32_t vstart, vcount, istart, icount;
    float color[3];
    int alpha;                   /* texture has alpha: draw after opaque */
} ModelSurf;

typedef struct {
    char name[64];
    int nsurf;
    ModelSurf surf[MODEL_MAX_SURF];
    uint32_t nverts, nindices;
    float bmin[3], bmax[3];
    GLuint vbo, ibo;
    int refs;
    /* CPU copy of positions for picking / collision of props (optional) */
} Model;

typedef struct {
    uint32_t first_index, index_count;
    uint32_t nb;
    uint8_t bones[SKIN_MAX];
    char tex[32];
    const Tex *t;
} AnimBatch;

typedef struct {
    int16_t q[4];
    float t[3];
    float s;
} BonePose;

typedef struct {
    char name[64];
    uint32_t nverts, nindices, nbones, first_frame, nframes, nbatches;
    float bmin[3], bmax[3];
    AnimBatch *batch;
    BonePose *frames;            /* nframes x nbones (v2) */
    float *mats;                 /* nframes x nbones x 12 (v1: 3x4 rows) */
    GLuint vbo, ibo;
    int refs;
} AnimModel;

/* lighting for a model draw: up to 4 directional lights (world space) + ambient */
typedef struct {
    float amb[3];
    int n;
    float dir[4][3];             /* towards the light */
    float col[4][3];
    float tint[4];               /* multiplied in (EntityColor / EntityAlpha) */
} ModelLight;

Model *model_get(const char *rel);           /* data/models/<rel>.scm, cached */
void model_put(Model *m);
void model_draw(const Model *m, const mat4 *xf, const ModelLight *l);
extern int g_model_additive;     /* blended model draws add (EntityBlend 3) instead of mixing */
/* override texture of every surface (NULL: their own) */
void model_draw_tex(const Model *m, const mat4 *xf, const ModelLight *l, const Tex *override);

AnimModel *anim_get(const char *rel);        /* data/models/<rel>.sca, cached */
/* the same, its bytes read on a thread: NULL until they are in (ask again each frame) */
AnimModel *anim_get_async(const char *rel);
void anim_async_shutdown(void);
void anim_put(AnimModel *m);
/* frame: absolute Blitz frame number (first_frame based); interpolated */
void anim_draw(const AnimModel *m, float frame, const mat4 *xf, const ModelLight *l);
void anim_draw_tex(const AnimModel *m, float frame, const mat4 *xf, const ModelLight *l, const Tex *override);
/* world position of a vertex-weighted point: bone's skin transform applied to a model-space point */
vec3 anim_bone_point(const AnimModel *m, float frame, int bone, vec3 p);

/* a static model's triangles read from its file (collisions): positions (x, y, z) and absolute indices,
 * malloc'd; returns the index count (0: none) */
int model_read_tris(const char *rel, float **verts, uint32_t **idx, int *nverts);

/* simple ambient light */
void model_light_flat(ModelLight *l, float v);

#endif
