#include "gfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stb_image.h"
#include "stb_truetype.h"

#ifdef __vita__
#include <psp2/io/stat.h>
#endif

Program g_prog[PROG_COUNT];
Camera g_cam;
int g_screen_w = 960, g_screen_h = 544;
size_t g_tex_bytes;
static int g_s3tc = -1;

/* The shaders' text comes after a prelude (gfx_init) that says what "hv4" and "H4(x)" are: on the Vita half4 and a
 * cast to it, so the colour work (vertex colour, fog, ambient, the texels they multiply) runs in half precision, which
 * the SGX does in fewer instructions and its varyings in half the registers (measured with
 * tools/gxp_stats.py). Texture coordinates and positions stay full precision. With config.txt's
 * fp32=1 (and on PC) they are vec4 and nothing: the full-precision shaders, baked into the bank as <name>.f32. */
#define VER ""
#ifdef __vita__
#define PRELUDE_HALF "#define hv4 half4\n#define H4(x) half4(x)\n"
#define PRELUDE_FULL "#define hv4 vec4\n#define H4(x) (x)\n"
#else
#define PRELUDE_HALF "#version 120\n#define hv4 vec4\n#define H4(x) (x)\n"
#define PRELUDE_FULL PRELUDE_HALF
#endif

/* GLSL that vitaGL translates to CG: no matrix types, plain dot products */
#define COMMON_VS                                                                                      \
    "uniform vec4 c0;\nuniform vec4 c1;\nuniform vec4 c2;\nuniform vec4 c3;\nuniform vec4 fogp;\n"     \
    "uniform vec2 fogk;\nuniform vec4 fogc;\n"

static const char *room_vs =
    VER "attribute vec3 aPos;\nattribute vec4 aCol;\nattribute vec2 aUv0;\nattribute vec2 aUv1;\n" COMMON_VS
    "uniform float scale;\nuniform float amb;\n"
    "varying hv4 vCol;\nvarying vec2 vT0;\nvarying vec2 vT1;\nvarying hv4 vFog;\nvarying hv4 vAmb;\n"
    "void main() {\n"
    "  gl_Position = c0 * aPos.x + c1 * aPos.y + c2 * aPos.z + c3;\n"
    "  float d = dot(fogp.xyz, aPos) + fogp.w;\n"
    "  float f = clamp(fogk.x - d * fogk.y, 0.0, 1.0);\n"
    "  vCol = vec4(aCol.rgb * f * scale, aCol.a);\n"
    "  vFog = vec4(fogc.rgb * (1.0 - f), 0.0);\n"
    "  vAmb = vec4(vec3(amb * f * scale), 0.0);\n"
    "  vT0 = aUv0; vT1 = aUv1;\n"
    "}\n";
static const char *room_fs =
    VER "uniform sampler2D tDiff;\nuniform sampler2D tLm;\n"
    "varying hv4 vCol;\nvarying vec2 vT0;\nvarying vec2 vT1;\nvarying hv4 vFog;\nvarying hv4 vAmb;\n"
    "void main() { gl_FragColor = (H4(texture2D(tLm, vT1)) * vCol + vAmb) * H4(texture2D(tDiff, vT0)) + vFog; }\n";
/* room + bump map. aLight is the direction to the room's lights in the vertex's tangent space (room.c), packed into
 * 0..1. The lightmap already holds the flat surface's lighting, so only the difference from a flat normal is applied */
static const char *bump_vs =
    VER "attribute vec3 aPos;\nattribute vec4 aCol;\nattribute vec2 aUv0;\nattribute vec2 aUv1;\nattribute vec4 aLight;\n" COMMON_VS
    "uniform float scale;\nuniform float amb;\n"
    "varying hv4 vCol;\nvarying vec2 vT0;\nvarying vec2 vT1;\nvarying hv4 vFog;\nvarying hv4 vAmb;\nvarying vec4 vL;\n"
    "void main() {\n"
    "  gl_Position = c0 * aPos.x + c1 * aPos.y + c2 * aPos.z + c3;\n"
    "  float d = dot(fogp.xyz, aPos) + fogp.w;\n"
    "  float f = clamp(fogk.x - d * fogk.y, 0.0, 1.0);\n"
    "  vCol = vec4(aCol.rgb * f * scale, aCol.a);\n"
    "  vFog = vec4(fogc.rgb * (1.0 - f), 0.0);\n"
    "  vAmb = vec4(vec3(amb * f * scale), 0.0);\n"
    "  vT0 = aUv0; vT1 = aUv1;\n"
    "  vL = vec4(aLight.xyz * 2.0 - vec3(1.0), clamp((9.0 - gl_Position.w) * 0.2, 0.0, 1.0));\n"   /* relief fades out from 4 to 9 */
    "}\n";
/* x = r * a reads both layouts: tools/make_bumps.py's (x in alpha, r = 1) and a plain RGB map (a = 1). z is rebuilt, so
 * the shortened normals of the small mip levels do not darken distant surfaces */
static const char *bump_fs =
    VER "uniform sampler2D tDiff;\nuniform sampler2D tLm;\nuniform sampler2D tBump;\n"
    "varying hv4 vCol;\nvarying vec2 vT0;\nvarying vec2 vT1;\nvarying hv4 vFog;\nvarying hv4 vAmb;\nvarying vec4 vL;\n"
    "void main() {\n"
    "  vec4 t = texture2D(tBump, vT0);\n"
    "  vec2 xy = vec2(t.r * t.a, t.g) * 2.0 - vec2(1.0);\n"
    "  vec3 n = vec3(xy, sqrt(max(1.0 - dot(xy, xy), 0.04)));\n"
    "  vec3 l = normalize(vL.xyz);\n"
    "  float k = clamp(1.0 + 2.0 * vL.w * (dot(n, l) - l.z), 0.4, 1.6);\n"
    "  gl_FragColor = (H4(texture2D(tLm, vT1)) * vCol + vAmb) * H4(texture2D(tDiff, vT0)) * H4(k) + vFog;\n"
    "}\n";

static const char *room_cut_fs =
    VER "uniform sampler2D tDiff;\nuniform sampler2D tLm;\n"
    "varying hv4 vCol;\nvarying vec2 vT0;\nvarying vec2 vT1;\nvarying hv4 vFog;\nvarying hv4 vAmb;\n"
    "void main() {\n"
    "  hv4 d = H4(texture2D(tDiff, vT0));\n"
    "  if (d.a * vCol.a < 0.5) discard;\n"
    "  gl_FragColor = vec4(((H4(texture2D(tLm, vT1)) * vCol + vAmb) * d + vFog).rgb, 1.0);\n"
    "}\n";

#define LIGHTS_VS                                                                                      \
    "  vec3 c = amb.rgb;\n"                                                                            \
    "  c += max(dot(n, ld[0].xyz), 0.0) * lc[0].rgb;\n"                                                \
    "  c += max(dot(n, ld[1].xyz), 0.0) * lc[1].rgb;\n"                                                \
    "  c += max(dot(n, ld[2].xyz), 0.0) * lc[2].rgb;\n"                                                \
    "  c += max(dot(n, ld[3].xyz), 0.0) * lc[3].rgb;\n"

static const char *model_vs =
    VER "attribute vec3 aPos;\nattribute vec3 aNrm;\nattribute vec2 aUv0;\n" COMMON_VS
    "uniform vec4 ld[4];\nuniform vec4 lc[4];\nuniform vec4 amb;\nuniform vec4 color;\n"
    "varying hv4 vCol;\nvarying vec2 vT0;\nvarying hv4 vFog;\n"
    "void main() {\n"
    "  gl_Position = c0 * aPos.x + c1 * aPos.y + c2 * aPos.z + c3;\n"
    "  float d = dot(fogp.xyz, aPos) + fogp.w;\n"
    "  float f = clamp(fogk.x - d * fogk.y, 0.0, 1.0);\n"
    "  vec3 n = aNrm;\n" LIGHTS_VS
    "  vCol = vec4(min(c, vec3(1.0)) * color.rgb * f, color.a);\n"
    "  vFog = vec4(fogc.rgb * (1.0 - f), 0.0);\n"
    "  vT0 = aUv0;\n"
    "}\n";
/* (the colour first and its alpha tested: the same product as t.a * vCol.a, 10 instructions in half precision where
 * testing the texel first took 12, and 11 in full) */
static const char *model_fs =
    VER "uniform sampler2D tDiff;\nvarying hv4 vCol;\nvarying vec2 vT0;\nvarying hv4 vFog;\n"
    "void main() {\n"
    "  hv4 c = H4(texture2D(tDiff, vT0)) * vCol;\n"
    "  if (c.a < 0.02) discard;\n"
    "  gl_FragColor = c + vFog;\n"
    "}\n";

