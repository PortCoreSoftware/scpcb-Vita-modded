/* Graphics: shader programs, textures, 2D drawing, fonts, 3D sprites. */
#ifndef GFX_H_
#define GFX_H_

#include "plat.h"
#include "util.h"

/* ---- shader programs ---- */
/* PROG_MODEL / PROG_SKIN discard (cut-out textures); the _OPQ ones do not (PowerVR: a discarding shader costs
 * the hidden surface removal, so models whose textures have no alpha use those) */
enum { PROG_ROOM, PROG_ROOM_CUT, PROG_MODEL, PROG_SKIN, PROG_SPRITE, PROG_MODEL_OPQ, PROG_SKIN_OPQ, PROG_COMPOSITE, PROG_ROOM_BUMP, PROG_SKIN_BUMP, PROG_MODEL_BUMP, PROG_COUNT };

typedef struct {
    GLuint id;
    GLint a_pos, a_col, a_uv0, a_uv1, a_nrm, a_bone, a_w, a_light;
    GLint u_c[4], u_fogp, u_fogk, u_fogc, u_scale, u_amb, u_tex0, u_tex1;
    GLint u_ld, u_lc, u_bones, u_color;
} Program;

extern Program g_prog[PROG_COUNT];

/* camera + fog state shared by the 3D passes */
typedef struct {
    mat4 view, proj, viewproj;
    vec3 eye, fwd;
    float fog_near, fog_far;
    float fog_color[3];
    float bright;                /* lightmap scale: 2 normal */
    float ambient;               /* added to lightmaps (night vision, brightness setting) */
    float frustum[6][4];         /* plane equations, world space: dot(n, p) + d >= 0 inside */
} Camera;

extern Camera g_cam;
extern int g_screen_w, g_screen_h;

int gfx_init(int w, int h);
void gfx_camera(vec3 eye, float pitch, float yaw, float roll, float fov, float znear, float zfar);
/* binds a program and loads the camera uniforms for a model matrix */
void gfx_use(int prog, const mat4 *model);
void gfx_set_lights(int prog, const float *dirs4, const float *cols4, int n, const float amb[3]);
int gfx_sphere_visible(vec3 c, float r);
int gfx_box_visible(const float *bmin, const float *bmax);   /* world space AABB */

/* ---- textures ---- */
typedef struct {
    GLuint id;
    int w, h;
    size_t bytes;
    int has_alpha;
} Tex;

#define TEXF_CLAMP 1
#define TEXF_NOMIP 2
#define TEXF_NEAREST 4
#define TEXF_KEEP 8              /* image loads: never freed by tex_cache_trim */
#define TEXF_WHITE 16            /* RGBA images: colour set to white, the alpha kept (smoke.png is black) */

int gfx_has_s3tc(void);
/* .stx (baked DXT) */
int tex_load_stx(Tex *t, const char *path);
int tex_load_stx_mem(Tex *t, const unsigned char *buf, size_t len);
/* png / jpg via stb_image; black_key: Blitz "flags 4" (black is transparent) */
int tex_load_image(Tex *t, const char *path, int flags);
int tex_from_rgba(Tex *t, const unsigned char *px, int w, int h, int flags);
int tex_from_rgb(Tex *t, const unsigned char *px, int w, int h, int flags);
void tex_free(Tex *t);
extern size_t g_tex_bytes;      /* texture memory in use */

/* named cache of world textures (data/tex/NAME.stx); refcounted */
const Tex *tex_get(const char *name);
void tex_release(const char *name);
const Tex *tex_get_cached(const char *name);
/* tex_get with the .stx file already read (buf may be NULL: read it here) */
const Tex *tex_get_mem(const char *name, const unsigned char *buf, size_t len);
int tex_cached(const char *name);
int tex_cache_entries(void);     /* (the bench's log: the texture cache's slots in use) */
const Tex *tex_white(void);
/* UI / misc images (data/<path>), cached forever */
const Tex *img_get(const char *path, int flags);

/* ---- immediate 2D / sprite drawing ---- */
typedef struct { unsigned char r, g, b, a; } Col;
static inline Col col4(int r, int g, int b, int a) { Col c = { (unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a }; return c; }
#define COL_WHITE col4(255, 255, 255, 255)

void ui_begin(void);             /* 2D pass, pixel coordinates of the virtual 960x544 screen */
void ui_end(void);
void ui_flush(void);
/* scales what follows: a point p is drawn at (ox, oy) + p * s; ui_begin / ui_end reset it */
void ui_transform(float s, float ox, float oy);
void ui_to_local(float *x, float *y);     /* a screen point (a touch) in the scaled coordinates */
void ui_rect(float x, float y, float w, float h, Col c);
void ui_frame(float x, float y, float w, float h, float t, Col c);
void ui_image(const Tex *t, float x, float y, float w, float h, Col c);
void ui_image_uv(const Tex *t, float x, float y, float w, float h, float u0, float v0, float u1, float v1, Col c);
void ui_image_rot(const Tex *t, float cx, float cy, float w, float h, float deg, Col c);
void ui_blend_add(int on);       /* additive blending for the next draws */
void ui_blend_mul(int on);       /* multiply blending (light/darkness overlays) */
/* the screen's last full-screen copy in one pass: scene (its uv rectangle) times vignette (the whole texture) times
 * c (a grey: the darkness), opaque. 0 when drawn, -1 when the program is missing (draw the passes separately) */
int gfx_composite(const Tex *scene, float u0, float v0, float u1, float v1, const Tex *vignette, Col c);
void ui_blend_off(int on);       /* no blending (opaque full-screen copies: the stretched 3D view) */

/* fonts */
enum { FONT_SMALL, FONT_MED, FONT_BIG, FONT_DIGI, FONT_MSG, FONT_MENU, FONT_JOURNAL, FONT_TINY, FONT_COUNT };
/* button pictures inside any text (data/buttonsicon/NAME.png) */
#define BI_CROSS    "\001"
#define BI_CIRCLE   "\002"
#define BI_SQUARE   "\003"
#define BI_TRIANGLE "\004"
#define BI_L        "\005"
#define BI_R        "\006"
#define BI_START    "\007"
int font_init(void);
float text_width(int font, const char *s);
float text_height(int font);
/* align: 0 left, 1 centre, 2 right; returns the width */
float text_draw(int font, float x, float y, const char *s, Col c, int align);
/* word wrapped into a box; returns the height used */
float text_draw_wrap(int font, float x, float y, float w, const char *s, Col c, float line_gap);

/* 3D sprites (world space, fogged, depth tested, no depth writes) */
void spr_begin(int additive);       /* 0 alpha blend, 1 additive, 2 multiply */
void spr_billboard(const Tex *t, vec3 p, float size, float rot_deg, Col c);
void spr_quad(const Tex *t, const vec3 corners[4], Col c);    /* arbitrary quad (decals) */
void spr_quad_uv(const Tex *t, const vec3 corners[4], float u0, float v0, float u1, float v1, Col c);
void spr_end(void);
void spr_nofog(void);
void spr_depth(int on);          /* depth test for the next sprites (off: drawn over everything, EntityOrder -1) */             /* the sprites after this (until spr_end) are not fogged */

/* ---- render targets: a texture the world can be drawn into (security camera feeds) ---- */
typedef struct {
    Tex tex;
    GLuint fbo, depth;
    int size, ok;
} RenderTarget;
int gfx_rt_create(RenderTarget *rt, int size);
int gfx_rt_create2(RenderTarget *rt, int w, int h);
void gfx_rt_bind(RenderTarget *rt);       /* NULL: back to the screen */

#endif
