/* libgd resources: the asset pack, meshes, SurfaceTool, scenes, loading, files, JSON, noise, config files. */
#include <math.h>
#include <string.h>
#include "gd_eng.h"

/* ---------------------------------------------------------------- the pack */
/* Only the directory stays in memory; every entry is read from the file when it is asked for and freed by the caller
 * (a game that held the whole 18 MB pack ran out of memory on small machines). The data is XOR-whitened with a 1 KiB key. */
static unsigned char *pack_dir; static u32 pack_count, pack_off; static char pack_file[256]; static unsigned char pack_key[1024];
u32 gd_hash_path(const char *s) { u32 h = 2166136261u; for (; *s; s++) h = (h ^ (u8)*s) * 16777619u; return h; }
static int pack_read_raw(u32 pos, unsigned char *out, u32 n)    /* pos is relative to the start of the pack */
{
    if (plat_read_range(pack_file, pack_off + pos, out, n) != (int)n) return -1;
    for (u32 i = 0; i < n; i++) out[i] ^= pack_key[(pos + i) & 1023];
    return 0;
}
int res_pack_open(const char *exe)
{
    u32 size = 0;
    if (plat_file_size(exe, &size) || size < 32) return -1;
    u32 len = size; pack_off = 0;
    unsigned char tail[16];
    if (plat_read_range(exe, size - 16, tail, 16) == 16 && !memcmp(tail + 8, "BGODOTPK", 8)) { pack_off = *(u32 *)tail; len = *(u32 *)(tail + 4); }
    (void)len;
    int n = 0; while (exe[n] && n < 255) { pack_file[n] = exe[n]; n++; } pack_file[n] = 0;
    for (u32 i = 0; i < 256; i++) { u32 k = (i * 2654435761u) ^ (i << 7) ^ 0xA5A5A5A5u; memcpy(pack_key + i * 4, &k, 4); }
    unsigned char head[12];
    if (pack_read_raw(0, head, 12) || memcmp(head, "BPAK", 4)) return -1;
    pack_count = *(u32 *)(head + 8);
    if (!pack_count || pack_count > 100000) return -1;
    gd_free(pack_dir);
    pack_dir = gd_alloc(pack_count * 64 + 16);
    if (pack_read_raw(12, pack_dir, pack_count * 64)) return -1;
    return 0;
}
static const unsigned char *pack_find_entry(const char *name)
{
    for (u32 i = 0; i < pack_count; i++) { const unsigned char *e = pack_dir + 64 * i; if (!strncmp((const char *)e, name, 55)) return e; }
    return NULL;
}
static unsigned char *pack_entry(const char *name, u32 *size)      /* a fresh buffer, free it with gd_free */
{
    const unsigned char *e = pack_find_entry(name);
    if (!e) return NULL;
    u32 off = *(const u32 *)(e + 56), n = *(const u32 *)(e + 60);
    unsigned char *buf = gd_alloc(n + 16);
    if (pack_read_raw(off, buf, n)) { gd_free(buf); return NULL; }
    *size = n;
    return buf;
}
static const char kinds_order[] = "gcmtsfd";
static void pack_key_name(char kind, const char *path, char *key) { gd_snprintf(key, 64, "%c.%08x", kind, gd_hash_path(path)); }
int res_pack_has(const char *path)
{
    char key[64];
    for (int k = 0; kinds_order[k]; k++) { pack_key_name(kinds_order[k], path, key); if (pack_find_entry(key)) return 1; }
    return 0;
}
const unsigned char *res_pack_find(const char *path, u32 *size)   /* a fresh buffer: the caller frees it with gd_free */
{
    char key[64];
    for (int k = 0; kinds_order[k]; k++) { pack_key_name(kinds_order[k], path, key); unsigned char *d = pack_entry(key, size); if (d) return d; }
    return NULL;
}
static unsigned char *pack_kind(char kind, const char *path, u32 *size) { char key[64]; pack_key_name(kind, path, key); return pack_entry(key, size); }
const char *res_manifest(u32 *size) { return (const char *)pack_entry("manifest", size); }