static const char *model_opq_fs =
    VER "uniform sampler2D tDiff;\nvarying hv4 vCol;\nvarying vec2 vT0;\nvarying hv4 vFog;\n"
    "void main() { gl_FragColor = H4(texture2D(tDiff, vT0)) * vCol + vFog; }\n";

static const char *skin_vs =
    VER "attribute vec3 aPos;\nattribute vec3 aNrm;\nattribute vec2 aUv0;\nattribute vec4 aBone;\nattribute vec4 aW;\n"
    COMMON_VS "uniform vec4 bones[200];\n"
    "uniform vec4 ld[4];\nuniform vec4 lc[4];\nuniform vec4 amb;\nuniform vec4 color;\n"
    "varying hv4 vCol;\nvarying vec2 vT0;\nvarying hv4 vFog;\n"
    "void main() {\n"
    "  vec4 p1 = vec4(aPos, 1.0);\n"
    "  int b0 = int(aBone.x) * 4; int b1 = int(aBone.y) * 4; int b2 = int(aBone.z) * 4; int b3 = int(aBone.w) * 4;\n"
    "  vec3 p = aW.x * vec3(dot(bones[b0], p1), dot(bones[b0 + 1], p1), dot(bones[b0 + 2], p1))\n"
    "         + aW.y * vec3(dot(bones[b1], p1), dot(bones[b1 + 1], p1), dot(bones[b1 + 2], p1))\n"
    "         + aW.z * vec3(dot(bones[b2], p1), dot(bones[b2 + 1], p1), dot(bones[b2 + 2], p1))\n"
    "         + aW.w * vec3(dot(bones[b3], p1), dot(bones[b3 + 1], p1), dot(bones[b3 + 2], p1));\n"
    "  vec3 n = aW.x * vec3(dot(bones[b0].xyz, aNrm), dot(bones[b0 + 1].xyz, aNrm), dot(bones[b0 + 2].xyz, aNrm))\n"
    "         + aW.y * vec3(dot(bones[b1].xyz, aNrm), dot(bones[b1 + 1].xyz, aNrm), dot(bones[b1 + 2].xyz, aNrm));\n"
    "  n = normalize(n);\n"
    "  gl_Position = c0 * p.x + c1 * p.y + c2 * p.z + c3;\n"
    "  float d = dot(fogp.xyz, p) + fogp.w;\n"
    "  float f = clamp(fogk.x - d * fogk.y, 0.0, 1.0);\n" LIGHTS_VS
    "  vCol = vec4(min(c, vec3(1.0)) * color.rgb * f, color.a);\n"
    "  vFog = vec4(fogc.rgb * (1.0 - f), 0.0);\n"
    "  vT0 = aUv0;\n"
    "}\n";

static const char *sprite_vs =
    VER "attribute vec3 aPos;\nattribute vec4 aCol;\nattribute vec2 aUv0;\n" COMMON_VS
    "varying hv4 vCol;\nvarying vec2 vT0;\n"
    "void main() {\n"
    "  gl_Position = c0 * aPos.x + c1 * aPos.y + c2 * aPos.z + c3;\n"
    "  float d = dot(fogp.xyz, aPos) + fogp.w;\n"
    "  float f = clamp(fogk.x - d * fogk.y, 0.0, 1.0);\n"
    "  vCol = vec4(aCol.rgb * f, aCol.a);\n"
    "  vT0 = aUv0;\n"
    "}\n";
static const char *sprite_fs =
    VER "uniform sampler2D tDiff;\nvarying hv4 vCol;\nvarying vec2 vT0;\n"
    "void main() { gl_FragColor = H4(texture2D(tDiff, vT0)) * vCol; }\n";

/* the final copy with the vignette and the darkness multiplied in (gfx_composite) */
static const char *composite_vs =
    VER "attribute vec3 aPos;\nattribute vec2 aUv0;\nattribute vec2 aUv1;\n"
    "uniform vec4 c0;\nuniform vec4 c1;\nuniform vec4 c2;\nuniform vec4 c3;\nuniform vec4 color;\n"
    "varying vec2 vT0;\nvarying vec2 vT1;\nvarying hv4 vCol;\n"
    "void main() {\n"
    "  gl_Position = c0 * aPos.x + c1 * aPos.y + c2 * aPos.z + c3;\n"
    "  vT0 = aUv0; vT1 = aUv1; vCol = color;\n"
    "}\n";
static const char *composite_fs =
    VER "uniform sampler2D tDiff;\nuniform sampler2D tLm;\nvarying vec2 vT0;\nvarying vec2 vT1;\nvarying hv4 vCol;\n"
    "void main() { gl_FragColor = H4(texture2D(tDiff, vT0)) * H4(texture2D(tLm, vT1)) * vCol; }\n";

static GLuint compile(GLenum type, const char *src, const char *name)
{
    GLuint s = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetShaderInfoLog(s, sizeof(log) - 1, &n, log);
        log[n > 0 ? n : 0] = 0;
        plat_log("shader %s (%s) failed: %s", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log);
        return 0;
    }
    return s;
}

/* The shader bank (Vita): every program compiled once ahead of time (in Vita3K, with the console's own compiler
 * libshacccg) and shipped in the VPK as app0:shaders/<name>.bin, so a start compiles nothing and does not need
 * libshacccg.suprx. A file is "SCPB", version, the FNV-1a hash of the GLSL it came from, the length, then what
 * glGetProgramBinary gave; a missing or stale file (the GLSL changed since the bake) falls back to compiling.
 * Baking: with ux0:data/scpcb/bake_shaders present, every program is compiled from its GLSL and written to
 * ux0:data/scpcb/shaders/ (tools/bake_shaders.sh does this in the emulator). */
#ifdef __vita__
#define BANK_MAGIC 0x42504353u /* "SCPB" */
#define BANK_VERSION 1u
static int g_bake = -1;

