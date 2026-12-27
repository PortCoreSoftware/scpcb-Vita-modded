#include "model.h"
#include "room.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Model *g_models[256];
static int g_nmodels;
static AnimModel *g_anims[96];
static int g_nanims;

void model_light_flat(ModelLight *l, float v)
{
    memset(l, 0, sizeof(*l));
    l->amb[0] = l->amb[1] = l->amb[2] = v;
    l->tint[0] = l->tint[1] = l->tint[2] = l->tint[3] = 1.0f;
}

static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static void surf_tex(char *dst, const unsigned char *src)
{
    memcpy(dst, src, 32);
    dst[31] = 0;
}

static Model *model_load(const char *rel)
{
    char path[600], r2[128];
    size_t len, o;
    unsigned char *d;
    Model *m;
    uint32_t ver, i;
    snprintf(r2, sizeof(r2), "models/%s.scm", rel);
    d = (unsigned char *)file_read_all(data_path(path, sizeof(path), r2), &len);
    if (!d) { plat_log("model %s missing", rel); return NULL; }
    if (len < 44 || memcmp(d, "SCPM", 4)) { free(d); return NULL; }
    m = (Model *)calloc(1, sizeof(Model));
    str_copy(m->name, rel, sizeof(m->name));
    ver = rd32(d + 4);
    m->nsurf = (int)rd32(d + 8);
    m->nverts = rd32(d + 12);
    m->nindices = rd32(d + 16);
    memcpy(m->bmin, d + 20, 12);
    memcpy(m->bmax, d + 32, 12);
    if (m->nsurf > MODEL_MAX_SURF) m->nsurf = MODEL_MAX_SURF;
    o = 44;
    for (i = 0; i < (uint32_t)m->nsurf; i++) {
        ModelSurf *s = &m->surf[i];
        surf_tex(s->tex, d + o);
        s->vstart = rd32(d + o + 32);
        s->vcount = rd32(d + o + 36);
        s->istart = rd32(d + o + 40);
        s->icount = rd32(d + o + 44);
        o += 48;
        s->color[0] = s->color[1] = s->color[2] = 1.0f;
        if (ver >= 2) { memcpy(s->color, d + o, 12); o += 12; }
        s->t = tex_get(s->tex);
        s->alpha = s->t && s->t->has_alpha && strstr(s->tex, "glass") != NULL;
    }
    if (o + (size_t)m->nverts * 32 + (size_t)m->nindices * 2 > len) { free(d); free(m); plat_log("model %s truncated", rel); return NULL; }
    glGenBuffers(1, &m->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)m->nverts * 32, d + o, GL_STATIC_DRAW);
    glGenBuffers(1, &m->ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)m->nindices * 2, d + o + (size_t)m->nverts * 32, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    free(d);
    return m;
}

Model *model_get(const char *rel)
{
    int i;
    Model *m;
    for (i = 0; i < g_nmodels; i++)
        if (g_models[i] && !strcmp(g_models[i]->name, rel)) { g_models[i]->refs++; return g_models[i]; }
    {
        /* (missing ones are remembered: props are looked up every frame) */
        static char missing[32][64];
        static int nmissing;
        int k;
        for (k = 0; k < nmissing; k++)
            if (!strcmp(missing[k], rel)) return NULL;
        double t0 = plat_time();
        m = model_load(rel);
        slow_op("model", rel, t0);
        if (!m) {
            str_copy(missing[nmissing % 32], rel, sizeof(missing[0]));
            if (nmissing < 32) nmissing++;
            return NULL;
        }
    }
    m->refs = 1;
    for (i = 0; i < g_nmodels; i++)
        if (!g_models[i]) break;
    if (i == g_nmodels && g_nmodels < 256) g_nmodels++;
    if (i < 256) g_models[i] = m;
    return m;
}

void model_put(Model *m)
{
    int i;
    if (!m || --m->refs > 0) return;
    for (i = 0; i < g_nmodels; i++)
        if (g_models[i] == m) g_models[i] = NULL;
    for (i = 0; i < m->nsurf; i++) tex_release(m->surf[i].tex);
    glDeleteBuffers(1, &m->vbo);
    glDeleteBuffers(1, &m->ibo);
    free(m);
}

