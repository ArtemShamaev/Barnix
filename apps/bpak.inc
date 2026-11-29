/* Barnix asset pack reader (tools/bpaklib.py writes the .bpk): models with skeletal animation, textures and sounds.
 * Included by games after barnix_opengl.h / barnix_sound.h and a definition of pak_path (see pak_init). */

#ifdef BREACH_HOST
#include <fcntl.h>
#include <unistd.h>
#endif
/* G.711 mu-law to 16-bit (the same as bsnd_ulaw, kept here so the host test build needs no sound library) */
static void pak_ulaw(const unsigned char *in, unsigned int frames, short *out)
{
    for (unsigned int i = 0; i < frames; i++) {
        unsigned int u = ~in[i] & 0xff; int sign = u & 0x80, exp = (int)(u >> 4 & 7), mant = (int)(u & 15);
        int v = ((mant << 3) + 0x84) << exp; v -= 0x84;
        out[i] = (short)(sign ? -v : v);
    }
}

/* ---------------------------------------------------------------- the memory pool for assets */
static unsigned char *pool; static unsigned int pool_size, pool_used;
void *memmove(void *destination, const void *source, size_t size);
static void *pool_alloc(unsigned int n)
{
    n = (n + 15) & ~15U;
    if (!pool || pool_used + n > pool_size) return 0;
    void *p = pool + pool_used; pool_used += n;
    return p;
}

/* ---------------------------------------------------------------- the file */
typedef struct { char name[56]; unsigned int offset, size; } PakEntry;
static PakEntry *pak_dir; static int pak_n; static char pak_file[96];
static int pak_raw_read(unsigned int offset, void *data, unsigned int size)
{
#ifdef BREACH_HOST
    int fd = open(pak_file, O_RDONLY); if (fd < 0) return -1;
    lseek(fd, (long)offset, SEEK_SET); int n = (int)read(fd, data, size); close(fd); return n;
#else
    unsigned char *d = data; unsigned int done = 0;
    while (done < size) {
        unsigned int chunk = size - done < 65536 ? size - done : 65536;
        int n = barnix->read(pak_file, offset + done, d + done, chunk);
        if (n <= 0) break;
        done += (unsigned)n;
    }
    return (int)done;
#endif
}
/* opens the pack; 0 when it is there. Without it the games keep their built-in boxes and synthesized sounds. */
static int pak_open(const char *path)
{
    int n = 0; while (path[n] && n < 95) { pak_file[n] = path[n]; n++; } pak_file[n] = 0;
    unsigned char head[12];
    if (pak_raw_read(0, head, 12) != 12 || head[0] != 'B' || head[1] != 'P' || head[2] != 'A' || head[3] != 'K') return -1;
    pak_n = (int)(head[8] | head[9] << 8 | head[10] << 16 | head[11] << 24);
    if (pak_n <= 0 || pak_n > 4096) return -1;
    pak_dir = pool_alloc((unsigned)pak_n * 64);
    if (!pak_dir || pak_raw_read(12, pak_dir, (unsigned)pak_n * 64) != pak_n * 64) { pak_dir = 0; return -1; }
    return 0;
}
static const PakEntry *pak_find(const char *name)
{
    if (!pak_dir) return 0;
    int lo = 0, hi = pak_n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = 0; const char *a = name, *b = pak_dir[mid].name;
        while (*a && *a == *b) { a++; b++; }
        c = (unsigned char)*a - (unsigned char)*b;
        if (!c) return &pak_dir[mid];
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return 0;
}
static unsigned char *pak_load(const char *name, unsigned int *size)
{
    const PakEntry *e = pak_find(name); if (!e) return 0;
    unsigned char *p = pool_alloc(e->size); if (!p) return 0;
    if (pak_raw_read(e->offset, p, e->size) != (int)e->size) return 0;
    if (size) *size = e->size;
    return p;
}
static unsigned int le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24; }
static float lef(const unsigned char *p) { union { unsigned int u; float f; } c; c.u = le32(p); return c.f; }