static unsigned src_hash(const char *vs, const char *fs)
{
    unsigned h = 2166136261u;
    const char *s;
    for (s = vs; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    h = (h ^ 0xFFu) * 16777619u;
    for (s = fs; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

static int bank_load(Program *p, const char *name, unsigned hash)
{
    char path[128];
    unsigned hdr[4];
    void *buf;
    FILE *f;
    snprintf(path, sizeof(path), "app0:shaders/%s.bin", name);
    if (!(f = fopen(path, "rb"))) return -1;
    if (fread(hdr, sizeof(hdr), 1, f) != 1 || hdr[0] != BANK_MAGIC || hdr[1] != BANK_VERSION || hdr[3] == 0 || hdr[3] > (1u << 20)) {
        fclose(f);
        plat_log("shader bank: %s unreadable", path);
        return -1;
    }
    if (hdr[2] != hash) {
        fclose(f);
        plat_log("shader bank: %s is stale (the GLSL changed since the bake), compiling it", path);
        return -1;
    }
    buf = malloc(hdr[3]);
    if (!buf || fread(buf, 1, hdr[3], f) != hdr[3]) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    p->id = glCreateProgram();
    glProgramBinary(p->id, 0, buf, (GLsizei)hdr[3]);
    free(buf);
    return 0;
}

static void bank_save(const Program *p, const char *name, unsigned hash)
{
    char path[128];
    unsigned hdr[4];
    GLint len = 0;
    GLsizei got = 0;
    void *buf;
    FILE *f;
    glGetProgramiv(p->id, GL_PROGRAM_BINARY_LENGTH, &len);
    if (len <= 0 || !(buf = calloc(1, (size_t)len))) return;
    glGetProgramBinary(p->id, len, &got, NULL, buf);
    sceIoMkdir("ux0:data/scpcb/shaders", 0777);
    snprintf(path, sizeof(path), "ux0:data/scpcb/shaders/%s.bin", name);
    hdr[0] = BANK_MAGIC;
    hdr[1] = BANK_VERSION;
    hdr[2] = hash;
    hdr[3] = (unsigned)got;
    if ((f = fopen(path, "wb"))) {
        fwrite(hdr, sizeof(hdr), 1, f);
        fwrite(buf, 1, (size_t)got, f);
        fclose(f);
        plat_log("shader bank: baked %s (%d bytes)", path, (int)got);
    }
    free(buf);
}
#endif

static int make_prog(Program *p, const char *vs, const char *fs, const char *name)
{
    GLuint v, f;
    GLint ok = 0;
    char u[16];
    int i;
#ifdef __vita__
    unsigned hash = src_hash(vs, fs);
    int from_bank = 0;
    if (g_bake < 0) {
        FILE *t = fopen("ux0:data/scpcb/bake_shaders", "rb");
        g_bake = t != NULL;
        if (t) fclose(t);
    }
#endif
    memset(p, 0, sizeof(*p));
#ifdef __vita__
    if (!g_bake && bank_load(p, name, hash) == 0) from_bank = 1;
    else {
#endif
    v = compile(GL_VERTEX_SHADER, vs, name);
    f = compile(GL_FRAGMENT_SHADER, fs, name);
    if (!v || !f) return -1;
    p->id = glCreateProgram();
    glAttachShader(p->id, v);
    glAttachShader(p->id, f);
    glLinkProgram(p->id);
#ifdef __vita__
    }
#endif
    glGetProgramiv(p->id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        GLsizei n = 0;
        glGetProgramInfoLog(p->id, sizeof(log) - 1, &n, log);
        log[n > 0 ? n : 0] = 0;
        plat_log("program %s link failed: %s", name, log);
        return -1;
    }
#ifdef __vita__
    if (g_bake) bank_save(p, name, hash);
#endif
    p->a_pos = glGetAttribLocation(p->id, "aPos");
    p->a_col = glGetAttribLocation(p->id, "aCol");
    p->a_uv0 = glGetAttribLocation(p->id, "aUv0");
    p->a_uv1 = glGetAttribLocation(p->id, "aUv1");
    p->a_nrm = glGetAttribLocation(p->id, "aNrm");
    p->a_bone = glGetAttribLocation(p->id, "aBone");
    p->a_w = glGetAttribLocation(p->id, "aW");
    p->a_light = glGetAttribLocation(p->id, "aLight");
    for (i = 0; i < 4; i++) {
        snprintf(u, sizeof(u), "c%d", i);
        p->u_c[i] = glGetUniformLocation(p->id, u);
    }
    p->u_fogp = glGetUniformLocation(p->id, "fogp");
    p->u_fogk = glGetUniformLocation(p->id, "fogk");
    p->u_fogc = glGetUniformLocation(p->id, "fogc");
    p->u_scale = glGetUniformLocation(p->id, "scale");
    p->u_amb = glGetUniformLocation(p->id, "amb");
    p->u_tex0 = glGetUniformLocation(p->id, "tDiff");
    p->u_tex1 = glGetUniformLocation(p->id, "tLm");
    p->u_ld = glGetUniformLocation(p->id, "ld");
    p->u_lc = glGetUniformLocation(p->id, "lc");
    p->u_bones = glGetUniformLocation(p->id, "bones");
    p->u_color = glGetUniformLocation(p->id, "color");
    glUseProgram(p->id);
    if (p->u_tex0 >= 0) glUniform1i(p->u_tex0, 0);
    if (p->u_tex1 >= 0) glUniform1i(p->u_tex1, 1);
    {
        GLint tb = glGetUniformLocation(p->id, "tBump");
        if (tb >= 0) glUniform1i(tb, 2);
    }
#ifdef __vita__
    plat_log("program %s ready%s", name, from_bank ? " (prebuilt)" : " (compiled)");
#else
    plat_log("program %s ready", name);
#endif
    return 0;
}

int gfx_has_s3tc(void)
{
    if (g_s3tc < 0) {
#ifdef __vita__
        g_s3tc = 1;
#else
        const char *e = (const char *)glGetString(GL_EXTENSIONS);
        g_s3tc = e && strstr(e, "GL_EXT_texture_compression_s3tc") ? 1 : 0;
        if (getenv("SCP_SOFT_DXT")) g_s3tc = 0;
#endif
    }
    return g_s3tc;
}

static const char g_pre_half[] = PRELUDE_HALF, g_pre_full[] = PRELUDE_FULL;

/* a program from a prelude + text (named <name>, or <name>.f32 for the full-precision set on the Vita); text_pre
 * NULL: the set's own prelude, else this one whatever the set (room_cutout: full precision in both) */
static int make_prog_p2(Program *p, const char *prelude, const char *text_pre, const char *vs, const char *fs, const char *name)
{
    static char vb[8192], fb[8192];
    char nm[32];
    snprintf(vb, sizeof(vb), "%s%s", text_pre ? text_pre : prelude, vs);
    snprintf(fb, sizeof(fb), "%s%s", text_pre ? text_pre : prelude, fs);
#ifdef __vita__
    snprintf(nm, sizeof(nm), "%s%s", name, prelude == g_pre_full ? ".f32" : "");
#else
    snprintf(nm, sizeof(nm), "%s", name);
#endif
    return make_prog(p, vb, fb, nm);
}
static int make_prog_p(Program *p, const char *prelude, const char *vs, const char *fs, const char *name)
{
    return make_prog_p2(p, prelude, NULL, vs, fs, name);
}

/* optional: without it rooms are drawn as before. It is not in the shipped shader bank, so on the Vita it needs
 * libshacccg.suprx until it has been baked */
static void make_bump(const char *pre)
{
#ifdef __vita__
    FILE *f = fopen(pre == g_pre_full ? "app0:shaders/room_bump.f32.bin" : "app0:shaders/room_bump.bin", "rb");
    if (!f) f = fopen("ur0:/data/libshacccg.suprx", "rb");
    if (!f) f = fopen("ur0:/data/external/libshacccg.suprx", "rb");
    if (!f) { plat_log("bump maps off: no prebuilt shader and no libshacccg.suprx"); g_prog[PROG_ROOM_BUMP].id = 0; return; }
    fclose(f);
#endif
    if (make_prog_p(&g_prog[PROG_ROOM_BUMP], pre, bump_vs, bump_fs, "room_bump")) g_prog[PROG_ROOM_BUMP].id = 0;
}

static const char *npc_bump_fs =
    VER "uniform sampler2D tDiff;\nuniform sampler2D tLm;\nvarying hv4 vCol;\nvarying vec2 vT0;\nvarying hv4 vFog;\n"
    "void main() {\n"
    "  vec4 n = texture2D(tLm, vT0);\n"
    "  float k = 1.0 + (n.r - 0.5) * 0.8 + (n.g - 0.5) * 0.8;\n"
    "  gl_FragColor = H4(texture2D(tDiff, vT0)) * vec4(vCol.rgb * k, vCol.a) + vFog;\n"
    "}\n";

static void make_npc_bump(const char *pre)
{
#ifdef __vita__
    FILE *f = fopen("ur0:/data/libshacccg.suprx", "rb");
    if (!f) f = fopen("ur0:/data/external/libshacccg.suprx", "rb");
    if (!f) { plat_log("npc bump maps off: no libshacccg.suprx"); return; }
    fclose(f);
#endif
    if (make_prog_p(&g_prog[PROG_SKIN_BUMP], pre, skin_vs, npc_bump_fs, "skin_bump")) g_prog[PROG_SKIN_BUMP].id = 0;
    if (make_prog_p(&g_prog[PROG_MODEL_BUMP], pre, model_vs, npc_bump_fs, "model_bump")) g_prog[PROG_MODEL_BUMP].id = 0;
}

static int make_progs(const char *pre)
{
    int bad = 0;
    bad |= make_prog_p(&g_prog[PROG_ROOM], pre, room_vs, room_fs, "room");
    bad |= make_prog_p(&g_prog[PROG_SPRITE], pre, sprite_vs, sprite_fs, "sprite");
    if (bad) return -1;
    make_bump(pre);
    make_npc_bump(pre);
    /* the others degrade: cut-out leaves drawn blended, models / NPCs skipped */
    /* (the cut-out test costs more in half precision: 17 instructions against 14, Vita3K + the Vita's compiler) */
    if (make_prog_p2(&g_prog[PROG_ROOM_CUT], pre, g_pre_full, room_vs, room_cut_fs, "room_cutout")) g_prog[PROG_ROOM_CUT] = g_prog[PROG_ROOM];
    if (make_prog_p(&g_prog[PROG_MODEL], pre, model_vs, model_fs, "model")) g_prog[PROG_MODEL].id = 0;
    if (make_prog_p(&g_prog[PROG_SKIN], pre, skin_vs, model_fs, "skin")) g_prog[PROG_SKIN].id = 0;
    if (make_prog_p(&g_prog[PROG_MODEL_OPQ], pre, model_vs, model_opq_fs, "model_opaque")) g_prog[PROG_MODEL_OPQ] = g_prog[PROG_MODEL];
    if (make_prog_p(&g_prog[PROG_SKIN_OPQ], pre, skin_vs, model_opq_fs, "skin_opaque")) g_prog[PROG_SKIN_OPQ] = g_prog[PROG_SKIN];
    if (make_prog_p(&g_prog[PROG_COMPOSITE], pre, composite_vs, composite_fs, "composite")) g_prog[PROG_COMPOSITE].id = 0;
    return 0;
}

int gfx_init(int w, int h)
{
    const char *pre = plat_fp32() ? g_pre_full : g_pre_half;
    g_screen_w = w;
    g_screen_h = h;
#ifdef __vita__
    if (g_bake < 0) {
        FILE *t = fopen("ux0:data/scpcb/bake_shaders", "rb");
        g_bake = t != NULL;
        if (t) fclose(t);
    }
    if (g_bake && make_progs(pre == g_pre_full ? g_pre_half : g_pre_full))   /* (baking: the other set too) */
        plat_fatal("could not build the shaders (see log.txt)");
#endif
    if (make_progs(pre)) plat_fatal("could not build the shaders (see log.txt)");
#ifdef __vita__
    plat_log("gfx: shaders in %s precision", pre == g_pre_half ? "half (colour)" : "full");
#endif
#ifdef __vita__
    /* every program is made: unload Sony's compiler if a stale bank file made vitaGL start it (its code and heap) */
    glReleaseShaderCompiler();
#endif
    gfx_has_s3tc();
    plat_log("gfx: s3tc %s", g_s3tc ? "yes" : "no (decoding on the CPU)");
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    g_cam.bright = 2.0f;
    g_cam.fog_near = 0.5f;
    g_cam.fog_far = 6.0f;
    return 0;
}

static void plane_norm(float *p)
{
    float l = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    if (l > 0) { p[0] /= l; p[1] /= l; p[2] /= l; p[3] /= l; }
}

void gfx_camera(vec3 eye, float pitch, float yaw, float roll, float fov, float znear, float zfar)
{
    const float *m;
    int i;
    g_cam.eye = eye;
    g_cam.fwd = m4_dir(m4_entity(v3(0, 0, 0), pitch, yaw, roll, 1, 1, 1), v3(0, 0, 1));
    g_cam.view = m4_view(eye, pitch, yaw, roll);
    g_cam.proj = m4_perspective(fov, (float)g_screen_w / (float)g_screen_h, znear, zfar);
    g_cam.viewproj = m4_mul(g_cam.proj, g_cam.view);
    m = g_cam.viewproj.m;
    for (i = 0; i < 4; i++) {
        float r0 = m[i * 4 + 0], r1 = m[i * 4 + 1], r2 = m[i * 4 + 2], r3 = m[i * 4 + 3];
        (void)r0;
        (void)r1;
        (void)r2;
        (void)r3;
    }
    /* rows of the matrix: row k = (m[k], m[4+k], m[8+k], m[12+k]) */
    for (i = 0; i < 4; i++) {
        float row3 = m[4 * i + 3], row0 = m[4 * i + 0], row1 = m[4 * i + 1], row2 = m[4 * i + 2];
        g_cam.frustum[0][i] = row3 + row0;
        g_cam.frustum[1][i] = row3 - row0;
        g_cam.frustum[2][i] = row3 + row1;
        g_cam.frustum[3][i] = row3 - row1;
        g_cam.frustum[4][i] = row3 + row2;
        g_cam.frustum[5][i] = row3 - row2;
    }
    for (i = 0; i < 6; i++) plane_norm(g_cam.frustum[i]);
}

int gfx_sphere_visible(vec3 c, float r)
{
    int i;
    for (i = 0; i < 6; i++) {
        const float *p = g_cam.frustum[i];
        if (p[0] * c.x + p[1] * c.y + p[2] * c.z + p[3] < -r) return 0;
    }
    return 1;
}

int gfx_box_visible(const float *bmin, const float *bmax)
{
    int i;
    for (i = 0; i < 6; i++) {
        const float *p = g_cam.frustum[i];
        float x = p[0] >= 0 ? bmax[0] : bmin[0], y = p[1] >= 0 ? bmax[1] : bmin[1], z = p[2] >= 0 ? bmax[2] : bmin[2];
        if (p[0] * x + p[1] * y + p[2] * z + p[3] < 0) return 0;
    }
    return 1;
}

void gfx_use(int prog, const mat4 *model)
{
    const Program *p = &g_prog[prog];
    mat4 mvp = model ? m4_mul(g_cam.viewproj, *model) : g_cam.viewproj;
    mat4 mv = model ? m4_mul(g_cam.view, *model) : g_cam.view;
    float fs = g_cam.fog_far - g_cam.fog_near;
    int i;
    glUseProgram(p->id);
    for (i = 0; i < 4; i++) glUniform4fv(p->u_c[i], 1, &mvp.m[i * 4]);
    /* camera-space depth of a model-space point: row 2 of the model-view matrix */
    glUniform4f(p->u_fogp, mv.m[2], mv.m[6], mv.m[10], mv.m[14]);
    if (fs < 0.01f) fs = 0.01f;
    glUniform2f(p->u_fogk, g_cam.fog_far / fs, 1.0f / fs);
    if (p->u_fogc >= 0) glUniform4f(p->u_fogc, g_cam.fog_color[0], g_cam.fog_color[1], g_cam.fog_color[2], 0.0f);
    if (p->u_scale >= 0) glUniform1f(p->u_scale, g_cam.bright);
    if (p->u_amb >= 0 && (prog == PROG_ROOM || prog == PROG_ROOM_CUT || prog == PROG_ROOM_BUMP)) glUniform1f(p->u_amb, g_cam.ambient);
}

void gfx_set_lights(int prog, const float *dirs4, const float *cols4, int n, const float amb[3])
{
    const Program *p = &g_prog[prog];
    float d[16], c[16];
    memset(d, 0, sizeof(d));
    memset(c, 0, sizeof(c));
    if (n > 4) n = 4;
    if (n > 0) {
        memcpy(d, dirs4, sizeof(float) * 4 * (size_t)n);
        memcpy(c, cols4, sizeof(float) * 4 * (size_t)n);
    }
    glUniform4fv(p->u_ld, 4, d);
    glUniform4fv(p->u_lc, 4, c);
    glUniform4f(p->u_amb, amb[0], amb[1], amb[2], 1.0f);
}

/* ---------------------------------------------------------------- textures */

static void apply_params(int flags, int mips)
{
    GLint wrap = (flags & TEXF_CLAMP) ? GL_CLAMP_TO_EDGE : GL_REPEAT;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    if (flags & TEXF_NEAREST) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
#ifndef __vita__
    if (mips > 0) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, mips - 1);
#endif
}

static unsigned short rd16(const unsigned char *p) { return (unsigned short)(p[0] | (p[1] << 8)); }

static void rgb565(unsigned c, unsigned char *o)
{
    o[0] = (unsigned char)(((c >> 11) & 31) * 255 / 31);
    o[1] = (unsigned char)(((c >> 5) & 63) * 255 / 63);
    o[2] = (unsigned char)((c & 31) * 255 / 31);
    o[3] = 255;
}

/* CPU fallback for drivers without S3TC */
static void dxt_decode(const unsigned char *src, int w, int h, int dxt5, unsigned char *out)
{
    int bx, by, i, j;
    for (by = 0; by < (h + 3) / 4; by++)
        for (bx = 0; bx < (w + 3) / 4; bx++) {
            unsigned char pal[4][4], alpha[16];
            const unsigned char *b = src;
            unsigned c0, c1, bits;
            if (dxt5) {
                unsigned a0 = b[0], a1 = b[1], av[8];
                uint64_t ab = 0;
                for (i = 0; i < 6; i++) ab |= (uint64_t)b[2 + i] << (8 * i);
                av[0] = a0;
                av[1] = a1;
                for (i = 2; i < 8; i++)
                    av[i] = a0 > a1 ? ((8 - i) * a0 + (i - 1) * a1) / 7 : (i < 6 ? ((6 - i) * a0 + (i - 1) * a1) / 5 : (i == 6 ? 0 : 255));
                for (i = 0; i < 16; i++) alpha[i] = (unsigned char)av[(ab >> (3 * i)) & 7];
                b += 8;
            } else
                memset(alpha, 255, sizeof(alpha));
            c0 = rd16(b);
            c1 = rd16(b + 2);
            bits = (unsigned)b[4] | ((unsigned)b[5] << 8) | ((unsigned)b[6] << 16) | ((unsigned)b[7] << 24);
            rgb565(c0, pal[0]);
            rgb565(c1, pal[1]);
            for (i = 0; i < 3; i++) {
                if (c0 > c1 || dxt5) {
                    pal[2][i] = (unsigned char)((2 * pal[0][i] + pal[1][i]) / 3);
                    pal[3][i] = (unsigned char)((pal[0][i] + 2 * pal[1][i]) / 3);
                } else {
                    pal[2][i] = (unsigned char)((pal[0][i] + pal[1][i]) / 2);
                    pal[3][i] = 0;
                }
            }
            pal[2][3] = 255;
            pal[3][3] = (c0 > c1 || dxt5) ? 255 : 0;
            for (j = 0; j < 4; j++)
                for (i = 0; i < 4; i++) {
                    int x = bx * 4 + i, y = by * 4 + j, k = j * 4 + i;
                    unsigned char *o;
                    if (x >= w || y >= h) continue;
                    o = out + ((size_t)y * (size_t)w + (size_t)x) * 4;
                    memcpy(o, pal[(bits >> (2 * k)) & 3], 4);
                    if (dxt5) o[3] = alpha[k];
                }
            src += dxt5 ? 16 : 8;
        }
}

/* does the top level really have see-through texels? (DXT1: a 3-colour block using index 3; DXT5: an alpha
 * below 250.) Most textures are DXT1 without any, and those can be drawn without a discarding shader. */
static int dxt_has_alpha(const unsigned char *p, int w, int h, int dxt5, size_t avail)
{
    size_t nb = (size_t)((w + 3) / 4) * (size_t)((h + 3) / 4), b;
    if (nb * (dxt5 ? 16u : 8u) > avail) return 1;
    for (b = 0; b < nb; b++, p += dxt5 ? 16 : 8) {
        if (dxt5) {
            int a0 = p[0], a1 = p[1], k;
            uint64_t bits = 0;
            if (a0 >= 250 && a1 >= 250 && a0 > a1) {
                /* 8-value mode between two opaque ends: all opaque */
                continue;
            }
            for (k = 0; k < 6; k++) bits |= (uint64_t)p[2 + k] << (8 * k);
            for (k = 0; k < 16; k++) {
                int idx = (int)((bits >> (3 * k)) & 7), a;
                if (a0 > a1) a = idx == 0 ? a0 : idx == 1 ? a1 : ((8 - idx) * a0 + (idx - 1) * a1) / 7;
                else a = idx == 0 ? a0 : idx == 1 ? a1 : idx == 6 ? 0 : idx == 7 ? 255 : ((6 - idx) * a0 + (idx - 1) * a1) / 5;
                if (a < 250) return 1;
            }
        } else {
            unsigned c0 = (unsigned)p[0] | ((unsigned)p[1] << 8), c1 = (unsigned)p[2] | ((unsigned)p[3] << 8), k;
            uint32_t bits = (uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
            if (c0 > c1) continue;
            for (k = 0; k < 16; k++)
                if (((bits >> (2 * k)) & 3) == 3) return 1;
        }
    }
    return 0;
}

int tex_load_stx_mem(Tex *t, const unsigned char *buf, size_t len)
{
    int w, h, fmt, mips, i, dxt5;
    const unsigned char *p;
    memset(t, 0, sizeof(*t));
    if (len < 16 || memcmp(buf, "STEX", 4)) return -1;
    w = rd16(buf + 8);
    h = rd16(buf + 10);
    fmt = buf[12];
    mips = buf[13];
    if (mips < 1) mips = 1;
    dxt5 = fmt == 5;
    t->w = w;
    t->h = h;
    t->has_alpha = (dxt5 || fmt == 1) && dxt_has_alpha(buf + 16, w, h, dxt5, len - 16);
    glGenTextures(1, &t->id);
    glBindTexture(GL_TEXTURE_2D, t->id);
    {
        /* the levels' places first; then uploaded 0, the last, then the ones between: vitaGL grows a compressed
         * texture's memory each time a level past its chain arrives (a reallocation, maybe a copy of the levels so
         * far), so in order 0, 1, 2 .. it grew once a level; this way once */
        const unsigned char *lp[16];
        size_t lsz[16];
        int k;
        p = buf + 16;
        if (mips > 16) mips = 16;
        for (i = 0; i < mips; i++) {
            int mw = w >> i, mh = h >> i;
            if (mw < 1) mw = 1;
            if (mh < 1) mh = 1;
            lsz[i] = (size_t)((mw + 3) / 4) * (size_t)((mh + 3) / 4) * (dxt5 ? 16 : 8);
            if ((size_t)(p - buf) + lsz[i] > len) { mips = i; break; }
            lp[i] = p;
            p += lsz[i];
        }
        for (k = 0; k < mips; k++) {
            int mw, mh;
            i = k == 0 ? 0 : (k == 1 ? mips - 1 : k - 1);
            mw = w >> i;
            mh = h >> i;
            if (mw < 1) mw = 1;
            if (mh < 1) mh = 1;
            if (gfx_has_s3tc()) {
                glCompressedTexImage2D(GL_TEXTURE_2D, i, dxt5 ? GL_COMPRESSED_RGBA_S3TC_DXT5_EXT : GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,
                                       mw, mh, 0, (GLsizei)lsz[i], lp[i]);
                t->bytes += lsz[i];
            } else {
                unsigned char *px = (unsigned char *)malloc((size_t)mw * (size_t)mh * 4);
                dxt_decode(lp[i], mw, mh, dxt5, px);
                glTexImage2D(GL_TEXTURE_2D, i, GL_RGBA, mw, mh, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
                free(px);
                t->bytes += (size_t)mw * (size_t)mh * 4;
            }
        }
    }
    apply_params(0, mips);
    g_tex_bytes += t->bytes;
    return 0;
}

int tex_load_stx(Tex *t, const char *path)
{
    size_t len;
    unsigned char *buf = (unsigned char *)file_read_all(path, &len);
    int r;
    if (!buf) { memset(t, 0, sizeof(*t)); return -1; }
    r = tex_load_stx_mem(t, buf, len);
    free(buf);
    return r;
}

static int upload(Tex *t, const unsigned char *px, int w, int h, int comps, int flags)
{
    GLenum f = comps == 4 ? GL_RGBA : GL_RGB;
    memset(t, 0, sizeof(*t));
    /* a mipmapped texture that is not a power of two does not show on the Vita (the documents) */
    if ((w & (w - 1)) || (h & (h - 1))) flags |= TEXF_NOMIP;
    t->w = w;
    t->h = h;
    t->has_alpha = 0;
    if (comps == 4) {
        size_t k, n = (size_t)w * (size_t)h;
        for (k = 0; k < n; k++)
            if (px[k * 4 + 3] < 250) { t->has_alpha = 1; break; }
    }
    glGenTextures(1, &t->id);
    glBindTexture(GL_TEXTURE_2D, t->id);
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)f, w, h, 0, f, GL_UNSIGNED_BYTE, px);
    t->bytes = (size_t)w * (size_t)h * (size_t)comps;
    if (!(flags & TEXF_NOMIP)) {
        glGenerateMipmap(GL_TEXTURE_2D);
        t->bytes += t->bytes / 3;
        apply_params(flags, 8);
    } else
        apply_params(flags, 1);
    g_tex_bytes += t->bytes;
    return 0;
}

int tex_from_rgba(Tex *t, const unsigned char *px, int w, int h, int flags) { return upload(t, px, w, h, 4, flags); }
int tex_from_rgb(Tex *t, const unsigned char *px, int w, int h, int flags) { return upload(t, px, w, h, 3, flags); }

int tex_load_image(Tex *t, const char *path, int flags)
{
    int w, h, n, r;
    unsigned char *px = stbi_load(path, &w, &h, &n, 0);
    memset(t, 0, sizeof(*t));
    if (!px) return -1;
    if (n == 4 && (flags & TEXF_WHITE)) {
        int i;
        for (i = 0; i < w * h; i++) px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = 255;
    }
    if (n == 4) r = upload(t, px, w, h, 4, flags);
    else if (n == 3) r = upload(t, px, w, h, 3, flags);
    else {
        unsigned char *q = stbi_load(path, &w, &h, &n, 4);
        r = q ? upload(t, q, w, h, 4, flags) : -1;
        stbi_image_free(q);
    }
    stbi_image_free(px);
    return r;
}

void tex_free(Tex *t)
{
    if (t->id) {
        glDeleteTextures(1, &t->id);
        g_tex_bytes -= t->bytes;
    }
    memset(t, 0, sizeof(*t));
}

typedef struct {
    char name[48];
    Tex t;
    int refs;
    int is_img;
} TexEntry;

/* the cache, in pages that never move: callers keep the Tex pointers (static image pointers, the rooms' texture
 * tables), so growing it with realloc past 256 entries would have left them all pointing at freed memory */
#define TEXC_PAGE 256
#define TEXC_PAGES 64
static TexEntry *g_texp[TEXC_PAGES];
static int g_ntexc;
#define TEXC(i) (&g_texp[(i) / TEXC_PAGE][(i) % TEXC_PAGE])

static TexEntry *find_entry(const char *name, int is_img)
{
    int i;
    for (i = 0; i < g_ntexc; i++) {
        TexEntry *e = TEXC(i);
        if (e->is_img == is_img && !strcmp(e->name, name)) return e;
    }
    return NULL;
}

static TexEntry *new_entry(const char *name, int is_img)
{
    TexEntry *e;
    int i;
    for (i = 0; i < g_ntexc; i++)
        if (!TEXC(i)->name[0]) break;
    if (i == g_ntexc) {
        if (g_ntexc % TEXC_PAGE == 0) {
            if (g_ntexc / TEXC_PAGE >= TEXC_PAGES) plat_fatal("texture cache full");
            g_texp[g_ntexc / TEXC_PAGE] = (TexEntry *)calloc(TEXC_PAGE, sizeof(TexEntry));
            if (!g_texp[g_ntexc / TEXC_PAGE]) plat_fatal("texture cache: out of memory");
        }
        g_ntexc++;
    }
    e = TEXC(i);
    memset(e, 0, sizeof(*e));
    str_copy(e->name, name, sizeof(e->name));
    e->is_img = is_img;
    return e;
}

const Tex *tex_white(void)
{
    static Tex white;
    if (!white.id) {
        static const unsigned char px[16] = { 255, 255, 255, 255, 255, 255, 255, 255,
                                               255, 255, 255, 255, 255, 255, 255, 255 };
        tex_from_rgba(&white, px, 2, 2, TEXF_NOMIP);
    }
    return &white;
}

int tex_cached(const char *name) { return find_entry(name, 0) != NULL; }

int tex_cache_entries(void)
{
    int i, n = 0;
    for (i = 0; i < g_ntexc; i++)
        if (TEXC(i)->name[0]) n++;
    return n;
}

const Tex *tex_get(const char *name) { return tex_get_mem(name, NULL, 0); }

/* a texture already in the cache, without taking a reference (NULL when it is not there) */
const Tex *tex_get_cached(const char *name)
{
    TexEntry *e = find_entry(name, 0);
    return e ? &e->t : NULL;
}

const Tex *tex_get_mem(const char *name, const unsigned char *buf, size_t len)
{
    TexEntry *e = find_entry(name, 0);
    char rel[96], path[600];
    int bad;
    if (e) { e->refs++; return &e->t; }
    if (!strcmp(name, "_white")) return tex_white();     /* (the model converter's name for an untextured surface) */
    double t0 = plat_time();
    e = new_entry(name, 0);
    snprintf(rel, sizeof(rel), "tex/%s.stx", name);
    bad = buf ? tex_load_stx_mem(&e->t, buf, len) : tex_load_stx(&e->t, data_path(path, sizeof(path), rel));
    slow_op("texture", name, t0);
    if (bad) {
        plat_log("texture %s missing", name);
        e->t = *tex_white();
        e->t.bytes = 0;
        e->t.id = tex_white()->id;
        e->refs = 1 << 20;     /* never freed */
        return &e->t;
    }
    e->refs = 1;
    return &e->t;
}

void tex_release(const char *name)
{
    TexEntry *e = find_entry(name, 0);
    if (!e || e->refs >= (1 << 20)) return;
    if (--e->refs <= 0) {
        tex_free(&e->t);
        e->name[0] = 0;
    }
}

int G_slow_flags;      /* (tests: the image lines say their flags) */
const Tex *img_get(const char *path, int flags)
{
    TexEntry *e = find_entry(path, 1);
    char full[600];
    double t0 = plat_time();
    if (e) return &e->t;
    e = new_entry(path, 1);
    if (tex_load_image(&e->t, data_path(full, sizeof(full), path), flags)) {
        plat_log("image %s missing", path);
        e->t = *tex_white();
        e->t.bytes = 0;
    }
    e->refs = 1 << 20;
    if (G_slow_flags) {
        char nm[160];
        snprintf(nm, sizeof(nm), "%s flags %d", path, flags);
        slow_op("image", nm, t0);
    } else slow_op("image", path, t0);
    return &e->t;
}

/* ---------------------------------------------------------------- immediate quads */

typedef struct {
    float x, y, z, u, v;
    unsigned char c[4];
} QVert;

#define QMAX 2048
static QVert g_q[QMAX * 4];
static unsigned short g_qi[QMAX * 6];
static int g_nq;
static GLuint g_qtex;
static int g_qmode;              /* 0 alpha, 1 additive, 2 multiply, 3 opaque (no blending) */
static int g_q3d;

static void q_state(int mode)
{
    if (mode == 3) { glDisable(GL_BLEND); return; }
    glEnable(GL_BLEND);
    if (mode == 1) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    else if (mode == 2) glBlendFunc(GL_DST_COLOR, GL_ZERO);
    else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void ui_flush(void)
{
    const Program *p = &g_prog[PROG_SPRITE];
    if (!g_nq) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_qtex);
    q_state(g_qmode);
    glEnableVertexAttribArray((GLuint)p->a_pos);
    glEnableVertexAttribArray((GLuint)p->a_uv0);
    glEnableVertexAttribArray((GLuint)p->a_col);
    glVertexAttribPointer((GLuint)p->a_pos, 3, GL_FLOAT, GL_FALSE, sizeof(QVert), &g_q[0].x);
    glVertexAttribPointer((GLuint)p->a_uv0, 2, GL_FLOAT, GL_FALSE, sizeof(QVert), &g_q[0].u);
    glVertexAttribPointer((GLuint)p->a_col, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(QVert), g_q[0].c);
    glDrawElements(GL_TRIANGLES, g_nq * 6, GL_UNSIGNED_SHORT, g_qi);
    glDisableVertexAttribArray((GLuint)p->a_pos);
    glDisableVertexAttribArray((GLuint)p->a_uv0);
    glDisableVertexAttribArray((GLuint)p->a_col);
    g_nq = 0;
}

static void q_init(void)
{
    static int done;
    int i;
    if (done) return;
    done = 1;
    for (i = 0; i < QMAX; i++) {
        g_qi[i * 6 + 0] = (unsigned short)(i * 4);
        g_qi[i * 6 + 1] = (unsigned short)(i * 4 + 1);
        g_qi[i * 6 + 2] = (unsigned short)(i * 4 + 2);
        g_qi[i * 6 + 3] = (unsigned short)(i * 4);
        g_qi[i * 6 + 4] = (unsigned short)(i * 4 + 2);
        g_qi[i * 6 + 5] = (unsigned short)(i * 4 + 3);
    }
}

static QVert *q_add(GLuint tex)
{
    if (tex != g_qtex || g_nq >= QMAX) { ui_flush(); g_qtex = tex; }
    return &g_q[(g_nq++) * 4];
}

static void qv(QVert *v, float x, float y, float z, float u, float t, Col c)
{
    v->x = x;
    v->y = y;
    v->z = z;
    v->u = u;
    v->v = t;
    v->c[0] = c.r;
    v->c[1] = c.g;
    v->c[2] = c.b;
    v->c[3] = c.a;
}

static float g_us = 1.0f, g_uox, g_uoy;

void ui_transform(float s, float ox, float oy) { g_us = s; g_uox = ox; g_uoy = oy; }
void ui_to_local(float *x, float *y) { *x = (*x - g_uox) / g_us; *y = (*y - g_uoy) / g_us; }

void ui_begin(void)
{
    ui_transform(1.0f, 0, 0);
    const Program *p = &g_prog[PROG_SPRITE];
    mat4 o = m4_ortho(0, 960, 544, 0, -1, 1);
    int i;
    q_init();
    ui_flush();
    g_q3d = 0;
    g_qmode = 0;
    glViewport(0, 0, g_screen_w, g_screen_h);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glUseProgram(p->id);
    for (i = 0; i < 4; i++) glUniform4fv(p->u_c[i], 1, &o.m[i * 4]);
    glUniform4f(p->u_fogp, 0, 0, 0, 0);
    glUniform2f(p->u_fogk, 1.0f, 0.0f);
}

void ui_end(void)
{
    ui_flush();
    ui_transform(1.0f, 0, 0);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
}

void ui_blend_add(int on)
{
    int m = on ? 1 : 0;
    if (m != g_qmode) { ui_flush(); g_qmode = m; }
}

void ui_blend_mul(int on)
{
    int m = on ? 2 : 0;
    if (m != g_qmode) { ui_flush(); g_qmode = m; }
}

void ui_blend_off(int on)
{
    int m = on ? 3 : 0;
    if (m != g_qmode) { ui_flush(); g_qmode = m; }
}

void ui_image_uv(const Tex *t, float x, float y, float w, float h, float u0, float v0, float u1, float v1, Col c)
{
    QVert *q;
    /* fully transparent with alpha or additive blending: no effect, no fill (a full-screen fade at 0 costs a
     * whole screen of blending on the Vita, 2 ms or so) */
    if (c.a == 0 && g_qmode < 2) return;
    q = q_add(t ? t->id : tex_white()->id);
    x = g_uox + x * g_us;
    y = g_uoy + y * g_us;
    w *= g_us;
    h *= g_us;
    qv(&q[0], x, y, 0, u0, v0, c);
    qv(&q[1], x + w, y, 0, u1, v0, c);
    qv(&q[2], x + w, y + h, 0, u1, v1, c);
    qv(&q[3], x, y + h, 0, u0, v1, c);
}

int gfx_composite(const Tex *scene, float u0, float v0, float u1, float v1, const Tex *vignette, Col c)
{
    const Program *p = &g_prog[PROG_COMPOSITE];
    mat4 o;
    int i;
    float v[4 * 7];
    static const unsigned short idx[6] = { 0, 1, 2, 0, 2, 3 };
    if (!p->id || p->a_uv1 < 0 || !scene || !vignette) return -1;
    ui_flush();
    o = m4_ortho(0, 960, 544, 0, -1, 1);
    /* x y z u0 v0 u1 v1 per corner */
    for (i = 0; i < 4; i++) {
        float *q = &v[i * 7];
        int r = i == 1 || i == 2, b = i >= 2;
        q[0] = r ? 960.0f : 0.0f; q[1] = b ? 544.0f : 0.0f; q[2] = 0;
        q[3] = r ? u1 : u0; q[4] = b ? v1 : v0;
        q[5] = r ? 1.0f : 0.0f; q[6] = b ? 1.0f : 0.0f;
    }
    glViewport(0, 0, g_screen_w, g_screen_h);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glUseProgram(p->id);
    for (i = 0; i < 4; i++) glUniform4fv(p->u_c[i], 1, &o.m[i * 4]);
    glUniform4f(p->u_color, c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, vignette->id);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene->id);
    glEnableVertexAttribArray((GLuint)p->a_pos);
    glEnableVertexAttribArray((GLuint)p->a_uv0);
    glEnableVertexAttribArray((GLuint)p->a_uv1);
    glVertexAttribPointer((GLuint)p->a_pos, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), &v[0]);
    glVertexAttribPointer((GLuint)p->a_uv0, 2, GL_FLOAT, GL_FALSE, 7 * sizeof(float), &v[3]);
    glVertexAttribPointer((GLuint)p->a_uv1, 2, GL_FLOAT, GL_FALSE, 7 * sizeof(float), &v[5]);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, idx);
    glDisableVertexAttribArray((GLuint)p->a_pos);
    glDisableVertexAttribArray((GLuint)p->a_uv0);
    glDisableVertexAttribArray((GLuint)p->a_uv1);
    glDepthMask(GL_TRUE);
    return 0;
}