/* light directions into model space (the shader works there) */
static GLuint bump_of(const Tex *t)
{
    static const char *const pair[][2] = {
        { "173texture", "173_norm" }, { "106_diffuse", "106_normals" }, { "966_diffusetest_1024_01", "966_normals" },
        { "scp-066_diffuse01", "scp-066_normal" }, { "scp-939_licker_diffusetest01", "scp-939_licker_normal" },
        { "mtf_newdiffuse02", "mtf_newnormal01" },
    };
    static Tex map[6];
    static int state[6];
    int i;
    if (!t) return 0;
    for (i = 0; i < 6; i++) {
        if (tex_get_cached(pair[i][0]) != t) continue;
        if (!state[i]) {
            char rel[64], path[600];
            snprintf(rel, sizeof(rel), "bmp/%s.stx", pair[i][1]);
            state[i] = tex_load_stx(&map[i], data_path(path, sizeof(path), rel)) ? -1 : 1;
        }
        return state[i] > 0 ? map[i].id : 0;
    }
    return 0;
}

static void bind_bump(const Tex *t)
{
    static GLuint flat;
    GLuint id = bump_of(t);
    glActiveTexture(GL_TEXTURE1);
    if (!id) {
        if (!flat) {
            static const unsigned char px[4] = { 128, 128, 255, 255 };
            glGenTextures(1, &flat);
            glBindTexture(GL_TEXTURE_2D, flat);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        }
        id = flat;
    }
    glBindTexture(GL_TEXTURE_2D, id);
    glActiveTexture(GL_TEXTURE0);
}

static void set_light(int prog, const mat4 *xf, const ModelLight *l, const float *surf_col)
{
    float d[16], c[16], amb[3];
    int i;
    mat4 inv;
    float sx, sy, sz;
    const Program *p = &g_prog[prog];
    memset(d, 0, sizeof(d));
    memset(c, 0, sizeof(c));
    /* rotation part may be scaled: normalise the columns for the inverse */
    sx = sqrtf(xf->m[0] * xf->m[0] + xf->m[1] * xf->m[1] + xf->m[2] * xf->m[2]);
    sy = sqrtf(xf->m[4] * xf->m[4] + xf->m[5] * xf->m[5] + xf->m[6] * xf->m[6]);
    sz = sqrtf(xf->m[8] * xf->m[8] + xf->m[9] * xf->m[9] + xf->m[10] * xf->m[10]);
    inv = *xf;
    for (i = 0; i < 3; i++) {
        inv.m[i] /= sx > 0 ? sx : 1;
        inv.m[4 + i] /= sy > 0 ? sy : 1;
        inv.m[8 + i] /= sz > 0 ? sz : 1;
    }
    inv = m4_inverse_rigid(inv);
    for (i = 0; i < l->n && i < 4; i++) {
        vec3 v = v3norm(m4_dir(inv, v3(l->dir[i][0], l->dir[i][1], l->dir[i][2])));
        d[i * 4] = v.x;
        d[i * 4 + 1] = v.y;
        d[i * 4 + 2] = v.z;
        c[i * 4] = l->col[i][0];
        c[i * 4 + 1] = l->col[i][1];
        c[i * 4 + 2] = l->col[i][2];
    }
    glUniform4fv(p->u_ld, 4, d);
    glUniform4fv(p->u_lc, 4, c);
    for (i = 0; i < 3; i++) amb[i] = l->amb[i];
    glUniform4f(p->u_amb, amb[0], amb[1], amb[2], 1.0f);
    glUniform4f(p->u_color, l->tint[0] * surf_col[0], l->tint[1] * surf_col[1], l->tint[2] * surf_col[2], l->tint[3]);
}

int g_model_additive;

/* the discarding program only when a texture can be cut out (or it is drawn see-through) */
static int needs_cut(const Tex *t) { return !t || t->has_alpha; }