/* ---------------------------------------------------------------- textures */
typedef struct { char name[40]; unsigned int id; } TexSlot;
static TexSlot tex_cache[96]; static int tex_n;
static unsigned int tex_tmp[512 * 512];
static unsigned int tex_get(const char *name)           /* 0 when there is no such texture */
{
    for (int i = 0; i < tex_n; i++) if (same(tex_cache[i].name, name)) return tex_cache[i].id;
    char full[80]; msg(full, sizeof(full), "t/%s.btex", name);
    const PakEntry *e = pak_find(full);
    if (!e || tex_n >= 96) return 0;
    unsigned char *buf = pak_load(full, 0);               /* the pool keeps it (small) */
    if (!buf) return 0;
    int w = buf[4] | buf[5] << 8, h = buf[6] | buf[7] << 8, flags = (int)le32(buf + 8);
    if (w * h > 512 * 512) return 0;
    const unsigned char *px = buf + 12, *al = flags & 1 ? px + w * h * 2 : 0;
    for (int i = 0; i < w * h; i++) {
        unsigned int v = px[i * 2] | px[i * 2 + 1] << 8;
        unsigned int r = (v >> 11 & 31) * 255 / 31, g = (v >> 5 & 63) * 255 / 63, b = (v & 31) * 255 / 31, a = al ? al[i] : 255;
        tex_tmp[i] = a << 24 | b << 16 | g << 8 | r;      /* GL_RGBA bytes are R, G, B, A in memory (little endian) */
    }
    unsigned int id = 0; glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, tex_tmp);
    pool_used -= (e->size + 15) & ~15U;                   /* the pixels live in GL now: give the pool back (it was the last allocation) */
    int n = 0; while (name[n] && n < 39) { tex_cache[tex_n].name[n] = name[n]; n++; } tex_cache[tex_n].name[n] = 0; tex_cache[tex_n].id = id; tex_n++;
    return id;
}