void ui_image(const Tex *t, float x, float y, float w, float h, Col c) { ui_image_uv(t, x, y, w, h, 0, 0, 1, 1, c); }
void ui_rect(float x, float y, float w, float h, Col c) { ui_image_uv(tex_white(), x, y, w, h, 0, 0, 1, 1, c); }

void ui_frame(float x, float y, float w, float h, float t, Col c)
{
    ui_rect(x, y, w, t, c);
    ui_rect(x, y + h - t, w, t, c);
    ui_rect(x, y + t, t, h - 2 * t, c);
    ui_rect(x + w - t, y + t, t, h - 2 * t, c);
}

void ui_image_rot(const Tex *t, float cx, float cy, float w, float h, float deg, Col c)
{
    QVert *q = q_add(t ? t->id : tex_white()->id);
    float cs = cosf(deg * DEG2RAD), sn = sinf(deg * DEG2RAD);
    cx = g_uox + cx * g_us;
    cy = g_uoy + cy * g_us;
    w *= g_us;
    h *= g_us;
    static const float k[4][2] = { { -0.5f, -0.5f }, { 0.5f, -0.5f }, { 0.5f, 0.5f }, { -0.5f, 0.5f } };
    static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    int i;
    for (i = 0; i < 4; i++) {
        float px = k[i][0] * w, py = k[i][1] * h;
        qv(&q[i], cx + px * cs - py * sn, cy + px * sn + py * cs, 0, uv[i][0], uv[i][1], c);
    }
}