void model_draw_tex(const Model *m, const mat4 *xf, const ModelLight *l, const Tex *override)
{
    const Program *p;
    int i, blend = l->tint[3] < 0.999f, prog = PROG_MODEL_OPQ;
    if (!m || !g_prog[PROG_MODEL].id) return;
    if (blend || (override && override->has_alpha)) prog = PROG_MODEL;
    else if (!override)
        for (i = 0; i < m->nsurf; i++)
            if (m->surf[i].t && needs_cut(m->surf[i].t)) { prog = PROG_MODEL; break; }
    if (prog == PROG_MODEL_OPQ && g_prog[PROG_MODEL_BUMP].id && !override)
        for (i = 0; i < m->nsurf; i++)
            if (bump_of(m->surf[i].t)) { prog = PROG_MODEL_BUMP; break; }
    p = &g_prog[prog];
    gfx_use(prog, xf);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
    glEnableVertexAttribArray((GLuint)p->a_pos);
    glEnableVertexAttribArray((GLuint)p->a_nrm);
    glEnableVertexAttribArray((GLuint)p->a_uv0);
    if (blend) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, g_model_additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
    }
    glActiveTexture(GL_TEXTURE0);
    for (i = 0; i < m->nsurf; i++) {
        const ModelSurf *s = &m->surf[i];
        const char *o = (const char *)((size_t)s->vstart * 32);
        set_light(prog, xf, l, s->color);
        glVertexAttribPointer((GLuint)p->a_pos, 3, GL_FLOAT, GL_FALSE, 32, o);
        glVertexAttribPointer((GLuint)p->a_nrm, 3, GL_FLOAT, GL_FALSE, 32, o + 12);
        glVertexAttribPointer((GLuint)p->a_uv0, 2, GL_FLOAT, GL_FALSE, 32, o + 24);
        if (prog == PROG_MODEL_BUMP) bind_bump(s->t);
        glBindTexture(GL_TEXTURE_2D, override ? override->id : (s->t ? s->t->id : tex_white()->id));
        glDrawElements(GL_TRIANGLES, (GLsizei)s->icount, GL_UNSIGNED_SHORT, (const GLvoid *)((size_t)s->istart * 2));
        g_draw_stats.draws++;
        g_draw_stats.tris += (int)s->icount / 3;
    }
    glDisableVertexAttribArray((GLuint)p->a_pos);
    glDisableVertexAttribArray((GLuint)p->a_nrm);
    glDisableVertexAttribArray((GLuint)p->a_uv0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    if (blend) {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
    }
}

void model_draw(const Model *m, const mat4 *xf, const ModelLight *l) { model_draw_tex(m, xf, l, NULL); }

/* ---------------------------------------------------------------- animated */

/* a batch's texture: from the bytes read ahead when there are some */
static const Tex *anim_tex(const char *name, char (*tnames)[32], unsigned char **tbuf, size_t *tlen, int ntex)
{
    int k;
    for (k = 0; k < ntex; k++)
        if (tbuf && tbuf[k] && !strcmp(tnames[k], name)) return tex_get_mem(name, tbuf[k], tlen[k]);
    return tex_get(name);
}

/* the textures a .sca names (for the reader thread to read ahead), at most max; their count */
static int anim_tex_names(const unsigned char *d, size_t len, char (*names)[32], int max)
{
    uint32_t ver, i, nb;
    size_t o;
    int n = 0;
    if (len < 84 || memcmp(d, "SCPA", 4)) return 0;
    ver = rd32(d + 4);
    if (ver == 1) {
        surf_tex(names[0], d + 28);
        return 1;
    }
    if (ver != 2) return 0;
    nb = rd32(d + 28);
    for (i = 0, o = 60; i < nb && o + 12 + SKIN_PAL + 32 <= len; i++, o += 12 + SKIN_PAL + 32) {
        char t[32];
        int k, dup = 0;
        surf_tex(t, d + o + 12 + SKIN_PAL);
        for (k = 0; k < n; k++)
            if (!strcmp(names[k], t)) dup = 1;
        if (!dup && n < max) memcpy(names[n++], t, 32);
    }
    return n;
}