/* ---------------------------------------------------------------- meshes */
MeshData *mesh_of(Obj *o)
{
    if (!o || !(o->fam & FAM_MESH)) return NULL;
    if (!o->nat) { MeshData *m = gd_alloc(sizeof(MeshData)); o->nat = m; if (o->ekind != (int)N_ArrayMesh && o->ekind != (int)N_ImmediateMesh) mesh_build_primitive(o); }
    return o->nat;
}
void mesh_surface_free(Surf *s) { gd_free(s->tuv); gd_free(s->tcol); gd_free(s->pos); gd_free(s->nrm); gd_free(s->uv); gd_free(s->col); gd_free(s->idx); v_drop(&s->mat); }
static void st_free_all(Obj *o);
void res_free_native(Obj *o)
{
    if (o->ekind == (int)N_SurfaceTool && o->nat) st_free_all(o);
    if (o->fam & FAM_MESH) { MeshData *m = o->nat; if (m) { for (int i = 0; i < m->ns; i++) mesh_surface_free(&m->s[i]); gd_free(m->s); gd_free(m); } }
    else if (o->nat) gd_free(o->nat);
    o->nat = NULL;
}
static Surf *mesh_add_surf(MeshData *m)
{
    if (m->ns == m->cs) { int nc = m->cs ? m->cs * 2 : 2; Surf *s = gd_alloc(nc * sizeof(Surf)); if (m->s) { memcpy(s, m->s, m->ns * sizeof(Surf)); gd_free(m->s); } m->s = s; m->cs = nc; }
    Surf *s = &m->s[m->ns++];
    memset(s, 0, sizeof *s);
    s->prim = 3;
    return s;
}
static void aabb_update(MeshData *m)
{
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (int i = 0; i < m->ns; i++) for (u32 v = 0; v < m->s[i].nv; v++) for (int k = 0; k < 3; k++) { float x = m->s[i].pos[v * 3 + k]; if (x < lo[k]) lo[k] = x; if (x > hi[k]) hi[k] = x; }
    if (!m->ns) { for (int k = 0; k < 3; k++) lo[k] = hi[k] = 0; }
    for (int k = 0; k < 3; k++) { m->aabb[k] = lo[k]; m->aabb[3 + k] = hi[k] - lo[k]; }
}
typedef struct { float *p, *n, *uv; u32 nv, cv; u32 *idx; u32 ni, ci; } Builder;
static void b_vert(Builder *b, float x, float y, float z, float nx, float ny, float nz, float u, float v)
{
    if (b->nv == b->cv) { u32 nc = b->cv ? b->cv * 2 : 64; float *p = gd_alloc(nc * 12), *n = gd_alloc(nc * 12), *t = gd_alloc(nc * 8); if (b->p) { memcpy(p, b->p, b->nv * 12); memcpy(n, b->n, b->nv * 12); memcpy(t, b->uv, b->nv * 8); gd_free(b->p); gd_free(b->n); gd_free(b->uv); } b->p = p; b->n = n; b->uv = t; b->cv = nc; }
    u32 i = b->nv++;
    b->p[i * 3] = x; b->p[i * 3 + 1] = y; b->p[i * 3 + 2] = z; b->n[i * 3] = nx; b->n[i * 3 + 1] = ny; b->n[i * 3 + 2] = nz; b->uv[i * 2] = u; b->uv[i * 2 + 1] = v;
}
static void b_tri(Builder *b, u32 a, u32 c, u32 d)
{
    if (b->ni + 3 > b->ci) { u32 nc = b->ci ? b->ci * 2 : 96; u32 *x = gd_alloc(nc * 4); if (b->idx) { memcpy(x, b->idx, b->ni * 4); gd_free(b->idx); } b->idx = x; b->ci = nc; }
    b->idx[b->ni++] = a; b->idx[b->ni++] = c; b->idx[b->ni++] = d;
}
static void b_quad(Builder *b, u32 a, u32 c, u32 d, u32 e) { b_tri(b, a, c, d); b_tri(b, a, d, e); }
static void builder_to_surf(Builder *b, Surf *s) { s->pos = b->p; s->nrm = b->n; s->uv = b->uv; s->nv = b->nv; s->idx = b->idx; s->ni = b->ni; s->prim = 3; }
static void v3prop(Obj *o, u32 name, float *out, float d0, float d1, float d2)
{
    Var *p = prop(o, name);
    if (p && p->t == T_VEC3) { out[0] = p->u.v[0]; out[1] = p->u.v[1]; out[2] = p->u.v[2]; } else { out[0] = d0; out[1] = d1; out[2] = d2; }
}
void mesh_build_primitive(Obj *o)
{
    MeshData *m = o->nat;
    Builder b = {0};
    Surf *s = mesh_add_surf(m);
    switch (o->ekind) {
    case N_BoxMesh: {
        float sz[3]; v3prop(o, N_size, sz, 1, 1, 1);
        float hx = sz[0] / 2, hy = sz[1] / 2, hz = sz[2] / 2;
        static const float F[6][4][3] = { {{1,-1,-1},{1,1,-1},{1,1,1},{1,-1,1}}, {{-1,-1,1},{-1,1,1},{-1,1,-1},{-1,-1,-1}}, {{-1,1,-1},{-1,1,1},{1,1,1},{1,1,-1}},
                                          {{-1,-1,1},{-1,-1,-1},{1,-1,-1},{1,-1,1}}, {{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}}, {{1,-1,-1},{-1,-1,-1},{-1,1,-1},{1,1,-1}} };
        static const float NRM[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        for (int f = 0; f < 6; f++) {
            u32 base = b.nv;
            for (int k = 0; k < 4; k++) b_vert(&b, F[f][k][0] * hx, F[f][k][1] * hy, F[f][k][2] * hz, NRM[f][0], NRM[f][1], NRM[f][2], (k == 1 || k == 2) ? 1.f : 0.f, (k >= 2) ? 0.f : 1.f);
            b_quad(&b, base, base + 1, base + 2, base + 3);
        }
        break; }
    case N_PlaneMesh: case N_QuadMesh: {
        Var *p = prop(o, N_size); float w = 2, h = 2;
        if (o->ekind == (int)N_QuadMesh) w = h = 1;
        if (p && p->t == T_VEC2) { w = p->u.v[0]; h = p->u.v[1]; }
        int sw = (int)propi(o, N_subdivide_width, 0) + 1, sd = (int)propi(o, N_subdivide_depth, 0) + 1;
        if (o->ekind == (int)N_QuadMesh) { sw = sd = 1; }
        for (int j = 0; j <= sd; j++) for (int i = 0; i <= sw; i++) {
            float fx = (float)i / sw, fz = (float)j / sd;
            if (o->ekind == (int)N_QuadMesh) b_vert(&b, (fx - 0.5f) * w, (0.5f - fz) * h, 0, 0, 0, 1, fx, fz);
            else b_vert(&b, (fx - 0.5f) * w, 0, (fz - 0.5f) * h, 0, 1, 0, fx, fz);
        }
        for (int j = 0; j < sd; j++) for (int i = 0; i < sw; i++) {
            u32 a = (u32)(j * (sw + 1) + i), c = a + 1, d = a + (u32)sw + 2, e = a + (u32)sw + 1;
            if (o->ekind == (int)N_QuadMesh) b_quad(&b, a, e, d, c); else b_quad(&b, a, c, d, e);
        }
        break; }
    case N_CylinderMesh: case N_CapsuleMesh: case N_PrismMesh: {
        float rt = (float)propf(o, N_top_radius, 0.5), rb = (float)propf(o, N_bottom_radius, 0.5), h = (float)propf(o, N_height, 2);
        if (o->ekind == (int)N_CapsuleMesh) { rt = rb = (float)propf(o, N_radius, 0.5); h = (float)propf(o, N_height, 2); }
        int seg = (int)propi(o, N_radial_segments, 24); if (seg < 3) seg = 3;
        if (o->ekind == (int)N_PrismMesh) seg = 3;
        for (int i = 0; i <= seg; i++) {
            float a = (float)i / seg * 6.2831853f, cx = cosf(a), sz = sinf(a);
            float ny = (rb - rt) / (h ? h : 1);
            b_vert(&b, cx * rt, h / 2, sz * rt, cx, ny, sz, (float)i / seg, 0);
            b_vert(&b, cx * rb, -h / 2, sz * rb, cx, ny, sz, (float)i / seg, 1);
        }
        for (int i = 0; i < seg; i++) { u32 a = (u32)i * 2; b_quad(&b, a, a + 1, a + 3, a + 2); }
        u32 ct = b.nv; b_vert(&b, 0, h / 2, 0, 0, 1, 0, .5f, .5f);
        u32 cb = b.nv; b_vert(&b, 0, -h / 2, 0, 0, -1, 0, .5f, .5f);
        u32 rt0 = b.nv;
        for (int i = 0; i <= seg; i++) { float a = (float)i / seg * 6.2831853f; b_vert(&b, cosf(a) * rt, h / 2, sinf(a) * rt, 0, 1, 0, .5f + cosf(a) / 2, .5f + sinf(a) / 2); }
        u32 rb0 = b.nv;
        for (int i = 0; i <= seg; i++) { float a = (float)i / seg * 6.2831853f; b_vert(&b, cosf(a) * rb, -h / 2, sinf(a) * rb, 0, -1, 0, .5f + cosf(a) / 2, .5f + sinf(a) / 2); }
        for (int i = 0; i < seg; i++) { b_tri(&b, ct, rt0 + (u32)i + 1, rt0 + (u32)i); b_tri(&b, cb, rb0 + (u32)i, rb0 + (u32)i + 1); }
        break; }
    case N_SphereMesh: case N_TorusMesh: {
        int seg = (int)propi(o, N_radial_segments, 24), rings = (int)propi(o, N_rings, 12);
        if (seg < 3) seg = 3; if (rings < 2) rings = 2;
        if (o->ekind == (int)N_SphereMesh) {
            float r = (float)propf(o, N_radius, 0.5), h = (float)propf(o, N_height, r * 2);
            for (int j = 0; j <= rings; j++) { float v = (float)j / rings, th = v * 3.14159265f; for (int i = 0; i <= seg; i++) { float u = (float)i / seg, ph = u * 6.2831853f; float x = sinf(th) * cosf(ph), y = cosf(th), z = sinf(th) * sinf(ph); b_vert(&b, x * r, y * h / 2, z * r, x, y, z, u, v); } }
            for (int j = 0; j < rings; j++) for (int i = 0; i < seg; i++) { u32 a = (u32)(j * (seg + 1) + i); b_quad(&b, a, a + (u32)seg + 1, a + (u32)seg + 2, a + 1); }
        } else {
            float ri = (float)propf(o, N_inner_radius, 0.5), ro = (float)propf(o, N_outer_radius, 1.0), rr = (ro - ri) / 2, rc = ri + rr;
            for (int j = 0; j <= rings; j++) { float v = (float)j / rings, th = v * 6.2831853f; for (int i = 0; i <= seg; i++) { float u = (float)i / seg, ph = u * 6.2831853f; float cx = cosf(ph), sz = sinf(ph); b_vert(&b, (rc + rr * cosf(th)) * cx, rr * sinf(th), (rc + rr * cosf(th)) * sz, cosf(th) * cx, sinf(th), cosf(th) * sz, u, v); } }
            for (int j = 0; j < rings; j++) for (int i = 0; i < seg; i++) { u32 a = (u32)(j * (seg + 1) + i); b_quad(&b, a, a + 1, a + (u32)seg + 2, a + (u32)seg + 1); }
        }
        break; }
    default: break;
    }
    builder_to_surf(&b, s);
    Var *mat = prop(o, N_material); if (mat) s->mat = v_dup(*mat);
    aabb_update(m);
}

/* ---------------------------------------------------------------- SurfaceTool */
typedef struct ST {
    int prim; float *p, *n, *uv, *c; int *smooth; u32 nv, cv; u32 *idx; u32 ni, ci;
    float cn[3], cuv[2], cc[4]; int csmooth; int has_n, has_uv, has_c; Var mat;
} ST;
static void st_clear(struct ST *s);
static void st_free_all(Obj *o) { st_clear(o->nat); }
static ST *st_of(Obj *o) { if (!o->nat) o->nat = gd_alloc(sizeof(ST)); ST *s = o->nat; return s; }
static void st_clear(ST *s)
{
    gd_free(s->p); gd_free(s->n); gd_free(s->uv); gd_free(s->c); gd_free(s->smooth); gd_free(s->idx); v_drop(&s->mat);
    memset(s, 0, sizeof *s);
    s->cc[0] = s->cc[1] = s->cc[2] = s->cc[3] = 1;
}
static void st_add(ST *s, const float *v)
{
    if (s->nv == s->cv) {
        u32 nc = s->cv ? s->cv * 2 : 256;
        float *p = gd_alloc(nc * 12), *n = gd_alloc(nc * 12), *t = gd_alloc(nc * 8), *c = gd_alloc(nc * 16); int *sm = gd_alloc(nc * 4);
        if (s->p) { memcpy(p, s->p, s->nv * 12); memcpy(n, s->n, s->nv * 12); memcpy(t, s->uv, s->nv * 8); memcpy(c, s->c, s->nv * 16); memcpy(sm, s->smooth, s->nv * 4); gd_free(s->p); gd_free(s->n); gd_free(s->uv); gd_free(s->c); gd_free(s->smooth); }
        s->p = p; s->n = n; s->uv = t; s->c = c; s->smooth = sm; s->cv = nc;
    }
    u32 i = s->nv++;
    memcpy(&s->p[i * 3], v, 12); memcpy(&s->n[i * 3], s->cn, 12); memcpy(&s->uv[i * 2], s->cuv, 8); memcpy(&s->c[i * 4], s->cc, 16); s->smooth[i] = s->csmooth;
}
static void st_normals(ST *s, int flip)
{
    if (s->prim != 3) return;
    u32 count = s->ni ? s->ni : s->nv;
    for (u32 i = 0; i < s->nv; i++) { s->n[i * 3] = s->n[i * 3 + 1] = s->n[i * 3 + 2] = 0; }
    float *acc = gd_alloc(s->nv * 12 + 12);
    /* face normals accumulated per vertex; smooth vertices share through a position dictionary */
    Dict *pos = dict_new();
    for (u32 t = 0; t + 2 < count; t += 3) {
        u32 a = s->ni ? s->idx[t] : t, b = s->ni ? s->idx[t + 1] : t + 1, c = s->ni ? s->idx[t + 2] : t + 2;
        float *pa = &s->p[a * 3], *pb = &s->p[b * 3], *pc = &s->p[c * 3];
        float e1[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] }, e2[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
        float nn[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
        u32 vs[3] = { a, b, c };
        for (int k = 0; k < 3; k++) {
            u32 v = vs[k];
            if (s->smooth[v] < 0) { for (int q = 0; q < 3; q++) acc[v * 3 + q] += nn[q]; continue; }
            Var key = v_vec3(s->p[v * 3], s->p[v * 3 + 1], s->p[v * 3 + 2]);
            Var *e = dict_find(pos, key);
            if (!e) { Var id = v_int(v); dict_set(pos, key, id); e = dict_find(pos, key); }
            u32 rep = (u32)e->u.i;
            for (int q = 0; q < 3; q++) acc[rep * 3 + q] += nn[q];
        }
    }
    for (u32 v = 0; v < s->nv; v++) {
        u32 src = v;
        if (s->smooth[v] >= 0) { Var key = v_vec3(s->p[v * 3], s->p[v * 3 + 1], s->p[v * 3 + 2]); Var *e = dict_find(pos, key); if (e) src = (u32)e->u.i; }
        float *a = &acc[src * 3]; float l = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (l > 0) { float k = (flip ? -1.f : 1.f) / l; s->n[v * 3] = a[0] * k; s->n[v * 3 + 1] = a[1] * k; s->n[v * 3 + 2] = a[2] * k; }
    }
    Var dv = {T_DICT, {0}}; dv.u.p = pos; v_drop(&dv);
    gd_free(acc);
}
static Var st_commit(ST *s, Var existing)
{
    Obj *mo;
    Var mv;
    if (existing.t == T_OBJ) { mv = v_dup(existing); mo = mv.u.p; }
    else { Obj *o = nd_new(N_ArrayMesh); mo = o; mv = v_obj(o); }
    MeshData *m = mesh_of(mo);
    Surf *sf = mesh_add_surf(m);
    sf->prim = s->prim;
    sf->nv = s->nv; sf->pos = gd_alloc(s->nv * 12 + 4); sf->nrm = gd_alloc(s->nv * 12 + 4); sf->uv = gd_alloc(s->nv * 8 + 4); sf->col = gd_alloc(s->nv * 16 + 4);
    memcpy(sf->pos, s->p, s->nv * 12); memcpy(sf->nrm, s->n, s->nv * 12); memcpy(sf->uv, s->uv, s->nv * 8); memcpy(sf->col, s->c, s->nv * 16);
    if (s->ni) { sf->idx = gd_alloc(s->ni * 4); memcpy(sf->idx, s->idx, s->ni * 4); sf->ni = s->ni; }
    sf->mat = v_dup(s->mat);
    if (!s->has_c) { gd_free(sf->col); sf->col = NULL; }
    aabb_update(m);
    return mv;
}

/* ---------------------------------------------------------------- array mesh from arrays */
static void surf_from_arrays(MeshData *m, int prim, Arr *arrays)
{
    Surf *s = mesh_add_surf(m);
    s->prim = prim;
    Arr *pv = arrays->n > 0 && arrays->a[0].t == T_ARRAY ? arrays->a[0].u.p : NULL;
    if (!pv) return;
    s->nv = pv->n;
    s->pos = gd_alloc(s->nv * 12 + 4);
    for (u32 i = 0; i < s->nv; i++) { Var v = pv->a[i]; s->pos[i * 3] = v.u.v[0]; s->pos[i * 3 + 1] = v.u.v[1]; s->pos[i * 3 + 2] = v.u.v[2]; }
    Arr *nv = arrays->n > 1 && arrays->a[1].t == T_ARRAY ? arrays->a[1].u.p : NULL;
    s->nrm = gd_alloc(s->nv * 12 + 4);
    if (nv && nv->n == s->nv) for (u32 i = 0; i < s->nv; i++) { Var v = nv->a[i]; s->nrm[i * 3] = v.u.v[0]; s->nrm[i * 3 + 1] = v.u.v[1]; s->nrm[i * 3 + 2] = v.u.v[2]; }
    else for (u32 i = 0; i < s->nv; i++) s->nrm[i * 3 + 1] = 1;
    Arr *cv = arrays->n > 3 && arrays->a[3].t == T_ARRAY ? arrays->a[3].u.p : NULL;
    if (cv && cv->n == s->nv) { s->col = gd_alloc(s->nv * 16 + 4); for (u32 i = 0; i < s->nv; i++) memcpy(&s->col[i * 4], cv->a[i].u.v, 16); }
    Arr *uv = arrays->n > 4 && arrays->a[4].t == T_ARRAY ? arrays->a[4].u.p : NULL;
    s->uv = gd_alloc(s->nv * 8 + 4);
    if (uv && uv->n == s->nv) for (u32 i = 0; i < s->nv; i++) { s->uv[i * 2] = uv->a[i].u.v[0]; s->uv[i * 2 + 1] = uv->a[i].u.v[1]; }
    Arr *ix = arrays->n > 12 && arrays->a[12].t == T_ARRAY ? arrays->a[12].u.p : NULL;
    if (ix && ix->n) { s->ni = ix->n; s->idx = gd_alloc(s->ni * 4); for (u32 i = 0; i < ix->n; i++) s->idx[i] = (u32)v_toint(ix->a[i]); }
}

/* ---------------------------------------------------------------- baked meshes and textures from the pack */
static Obj *make_material(float r, float g, float b, float a, Var tex)
{
    Obj *m = nd_new(N_StandardMaterial3D);
    prop_set(m, N_albedo_color, v_color(r, g, b, a));
    if (tex.t == T_OBJ) prop_set(m, N_albedo_texture, tex);
    return m;
}
static Var load_texture(const char *path);
static Var load_bmsh(const unsigned char *d, u32 size, const char *path)
{
    (void)size;
    if (memcmp(d, "BMSH", 4)) return V_NIL;
    const u32 *h = (const u32 *)(d + 4);
    u32 nv = h[0], nt = h[1], np = h[2];
    const float *bb = (const float *)(d + 24);
    const unsigned char *parts = d + 48, *verts = parts + 56 * np, *idx = verts + 40 * nv;
    Obj *mo = nd_new(N_ArrayMesh);
    Var mv = v_obj(mo);
    MeshData *m = mesh_of(mo);
    (void)nt;
    for (u32 p = 0; p < np; p++) {
        const unsigned char *pp = parts + 56 * p;
        u32 ts = *(const u32 *)(pp + 32), tc = *(const u32 *)(pp + 36);
        const float *rgba = (const float *)(pp + 40);
        Surf *s = mesh_add_surf(m);
        s->nv = tc * 3; s->pos = gd_alloc(s->nv * 12 + 4); s->nrm = gd_alloc(s->nv * 12 + 4); s->uv = gd_alloc(s->nv * 8 + 4);
        const unsigned short *ix = (const unsigned short *)idx;
        for (u32 t = 0; t < tc * 3; t++) {
            const float *v = (const float *)(verts + 40 * ix[ts * 3 + t]);
            memcpy(&s->pos[t * 3], v, 12); memcpy(&s->nrm[t * 3], v + 3, 12); memcpy(&s->uv[t * 2], v + 6, 8);
        }
        Var tex = V_NIL;
        if (pp[0] && pp[0] != '@') { char tp[64]; gd_snprintf(tp, sizeof tp, "%s#%s", path, (const char *)pp); tex = load_texture(tp); }
        Obj *mat = make_material(rgba[0], rgba[1], rgba[2], rgba[3], tex);
        if (pp[0] == '@') { Var nm = v_str((const char *)pp + 1); prop_set(mat, N_resource_name, nm); v_drop(&nm); }
        s->mat = v_obj(mat);
        v_drop(&tex);
    }
    for (int i = 0; i < 6; i++) m->aabb[i] = bb[i];
    for (int k = 0; k < 3; k++) m->aabb[3 + k] = bb[3 + k] - bb[k];
    return mv;
}
static Var load_texture(const char *path)
{
    u32 size; const unsigned char *d = pack_kind('t', path, &size);
    if (!d || memcmp(d, "BTEX", 4)) return V_NIL;
    Obj *o = nd_new(N_ImageTexture);
    unsigned w = *(const unsigned short *)(d + 4), h = *(const unsigned short *)(d + 6), flags = *(const u32 *)(d + 8);
    const unsigned short *px = (const unsigned short *)(d + 12);
    const unsigned char *al = flags & 1 ? d + 12 + w * h * 2 : NULL;
    u32 *rgba = gd_alloc(w * h * 4 + 4);
    for (u32 i = 0; i < w * h; i++) {
        unsigned c = px[i], r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
        rgba[i] = ((al ? al[i] : 255u) << 24) | ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    }
    o->nat = rgba;
    prop_set(o, N_width, v_int(w)); prop_set(o, N_height, v_int(h)); prop_set(o, N__rgba, v_int((i64)(size_t)rgba)); prop_set(o, N__from_pack, v_bool(1));
    gd_free((void *)d);
    return v_obj(o);
}
static Var load_sound(const char *path)
{
    u32 size; const unsigned char *d = pack_kind('s', path, &size);
    if (!d || memcmp(d, "BSND", 4)) return V_NIL;
    u32 rate = *(const u32 *)(d + 4), frames = *(const u32 *)(d + 8);
    short *pcm = gd_alloc(frames * 2 + 4);
    for (u32 i = 0; i < frames; i++) {   /* mu-law decode */
        unsigned u = ~d[12 + i] & 0xff; int sign = u & 0x80, e = (u >> 4) & 7, mant = u & 15;
        int v = (((mant << 3) + 0x84) << e) - 0x84;
        pcm[i] = (short)(sign ? -v : v);
    }
    Obj *o = nd_new(N_AudioStreamWAV);
    o->nat = pcm;
    prop_set(o, N_mix_rate, v_int(rate)); prop_set(o, N__frames, v_int(frames)); prop_set(o, N__pcm, v_int((i64)(size_t)pcm)); prop_set(o, N_stereo, v_bool(0));
    gd_free((void *)d);
    return v_obj(o);
}
Var res_load(const char *path)
{
    static Dict *cache;
    if (!cache) cache = dict_new();
    Var key = v_str(path);
    Var *hit = dict_find(cache, key);
    if (hit) { Var r = v_dup(*hit); v_drop(&key); return r; }
    Var res = V_NIL;
    u32 len = (u32)strlen(path);
    const char *ext = path + len; while (ext > path && *ext != '.') ext--;
    u32 size;
    if (!strcmp(ext, ".gd")) { ClassDef *c = gd_class_by_path(path); if (c) { res.t = T_TYPE; res.u.i = c->name; } }
    else if (strstr(path, ".glb#") || strstr(path, ".gltf#")) {   /* one node of a split model: its mesh */
        const unsigned char *d = pack_kind('m', path, &size);
        if (d) { char base[200]; u32 bl = (u32)(strstr(path, "#") - path); if (bl > 199) bl = 199; memcpy(base, path, bl); base[bl] = 0; res = load_bmsh(d, size, base); gd_free((void *)d); }
    }
    else if ((!strcmp(ext, ".glb") || !strcmp(ext, ".gltf")) && pack_kind('c', path, &size)) {
        const unsigned char *d = pack_kind('c', path, &size);
        Obj *ps = nd_new(N_PackedScene); ps->is_res = 1; prop_set(ps, N__scene, v_strn((const char *)d, size)); prop_set(ps, N__glb, v_str(path)); res = v_obj(ps); gd_free((void *)d);
    }
    else if (!strcmp(ext, ".glb") || !strcmp(ext, ".gltf")) {
        const unsigned char *d = pack_kind('m', path, &size);
        if (d) { Var mesh = load_bmsh(d, size, path); gd_free((void *)d); Obj *ps = nd_new(N_PackedScene); ps->is_res = 1; prop_set(ps, N__mesh, mesh); prop_set(ps, N__glb, v_str(path)); res = v_obj(ps); v_drop(&mesh); }
    }
    else if (!strcmp(ext, ".tscn")) { const unsigned char *d = pack_kind('c', path, &size); if (d) { Obj *ps = nd_new(N_PackedScene); ps->is_res = 1; prop_set(ps, N__scene, v_strn((const char *)d, size)); prop_set(ps, N__glb, v_str(path)); res = v_obj(ps); gd_free((void *)d); } }
    else if (!strcmp(ext, ".wav") || !strcmp(ext, ".ogg") || !strcmp(ext, ".mp3")) res = load_sound(path);
    else if (!strcmp(ext, ".png") || !strcmp(ext, ".jpg") || !strcmp(ext, ".jpeg") || !strcmp(ext, ".webp")) res = load_texture(path);
    else if (!strcmp(ext, ".ttf") || !strcmp(ext, ".otf")) { Obj *f = nd_new(N_FontFile); res = v_obj(f); }
    else if (!strcmp(ext, ".gdshader")) { Obj *f = nd_new(N_Shader); f->is_res = 1; prop_set(f, N__path, v_str(path)); res = v_obj(f); }
    else if (!strcmp(ext, ".tres") || !strcmp(ext, ".res")) { Obj *f = nd_new(N_Resource); res = v_obj(f); }
    if (res.t == T_NIL) gd_printf("load: cannot load %s\n", path);
    else dict_set(cache, key, res);
    v_drop(&key);
    return res;
}

/* ---------------------------------------------------------------- scenes */
static void set_node_props(Obj *o, Nd *n, int from)
{
    for (int i = from; i < n->nk; i++) {
        Nd *s = n->k[i];
        if (s->op != 28 && 0) {}
        Var v = gd_eval_const(s->k[0]);
        Var ov = v_obj(o);
        gd_set_prop(ov, (u32)s->a, v);
        v_drop(&v); v_drop(&ov);
    }
}
Var res_load_scene(Obj *ps)
{
    Var *glb = prop(ps, N__mesh);
    if (glb && glb->t == T_OBJ) {   /* a baked model: Node3D with one MeshInstance3D */
        Obj *root = nd_new(N_Node3D); Var rv = v_obj(root);
        const char *p = props(ps, N__glb, "model"); const char *base = p; for (const char *q = p; *q; q++) if (*q == '/') base = q + 1;
        NDOF(root)->name = intern(base);
        Obj *mi = nd_new(N_MeshInstance3D);
        prop_set(mi, N_mesh, *glb);
        NDOF(mi)->name = intern("mesh");
        nd_add_child(root, mi);
        return rv;
    }
    Var *sc = prop(ps, N__scene);
    if (!sc) return V_NIL;
    Str *text = sc->u.p;
    Nd *scene = gd_read_sexpr(text->s, text->len, "scene");
    Obj *objs[512]; int no = 0;
    Var result = V_NIL;
    for (int i = 0; i < scene->nk && no < 512; i++) {
        Nd *n = scene->k[i];   /* (node "Name" "Type" (plus parent) (str "script") (set ..)...) */
        int parent = n->k[0]->a;
        const char *script = ((Str *)n->k[1]->cv.u.p)->s;
        Obj *o = NULL;
        if (script[0]) { ClassDef *c = gd_class_by_path(script); if (c) { Var iv = gd_instantiate(c, NULL, 0); o = iv.u.p; o->h.rc++; v_drop(&iv); o->h.rc--; } }
        if (!o) o = nd_new((u32)n->b);
        NDOF(o)->name = (u32)n->a;
        objs[no++] = o;
        o->h.rc++;   /* the scene builder's reference */
        if (parent >= 0 && parent < no - 1) nd_add_child(objs[parent], o);
        set_node_props(o, n, 2);
        if (i == 0) result = v_obj(o);
    }
    for (int i = 0; i < no; i++) { Var d = {T_OBJ, {0}}; d.u.p = objs[i]; v_drop(&d); }
    return result;
}
Var res_duplicate_node(Obj *o)
{
    Obj *c = o->cls ? gd_instantiate(o->cls, NULL, 0).u.p : nd_new((u32)o->ekind);
    if (o->cls) c->h.rc--;   /* gd_instantiate returned an owned Var; adopt it */
    Var cv = v_obj(c);
    if (o->cls) c->h.rc--;
    ND *a = NDOF(o), *b = NDOF(c);
    b->name = a->name; memcpy(b->tf, a->tf, 48); b->visible = a->visible;
    if (o->meta) { int it = 0; Var *k, *v; while (dict_next(o->meta, &it, &k, &v)) prop_set(c, (u32)k->u.i, *v); }
    for (int i = 0; i < a->nkids; i++) { Var kv = res_duplicate_node(a->kids[i]); nd_add_child(c, kv.u.p); v_drop(&kv); }
    if (o->cls) c->h.rc++;
    return cv;
}

/* ---------------------------------------------------------------- JSON */
static void json_out(Var v, char **buf, u32 *len, u32 *cap, int indent, int depth)
{
    #define PUT(s, n) do { u32 nn = (n); if (*len + nn + 1 > *cap) { u32 nc = *cap ? *cap * 2 : 256; while (nc < *len + nn + 1) nc *= 2; char *nb = gd_alloc(nc); if (*buf) { memcpy(nb, *buf, *len); gd_free(*buf); } *buf = nb; *cap = nc; } memcpy(*buf + *len, (s), nn); *len += nn; } while (0)
    char t[64];
    switch (v.t) {
    case T_NIL: PUT("null", 4); return;
    case T_BOOL: if (v.u.i) PUT("true", 4); else PUT("false", 5); return;
    case T_INT: PUT(t, (u32)gd_snprintf(t, sizeof t, "%lld", (long long)v.u.i)); return;
    case T_FLOAT: PUT(t, (u32)gd_fmt_double(t, v.u.f)); return;
    case T_STR: { PUT("\"", 1); Str *s = v.u.p; for (u32 i = 0; i < s->len; i++) { char c = s->s[i]; if (c == '"' || c == '\\') { PUT("\\", 1); PUT(&c, 1); } else if (c == '\n') PUT("\\n", 2); else if (c == '\t') PUT("\\t", 2); else if ((u8)c < 32) {} else PUT(&c, 1); } PUT("\"", 1); return; }
    case T_ARRAY: { Arr *a = v.u.p; PUT("[", 1); for (u32 i = 0; i < a->n; i++) { if (i) PUT(",", 1); if (indent) { PUT("\n", 1); for (int k = 0; k < (depth + 1) * indent; k++) PUT(" ", 1); } json_out(a->a[i], buf, len, cap, indent, depth + 1); } if (indent && a->n) { PUT("\n", 1); for (int k = 0; k < depth * indent; k++) PUT(" ", 1); } PUT("]", 1); return; }
    case T_DICT: { Dict *d = v.u.p; PUT("{", 1); int it = 0, first = 1; Var *k, *x; while (dict_next(d, &it, &k, &x)) { if (!first) PUT(",", 1); first = 0; if (indent) { PUT("\n", 1); for (int q = 0; q < (depth + 1) * indent; q++) PUT(" ", 1); } Var ks = v_tostr(*k); json_out(ks, buf, len, cap, 0, 0); v_drop(&ks); PUT(indent ? ": " : ":", indent ? 2 : 1); json_out(*x, buf, len, cap, indent, depth + 1); } if (indent && d->n) { PUT("\n", 1); for (int q = 0; q < depth * indent; q++) PUT(" ", 1); } PUT("}", 1); return; }
    case T_VEC2: case T_VEC3: case T_COLOR: case T_VEC2I: case T_VEC3I: { Var s = v_tostr(v); json_out(s, buf, len, cap, 0, 0); v_drop(&s); return; }
    }
    PUT("null", 4);
    #undef PUT
}
static Var json_parse(const char **pp, int *ok)
{
    const char *p = *pp;
    while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++;
    Var r = V_NIL;
    if (*p == '{') {
        p++; r = v_dict();
        for (;;) {
            while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r' || *p == ',') p++;
            if (*p == '}') { p++; break; }
            if (*p != '"') { *ok = 0; break; }
            Var k = json_parse(&p, ok);
            while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++;
            if (*p != ':') { *ok = 0; v_drop(&k); break; }
            p++;
            Var v = json_parse(&p, ok);
            dict_set(r.u.p, k, v); v_drop(&k); v_drop(&v);
            if (!*ok) break;
        }
    } else if (*p == '[') {
        p++; r = v_array();
        for (;;) {
            while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r' || *p == ',') p++;
            if (*p == ']') { p++; break; }
            if (!*p) { *ok = 0; break; }
            Var v = json_parse(&p, ok); arr_push(r.u.p, v); v_drop(&v);
            if (!*ok) break;
        }
    } else if (*p == '"') {
        p++; char *b = gd_alloc(4096); u32 n = 0;
        while (*p && *p != '"' && n < 4090) { if (*p == '\\') { p++; char c = *p++; b[n++] = c == 'n' ? '\n' : c == 't' ? '\t' : c; } else b[n++] = *p++; }
        if (*p == '"') p++;
        r = v_strn(b, n); gd_free(b);
    } else if (!strncmp(p, "true", 4)) { r = v_bool(1); p += 4; }
    else if (!strncmp(p, "false", 5)) { r = v_bool(0); p += 5; }
    else if (!strncmp(p, "null", 4)) { r = V_NIL; p += 4; }
    else if (*p == '-' || (*p >= '0' && *p <= '9')) {
        const char *s = p; int fl = 0; if (*p == '-') p++;
        while ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-') { if (*p == '.' || *p == 'e' || *p == 'E') fl = 1; p++; }
        Var sv = v_strn(s, (u32)(p - s)); Var a[1] = { sv };
        if (fl) bi_construct(N_float, a, 1, &r); else r = v_int(v_toint(sv));
        v_drop(&sv);
    } else *ok = 0;
    *pp = p;
    return r;
}

/* ---------------------------------------------------------------- noise */
static float hash2(int x, int y, int seed) { u32 h = (u32)x * 374761393u + (u32)y * 668265263u + (u32)seed * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16; return (float)(h & 0xffff) / 32767.5f - 1.f; }
static float smooth(float t) { return t * t * (3 - 2 * t); }
static float noise2(float x, float y, int seed)
{
    int xi = (int)floorf(x), yi = (int)floorf(y); float fx = x - xi, fy = y - yi, u = smooth(fx), v = smooth(fy);
    float a = hash2(xi, yi, seed), b = hash2(xi + 1, yi, seed), c = hash2(xi, yi + 1, seed), d = hash2(xi + 1, yi + 1, seed);
    return (a + (b - a) * u) + ((c + (d - c) * u) - (a + (b - a) * u)) * v;
}
static float fbm(Obj *o, float x, float y, float z)
{
    int seed = (int)propi(o, N_seed, 0), oct = (int)propi(o, N_fractal_octaves, 5);
    float f = (float)propf(o, N_frequency, 0.01), gain = (float)propf(o, N_fractal_gain, 0.5), lac = (float)propf(o, N_fractal_lacunarity, 2.0), amp = 1, sum = 0, norm = 0;
    if (propi(o, N_fractal_type, 1) == 0) oct = 1;
    x *= f; y *= f; z *= f;
    for (int i = 0; i < oct; i++) { sum += amp * (noise2(x + z * 0.7f, y - z * 0.3f, seed + i)); norm += amp; amp *= gain; x *= lac; y *= lac; z *= lac; }
    return norm > 0 ? sum / norm : 0;
}

/* ---------------------------------------------------------------- config files and file access */
static Var cfg_data(Obj *o) { Var *p = prop(o, N__cfg); if (!p) { Var d = v_dict(); prop_set(o, N__cfg, d); v_drop(&d); p = prop(o, N__cfg); } return *p; }
static void cfg_save(Obj *o, const char *path)
{
    Var d = cfg_data(o); char *buf = gd_alloc(1 << 16); u32 n = 0;
    int it = 0; Var *k, *v;
    while (dict_next(d.u.p, &it, &k, &v) && n < 60000) {
        n += (u32)gd_snprintf(buf + n, 65536 - n, "[%s]\n\n", v_cstr(k));
        int i2 = 0; Var *kk, *vv;
        while (dict_next(v->u.p, &i2, &kk, &vv) && n < 60000) {
            char *jb = NULL; u32 jl = 0, jc = 0; json_out(*vv, &jb, &jl, &jc, 0, 0);
            n += (u32)gd_snprintf(buf + n, 65536 - n, "%s=%s\n", v_cstr(kk), jb ? jb : "null"); gd_free(jb);
        }
        buf[n++] = '\n';
    }
    plat_write_file(path, buf, n);
    gd_free(buf);
}
static int cfg_load(Obj *o, const char *path)
{
    unsigned char *data; u32 size;
    if (plat_read_file(path, &data, &size)) return 1;
    Var d = cfg_data(o); dict_clear(d.u.p);
    char sec[128] = "";
    const char *p = (const char *)data, *end = p + size;
    while (p < end) {
        const char *e = p; while (e < end && *e != '\n') e++;
        if (*p == '[') { u32 l = (u32)(e - p - 2); if (l > 127) l = 127; memcpy(sec, p + 1, l); sec[l] = 0; }
        else if (*p != ';' && e > p) {
            const char *eq = p; while (eq < e && *eq != '=') eq++;
            if (eq < e) {
                Var key = v_strn(p, (u32)(eq - p)); char *vb = gd_alloc((u32)(e - eq) + 1); memcpy(vb, eq + 1, (u32)(e - eq - 1)); vb[e - eq - 1] = 0;
                const char *vp = vb; int ok = 1; Var val = json_parse(&vp, &ok);
                Var sk = v_str(sec); Var *sd = dict_find(d.u.p, sk); if (!sd) { Var nd = v_dict(); dict_set(d.u.p, sk, nd); v_drop(&nd); sd = dict_find(d.u.p, sk); }
                dict_set(sd->u.p, key, val); v_drop(&sk); v_drop(&key); v_drop(&val); gd_free(vb);
            }
        }
        p = e + 1;
    }
    gd_free(data);
    return 0;
}

/* ---------------------------------------------------------------- creation hooks */
Var res_new(u32 kind, int *h)
{
    *h = 0;
    switch (kind) {
    case N_Image: case N_AStar2D: case N_MultiMesh: case N_RandomNumberGenerator: case N_SurfaceTool: case N_ConfigFile: case N_FastNoiseLite: case N_ArrayMesh: case N_StandardMaterial3D: case N_JSON: break;
    default: return V_NIL;
    }
    Obj *o = nd_new(kind);
    o->is_res = 1;
    if (kind == N_SurfaceTool) { ST *s = st_of(o); s->cc[0] = s->cc[1] = s->cc[2] = s->cc[3] = 1; }
    if (kind == N_ArrayMesh) { o->nat = gd_alloc(sizeof(MeshData)); }
    if (kind == N_RandomNumberGenerator) { Var st = v_int(0x2545F491u); prop_set(o, N__rng, st); }
    *h = 1;
    return v_obj(o);
}
void res_timers_step(double dt, int paused) { (void)dt; (void)paused; }

/* ---------------------------------------------------------------- resource methods */
static u32 rng_step(Obj *o)
{
    u32 x = (u32)propi(o, N__rng, 0x2545F491u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    prop_set(o, N__rng, v_int(x));
    return x;
}
Var res_call(Var self, u32 name, Var *args, int argc, int *h)
{
    *h = 1;
    #define A0 (argc > 0 ? args[0] : V_NIL)
    #define A1 (argc > 1 ? args[1] : V_NIL)
    #define A2 (argc > 2 ? args[2] : V_NIL)
    if (self.t == T_TYPE) {   /* static calls */
        u32 type = (u32)self.u.i;
        if (type == N_FileAccess) {
            if (name == N_file_exists) { const char *p = v_cstr(&args[0]); u32 sz; return v_bool(plat_file_exists(p) || res_pack_has(p)); }
            if (name == N_open) {
                const char *p = v_cstr(&args[0]); i64 mode = v_toint(A1);   /* READ 1, WRITE 2, READ_WRITE 3 */
                Obj *o = nd_new(N_FileAccess); o->is_res = 1; Var ov = v_obj(o);
                prop_set(o, N__path, args[0]); prop_set(o, N__mode, v_int(mode)); prop_set(o, N__pos, v_int(0));
                if (mode == 1) { unsigned char *d; u32 sz; if (plat_read_file(p, &d, &sz)) { v_drop(&ov); return V_NIL; } Var s = v_strn((const char *)d, sz); prop_set(o, N__buf, s); v_drop(&s); gd_free(d); }
                else { Var s = v_str(""); prop_set(o, N__buf, s); v_drop(&s); }
                return ov;
            }
            if (name == N_get_file_as_string) { unsigned char *d; u32 sz; if (plat_read_file(v_cstr(&args[0]), &d, &sz)) return v_str(""); Var s = v_strn((const char *)d, sz); gd_free(d); return s; }
        }
        if (type == N_DirAccess) {
            if (name == N_dir_exists_absolute || name == N_dir_exists) return v_bool(1);
            if (name == N_make_dir_recursive_absolute || name == N_make_dir_absolute) return v_int(0);
            if (name == N_open) return V_NIL;
            if (name == N_remove_absolute) return v_int(0);
        }
        if (type == N_JSON) {
            if (name == N_stringify) { char *b = NULL; u32 l = 0, c = 0; json_out(A0, &b, &l, &c, argc > 1 && A1.t == T_STR ? (int)((Str *)A1.u.p)->len : 0, 0); Var s = v_strn(b ? b : "", l); gd_free(b); return s; }
            if (name == N_parse_string) { const char *p = v_cstr(&args[0]); int ok = 1; Var v = json_parse(&p, &ok); if (!ok) { v_drop(&v); return V_NIL; } return v; }
        }
        if (type == N_Image && (name == N_create || name == N_create_empty)) {
            Obj *im = nd_new(N_Image); im->is_res = 1; Var iv = v_obj(im);
            int w = (int)v_toint(A0), h = (int)v_toint(A1); if (w < 1) w = 1; if (h < 1) h = 1;
            im->nat = gd_alloc((size_t)w * h * 4 + 4); for (int i = 0; i < w * h; i++) ((u32 *)im->nat)[i] = 0xff000000u;
            prop_set(im, N_width, v_int(w)); prop_set(im, N_height, v_int(h)); return iv;
        }
        if (type == N_Image && name == N_load_from_file) return V_NIL;
        if (type == N_ImageTexture && name == N_create_from_image) {
            Obj *src = A0.t == T_OBJ ? A0.u.p : NULL; if (!src || !src->nat) return V_NIL;
            Obj *t = nd_new(N_ImageTexture); t->is_res = 1; Var tv = v_obj(t);
            int w = (int)propi(src, N_width, 1), h = (int)propi(src, N_height, 1);
            t->nat = gd_alloc((size_t)w * h * 4 + 4); memcpy(t->nat, src->nat, (size_t)w * h * 4);
            prop_set(t, N_width, v_int(w)); prop_set(t, N_height, v_int(h)); return tv;
        }
        if (type == N_ResourceSaver && name == N_save) return v_int(0);
        if (type == N_PackedScene || type == N_Mesh || type == N_AudioStreamWAV || type == N_Gradient || type == N_Image || type == N_Color) {}
        *h = 0;
        return V_NIL;
    }
    Obj *o = self.t == T_OBJ ? self.u.p : NULL;
    if (!o) { *h = 0; return V_NIL; }
    /* property getter hook (name has the top bit set) */
    if (name & 0x80000000u) {
        name &= 0x7fffffffu;
        if (o->fam & FAM_MESH) { MeshData *m = mesh_of(o); if (name == N_aabb) { Var a[1]; (void)a; } (void)m; }
        *h = 0; return V_NIL;
    }
    if (name == N_duplicate && o->is_res) {
        Obj *c = nd_new((u32)o->ekind); c->is_res = 1; Var cv = v_obj(c);
        if (o->meta) { int it = 0; Var *k, *v; while (dict_next(o->meta, &it, &k, &v)) if ((u32)k->u.i != N__gltex) prop_set(c, (u32)k->u.i, *v); }
        if (o->fam & FAM_MESH) {
            MeshData *m = mesh_of(o), *d = mesh_of(c);
            for (int i = 0; i < m->ns; i++) {
                Surf *src = &m->s[i], *dst = mesh_add_surf(d);
                *dst = *src; dst->mat = v_dup(src->mat);
                dst->pos = gd_alloc(src->nv * 12 + 4); memcpy(dst->pos, src->pos, src->nv * 12);
                dst->nrm = gd_alloc(src->nv * 12 + 4); memcpy(dst->nrm, src->nrm, src->nv * 12);
                if (src->uv) { dst->uv = gd_alloc(src->nv * 8 + 4); memcpy(dst->uv, src->uv, src->nv * 8); }
                if (src->col) { dst->col = gd_alloc(src->nv * 16 + 4); memcpy(dst->col, src->col, src->nv * 16); }
                if (src->idx) { dst->idx = gd_alloc(src->ni * 4 + 4); memcpy(dst->idx, src->idx, src->ni * 4); }
            }
            memcpy(d->aabb, m->aabb, sizeof d->aabb);
        }
        return cv;
    }
    if (o->ekind == (int)N_ShaderMaterial) {
        char key[96];
        if (name == N_set_shader_parameter) { gd_snprintf(key, sizeof key, "shader_parameter/%s", v_cstr(&args[0])); prop_set(o, intern(key), A1); return V_NIL; }
        if (name == N_get_shader_parameter) { gd_snprintf(key, sizeof key, "shader_parameter/%s", v_cstr(&args[0])); return v_dup(propv(o, intern(key))); }
    }
    if (o->ekind == (int)N_StyleBoxFlat) {
        switch (name) {
        case N_set_border_width_all: { Var w = A0; prop_set(o, N_border_width_left, w); prop_set(o, N_border_width_top, w); prop_set(o, N_border_width_right, w); prop_set(o, N_border_width_bottom, w); return V_NIL; }
        case N_set_corner_radius_all: case N_set_expand_margin_all: return V_NIL;
        case N_set_content_margin_all: { Var w = A0; prop_set(o, N_content_margin_left, w); prop_set(o, N_content_margin_top, w); prop_set(o, N_content_margin_right, w); prop_set(o, N_content_margin_bottom, w); return V_NIL; }
        case N_set_content_margin: { static const u32 sides[4] = { 0 }; (void)sides; i64 sd = v_toint(A0); u32 n = sd == 0 ? N_content_margin_left : sd == 1 ? N_content_margin_top : sd == 2 ? N_content_margin_right : N_content_margin_bottom; prop_set(o, n, A1); return V_NIL; }
        }
    }
    if (o->ekind == (int)N_Theme) {
        char key[96];
        switch (name) {
        case N_set_stylebox: case N_set_color: case N_set_font_size: case N_set_constant: case N_set_font: case N_set_icon: gd_snprintf(key, sizeof key, "%s/%s", v_cstr(&args[2]), v_cstr(&args[0])); prop_set(o, intern(key), A1); return V_NIL;
        case N_set_default_font: case N_set_default_font_size: prop_set(o, name, A0); return V_NIL;
        }
    }
    if (o->ekind == (int)N_MultiMesh) {
        Var *xs = prop(o, N__xforms); if (!xs) { Var a = v_array(); prop_set(o, N__xforms, a); v_drop(&a); xs = prop(o, N__xforms); }
        switch (name) {
        case N_set_instance_transform: { i64 i = v_toint(A0); Arr *a = xs->u.p; if (i >= 0) { if (i >= (i64)a->n) arr_resize(a, i + 1); Var old = a->a[i]; a->a[i] = v_dup(A1); v_drop(&old); } return V_NIL; }
        case N_get_instance_transform: { i64 i = v_toint(A0); Arr *a = xs->u.p; return i >= 0 && i < (i64)a->n ? v_dup(a->a[i]) : V_NIL; }
        case N_set_instance_color: { Var *cs = prop(o, N__colors); if (!cs) { Var a = v_array(); prop_set(o, N__colors, a); v_drop(&a); cs = prop(o, N__colors); } i64 i = v_toint(A0); Arr *a = cs->u.p; if (i >= 0) { if (i >= (i64)a->n) arr_resize(a, i + 1); Var old = a->a[i]; a->a[i] = v_dup(A1); v_drop(&old); } return V_NIL; }
        case N_set_instance_custom_data: return V_NIL;
        }
    }
    if (o->ekind == (int)N_Image && o->nat) {
        int w = (int)propi(o, N_width, 1), h = (int)propi(o, N_height, 1); u32 *px = o->nat;
        switch (name) {
        case N_set_pixel: { int x = (int)v_toint(A0), y = (int)v_toint(A1); if (x >= 0 && y >= 0 && x < w && y < h && args[2].t == T_COLOR) { const float *c = args[2].u.v; px[y * w + x] = ((u32)(c[3] * 255 + 0.5f) << 24) | ((u32)(c[0] * 255 + 0.5f) << 16) | ((u32)(c[1] * 255 + 0.5f) << 8) | (u32)(c[2] * 255 + 0.5f); } return V_NIL; }
        case N_set_pixelv: { int x = (int)A0.u.v[0], y = (int)A0.u.v[1]; if (x >= 0 && y >= 0 && x < w && y < h && A1.t == T_COLOR) { const float *c = A1.u.v; px[y * w + x] = ((u32)(c[3] * 255 + 0.5f) << 24) | ((u32)(c[0] * 255 + 0.5f) << 16) | ((u32)(c[1] * 255 + 0.5f) << 8) | (u32)(c[2] * 255 + 0.5f); } return V_NIL; }
        case N_get_pixel: { int x = (int)v_toint(A0), y = (int)v_toint(A1); if (x < 0 || y < 0 || x >= w || y >= h) return v_color(0, 0, 0, 0); u32 c = px[y * w + x]; return v_color(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, (c >> 24) / 255.f); }
        case N_fill: { const float *c = A0.u.v; u32 v = ((u32)(c[3] * 255 + 0.5f) << 24) | ((u32)(c[0] * 255 + 0.5f) << 16) | ((u32)(c[1] * 255 + 0.5f) << 8) | (u32)(c[2] * 255 + 0.5f); for (int i = 0; i < w * h; i++) px[i] = v; return V_NIL; }
        case N_get_width: return v_int(w);
        case N_get_height: return v_int(h);
        case N_get_size: return v_vec2i(w, h);
        case N_generate_mipmaps: case N_save_png: case N_convert: return V_NIL;
        }
    }
    if (o->ekind == (int)N_ImageTexture && name == N_update) { Obj *src = A0.t == T_OBJ ? A0.u.p : NULL; if (src && src->nat && o->nat) { int w = (int)propi(src, N_width, 1), h = (int)propi(src, N_height, 1); memcpy(o->nat, src->nat, (size_t)w * h * 4); extern void tex_invalidate(Obj *); tex_invalidate(o); } return V_NIL; }
    if (o->ekind == (int)N_AStar2D) {
        Var *pts = prop(o, N__pts); if (!pts) { Var d = v_dict(); prop_set(o, N__pts, d); v_drop(&d); pts = prop(o, N__pts); }
        Dict *P = pts->u.p;
        switch (name) {
        case N_add_point: { Var e = v_array(); arr_push(e.u.p, A1); Var wgt = argc > 2 ? A2 : v_float(1); arr_push(e.u.p, wgt); Var nb = v_array(); arr_push(e.u.p, nb); v_drop(&nb); dict_set(P, A0, e); v_drop(&e); return V_NIL; }
        case N_remove_point: dict_erase(P, A0); { int it = 0; Var *k, *v; while (dict_next(P, &it, &k, &v)) { Arr *nb = ((Arr *)v->u.p)->a[2].u.p; for (u32 i = 0; i < nb->n; i++) if (v_equal(nb->a[i], A0)) { arr_remove(nb, i); break; } } } return V_NIL;
        case N_has_point: return v_bool(dict_find(P, A0) != NULL);
        case N_get_point_position: { Var *e = dict_find(P, A0); return e ? v_dup(((Arr *)e->u.p)->a[0]) : V_NIL; }
        case N_set_point_disabled: { Var *e = dict_find(P, A0); if (e) { Arr *a = e->u.p; if (a->n < 4) arr_push(a, v_bool(0)); Var old = a->a[3]; a->a[3] = v_bool(argc < 2 || v_truthy(A1)); v_drop(&old); } return V_NIL; }
        case N_get_point_count: return v_int(P->n);
        case N_clear: dict_clear(P); return V_NIL;
        case N_get_available_point_id: { i64 id = 0; while (dict_find(P, v_int(id))) id++; return v_int(id); }
        case N_connect_points: case N_disconnect_points: {
            Var *a = dict_find(P, A0), *b = dict_find(P, A1); if (!a || !b) return V_NIL;
            int bi = argc < 3 || v_truthy(A2);
            for (int pass = 0; pass < (bi ? 2 : 1); pass++) {
                Arr *nb = ((Arr *)(pass ? b : a)->u.p)->a[2].u.p; Var other = pass ? A0 : A1; int has = 0;
                for (u32 i = 0; i < nb->n; i++) if (v_equal(nb->a[i], other)) { has = 1; if (name == N_disconnect_points) { arr_remove(nb, i); } break; }
                if (!has && name == N_connect_points) arr_push(nb, other);
            }
            return V_NIL; }
        case N_are_points_connected: { Var *a = dict_find(P, A0); if (!a) return v_bool(0); Arr *nb = ((Arr *)a->u.p)->a[2].u.p; for (u32 i = 0; i < nb->n; i++) if (v_equal(nb->a[i], A1)) return v_bool(1); return v_bool(0); }
        case N_get_id_path: case N_get_point_path: {
            /* A* over the connection lists with Euclidean distance */
            Var from = A0, to = A1; Dict *came = dict_new(), *gs = dict_new(); Var open = v_array();
            if (!dict_find(P, from) || !dict_find(P, to)) { Var dv = {T_DICT, {0}}; dv.u.p = came; v_drop(&dv); dv.u.p = gs; v_drop(&dv); v_drop(&open); return v_array(); }
            dict_set(gs, from, v_float(0)); arr_push(open.u.p, from);
            int found = 0;
            while (((Arr *)open.u.p)->n) {
                Arr *op = open.u.p; u32 bi = 0; double bf = 1e300;
                for (u32 i = 0; i < op->n; i++) { Var *e = dict_find(P, op->a[i]); Var *tp = dict_find(P, to); double g = v_num(*dict_find(gs, op->a[i])); const float *x = ((Arr *)e->u.p)->a[0].u.v, *y = ((Arr *)tp->u.p)->a[0].u.v; double h = sqrt((double)((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]))); if (g + h < bf) { bf = g + h; bi = i; } }
                Var cur = v_dup(op->a[bi]); arr_remove(op, bi);
                if (v_equal(cur, to)) { found = 1; v_drop(&cur); break; }
                Var *ce = dict_find(P, cur); Arr *nb = ((Arr *)ce->u.p)->a[2].u.p; double cg = v_num(*dict_find(gs, cur));
                for (u32 i = 0; i < nb->n; i++) {
                    Var *ne = dict_find(P, nb->a[i]); if (!ne) continue; Arr *na = ne->u.p; if (na->n > 3 && v_truthy(na->a[3])) continue;
                    const float *x = ((Arr *)ce->u.p)->a[0].u.v, *y = na->a[0].u.v; double step = sqrt((double)((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]))) * v_num(na->a[1]);
                    Var *old = dict_find(gs, nb->a[i]);
                    if (!old || cg + step < v_num(*old)) { Var gv = v_float(cg + step); dict_set(gs, nb->a[i], gv); dict_set(came, nb->a[i], cur); int inopen = 0; for (u32 q = 0; q < op->n; q++) if (v_equal(op->a[q], nb->a[i])) inopen = 1; if (!inopen) arr_push(op, nb->a[i]); }
                }
                v_drop(&cur);
            }
            Var path = v_array();
            if (found) { Var c = v_dup(to); for (;;) { Var cc = c; if (name == N_get_id_path) arr_push(path.u.p, cc); else { Var *e = dict_find(P, cc); arr_push(path.u.p, ((Arr *)e->u.p)->a[0]); } if (v_equal(cc, from)) break; Var *pr = dict_find(came, cc); if (!pr) break; Var nx = v_dup(*pr); v_drop(&c); c = nx; } v_drop(&c); Arr *pa = path.u.p; for (u32 i = 0; i < pa->n / 2; i++) { Var t = pa->a[i]; pa->a[i] = pa->a[pa->n - 1 - i]; pa->a[pa->n - 1 - i] = t; } }
            { Var dv = {T_DICT, {0}}; dv.u.p = came; v_drop(&dv); dv.u.p = gs; v_drop(&dv); }
            v_drop(&open);
            return path; }
        }
    }
    switch (o->ekind) {
    case N_RandomNumberGenerator:
        switch (name) {
        case N_randf: return v_float((rng_step(o) >> 8) / 16777216.0);
        case N_randi: return v_int(rng_step(o));
        case N_randf_range: return v_float(v_num(A0) + (v_num(A1) - v_num(A0)) * ((rng_step(o) >> 8) / 16777216.0));
        case N_randi_range: { i64 lo = v_toint(A0), hi = v_toint(A1); return v_int(lo + (i64)(rng_step(o) % (u32)(hi - lo + 1))); }
        case N_randfn: { double u1 = ((rng_step(o) >> 8) + 1) / 16777217.0, u2 = (rng_step(o) >> 8) / 16777216.0; return v_float((argc ? v_num(A0) : 0) + (argc > 1 ? v_num(A1) : 1) * sqrt(-2 * log(u1)) * cos(6.2831853 * u2)); }
        case N_randomize: prop_set(o, N__rng, v_int(0x2545F491u ^ plat_millis())); return V_NIL;
        case N_set_seed: prop_set(o, N__rng, v_int((u32)v_toint(A0) * 2654435761u | 1)); return V_NIL;
        }
        break;
    case N_FastNoiseLite:
        switch (name) {
        case N_get_noise_2d: return v_float(fbm(o, A0.t == T_VEC2 ? A0.u.v[0] : (float)v_num(A0), A0.t == T_VEC2 ? A0.u.v[1] : (float)v_num(A1), 0));
        case N_get_noise_3d: return v_float(fbm(o, (float)v_num(A0), (float)v_num(A1), (float)v_num(A2)));
        case N_get_noise_1d: return v_float(fbm(o, (float)v_num(A0), 0, 0));
        }
        break;
    case N_ConfigFile:
        switch (name) {
        case N_set_value: { Var d = cfg_data(o); Var sk = A0; Var *sd = dict_find(d.u.p, sk); if (!sd) { Var nd = v_dict(); dict_set(d.u.p, sk, nd); v_drop(&nd); sd = dict_find(d.u.p, sk); } dict_set(sd->u.p, A1, args[2]); return V_NIL; }
        case N_get_value: { Var d = cfg_data(o); Var *sd = dict_find(d.u.p, A0); Var *v = sd ? dict_find(sd->u.p, A1) : NULL; return v ? v_dup(*v) : (argc > 2 ? v_dup(args[2]) : V_NIL); }
        case N_has_section_key: { Var d = cfg_data(o); Var *sd = dict_find(d.u.p, A0); return v_bool(sd && dict_find(sd->u.p, A1)); }
        case N_has_section: { Var d = cfg_data(o); return v_bool(dict_find(d.u.p, A0) != NULL); }
        case N_save: cfg_save(o, v_cstr(&args[0])); return v_int(0);
        case N_load: return v_int(cfg_load(o, v_cstr(&args[0])) ? 7 : 0);
        case N_get_sections: { Var d = cfg_data(o); Var a = v_array(); int it = 0; Var *k, *v; while (dict_next(d.u.p, &it, &k, &v)) arr_push(a.u.p, *k); return a; }
        case N_get_section_keys: { Var d = cfg_data(o); Var a = v_array(); Var *sd = dict_find(d.u.p, A0); if (sd) { int it = 0; Var *k, *v; while (dict_next(sd->u.p, &it, &k, &v)) arr_push(a.u.p, *k); } return a; }
        case N_clear: { Var d = cfg_data(o); dict_clear(d.u.p); return V_NIL; }
        }
        break;
    case N_FileAccess: {
        Var *buf = prop(o, N__buf);
        switch (name) {
        case N_get_as_text: return buf ? v_dup(*buf) : v_str("");
        case N_get_length: return v_int(buf ? ((Str *)buf->u.p)->len : 0);
        case N_eof_reached: return v_bool(!buf || propi(o, N__pos, 0) >= (i64)((Str *)buf->u.p)->len);
        case N_get_line: { Str *s = buf->u.p; i64 p = propi(o, N__pos, 0); i64 e = p; while (e < (i64)s->len && s->s[e] != '\n') e++; Var l = v_strn(s->s + p, (u32)(e - p)); prop_set(o, N__pos, v_int(e + 1)); return l; }
        case N_store_string: case N_store_line: { Var cur = buf ? *buf : v_str(""); Var add = v_tostr(A0); Var nl = v_str("\n"); Var j = bi_str_cat(cur, add); if (name == N_store_line) { Var j2 = bi_str_cat(j, nl); v_drop(&j); j = j2; } prop_set(o, N__buf, j); v_drop(&j); v_drop(&add); v_drop(&nl); return v_bool(1); }
        case N_close: case N_flush: if (propi(o, N__mode, 1) != 1 && buf) plat_write_file(props(o, N__path, ""), ((Str *)buf->u.p)->s, ((Str *)buf->u.p)->len); return V_NIL;
        }
        break; }
    case N_JSON:
        switch (name) {
        case N_parse: { const char *p = v_cstr(&args[0]); int ok = 1; Var v = json_parse(&p, &ok); prop_set(o, N_data, v); v_drop(&v); return v_int(ok ? 0 : 1); }
        }
        break;
    case N_PackedScene:
        if (name == N_instantiate) return res_load_scene(o);
        if (name == N_can_instantiate) return v_bool(1);
        break;
    case N_SurfaceTool: {
        ST *s = st_of(o);
        switch (name) {
        case N_begin: st_clear(s); s->prim = (int)v_toint(A0); s->cc[0] = s->cc[1] = s->cc[2] = s->cc[3] = 1; return V_NIL;
        case N_set_normal: s->cn[0] = A0.u.v[0]; s->cn[1] = A0.u.v[1]; s->cn[2] = A0.u.v[2]; s->has_n = 1; return V_NIL;
        case N_set_uv: s->cuv[0] = A0.u.v[0]; s->cuv[1] = A0.u.v[1]; s->has_uv = 1; return V_NIL;
        case N_set_color: memcpy(s->cc, A0.u.v, 16); s->has_c = 1; return V_NIL;
        case N_set_smooth_group: s->csmooth = (int)v_toint(A0); return V_NIL;
        case N_set_material: v_drop(&s->mat); s->mat = v_dup(A0); return V_NIL;
        case N_add_vertex: st_add(s, A0.u.v); return V_NIL;
        case N_add_index: { if (s->ni == s->ci) { u32 nc = s->ci ? s->ci * 2 : 256; u32 *x = gd_alloc(nc * 4); if (s->idx) { memcpy(x, s->idx, s->ni * 4); gd_free(s->idx); } s->idx = x; s->ci = nc; } s->idx[s->ni++] = (u32)v_toint(A0); return V_NIL; }
        case N_generate_normals: st_normals(s, argc && v_truthy(A0)); return V_NIL;
        case N_generate_tangents: case N_optimize_by_indices: case N_index: return V_NIL;
        case N_clear: st_clear(s); return V_NIL;
        case N_commit: { Var r = st_commit(s, A0); return r; }
        }
        break; }
    case N_ArrayMesh: case N_ImmediateMesh: {
        MeshData *m = mesh_of(o);
        switch (name) {
        case N_add_surface_from_arrays: if (A1.t == T_ARRAY) surf_from_arrays(m, (int)v_toint(A0), A1.u.p); aabb_update(m); return V_NIL;
        case N_clear_surfaces: for (int i = 0; i < m->ns; i++) mesh_surface_free(&m->s[i]); m->ns = 0; return V_NIL;
        case N_get_surface_count: return v_int(m->ns);
        case N_surface_set_material: { i64 i = v_toint(A0); if (i >= 0 && i < m->ns) { v_drop(&m->s[i].mat); m->s[i].mat = v_dup(A1); } return V_NIL; }
        case N_surface_get_material: { i64 i = v_toint(A0); return i >= 0 && i < m->ns ? v_dup(m->s[i].mat) : V_NIL; }
        case N_get_aabb: { float b[9] = {0}; (void)b; return v_rect2(0, 0, 0, 0); }
        }
        break; }
    }
    if (o->fam & FAM_MESH) {
        MeshData *m = mesh_of(o);
        switch (name) {
        case N_surface_set_material: { i64 i = v_toint(A0); if (m && i >= 0 && i < m->ns) { v_drop(&m->s[i].mat); m->s[i].mat = v_dup(A1); } return V_NIL; }
        case N_get_surface_count: return v_int(m ? m->ns : 0);
        case N_surface_get_arrays: {
            i64 si = v_toint(A0); if (!m || si < 0 || si >= m->ns) return V_NIL;
            Surf *sf = &m->s[si]; Var out = v_array(); Arr *oa = out.u.p; arr_resize(oa, 13);
            Var pv = v_array(); ((Arr *)pv.u.p)->ptype = 5; Var nv = v_array(); ((Arr *)nv.u.p)->ptype = 5; Var uv = v_array(); ((Arr *)uv.u.p)->ptype = 6;
            for (u32 i = 0; i < sf->nv; i++) { Var a = v_vec3(sf->pos[i * 3], sf->pos[i * 3 + 1], sf->pos[i * 3 + 2]); arr_push(pv.u.p, a); Var b = v_vec3(sf->nrm[i * 3], sf->nrm[i * 3 + 1], sf->nrm[i * 3 + 2]); arr_push(nv.u.p, b); Var c = v_vec2(sf->uv ? sf->uv[i * 2] : 0, sf->uv ? sf->uv[i * 2 + 1] : 0); arr_push(uv.u.p, c); }
            oa->a[0] = pv; oa->a[1] = nv; oa->a[4] = uv;
            if (sf->col) { Var cv = v_array(); ((Arr *)cv.u.p)->ptype = 7; for (u32 i = 0; i < sf->nv; i++) { Var c = v_color(sf->col[i * 4], sf->col[i * 4 + 1], sf->col[i * 4 + 2], sf->col[i * 4 + 3]); arr_push(cv.u.p, c); } oa->a[3] = cv; }
            if (sf->idx) { Var iv = v_array(); ((Arr *)iv.u.p)->ptype = 2; for (u32 i = 0; i < sf->ni; i++) { Var c = v_int(sf->idx[i]); arr_push(iv.u.p, c); } oa->a[12] = iv; }
            return out; }
        case N_create_trimesh_shape: case N_create_convex_shape: { Obj *sh = nd_new(N_ConcavePolygonShape3D); return v_obj(sh); }
        case N_get_faces: return v_array();
        }
    }
    if (o->fam & FAM_MESHI) {
        switch (name) {
        case N_set_surface_override_material: prop_set(o, N_material_override, A1); return V_NIL;
        case N_get_surface_override_material: return V_NIL;
        case N_create_trimesh_collision: case N_create_convex_collision: return V_NIL;
        case N_get_aabb: return v_rect2(0, 0, 0, 0);
        case N_get_active_material: return v_dup(propv(o, N_material_override));
        case N_set_instance_shader_parameter: return V_NIL;
        }
    }
    if (o->fam & FAM_CAM) {
        switch (name) {
        case N_make_current: { extern Obj *render_current_camera; if (render_current_camera && render_current_camera != o) prop_set(render_current_camera, N_current, v_bool(0)); render_current_camera = o; prop_set(o, N_current, v_bool(1)); return V_NIL; }
        case N_clear_current: prop_set(o, N_current, v_bool(0)); return V_NIL;
        case N_project_ray_origin: { float org[3], dir[3]; render_ray(o, A0.u.v[0], A0.u.v[1], org, dir); return v_vec3(org[0], org[1], org[2]); }
        case N_project_ray_normal: { float org[3], dir[3]; render_ray(o, A0.u.v[0], A0.u.v[1], org, dir); return v_vec3(dir[0], dir[1], dir[2]); }
        case N_project_position: { float org[3], dir[3]; render_ray(o, A0.u.v[0], A0.u.v[1], org, dir); float d = (float)v_num(A1); return v_vec3(org[0] + dir[0] * d, org[1] + dir[1] * d, org[2] + dir[2] * d); }
        case N_unproject_position: { float w[3] = { A0.u.v[0], A0.u.v[1], A0.u.v[2] }, sx, sy, d; float tf[12]; memset(tf, 0, 48); tf[0] = tf[4] = tf[8] = 1; tf[9] = w[0]; tf[10] = w[1]; tf[11] = w[2]; render_project(o, tf, &sx, &sy, &d); return v_vec2(sx, sy); }
        case N_is_position_behind: { float tf[12]; memset(tf, 0, 48); tf[0] = tf[4] = tf[8] = 1; tf[9] = A0.u.v[0]; tf[10] = A0.u.v[1]; tf[11] = A0.u.v[2]; float sx, sy, d; render_project(o, tf, &sx, &sy, &d); return v_bool(d < 0); }
        case N_is_position_in_frustum: { float tf[12]; memset(tf, 0, 48); tf[0] = tf[4] = tf[8] = 1; tf[9] = A0.u.v[0]; tf[10] = A0.u.v[1]; tf[11] = A0.u.v[2]; float sx, sy, d; render_project(o, tf, &sx, &sy, &d); return v_bool(d > 0 && sx >= 0 && sy >= 0 && sx < eng_ui_w && sy < eng_ui_h); }
        case N_get_camera_transform: { float w[12]; nd_world(o, w); return v_xform(w); }
        }
    }
    if (o->fam & FAM_WINDOW && name == N_get_camera_3d) { extern Obj *render_current_camera; return render_current_camera ? v_obj(render_current_camera) : V_NIL; }
    *h = 0;
    return V_NIL;
}