/* ---------------------------------------------------------------- fonts */

typedef struct {
    Tex tex;
    stbtt_packedchar ch[96];
    float size, ascent;
    int aw, ah;
} Font;

static Font g_font[FONT_COUNT];

#define ICON_PX 40
static Tex g_icon[7];
static int g_icon_state[7];   /* 0 not tried, 1 loaded, -1 missing */

/* the 400x400 pictures shrunk (area average) so they stay smooth at text size */
static const Tex *button_icon(int i)
{
    static const char *const name[7] = { "XBtn", "CircleBtn", "SquareBtn", "TriangleBtn", "LBtn", "RBtn", "StartBtn" };
    static unsigned char small[ICON_PX * ICON_PX * 4];
    char rel[64], path[600];
    unsigned char *px;
    int w, h, n, x, y, k;
    if (g_icon_state[i]) return g_icon_state[i] > 0 ? &g_icon[i] : NULL;
    g_icon_state[i] = -1;
    snprintf(rel, sizeof(rel), "buttonsicon/%s.png", name[i]);
    px = stbi_load(data_path(path, sizeof(path), rel), &w, &h, &n, 4);
    if (!px || w < ICON_PX || h < ICON_PX) {
        plat_log("button icon %s missing or too small", rel);
        stbi_image_free(px);
        return NULL;
    }
    for (y = 0; y < ICON_PX; y++)
        for (x = 0; x < ICON_PX; x++) {
            unsigned sum[4] = { 0, 0, 0, 0 }, cnt = 0;
            int sx, sy;
            for (sy = y * h / ICON_PX; sy < (y + 1) * h / ICON_PX; sy++)
                for (sx = x * w / ICON_PX; sx < (x + 1) * w / ICON_PX; sx++, cnt++) {
                    const unsigned char *q = px + (sy * w + sx) * 4;
                    sum[0] += (unsigned)q[0] * q[3];
                    sum[1] += (unsigned)q[1] * q[3];
                    sum[2] += (unsigned)q[2] * q[3];
                    sum[3] += q[3];
                }
            for (k = 0; k < 3; k++) small[(y * ICON_PX + x) * 4 + k] = (unsigned char)(sum[3] ? sum[k] / sum[3] : 0);
            small[(y * ICON_PX + x) * 4 + 3] = (unsigned char)(sum[3] / (cnt ? cnt : 1));
        }
    stbi_image_free(px);
    tex_from_rgba(&g_icon[i], small, ICON_PX, ICON_PX, TEXF_NOMIP | TEXF_CLAMP);
    g_icon_state[i] = 1;
    return &g_icon[i];
}