/* builds the model from the file's bytes (texbuf: the textures read ahead, or NULL; takes d) */
static AnimModel *anim_from_mem(const char *rel, unsigned char *d, size_t len, char (*tnames)[32], unsigned char **tbuf,
                                size_t *tlen, int ntex)
{
    size_t o;
    AnimModel *m;
    uint32_t i, ver;
    ver = len >= 8 ? rd32(d + 4) : 0;
    if (len < 84 || memcmp(d, "SCPA", 4) || (ver != 1 && ver != 2)) { free(d); plat_log("anim model %s: bad", rel); return NULL; }
    m = (AnimModel *)calloc(1, sizeof(AnimModel));
    str_copy(m->name, rel, sizeof(m->name));
    m->nverts = rd32(d + 8);
    m->nindices = rd32(d + 12);
    m->nbones = rd32(d + 16);
    m->first_frame = rd32(d + 20);
    m->nframes = rd32(d + 24);
    if (ver == 1) {
        /* one texture, every bone in one palette, frames as 3x4 matrices */
        m->nbatches = 1;
        m->batch = (AnimBatch *)calloc(1, sizeof(AnimBatch));
        surf_tex(m->batch[0].tex, d + 28);
        memcpy(m->bmin, d + 60, 12);
        memcpy(m->bmax, d + 72, 12);
        m->batch[0].first_index = 0;
        m->batch[0].index_count = m->nindices;
        m->batch[0].nb = m->nbones < SKIN_MAX ? m->nbones : SKIN_MAX;
        for (i = 0; i < m->batch[0].nb; i++) m->batch[0].bones[i] = (uint8_t)i;
        m->batch[0].t = anim_tex(m->batch[0].tex, tnames, tbuf, tlen, ntex);
        o = 84;
    } else {
        m->nbatches = rd32(d + 28);
        memcpy(m->bmin, d + 36, 12);
        memcpy(m->bmax, d + 48, 12);
        o = 60;
        m->batch = (AnimBatch *)calloc(m->nbatches ? m->nbatches : 1, sizeof(AnimBatch));
        for (i = 0; i < m->nbatches; i++) {
            AnimBatch *b = &m->batch[i];
            b->first_index = rd32(d + o);
            b->index_count = rd32(d + o + 4);
            b->nb = rd32(d + o + 8);
            if (b->nb > SKIN_PAL) b->nb = SKIN_PAL;
            memcpy(b->bones, d + o + 12, SKIN_PAL);
            surf_tex(b->tex, d + o + 12 + SKIN_PAL);
            b->t = anim_tex(b->tex, tnames, tbuf, tlen, ntex);
            o += 12 + SKIN_PAL + 32;
        }
    }
    glGenBuffers(1, &m->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)m->nverts * 52, d + o, GL_STATIC_DRAW);
    o += (size_t)m->nverts * 52;
    glGenBuffers(1, &m->ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)m->nindices * 2, d + o, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    o += ((size_t)m->nindices * 2 + 3) & ~(size_t)3;
    if (ver == 1) {
        size_t need = (size_t)m->nframes * m->nbones * 48;
        if (o + need > len) { plat_log("anim model %s: frames truncated", rel); m->nframes = 0; }
        else { m->mats = (float *)malloc(need); memcpy(m->mats, d + o, need); }
    } else if (o + (size_t)m->nframes * m->nbones * sizeof(BonePose) > len) {
        plat_log("anim model %s: frames truncated", rel);
        m->nframes = 0;
    } else {
        m->frames = (BonePose *)malloc((size_t)m->nframes * m->nbones * sizeof(BonePose) + 1);
        memcpy(m->frames, d + o, (size_t)m->nframes * m->nbones * sizeof(BonePose));
    }
    free(d);
    return m;
}

static AnimModel *anim_load(const char *rel)
{
    char path[600], r2[128];
    size_t len;
    unsigned char *d;
    snprintf(r2, sizeof(r2), "models/%s.sca", rel);
    d = (unsigned char *)file_read_all(data_path(path, sizeof(path), r2), &len);
    if (!d) { plat_log("anim model %s missing", rel); return NULL; }
    return anim_from_mem(rel, d, len, NULL, NULL, NULL, 0);
}

static void anim_register(AnimModel *m)
{
    int i;
    m->refs = 1;
    for (i = 0; i < g_nanims; i++)
        if (!g_anims[i]) break;
    if (i == g_nanims && g_nanims < 96) g_nanims++;
    if (i < 96) g_anims[i] = m;
}