/* ---------------------------------------------------------------- models */
typedef struct { char tex[32]; unsigned int tri_start, tri_count; float rgba[4]; } MeshPartRaw;
typedef struct { float p[3], n[3], uv[2]; unsigned char j[4], w[4]; } MeshVert;
typedef struct { char name[24]; unsigned int nframes; float fps; unsigned int loop; } ClipRaw;
typedef struct {
    unsigned int nv, nt, nparts, nbones, nclips;
    float bbox[6];
    const MeshPartRaw *parts; const MeshVert *v; const unsigned short *idx; const ClipRaw *clips;
    const float *frames[24];
    unsigned int tex[16];
    float *out;                  /* skinned vertices: x y z nx ny nz per vertex (world space) */
} Mesh;
static Mesh *mesh_load(const char *name)
{
    char full[80]; msg(full, sizeof(full), "m/%s.bmsh", name);
    unsigned int size = 0; unsigned char *b = pak_load(full, &size);
    if (!b || b[0] != 'B' || b[1] != 'M') return 0;
    Mesh *m = pool_alloc(sizeof(Mesh)); if (!m) return 0;
    memset(m, 0, sizeof(*m));
    m->nv = le32(b + 4); m->nt = le32(b + 8); m->nparts = le32(b + 12); m->nbones = le32(b + 16); m->nclips = le32(b + 20);
    for (int i = 0; i < 6; i++) m->bbox[i] = lef(b + 24 + i * 4);
    unsigned char *q = b + 48;
    m->parts = (const MeshPartRaw *)q; q += m->nparts * sizeof(MeshPartRaw);
    m->v = (const MeshVert *)q; q += m->nv * sizeof(MeshVert);
    m->idx = (const unsigned short *)q; q += (m->nt * 3 * 2 + 3) & ~3U;
    m->clips = (const ClipRaw *)q; q += m->nclips * sizeof(ClipRaw);
    for (unsigned c = 0; c < m->nclips && c < 24; c++) { m->frames[c] = (const float *)q; q += (unsigned)m->clips[c].nframes * m->nbones * 48; }
    for (unsigned i = 0; i < m->nparts && i < 16; i++) m->tex[i] = m->parts[i].tex[0] ? tex_get(m->parts[i].tex) : 0;
    m->out = pool_alloc(m->nv * 24);
    return m;
}
static int mesh_clip(const Mesh *m, const char *name)
{
    for (unsigned c = 0; c < m->nclips; c++) if (same(m->clips[c].name, name)) return (int)c;
    return -1;
}
/* lighting: a callback gets the world position and normal and returns r, g, b; null means a plain sun */
typedef void (*MeshLight)(float x, float y, float z, float nx, float ny, float nz, float *rgb);
static MeshLight mesh_light_fn;
static float mesh_sun[3] = {0.4f, 0.8f, 0.45f}, mesh_ambient = 0.45f, mesh_tint[3] = {1, 1, 1};
static float mesh_alpha_cut;     /* unused: the pack textures have no cut-outs yet */
/* Draws the mesh. to_world is a 3x4 row-major matrix (model space to world space). clip < 0 draws the rest pose, t is the time in seconds. */
static void mesh_draw(Mesh *m, const float *w34, int clip, float t)
{
    if (!m) return;
    float bm[64][12];
    unsigned int nb = m->nbones < 64 ? m->nbones : 64;
    if (nb) {
        int c = clip < 0 || (unsigned)clip >= m->nclips ? 0 : clip;
        const ClipRaw *cr = &m->clips[c]; unsigned int nf = cr->nframes;
        float fpos = nf > 1 ? t * cr->fps : 0;
        if (nf > 1) { float len = (float)nf; fpos -= len * floorf(fpos / len); if (fpos >= (float)(nf - 1)) fpos = (float)(nf - 1); }
        unsigned int f0 = (unsigned)fpos, f1 = f0 + 1 < nf ? f0 + 1 : f0; float a = fpos - (float)f0;
        const float *fa = m->frames[c] + (size_t)f0 * nb * 12, *fb = m->frames[c] + (size_t)f1 * nb * 12;
        for (unsigned b = 0; b < nb; b++) {
            float local[12];
            for (int k = 0; k < 12; k++) local[k] = fa[b * 12 + k] * (1 - a) + fb[b * 12 + k] * a;
            for (int r = 0; r < 3; r++) for (int cc = 0; cc < 4; cc++) {      /* world * bone */
                float s = w34[r * 4 + 0] * local[0 * 4 + cc] + w34[r * 4 + 1] * local[1 * 4 + cc] + w34[r * 4 + 2] * local[2 * 4 + cc];
                if (cc == 3) s += w34[r * 4 + 3];
                bm[b][r * 4 + cc] = s;
            }
        }
    }
    for (unsigned i = 0; i < m->nv; i++) {
        const MeshVert *v = &m->v[i]; float *o = m->out + i * 6;
        if (nb) {
            float px = 0, py = 0, pz = 0, nx = 0, ny = 0, nz = 0;
            for (int k = 0; k < 4; k++) {
                if (!v->w[k]) continue;
                float wt = v->w[k] * (1.0f / 255.0f); const float *M = bm[v->j[k] < nb ? v->j[k] : 0];
                px += wt * (M[0] * v->p[0] + M[1] * v->p[1] + M[2] * v->p[2] + M[3]); py += wt * (M[4] * v->p[0] + M[5] * v->p[1] + M[6] * v->p[2] + M[7]); pz += wt * (M[8] * v->p[0] + M[9] * v->p[1] + M[10] * v->p[2] + M[11]);
                nx += wt * (M[0] * v->n[0] + M[1] * v->n[1] + M[2] * v->n[2]); ny += wt * (M[4] * v->n[0] + M[5] * v->n[1] + M[6] * v->n[2]); nz += wt * (M[8] * v->n[0] + M[9] * v->n[1] + M[10] * v->n[2]);
            }
            o[0] = px; o[1] = py; o[2] = pz; o[3] = nx; o[4] = ny; o[5] = nz;
        } else {
            o[0] = w34[0] * v->p[0] + w34[1] * v->p[1] + w34[2] * v->p[2] + w34[3]; o[1] = w34[4] * v->p[0] + w34[5] * v->p[1] + w34[6] * v->p[2] + w34[7]; o[2] = w34[8] * v->p[0] + w34[9] * v->p[1] + w34[10] * v->p[2] + w34[11];
            o[3] = w34[0] * v->n[0] + w34[1] * v->n[1] + w34[2] * v->n[2]; o[4] = w34[4] * v->n[0] + w34[5] * v->n[1] + w34[6] * v->n[2]; o[5] = w34[8] * v->n[0] + w34[9] * v->n[1] + w34[10] * v->n[2];
        }
        float l = sqrtf(o[3] * o[3] + o[4] * o[4] + o[5] * o[5]); if (l > 1e-6f) { o[3] /= l; o[4] /= l; o[5] /= l; }
    }
    for (unsigned pi = 0; pi < m->nparts; pi++) {
        const MeshPartRaw *p = &m->parts[pi];
        if (m->tex[pi]) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, m->tex[pi]); } else glDisable(GL_TEXTURE_2D);
        glBegin(GL_TRIANGLES);
        for (unsigned t3 = 0; t3 < p->tri_count * 3; t3++) {
            unsigned int vi = m->idx[p->tri_start * 3 + t3]; const float *o = m->out + vi * 6; const MeshVert *v = &m->v[vi];
            float rgb[3];
            if (mesh_light_fn) mesh_light_fn(o[0], o[1], o[2], o[3], o[4], o[5], rgb);
            else { float d = o[3] * mesh_sun[0] + o[4] * mesh_sun[1] + o[5] * mesh_sun[2]; float k = mesh_ambient + (d > 0 ? d : 0) * (1 - mesh_ambient); rgb[0] = rgb[1] = rgb[2] = k; }
            float r = rgb[0] * p->rgba[0] * mesh_tint[0], g = rgb[1] * p->rgba[1] * mesh_tint[1], b = rgb[2] * p->rgba[2] * mesh_tint[2];
            glColor3f(r > 1 ? 1 : r, g > 1 ? 1 : g, b > 1 ? 1 : b);
            glTexCoord2f(v->uv[0], v->uv[1]);
            glVertex3f(o[0], o[1], o[2]);
        }
        glEnd();
    }
    glDisable(GL_TEXTURE_2D);
}
/* a 3x4 matrix from a position, a yaw around Y and a uniform scale (the usual transform of a game object) */
static void mat_yaw(float *m, float x, float y, float z, float yaw, float s)
{
    float c = cosf(yaw) * s, sn = sinf(yaw) * s;
    m[0] = c; m[1] = 0; m[2] = sn; m[3] = x; m[4] = 0; m[5] = s; m[6] = 0; m[7] = y; m[8] = -sn; m[9] = 0; m[10] = c; m[11] = z;
}