static float icon_size(int font) { return g_font[font].size * 1.4f; }

static int font_make(Font *f, const char *file, float px, int aw, int ah)
{
    char path[600];
    size_t len;
    unsigned char *ttf = (unsigned char *)file_read_all(data_path(path, sizeof(path), file), &len);
    unsigned char *alpha, *rgba;
    stbtt_pack_context pc;
    stbtt_fontinfo info;
    int asc, desc, gap, i;
    if (!ttf) { plat_log("font %s missing", file); return -1; }
    alpha = (unsigned char *)calloc((size_t)aw * (size_t)ah, 1);
    stbtt_PackBegin(&pc, alpha, aw, ah, 0, 1, NULL);
    stbtt_PackSetOversampling(&pc, aw >= 512 && px < 30.0f ? 2 : 1, aw >= 512 && px < 30.0f ? 2 : 1);
    stbtt_PackFontRange(&pc, ttf, 0, px, 32, 96, f->ch);
    stbtt_PackEnd(&pc);
    stbtt_InitFont(&info, ttf, 0);
    stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
    f->ascent = (float)asc * stbtt_ScaleForPixelHeight(&info, px);
    f->size = px;
    rgba = (unsigned char *)malloc((size_t)aw * (size_t)ah * 4);
    for (i = 0; i < aw * ah; i++) {
        rgba[i * 4 + 0] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
        rgba[i * 4 + 3] = alpha[i];
    }
    tex_from_rgba(&f->tex, rgba, aw, ah, TEXF_NOMIP | TEXF_CLAMP);
    f->aw = aw;
    f->ah = ah;
    free(rgba);
    free(alpha);
    free(ttf);
    return 0;
}