AnimModel *anim_get(const char *rel)
{
    int i;
    AnimModel *m;
    for (i = 0; i < g_nanims; i++)
        if (g_anims[i] && !strcmp(g_anims[i]->name, rel)) { g_anims[i]->refs++; return g_anims[i]; }
    m = anim_load(rel);
    if (!m) return NULL;
    anim_register(m);
    return m;
}

/* ---------------------------------------------------------------- NPC models read on a thread
 * An NPC's model (0.2 .. 2.5 MB .sca, plus its textures) was read off the memory card in the frame the NPC first
 * appeared: on the Vita a stall of maybe 50 .. 150 ms each time a kind of NPC is first met (SCP-096, 049, the MTF...).
 * The bytes are read on a thread now (core 1, below the room loader) and the model built from them on the main
 * thread a few frames later; the NPC is not drawn until then (its logic does not need the model). */
#define AREQ 8
#define AREQ_TEX 8
typedef struct {
    char rel[64];
    int state;                   /* 0 free, 1 queued, 2 read, 3 missing (under g_ar_mx) */
    unsigned char *buf;
    size_t len;
    char tnames[AREQ_TEX][32];
    unsigned char *tbuf[AREQ_TEX];
    size_t tlen[AREQ_TEX];
    int ntex;
} AReq;
static AReq g_areq[AREQ];
static PlatThread *g_ar_thread;
static PlatMutex *g_ar_mx;
static PlatSem *g_ar_sem;
static volatile int g_ar_quit;

static void ar_main(void *arg)
{
    (void)arg;
    for (;;) {
        char rel[64], path[600], r2[320], tn[AREQ_TEX][32];
        unsigned char *d, *tb[AREQ_TEX];
        size_t len = 0, tl[AREQ_TEX];
        int i, k = -1, nt, j;
        plat_sem_wait(g_ar_sem);
        if (g_ar_quit) break;
        plat_mutex_lock(g_ar_mx);
        for (i = 0; i < AREQ; i++)
            if (g_areq[i].state == 1) { k = i; break; }
        if (k >= 0) str_copy(rel, g_areq[k].rel, sizeof(rel));
        plat_mutex_unlock(g_ar_mx);
        if (k < 0) continue;
        snprintf(r2, sizeof(r2), "models/%s.sca", rel);
        d = (unsigned char *)file_read_all(data_path(path, sizeof(path), r2), &len);
        nt = d ? anim_tex_names(d, len, tn, AREQ_TEX) : 0;
        for (j = 0; j < nt; j++) {
            snprintf(r2, sizeof(r2), "tex/%s.stx", tn[j]);
            tl[j] = 0;
            tb[j] = (unsigned char *)file_read_all(data_path(path, sizeof(path), r2), &tl[j]);
        }
        plat_mutex_lock(g_ar_mx);
        g_areq[k].buf = d;
        g_areq[k].len = len;
        g_areq[k].ntex = nt;
        for (j = 0; j < nt; j++) {
            memcpy(g_areq[k].tnames[j], tn[j], 32);
            g_areq[k].tbuf[j] = tb[j];
            g_areq[k].tlen[j] = tl[j];
        }
        g_areq[k].state = d ? 2 : 3;
        plat_mutex_unlock(g_ar_mx);
    }
}