/* ---------------------------------------------------------------- sounds */
typedef struct { short *pcm; unsigned int frames, rate; } Snd;
static Snd *snd_get(const char *name)
{
    static Snd table[160]; static char names[160][40]; static int n;
    for (int i = 0; i < n; i++) if (same(names[i], name)) return table[i].pcm ? &table[i] : 0;
    if (n >= 160) return 0;
    unsigned int size = 0, mark = pool_used; unsigned char *b = pak_load(name, &size);
    int idx = n++; int k = 0; while (name[k] && k < 39) { names[idx][k] = name[k]; k++; } names[idx][k] = 0;
    table[idx].pcm = 0;
    if (!b || b[0] != 'B' || b[1] != 'S') { pool_used = mark; return 0; }
    table[idx].rate = le32(b + 4); table[idx].frames = le32(b + 8);
    short *pcm = pool_alloc(table[idx].frames * 2); if (!pcm) { pool_used = mark; return 0; }
    pak_ulaw(b + 12, table[idx].frames, pcm);
    memmove(pool + mark, pcm, table[idx].frames * 2); pcm = (short *)(pool + mark);        /* keep the pcm, drop the mu-law bytes */
    pool_used = mark + ((table[idx].frames * 2 + 15) & ~15U);
    table[idx].pcm = pcm;
    return &table[idx];
}
static int snd_play_pak(const char *name, int volume, int pan)
{
    Snd *s = snd_get(name); if (!s) return -1;
    return bsnd_play(s->pcm, s->frames, s->rate, volume, pan);
}