/* loads the fonts not loaded yet (again after the first start's unpacking, which is what brings them); returns
 * how many are still missing */
int font_init(void)
{
    static const struct { const char *file; float px; int aw, ah; } spec[FONT_COUNT] = {
        [FONT_SMALL] = {"gfx/font/cour.ttf", 17.0f, 512, 512},
        [FONT_MED] = {"gfx/font/cour.ttf", 21.0f, 512, 512},
        [FONT_BIG] = {"gfx/font/courbd.ttf", 40.0f, 512, 512},
        [FONT_DIGI] = {"gfx/font/digi.ttf", 30.0f, 512, 256},
        [FONT_MSG] = {"gfx/font/cour.ttf", 14.0f, 512, 512},
        [FONT_MENU] = {"gfx/font/courbd.ttf", 26.0f, 512, 512},
        [FONT_TINY] = {"gfx/font/cour.ttf", 11.0f, 512, 256},
        [FONT_JOURNAL] = {"gfx/Journal.ttf", 36.0f, 512, 512},
    };
    char path[600];
    int i, missing = 0;
    for (i = 0; i < FONT_COUNT; i++) {
        if (g_font[i].tex.id) continue;
        if (!plat_file_exists(data_path(path, sizeof(path), spec[i].file)) ||
            font_make(&g_font[i], spec[i].file, spec[i].px, spec[i].aw, spec[i].ah) < 0)
            if (i != FONT_JOURNAL) missing++;
    }
    return missing;
}