AnimModel *anim_get_async(const char *rel)
{
    int i, k = -1, freek = -1;
    for (i = 0; i < g_nanims; i++)
        if (g_anims[i] && !strcmp(g_anims[i]->name, rel)) { g_anims[i]->refs++; return g_anims[i]; }
    if (!g_ar_thread) {
        if (!g_ar_mx) g_ar_mx = plat_mutex_new();
        if (!g_ar_sem) g_ar_sem = plat_sem_new(0);
        if (g_ar_mx && g_ar_sem) g_ar_thread = plat_thread_start("modelread", ar_main, NULL, 1);
        if (!g_ar_thread) return anim_get(rel);
    }
    plat_mutex_lock(g_ar_mx);
    for (i = 0; i < AREQ; i++) {
        if (g_areq[i].state && !strcmp(g_areq[i].rel, rel)) k = i;
        else if (!g_areq[i].state && freek < 0) freek = i;
    }
    if (k >= 0 && g_areq[k].state == 2) {
        AReq r = g_areq[k];
        AnimModel *m;
        int j;
        memset(&g_areq[k], 0, sizeof(g_areq[k]));
        plat_mutex_unlock(g_ar_mx);
        m = anim_from_mem(rel, r.buf, r.len, r.tnames, r.tbuf, r.tlen, r.ntex);
        for (j = 0; j < r.ntex; j++) free(r.tbuf[j]);
        if (m) anim_register(m);
        return m;
    }
    if (k < 0) {
        if (freek < 0) {                       /* (all slots busy: read it here, as before) */
            plat_mutex_unlock(g_ar_mx);
            return anim_get(rel);
        }
        memset(&g_areq[freek], 0, sizeof(g_areq[freek]));
        str_copy(g_areq[freek].rel, rel, sizeof(g_areq[freek].rel));
        g_areq[freek].state = 1;
        plat_mutex_unlock(g_ar_mx);
        plat_sem_post(g_ar_sem);
        return NULL;
    }
    if (g_areq[k].state == 3) {
        g_areq[k].state = 4;                   /* (said once; the slot stays taken so it is not read again) */
        plat_mutex_unlock(g_ar_mx);
        plat_log("anim model %s missing", rel);
        return NULL;
    }
    plat_mutex_unlock(g_ar_mx);
    return NULL;                               /* (still being read) */
}

void anim_async_shutdown(void)
{
    int i, j;
    if (g_ar_thread) {
        g_ar_quit = 1;
        plat_sem_post(g_ar_sem);
        plat_thread_join(g_ar_thread);
        g_ar_thread = NULL;
    }
    for (i = 0; i < AREQ; i++) {
        free(g_areq[i].buf);
        for (j = 0; j < g_areq[i].ntex; j++) free(g_areq[i].tbuf[j]);
    }
    memset(g_areq, 0, sizeof(g_areq));
    if (g_ar_sem) plat_sem_free(g_ar_sem);
    if (g_ar_mx) plat_mutex_free(g_ar_mx);
    g_ar_sem = NULL;
    g_ar_mx = NULL;
}

void anim_put(AnimModel *m)
{
    int i;
    if (!m || --m->refs > 0) return;
    for (i = 0; i < g_nanims; i++)
        if (g_anims[i] == m) g_anims[i] = NULL;
    for (i = 0; i < (int)m->nbatches; i++) tex_release(m->batch[i].tex);
    glDeleteBuffers(1, &m->vbo);
    glDeleteBuffers(1, &m->ibo);
    free(m->batch);
    free(m->frames);
    free(m->mats);
    free(m);
}

/* 3x4 rows of a bone's skin matrix at an interpolated frame */
static void bone_rows(const AnimModel *m, int f0, int f1, float k, int bone, float *out)
{
    if (m->mats) {
        const float *a = &m->mats[((size_t)f0 * m->nbones + (size_t)bone) * 12], *b = &m->mats[((size_t)f1 * m->nbones + (size_t)bone) * 12];
        int i;
        for (i = 0; i < 12; i++) out[i] = a[i] + (b[i] - a[i]) * k;
        return;
    }
    {
    const BonePose *a = &m->frames[(size_t)f0 * m->nbones + (size_t)bone], *b = &m->frames[(size_t)f1 * m->nbones + (size_t)bone];
    float q[4], t[3], s, l, x, y, z, w;
    float dotq = (float)a->q[0] * b->q[0] + (float)a->q[1] * b->q[1] + (float)a->q[2] * b->q[2] + (float)a->q[3] * b->q[3];
    float sg = dotq < 0 ? -1.0f : 1.0f;
    int i;
    for (i = 0; i < 4; i++) q[i] = ((float)a->q[i] * (1 - k) + (float)b->q[i] * k * sg) / 32767.0f;
    for (i = 0; i < 3; i++) t[i] = a->t[i] * (1 - k) + b->t[i] * k;
    s = a->s * (1 - k) + b->s * k;
    l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (l < 1e-6f) l = 1;
    x = q[0] / l;
    y = q[1] / l;
    z = q[2] / l;
    w = q[3] / l;
    out[0] = (1 - 2 * (y * y + z * z)) * s; out[1] = 2 * (x * y - z * w) * s; out[2] = 2 * (x * z + y * w) * s; out[3] = t[0];
    out[4] = 2 * (x * y + z * w) * s; out[5] = (1 - 2 * (x * x + z * z)) * s; out[6] = 2 * (y * z - x * w) * s; out[7] = t[1];
    out[8] = 2 * (x * z - y * w) * s; out[9] = 2 * (y * z + x * w) * s; out[10] = (1 - 2 * (x * x + y * y)) * s; out[11] = t[2];
    }
}