float text_width(int font, const char *s)
{
    const Font *f = &g_font[font];
    float w = 0;
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c >= 1 && c <= 7) { w += icon_size(font); continue; }
        if (c < 32 || c >= 128) c = '?';
        w += f->ch[c - 32].xadvance;
    }
    return w;
}

float text_height(int font) { return g_font[font].size; }

float text_draw(int font, float x, float y, const char *s, Col c, int align)
{
    const Font *f = &g_font[font];
    float w = text_width(font, s), px;
    if (!f->tex.id) return w;
    if (align == 1) x -= w * 0.5f;
    else if (align == 2) x -= w;
    px = x;
    y += f->ascent;
    for (; *s; s++) {
        stbtt_aligned_quad q;
        int c2 = (unsigned char)*s;
        if (c2 >= 1 && c2 <= 7) {
            const Tex *ic = button_icon(c2 - 1);
            float sz = icon_size(font);
            /* (a black draw is the text's shadow) */
            Col tint = (c.r | c.g | c.b) ? col4(255, 255, 255, c.a) : c;
            if (ic) ui_image(ic, px, y - f->ascent * 0.5f - sz * 0.45f, sz, sz, tint);
            else {
                static const char *const alt[7] = { "X", "O", "[]", "/\\", "L", "R", "ST" };
                text_draw(font, px, y - f->ascent, alt[c2 - 1], c, 0);
            }
            px += sz;
            continue;
        }
        if (c2 < 32 || c2 >= 128) c2 = '?';
        stbtt_GetPackedQuad(f->ch, f->aw, f->ah, c2 - 32, &px, &y, &q, 0);
        if (c2 != ' ') ui_image_uv(&f->tex, q.x0, q.y0, q.x1 - q.x0, q.y1 - q.y0, q.s0, q.t0, q.s1, q.t1, c);
    }
    return w;
}

float text_draw_wrap(int font, float x, float y, float w, const char *s, Col c, float line_gap)
{
    char line[512];
    float lh = text_height(font) + line_gap, y0 = y;
    while (*s) {
        int n = 0, last_space = -1;
        float lw = 0;
        while (s[n] && s[n] != '\n' && n < (int)sizeof(line) - 1) {
            int ch = (unsigned char)s[n];
            if (ch >= 1 && ch <= 7) lw += icon_size(font);
            else {
                if (ch < 32 || ch >= 128) ch = '?';
                lw += g_font[font].ch[ch - 32].xadvance;
            }
            if (s[n] == ' ') last_space = n;
            if (lw > w && last_space > 0) { n = last_space; break; }
            n++;
        }
        memcpy(line, s, (size_t)n);
        line[n] = 0;
        text_draw(font, x, y, line, c, 0);
        y += lh;
        s += n;
        if (*s == ' ' || *s == '\n') s++;
    }
    return y - y0;
}

/* ---------------------------------------------------------------- 3D sprites */

static vec3 g_spr_right, g_spr_up;

void spr_begin(int additive)
{
    mat4 cam = m4_inverse_rigid(g_cam.view);
    q_init();
    ui_flush();
    g_q3d = 1;
    g_qmode = additive;                  /* 0 alpha, 1 additive, 2 multiply */
    gfx_use(PROG_SPRITE, NULL);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    g_spr_right = v3(cam.m[0], cam.m[1], cam.m[2]);
    g_spr_up = v3(cam.m[4], cam.m[5], cam.m[6]);
}

void spr_billboard(const Tex *t, vec3 p, float size, float rot_deg, Col c)
{
    QVert *q = q_add(t ? t->id : tex_white()->id);
    float cs = cosf(rot_deg * DEG2RAD) * size * 0.5f, sn = sinf(rot_deg * DEG2RAD) * size * 0.5f;
    vec3 r = v3add(v3scale(g_spr_right, cs), v3scale(g_spr_up, sn));
    vec3 u = v3sub(v3scale(g_spr_up, cs), v3scale(g_spr_right, sn));
    vec3 a = v3sub(v3sub(p, r), v3scale(u, -1.0f)), b = v3add(v3add(p, r), u), cc = v3sub(v3add(p, r), u), d = v3sub(v3sub(p, r), u);
    qv(&q[0], a.x, a.y, a.z, 0, 0, c);
    qv(&q[1], b.x, b.y, b.z, 1, 0, c);
    qv(&q[2], cc.x, cc.y, cc.z, 1, 1, c);
    qv(&q[3], d.x, d.y, d.z, 0, 1, c);
}

void spr_quad(const Tex *t, const vec3 k[4], Col c)
{
    QVert *q = q_add(t ? t->id : tex_white()->id);
    qv(&q[0], k[0].x, k[0].y, k[0].z, 0, 0, c);
    qv(&q[1], k[1].x, k[1].y, k[1].z, 1, 0, c);
    qv(&q[2], k[2].x, k[2].y, k[2].z, 1, 1, c);
    qv(&q[3], k[3].x, k[3].y, k[3].z, 0, 1, c);
}

void spr_quad_uv(const Tex *t, const vec3 k[4], float u0, float v0, float u1, float v1, Col c)
{
    QVert *q = q_add(t ? t->id : tex_white()->id);
    qv(&q[0], k[0].x, k[0].y, k[0].z, u0, v0, c);
    qv(&q[1], k[1].x, k[1].y, k[1].z, u1, v0, c);
    qv(&q[2], k[2].x, k[2].y, k[2].z, u1, v1, c);
    qv(&q[3], k[3].x, k[3].y, k[3].z, u0, v1, c);
}

void spr_nofog(void)
{
    ui_flush();
    glUniform2f(g_prog[PROG_SPRITE].u_fogk, 1.0f, 0.0f);
}

void spr_depth(int on)
{
    ui_flush();
    if (on) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);
}

void spr_end(void)
{
    ui_flush();
    glEnable(GL_DEPTH_TEST);
    g_q3d = 0;
    g_qmode = 0;
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

/* ---------------------------------------------------------------- render targets (security camera feeds) */

int gfx_rt_create(RenderTarget *rt, int size) { return gfx_rt_create2(rt, size, size); }

int gfx_rt_create2(RenderTarget *rt, int w, int h)
{
    int size = w;
    memset(rt, 0, sizeof(*rt));
    glGenTextures(1, &rt->tex.id);
    glBindTexture(GL_TEXTURE_2D, rt->tex.id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    rt->tex.w = w;
    rt->tex.h = h;
    glGenFramebuffers(1, &rt->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt->tex.id, 0);
    glGenRenderbuffers(1, &rt->depth);
    glBindRenderbuffer(GL_RENDERBUFFER, rt->depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rt->depth);
    rt->ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    rt->size = size;
    if (!rt->ok) plat_log("gfx: render target %dx%d failed", w, h);
    return rt->ok ? 0 : -1;
}

void gfx_rt_bind(RenderTarget *rt)
{
    ui_flush();
    glBindFramebuffer(GL_FRAMEBUFFER, rt ? rt->fbo : 0);
}