static void frame_pair(const AnimModel *m, float frame, int *f0, int *f1, float *k)
{
    float f = frame - (float)m->first_frame;
    int n = (int)m->nframes;
    if (f < 0) f = 0;
    if (f > (float)(n - 1)) f = (float)(n - 1);
    *f0 = (int)f;
    *f1 = *f0 + 1 < n ? *f0 + 1 : *f0;
    *k = f - (float)*f0;
}

vec3 anim_bone_point(const AnimModel *m, float frame, int bone, vec3 p)
{
    float r[12];
    int f0, f1;
    float k;
    if (!m || !m->nframes || bone < 0 || bone >= (int)m->nbones) return p;
    frame_pair(m, frame, &f0, &f1, &k);
    bone_rows(m, f0, f1, k, bone, r);
    return v3(r[0] * p.x + r[1] * p.y + r[2] * p.z + r[3], r[4] * p.x + r[5] * p.y + r[6] * p.z + r[7],
              r[8] * p.x + r[9] * p.y + r[10] * p.z + r[11]);
}

static const float *g_neck_rot;
static vec3 g_neck_bind;

void anim_set_neck(const float *rot, vec3 bind)
{
    g_neck_rot = rot;
    g_neck_bind = bind;
}

static void neck_turn(float *rows, vec3 c)
{
    const float *R = g_neck_rot;
    float in[12], cv[3];
    int i, j;
    cv[0] = c.x; cv[1] = c.y; cv[2] = c.z;
    memcpy(in, rows, sizeof(in));
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++)
            rows[i * 4 + j] = R[i * 3] * in[j] + R[i * 3 + 1] * in[4 + j] + R[i * 3 + 2] * in[8 + j];
        rows[i * 4 + 3] = cv[i] + R[i * 3] * (in[3] - cv[0]) + R[i * 3 + 1] * (in[7] - cv[1]) + R[i * 3 + 2] * (in[11] - cv[2]);
    }
}

void anim_draw_tex(const AnimModel *m, float frame, const mat4 *xf, const ModelLight *l, const Tex *override)
{
    static float pal[SKIN_MAX * 16];       /* (4 rows a bone, the 4th unused: see SKIN_MAX) */
    static float cache[256 * 12];
    static unsigned char have[256];
    const Program *p;
    static const float white[3] = { 1, 1, 1 };
    int f0, f1, i, blend = l->tint[3] < 0.999f, prog = PROG_SKIN_OPQ;
    float k;
    uint32_t bi;
    if (!m || !m->nframes || (!m->frames && !m->mats) || !g_prog[PROG_SKIN].id) return;
    if (blend || (override && override->has_alpha)) prog = PROG_SKIN;
    else if (!override)
        for (bi = 0; bi < m->nbatches; bi++)
            if (m->batch[bi].t && needs_cut(m->batch[bi].t)) { prog = PROG_SKIN; break; }
    if (prog == PROG_SKIN_OPQ && g_prog[PROG_SKIN_BUMP].id && !override)
        for (bi = 0; bi < m->nbatches; bi++)
            if (bump_of(m->batch[bi].t)) { prog = PROG_SKIN_BUMP; break; }
    p = &g_prog[prog];
    frame_pair(m, frame, &f0, &f1, &k);
    memset(have, 0, sizeof(have));
    gfx_use(prog, xf);
    set_light(prog, xf, l, white);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
    glEnableVertexAttribArray((GLuint)p->a_pos);
    glEnableVertexAttribArray((GLuint)p->a_nrm);
    glEnableVertexAttribArray((GLuint)p->a_uv0);
    glEnableVertexAttribArray((GLuint)p->a_bone);
    glEnableVertexAttribArray((GLuint)p->a_w);
    glVertexAttribPointer((GLuint)p->a_pos, 3, GL_FLOAT, GL_FALSE, 52, (const void *)0);
    glVertexAttribPointer((GLuint)p->a_nrm, 3, GL_FLOAT, GL_FALSE, 52, (const void *)12);
    glVertexAttribPointer((GLuint)p->a_uv0, 2, GL_FLOAT, GL_FALSE, 52, (const void *)24);
    glVertexAttribPointer((GLuint)p->a_bone, 4, GL_UNSIGNED_BYTE, GL_FALSE, 52, (const void *)32);
    glVertexAttribPointer((GLuint)p->a_w, 4, GL_FLOAT, GL_FALSE, 52, (const void *)36);
    if (blend) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
    }
    glActiveTexture(GL_TEXTURE0);
    for (bi = 0; bi < m->nbatches; bi++) {
        const AnimBatch *b = &m->batch[bi];
        uint32_t j;
        for (j = 0; j < b->nb && j < SKIN_MAX; j++) {
            int bone = b->bones[j];
            if (bone < 256 && bone < (int)m->nbones) {
                if (!have[bone]) {
                    bone_rows(m, f0, f1, k, bone, &cache[bone * 12]);
                    if (g_neck_rot && bone >= 30 && bone <= 32) neck_turn(&cache[bone * 12], anim_bone_point(m, frame, 30, g_neck_bind));
                    have[bone] = 1;
                }
                memcpy(&pal[j * 16], &cache[bone * 12], 48);
            }
        }
        glUniform4fv(p->u_bones, (GLsizei)(b->nb * 4), pal);
        if (prog == PROG_SKIN_BUMP) bind_bump(b->t);
        glBindTexture(GL_TEXTURE_2D, override ? override->id : (b->t ? b->t->id : tex_white()->id));
        glDrawElements(GL_TRIANGLES, (GLsizei)b->index_count, GL_UNSIGNED_SHORT, (const GLvoid *)((size_t)b->first_index * 2));
        g_draw_stats.draws++;
        g_draw_stats.tris += (int)b->index_count / 3;
    }
    (void)i;
    glDisableVertexAttribArray((GLuint)p->a_pos);
    glDisableVertexAttribArray((GLuint)p->a_nrm);
    glDisableVertexAttribArray((GLuint)p->a_uv0);
    glDisableVertexAttribArray((GLuint)p->a_bone);
    glDisableVertexAttribArray((GLuint)p->a_w);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    if (blend) {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
    }
}

void anim_draw(const AnimModel *m, float frame, const mat4 *xf, const ModelLight *l) { anim_draw_tex(m, frame, xf, l, NULL); }

int model_read_tris(const char *rel, float **verts, uint32_t **idx, int *nverts)
{
    char r2[128], path[600];
    size_t len;
    unsigned char *d;
    int n = 0;
    *verts = NULL;
    *idx = NULL;
    *nverts = 0;
    snprintf(r2, sizeof(r2), "models/%s.scm", rel);
    d = (unsigned char *)file_read_all(data_path(path, sizeof(path), r2), &len);
    if (d && len > 44 && !memcmp(d, "SCPM", 4) && rd32(d + 4) == 2) {
        uint32_t ns = rd32(d + 8), nv = rd32(d + 12), ni = rd32(d + 16), s, j;
        const unsigned char *sp = d + 44;
        if (44 + (size_t)ns * 60 + (size_t)nv * 32 + (size_t)ni * 2 <= len) {
            const unsigned char *vp = sp + ns * 60, *ip = vp + nv * 32;
            float *v = (float *)malloc(nv * 12 + 4);
            uint32_t *ix = (uint32_t *)calloc(ni + 1, 4);
            for (j = 0; j < nv; j++) memcpy(&v[j * 3], vp + j * 32, 12);
            for (s = 0; s < ns; s++) {
                uint32_t vs = rd32(sp + s * 60 + 32), is = rd32(sp + s * 60 + 40), ic = rd32(sp + s * 60 + 44), q;
                for (q = 0; q < ic && is + q < ni; q++) {
                    uint16_t x;
                    memcpy(&x, ip + (is + q) * 2, 2);
                    ix[is + q] = vs + x < nv ? vs + x : 0;
                }
            }
            *verts = v;
            *idx = ix;
            *nverts = (int)nv;
            n = (int)ni;
        }
    }
    free(d);
    return n;
}
