/* NoCubeCraft for Barnix: meshes. Shaped 25 cm cells near the player (merged cube faces, shape polygons, baked light and
 * ambient occlusion, one display list per section and texture), smooth height-field tiles of growing size farther out.
 * Included by nocubecraft.c after ncc_world.inc. */

/* ---------------------------------------------------------------- shape polygons */
typedef struct { signed char n, side; float v[4][3], nrm[3]; } Poly;
static Poly polys[NSHAPE][8];
static int npoly[NSHAPE];
static unsigned char shape_full[NSHAPE], shape_hide[NSHAPE];
static const signed char turn_side[6] = {4, 5, 2, 3, 1, 0};
static void poly_add(int shape, int side, int n, const float *pts, const float *inside)
{
    Poly *p = &polys[shape][npoly[shape]++];
    p->n = (signed char)n; p->side = (signed char)side;
    for (int i = 0; i < n; i++) for (int k = 0; k < 3; k++) p->v[i][k] = pts[i * 3 + k];
    float a[3], b[3], c[3] = {0, 0, 0};
    for (int k = 0; k < 3; k++) { a[k] = p->v[1][k] - p->v[0][k]; b[k] = p->v[2][k] - p->v[0][k]; for (int i = 0; i < n; i++) c[k] += p->v[i][k] / n; }
    float nr[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    float l = sqrtf(nr[0] * nr[0] + nr[1] * nr[1] + nr[2] * nr[2]);
    if (nr[0] * (c[0] - inside[0]) + nr[1] * (c[1] - inside[1]) + nr[2] * (c[2] - inside[2]) < 0) {
        for (int k = 0; k < 3; k++) { float t = p->v[1][k]; p->v[1][k] = p->v[n - 1][k]; p->v[n - 1][k] = t; nr[k] = -nr[k]; }
    }
    for (int k = 0; k < 3; k++) p->nrm[k] = nr[k] / l;
}
static void side_quad(float *o, int side, float y0, float y1)
{
    static const float t[6][4][3] = {{{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}, {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}, {{0, 1, 0}, {0, 1, 1}, {1, 1, 1}, {1, 1, 0}},
                                      {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, {{0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}}};
    for (int i = 0; i < 4; i++) { o[i * 3] = t[side][i][0]; o[i * 3 + 1] = t[side][i][1] > 0.5f ? y1 : y0; o[i * 3 + 2] = t[side][i][2]; }
    if (side == 2) for (int i = 0; i < 4; i++) o[i * 3 + 1] = y1;
    if (side == 3) for (int i = 0; i < 4; i++) o[i * 3 + 1] = y0;
}
static void shapes_init(void)
{
    float q[12], in[3];
    shape_full[SH_CUBE] = 63;
    for (int top = 0; top < 2; top++) {   /* slabs */
        int sh = top ? SH_TOP : SH_SLAB;
        float y0 = top ? 0.5f : 0, y1 = top ? 1 : 0.5f;
        in[0] = 0.5f; in[1] = (y0 + y1) / 2; in[2] = 0.5f;
        for (int k = 0; k < 4; k++) { static const int sd[4] = {0, 1, 4, 5}; side_quad(q, sd[k], y0, y1); poly_add(sh, sd[k], 4, q, in); }
        int full = top ? 2 : 3;
        side_quad(q, full, 0, 1); poly_add(sh, full, 4, q, in);
        side_quad(q, top ? 3 : 2, 0, 1);
        for (int i = 0; i < 4; i++) q[i * 3 + 1] = 0.5f;
        poly_add(sh, -1, 4, q, in);
        shape_full[sh] = (unsigned char)(1 << full); shape_hide[sh] = 0x33;
    }
    {   /* slope rising to +X */
        in[0] = 0.75f; in[1] = 0.25f; in[2] = 0.5f;
        side_quad(q, 3, 0, 1); poly_add(SH_SLOPE, 3, 4, q, in);
        side_quad(q, 0, 0, 1); poly_add(SH_SLOPE, 0, 4, q, in);
        static const float slant[12] = {0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0}, t5[9] = {0, 0, 0, 1, 0, 0, 1, 1, 0}, t4[9] = {0, 0, 1, 1, 0, 1, 1, 1, 1};
        poly_add(SH_SLOPE, -1, 4, slant, in); poly_add(SH_SLOPE, 5, 3, t5, in); poly_add(SH_SLOPE, 4, 3, t4, in);
        shape_full[SH_SLOPE] = 1 << 3 | 1 << 0; shape_hide[SH_SLOPE] = 1 << 4 | 1 << 5;
    }
    {   /* outer corner, high at +X +Z */
        in[0] = 0.8f; in[1] = 0.2f; in[2] = 0.8f;
        static const float tx[9] = {1, 0, 0, 1, 0, 1, 1, 1, 1}, tz[9] = {0, 0, 1, 1, 0, 1, 1, 1, 1}, s1[9] = {0, 0, 0, 0, 0, 1, 1, 1, 1}, s2[9] = {0, 0, 0, 1, 0, 0, 1, 1, 1};
        side_quad(q, 3, 0, 1); poly_add(SH_OUTER, 3, 4, q, in);
        poly_add(SH_OUTER, 0, 3, tx, in); poly_add(SH_OUTER, 4, 3, tz, in); poly_add(SH_OUTER, -1, 3, s1, in); poly_add(SH_OUTER, -1, 3, s2, in);
        shape_full[SH_OUTER] = 1 << 3;
    }
    {   /* inner corner, low at -X -Z */
        in[0] = 0.7f; in[1] = 0.6f; in[2] = 0.7f;
        static const float w[9] = {0, 0, 0, 0, 0, 1, 0, 1, 1}, n5[9] = {0, 0, 0, 1, 0, 0, 1, 1, 0}, tp[9] = {1, 1, 0, 0, 1, 1, 1, 1, 1}, sl[9] = {0, 0, 0, 1, 1, 0, 0, 1, 1};
        side_quad(q, 3, 0, 1); poly_add(SH_INNER, 3, 4, q, in);
        side_quad(q, 0, 0, 1); poly_add(SH_INNER, 0, 4, q, in);
        side_quad(q, 4, 0, 1); poly_add(SH_INNER, 4, 4, q, in);
        poly_add(SH_INNER, 1, 3, w, in); poly_add(SH_INNER, 5, 3, n5, in); poly_add(SH_INNER, 2, 3, tp, in); poly_add(SH_INNER, -1, 3, sl, in);
        shape_full[SH_INNER] = 1 << 3 | 1 << 0 | 1 << 4;
    }
    for (int base = 0; base < 3; base++) {   /* the three other quarter turns of slope, outer, inner */
        int b0 = SH_SLOPE + base * 4;
        if (base == 1) b0 = SH_OUTER; else if (base == 2) b0 = SH_INNER;
        for (int t = 1; t < 4; t++) {
            int sh = b0 + t;
            for (int i = 0; i < npoly[b0]; i++) {
                Poly *s = &polys[b0][i], *d = &polys[sh][npoly[sh]++];
                *d = *s;
                for (int k = 0; k < t; k++) {   /* (x, z) -> (1 - z, x) */
                    for (int v = 0; v < d->n; v++) { float x = d->v[v][0]; d->v[v][0] = 1 - d->v[v][2]; d->v[v][2] = x; }
                    float nx = d->nrm[0]; d->nrm[0] = -d->nrm[2]; d->nrm[2] = nx;
                    if (d->side >= 0) d->side = turn_side[(int)d->side];
                }
            }
            unsigned char f = shape_full[b0], h = shape_hide[b0];
            for (int k = 0; k < t; k++) {
                unsigned char nf = 0, nh = 0;
                for (int s = 0; s < 6; s++) { if (f >> s & 1) nf |= (unsigned char)(1 << turn_side[s]); if (h >> s & 1) nh |= (unsigned char)(1 << turn_side[s]); }
                f = nf; h = nh;
            }
            shape_full[sh] = f; shape_hide[sh] = h;
        }
    }
}
static int covers(blk nb, int side)   /* does the neighbour fully hide a face looking at it from the cell on `side`'s opposite */
{
    if (nb == UNKNOWN) return 1;
    int m = BMAT(nb);
    return m != M_AIR && m != M_WATER && (shape_full[BSHP(nb)] >> side & 1);
}

/* ---------------------------------------------------------------- vertex buffers */
typedef struct { float x, y, z, u, v; unsigned char r, g, b, a; } Vert;
#define MAXQ 24000
#define MAXT 12000
static Vert *qv, *tv, *sq, *st;
static unsigned char *qtex, *ttex;
static int nq, nt;
static blk pad[18][18][18];
static const float SUN[3] = {0.46f, 0.82f, 0.31f};
static const float ao_k[4] = {0.5f, 0.68f, 0.84f, 1.0f};
static float dir_shade(float nx, float ny, float nz) { float d = nx * SUN[0] + ny * SUN[1] + nz * SUN[2]; return 0.62f + 0.45f * (d > 0 ? d : 0); }
/* a gentle normal of the natural ground around a point (cell coordinates inside the column) */
static float ground_shade(const Col *c, int x, int z)
{
    int x0 = clampi(x - 4, 0, 64), x1 = clampi(x + 4, 0, 64), z0 = clampi(z - 4, 0, 64), z1 = clampi(z + 4, 0, 64);
    float sx = (c->cor[clampi(z, 0, 64)][x1] - c->cor[clampi(z, 0, 64)][x0]) / 128.0f / ((x1 - x0) * 0.25f);
    float sz = (c->cor[z1][clampi(x, 0, 64)] - c->cor[z0][clampi(x, 0, 64)]) / 128.0f / ((z1 - z0) * 0.25f);
    float l = 1 / sqrtf(sx * sx + 1 + sz * sz);
    return dir_shade(-sx * l, l, -sz * l);
}
static float ground_at(const Col *c, int x, int z) { return c->cor[clampi(z, 0, 64)][clampi(x, 0, 64)] / 128.0f; }
/* skylight at a cell (column-local x, z, absolute row y) */
static float sky_light(const Col *c, int x, int y, int z)
{
    int t = c->top[clampi(z, 0, 63) * 64 + clampi(x, 0, 63)];
    if (y >= t) return 1;
    float l = 1 - 0.115f * (t - y) * 0.25f;
    return l < 0.1f ? 0.1f : l;
}
static void tint_at(const Col *c, float lx, float lz, float *o)   /* lx, lz: metres inside the column */
{
    lx = clampf(lx, 0, 15.999f); lz = clampf(lz, 0, 15.999f);
    int i = (int)lx, j = (int)lz;
    float fx = lx - i, fz = lz - j;
    for (int k = 0; k < 3; k++)
        o[k] = lerpf(lerpf(c->tint[j][i][k], c->tint[j][i + 1][k], fx), lerpf(c->tint[j + 1][i][k], c->tint[j + 1][i + 1][k], fx), fz) / 170.0f;
}
static unsigned char pk(float v) { return (unsigned char)(clampf(v, 0, 1) * 255.0f + 0.5f); }
static void put_vert(Vert *o, float x, float y, float z, float s, float t, float r, float g, float b, float a)
{
    o->x = x; o->y = y; o->z = z; o->u = s; o->v = t; o->r = pk(r); o->g = pk(g); o->b = pk(b); o->a = pk(a);
}
static void face_uv(const float *n, float x, float y, float z, float *s, float *t)
{
    float ax = fabsf(n[0]), ay = fabsf(n[1]), az = fabsf(n[2]);
    if (ay >= ax && ay >= az) { *s = x; *t = z; } else if (ax >= az) { *s = z; *t = y; } else { *s = x; *t = y; }
}
static int tex_of(int m, const float *n) { return mat_tex[m][n[1] > 0.5f ? 0 : n[1] < -0.5f ? 2 : 1]; }

/* ---------------------------------------------------------------- meshing one section */
static void fill_pad(int gsx, int gsy, int gsz)
{
    for (int dz = -1; dz <= 1; dz++) for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        const blk *cells; blk uni;
        sec_ref(gsx + dx, gsy + dy, gsz + dz, &cells, &uni);
        int x0 = dx < 0 ? 0 : dx == 0 ? 1 : 17, nx = dx == 0 ? 16 : 1, y0 = dy < 0 ? 0 : dy == 0 ? 1 : 17, ny = dy == 0 ? 16 : 1, z0 = dz < 0 ? 0 : dz == 0 ? 1 : 17, nz = dz == 0 ? 16 : 1;
        int sx0 = dx < 0 ? 15 : 0, sy0 = dy < 0 ? 15 : 0, sz0 = dz < 0 ? 15 : 0;
        for (int z = 0; z < nz; z++) for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++)
            pad[y0 + y][z0 + z][x0 + x] = cells ? cells[((sy0 + y) * 16 + sz0 + z) * 16 + sx0 + x] : uni;
    }
}
static int psolid(int x, int y, int z) { return is_solid(pad[y][z][x]); }
static int ao_corner(const int *c, int a, int pos, int du, int dv)
{
    int ua = (a + 1) % 3, va = (a + 2) % 3, f[3] = {c[0], c[1], c[2]};
    f[a] += pos ? 1 : -1;
    int p1[3] = {f[0], f[1], f[2]}, p2[3] = {f[0], f[1], f[2]}, p3[3] = {f[0], f[1], f[2]};
    p1[ua] += du; p2[va] += dv; p3[ua] += du; p3[va] += dv;
    int s1 = psolid(p1[0], p1[1], p1[2]), s2 = psolid(p2[0], p2[1], p2[2]), s3 = psolid(p3[0], p3[1], p3[2]);
    return s1 && s2 ? 0 : 3 - (s1 + s2 + s3);
}
static void emit_quad(int tex, const Vert *v) { if (nq < MAXQ) { for (int i = 0; i < 4; i++) qv[nq * 4 + i] = v[i]; qtex[nq++] = (unsigned char)tex; } }
static void emit_tri(int tex, const Vert *v) { if (nt < MAXT) { for (int i = 0; i < 3; i++) tv[nt * 3 + i] = v[i]; ttex[nt++] = (unsigned char)tex; } }

/* origin of the section being meshed, in column cells and absolute cell rows */
static Col *mcol;
static int mx0, my0, mz0;
static void cube_vertex_color(int m, int side, float x, float y, float z, int ao, float light, float *rgb)
{
    /* x, y, z: section-local metres */
    float n[3] = {0, 0, 0}, s;
    n[side >> 1] = side & 1 ? -1.0f : 1.0f;
    s = dir_shade(n[0], n[1], n[2]);
    if (side != 3 && y + my0 * 0.25f + WORLD_BOTTOM > ground_at(mcol, mx0 + (int)(x * 4), mz0 + (int)(z * 4)) - 1.5f) s = lerpf(s, ground_shade(mcol, mx0 + (int)(x * 4 + 0.5f), mz0 + (int)(z * 4 + 0.5f)), side == 2 ? 1.0f : 0.6f);
    float k = s * ao_k[ao] * light;
    rgb[0] = rgb[1] = rgb[2] = k;
    if ((m == M_GRASS && side == 2) || m == M_LEAVES) {
        float t[3];
        tint_at(mcol, (mx0 & 63) * 0.25f + x, (mz0 & 63) * 0.25f + z, t);
        for (int i = 0; i < 3; i++) rgb[i] *= t[i];
    }
}
static void greedy_cubes(void)
{
    static unsigned int mask[16][16];
    for (int side = 0; side < 6; side++) {
        int a = side >> 1, pos = !(side & 1), ua = (a + 1) % 3, va = (a + 2) % 3;
        for (int slice = 0; slice < 16; slice++) {
            int any = 0;
            for (int j = 0; j < 16; j++) for (int i = 0; i < 16; i++) {
                int c[3];
                c[a] = slice + 1; c[ua] = i + 1; c[va] = j + 1;
                blk b = pad[c[1]][c[2]][c[0]];
                mask[j][i] = 0;
                int m = BMAT(b);
                if (m == M_AIR || BSHP(b) != SH_CUBE) continue;
                int f[3] = {c[0], c[1], c[2]};
                f[a] += pos ? 1 : -1;
                blk nb = pad[f[1]][f[2]][f[0]];
                if (m == M_WATER) { if (side != 2 || nb != 0) continue; mask[j][i] = 1u << 30 | 15u << 24 | 3u * 0x55 << 16 | M_WATER; any = 1; continue; }
                if (covers(nb, side ^ 1)) continue;
                int aoc[4];
                int lx = c[0] - 1 + mx0, ly = c[1] - 1 + my0, lz = c[2] - 1 + mz0;
                float l = sky_light(mcol, lx + (a == 0 ? (pos ? 1 : -1) : 0), ly + (a == 1 ? (pos ? 1 : -1) : 0), lz + (a == 2 ? (pos ? 1 : -1) : 0));
                static const int du[4] = {-1, 1, 1, -1}, dv[4] = {-1, -1, 1, 1};
                unsigned int aoall = 0;
                for (int k = 0; k < 4; k++) { aoc[k] = ao_corner(c, a, pos, du[k], dv[k]); aoall |= (unsigned)aoc[k] << (2 * k); }
                mask[j][i] = 1u << 30 | (unsigned)(l * 15 + 0.5f) << 24 | aoall << 16 | (unsigned)m;
                any = 1;
            }
            if (!any) continue;
            for (int j = 0; j < 16; j++) for (int i = 0; i < 16; i++) {
                unsigned int key = mask[j][i];
                if (!key) continue;
                int w = 1, h = 1, aoall = key >> 16 & 255;
                int uniform = (aoall & 3) == (aoall >> 2 & 3) && (aoall & 3) == (aoall >> 4 & 3) && (aoall & 3) == (aoall >> 6 & 3);
                if (uniform) {
                    while (i + w < 16 && mask[j][i + w] == key) w++;
                    for (; j + h < 16; h++) { int ok = 1; for (int k = 0; k < w; k++) if (mask[j + h][i + k] != key) { ok = 0; break; } if (!ok) break; }
                }
                for (int q = 0; q < h; q++) for (int k = 0; k < w; k++) mask[j + q][i + k] = 0;
                int m = (int)(key & 255), lq = (int)(key >> 24 & 15);
                float light = lq / 15.0f, plane = (slice + pos) * 0.25f;
                /* corners in (u, v) order for a positive side; negative sides run the other way round */
                static const int cu[4] = {0, 1, 1, 0}, cv[4] = {0, 0, 1, 1};
                Vert vt[4];
                float nrm[3] = {0, 0, 0};
                nrm[a] = pos ? 1.0f : -1.0f;
                int tex = m == M_WATER ? TX_WATER : tex_of(m, nrm);
                for (int k = 0; k < 4; k++) {
                    int kk = pos ? k : (4 - k) & 3, ao = aoall >> (2 * kk) & 3;
                    float p[3];
                    p[a] = plane; p[ua] = (i + cu[kk] * w) * 0.25f; p[va] = (j + cv[kk] * h) * 0.25f;
                    float s, t, rgb[3];
                    face_uv(nrm, p[0], p[1], p[2], &s, &t);
                    if (m == M_WATER) { put_vert(&vt[k], p[0], p[1] - 0.04f, p[2], s, t, 1, 1, 1, 0.62f); continue; }
                    cube_vertex_color(m, side, p[0], p[1], p[2], ao, light, rgb);
                    put_vert(&vt[k], p[0], p[1], p[2], s, t, rgb[0], rgb[1], rgb[2], 1);
                }
                if (!uniform && ((aoall & 3) + (aoall >> 4 & 3)) < ((aoall >> 2 & 3) + (aoall >> 6 & 3))) {
                    Vert r0 = vt[0]; vt[0] = vt[1]; vt[1] = vt[2]; vt[2] = vt[3]; vt[3] = r0;
                }
                emit_quad(tex, vt);
            }
        }
    }
}
static void shaped_cells(void)
{
    for (int y = 1; y <= 16; y++) for (int z = 1; z <= 16; z++) for (int x = 1; x <= 16; x++) {
        blk b = pad[y][z][x];
        int m = BMAT(b), sh = BSHP(b);
        if (m == M_AIR || m == M_WATER || sh == SH_CUBE) continue;
        for (int pi = 0; pi < npoly[sh]; pi++) {
            const Poly *p = &polys[sh][pi];
            float light;
            int lx = x - 1 + mx0, ly = y - 1 + my0, lz = z - 1 + mz0;
            if (p->side >= 0) {
                static const int off[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
                blk nb = pad[y + off[(int)p->side][1]][z + off[(int)p->side][2]][x + off[(int)p->side][0]];
                if (covers(nb, p->side ^ 1) || (BSHP(nb) == sh && nb != UNKNOWN && is_opaque_mat(BMAT(nb)) && (shape_hide[sh] >> p->side & 1))) continue;
                light = sky_light(mcol, lx + off[(int)p->side][0], ly + off[(int)p->side][1], lz + off[(int)p->side][2]);
            } else light = sky_light(mcol, lx, ly + 1, lz);
            Vert vt[4];
            int tex = tex_of(m, p->nrm);
            for (int k = 0; k < p->n; k++) {
                float px = (x - 1 + p->v[k][0]) * 0.25f, py = (y - 1 + p->v[k][1]) * 0.25f, pz = (z - 1 + p->v[k][2]) * 0.25f, s, t, sh2;
                face_uv(p->nrm, px, py, pz, &s, &t);
                float gx = (mx0 & 63) + (x - 1 + p->v[k][0]), gz = (mz0 & 63) + (z - 1 + p->v[k][2]);
                sh2 = dir_shade(p->nrm[0], p->nrm[1], p->nrm[2]);
                if (p->nrm[1] > -0.5f && my0 * 0.25f + WORLD_BOTTOM + py > ground_at(mcol, (int)gx, (int)gz) - 1.5f) sh2 = lerpf(sh2, ground_shade(mcol, (int)(gx + 0.5f), (int)(gz + 0.5f)), p->nrm[1] > 0.3f ? 1.0f : 0.6f);
                float k2 = sh2 * light, rgb[3] = {k2, k2, k2};
                if ((m == M_GRASS && p->nrm[1] > 0.5f) || m == M_LEAVES) { float tt[3]; tint_at(mcol, gx * 0.25f, gz * 0.25f, tt); for (int i = 0; i < 3; i++) rgb[i] *= tt[i]; }
                put_vert(&vt[k], px, py, pz, s, t, rgb[0], rgb[1], rgb[2], 1);
            }
            if (p->n == 4) emit_quad(tex, vt); else emit_tri(tex, vt);
        }
    }
}

/* ---------------------------------------------------------------- display lists */
static GLuint tex_name[NTEX];
/* BXGL keeps few ranges of list names, so names come from one big range in blocks of LBLK; a freed block's lists are emptied */
#define LBLK 12
#define NLBLK 7000
static unsigned int list_origin;
static unsigned short list_free[NLBLK];
static int list_nfree;
static void lists_init(void)
{
    list_origin = glGenLists(LBLK * NLBLK);
    for (int i = 0; i < NLBLK; i++) list_free[i] = (unsigned short)i;
    list_nfree = NLBLK;
}
static int list_alloc(void) { return list_nfree ? (int)(list_origin + list_free[--list_nfree] * LBLK) : 0; }
static void list_blank(int name, int count) { for (int i = 0; i < count; i++) { glNewList((GLuint)(name + i), GL_COMPILE); glEndList(); } }
static void gl_drop_lists(Sec *s)
{
    if (s->list) { list_blank(s->list, __builtin_popcount(s->texmask)); list_free[list_nfree++] = (unsigned short)((s->list - (int)list_origin) / LBLK); }
    s->list = 0; s->texmask = 0;
}
static int quad_start[NTEX + 1], tri_start[NTEX + 1];
static long stat_q_cube, stat_q_shape, stat_t_shape, stat_builds;
static void sec_build(Col *c, int sxi, int szi, int sy)
{
    Sec *s = &c->sec[sy][szi * 4 + sxi];
    s->dirty = 0;
    if (!s->cells) {   /* a uniform section among equal ones has no faces */
        static const int o[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        int trivial = 1;
        for (int k = 0; k < 6 && trivial; k++) {
            const blk *nc; blk nu;
            sec_ref(c->cx * 4 + sxi + o[k][0], sy + o[k][1], c->cz * 4 + szi + o[k][2], &nc, &nu);
            if (nc || nu != s->uni) trivial = 0;
        }
        if (trivial) { gl_drop_lists(s); return; }
    }
    mcol = c; mx0 = sxi * 16; mz0 = szi * 16; my0 = sy * 16;
    fill_pad(c->cx * 4 + sxi, sy, c->cz * 4 + szi);
    nq = nt = 0;
    greedy_cubes();
    int q_cube = nq, t_cube = nt;
    shaped_cells();
    s->tri_cube = (unsigned short)(q_cube * 2); s->tri_shape = (unsigned short)((nq - q_cube) * 2 + nt - t_cube); stat_q_cube += q_cube; stat_q_shape += nq - q_cube; stat_t_shape += nt - t_cube; stat_builds++;
    gl_drop_lists(s);
    if (!nq && !nt) return;
    int qn[NTEX] = {0}, tn[NTEX] = {0};
    for (int i = 0; i < nq; i++) qn[qtex[i]]++;
    for (int i = 0; i < nt; i++) tn[ttex[i]]++;
    unsigned int mask = 0;
    int qo = 0, to = 0;
    for (int t = 0; t < NTEX; t++) { quad_start[t] = qo; tri_start[t] = to; qo += qn[t]; to += tn[t]; if (qn[t] || tn[t]) mask |= 1u << t; }
    quad_start[NTEX] = qo; tri_start[NTEX] = to;
    int qpos[NTEX], tpos[NTEX];
    for (int t = 0; t < NTEX; t++) { qpos[t] = quad_start[t]; tpos[t] = tri_start[t]; }
    for (int i = 0; i < nq; i++) { int d = qpos[qtex[i]]++; for (int k = 0; k < 4; k++) sq[d * 4 + k] = qv[i * 4 + k]; }
    for (int i = 0; i < nt; i++) { int d = tpos[ttex[i]]++; for (int k = 0; k < 3; k++) st[d * 3 + k] = tv[i * 3 + k]; }
    while (__builtin_popcount(mask) > LBLK) mask &= mask - 1;
    int base = list_alloc(), rank = 0;
    if (!base) return;
    s->list = base; s->texmask = mask;
    for (int t = 0; t < NTEX; t++) {
        if (!(mask >> t & 1)) continue;
        glNewList((GLuint)(base + rank++), GL_COMPILE);
        if (qn[t]) {
            glVertexPointer(3, GL_FLOAT, sizeof(Vert), &sq[0].x); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &sq[0].r); glTexCoordPointer(2, GL_FLOAT, sizeof(Vert), &sq[0].u);
            glDrawArrays(GL_QUADS, quad_start[t] * 4, qn[t] * 4);
        }
        if (tn[t]) {
            glVertexPointer(3, GL_FLOAT, sizeof(Vert), &st[0].x); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &st[0].r); glTexCoordPointer(2, GL_FLOAT, sizeof(Vert), &st[0].u);
            glDrawArrays(GL_TRIANGLES, tri_start[t] * 3, tn[t] * 3);
        }
        glEndList();
    }
}

/* ---------------------------------------------------------------- far tiles: height field with the terrain's own colours */
typedef struct { int used, level, tx, tz, stamp, list, tri_list; } Tile;
#define NTILE 160
static Tile tiles[NTILE];
static int frame_no;
static void far_color(float x, float z, float h, float sx, float sz, int level, float *rgb)
{
    float t0 = climate_t(x, z), hu = climate_h(x, z);
    int b = biome_of(t0, hu, h), m;
    float slope = fmaxf(fabsf(sx), fabsf(sz));
    float snow_line = SNOW_M + perlin2(&N.snow, x / 30, z / 30) * 8;
    if (b == B_SNOWY) snow_line = -1e9f; else if (b == B_TAIGA) snow_line -= 30;
    if (h < SEA_M - 1) m = M_SAND;
    else if (b == B_DESERT || h < BEACH_M) m = M_SAND;
    else if (slope > 1.3f) m = M_STONE;
    else if (h > snow_line) m = M_SNOW;
    else m = M_GRASS;
    for (int i = 0; i < 3; i++) rgb[i] = mat_rgb[m][i] / 255.0f;
    if (m == M_GRASS) { float t[3]; foliage_tint(t0, hu, h, t); for (int i = 0; i < 3; i++) rgb[i] *= t[i]; }
    if (m == M_STONE) { rgb[0] *= 0.9f; rgb[1] *= 0.9f; rgb[2] *= 0.95f; }
    if (level >= 1 && m == M_GRASS && (b == B_FOREST || b == B_TAIGA || b == B_SWAMP)) { rgb[0] *= 0.72f; rgb[1] *= 0.8f; rgb[2] *= 0.72f; }
    float l = 1 / sqrtf(sx * sx + 1 + sz * sz), shade = dir_shade(-sx * l, l, -sz * l);
    float j = 0.95f + 0.1f * hash_f((int)x, level, (int)z, 5);
    for (int i = 0; i < 3; i++) rgb[i] *= shade * j;
}
#define TNMAX 16
static void tile_build(Tile *t)
{
    const int TN = t->level == 0 ? 16 : 8;
    static Vert row[1][(TNMAX + 1) * 2];
    static float H[TNMAX + 1][TNMAX + 1];
    float size = 16.0f * (1 << t->level), sp = size / TN, x0 = t->tx * size, z0 = t->tz * size;
    for (int j = 0; j <= TN; j++) for (int i = 0; i <= TN; i++) H[j][i] = terrain_h(x0 + i * sp, z0 + j * sp);
    if (!t->list) t->list = list_alloc();
    if (!t->list) return;
    t->tri_list = t->list + 1;
    glNewList((GLuint)t->list, GL_COMPILE);
    for (int j = 0; j < TN; j++) {
        for (int k = 0; k < 2; k++) for (int i = 0; i <= TN; i++) {
            int jj = j + k;
            float x = x0 + i * sp, z = z0 + jj * sp, h = H[jj][i];
            float sx = (H[jj][i < TN ? i + 1 : i] - H[jj][i > 0 ? i - 1 : i]) / ((i > 0 && i < TN ? 2 : 1) * sp);
            float sz = (H[jj < TN ? jj + 1 : jj][i] - H[jj > 0 ? jj - 1 : jj][i]) / ((jj > 0 && jj < TN ? 2 : 1) * sp);
            float rgb[3], y = h;
            far_color(x, z, h, sx, sz, t->level, rgb);
            if (h < SEA_M) { float d = clampf((SEA_M - h) / 12, 0, 1); y = SEA_M; rgb[0] = lerpf(0.25f, 0.1f, d); rgb[1] = lerpf(0.5f, 0.28f, d); rgb[2] = lerpf(0.78f, 0.55f, d); }
            put_vert(&row[0][i * 2 + k], x, y, z, 0, 0, rgb[0], rgb[1], rgb[2], 1);
        }
        static Vert strip[(TNMAX + 1) * 2];
        for (int i = 0; i <= TN; i++) { strip[i * 2] = row[0][i * 2 + 1]; strip[i * 2 + 1] = row[0][i * 2]; }
        glVertexPointer(3, GL_FLOAT, sizeof(Vert), &strip[0].x); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &strip[0].r);
        glDrawArrays(GL_QUAD_STRIP, 0, (TN + 1) * 2);
    }
    {   /* skirts: the four edges hang down so seams to other levels stay closed */
        float drop = sp * 1.2f + 1.5f;
        static Vert sk[(TNMAX + 1) * 2];
        for (int e = 0; e < 4; e++) {
            for (int i = 0; i <= TN; i++) {
                int ii = e < 2 ? i : (e == 2 ? 0 : TN), jj = e < 2 ? (e == 0 ? 0 : TN) : i;
                float x = x0 + ii * sp, z = z0 + jj * sp, h = H[jj][ii], rgb[3], y = h < SEA_M ? SEA_M : h;
                far_color(x, z, h, 0, 0, t->level, rgb);
                if (h < SEA_M) { rgb[0] = 0.2f; rgb[1] = 0.4f; rgb[2] = 0.7f; }
                put_vert(&sk[i * 2], x, y, z, 0, 0, rgb[0], rgb[1], rgb[2], 1);
                put_vert(&sk[i * 2 + 1], x, (h < SEA_M ? h : y) - drop, z, 0, 0, rgb[0] * 0.8f, rgb[1] * 0.8f, rgb[2] * 0.8f, 1);
            }
            glVertexPointer(3, GL_FLOAT, sizeof(Vert), &sk[0].x); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &sk[0].r);
            glDrawArrays(GL_QUAD_STRIP, 0, (TN + 1) * 2);
        }
    }
    glEndList();
    /* trees as small cones on the finer levels */
    glNewList((GLuint)t->tri_list, GL_COMPILE);
    if (t->level <= 1) {
        static Vert tv2[64 * 12];
        int n = 0;
        for (int iz = (int)floorf((z0 - 3) / 7); iz <= (int)floorf((z0 + size + 3) / 7); iz++)
            for (int ix = (int)floorf((x0 - 3) / 7); ix <= (int)floorf((x0 + size + 3) / 7); ix++) {
                Tree tr;
                if (n > 64 * 12 - 12 || !tree_at(ix, iz, &tr) || tr.x < x0 || tr.x >= x0 + size || tr.z < z0 || tr.z >= z0 + size) continue;
                float ft[3], s = tr.scale;
                foliage_tint(climate_t(tr.x, tr.z), climate_h(tr.x, tr.z), tr.y, ft);
                float r = 0.2f * ft[0], g = 0.42f * ft[1], b = 0.16f * ft[2];
                float yb, yt, rad;
                if (tr.kind == T_PINE) { yb = tr.y + 1.6f * s; yt = tr.y + 9 * s; rad = 2.2f * s; }
                else if (tr.kind == T_BROAD) { yb = tr.y + 2.8f * s; yt = tr.y + 7.2f * s; rad = 2.4f * s; }
                else if (tr.kind == T_ACACIA) { yb = tr.y + 3.2f * s; yt = tr.y + 4.4f * s; rad = 3 * s; }
                else { yb = tr.y; yt = tr.y + 2.4f * s; rad = 0.4f; r = 0.2f; g = 0.45f; b = 0.15f; }
                for (int k = 0; k < 4; k++) {   /* a four sided pyramid */
                    float a0 = k * 1.5708f + 0.4f, a1 = a0 + 1.5708f;
                    float sh = 0.75f + 0.25f * (k & 1);
                    put_vert(&tv2[n++], tr.x + cosf(a0) * rad, yb, tr.z + sinf(a0) * rad, 0, 0, r * sh, g * sh, b * sh, 1);
                    put_vert(&tv2[n++], tr.x, yt, tr.z, 0, 0, r * sh * 1.2f, g * sh * 1.2f, b * sh * 1.2f, 1);
                    put_vert(&tv2[n++], tr.x + cosf(a1) * rad, yb, tr.z + sinf(a1) * rad, 0, 0, r * sh, g * sh, b * sh, 1);
                }
            }
        if (n) { glVertexPointer(3, GL_FLOAT, sizeof(Vert), &tv2[0].x); glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &tv2[0].r); glDrawArrays(GL_TRIANGLES, 0, n); }
    }
    glEndList();
}
static int builds_left;
static Tile *tile_get(int level, int tx, int tz, int build)
{
    Tile *free_t = 0, *old = 0;
    for (int i = 0; i < NTILE; i++) {
        Tile *t = &tiles[i];
        if (t->used && t->level == level && t->tx == tx && t->tz == tz) { t->stamp = frame_no; return t; }
        if (!t->used) free_t = t;
        else if (!old || t->stamp < old->stamp) old = t;
    }
    if (!build) return 0;
    Tile *t = free_t ? free_t : old;
    if (!t || (!free_t && t->stamp >= frame_no - 1)) return 0;
    t->used = 1; t->level = level; t->tx = tx; t->tz = tz; t->stamp = frame_no;
    tile_build(t);
    builds_left--;
    return t;
}

/* ---------------------------------------------------------------- view frustum and the draw loop */
static float fr[4][4];
static float fcx, fcy, fcz;
static void frustum_set(float x, float y, float z, float yaw, float pitch, float fovy, float aspect)
{
    float f[3] = {-sinf(yaw) * cosf(pitch), sinf(pitch), -cosf(yaw) * cosf(pitch)}, r[3] = {cosf(yaw), 0, -sinf(yaw)};
    float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    float tv_ = tanf(fovy * 0.5f), th = tv_ * aspect, lh = 1 / sqrtf(1 + th * th), lv = 1 / sqrtf(1 + tv_ * tv_);
    for (int k = 0; k < 3; k++) {
        fr[0][k] = (r[k] + f[k] * th) * lh;       /* left */
        fr[1][k] = (-r[k] + f[k] * th) * lh;      /* right */
        fr[2][k] = (u[k] + f[k] * tv_) * lv;      /* bottom */
        fr[3][k] = (-u[k] + f[k] * tv_) * lv;     /* top */
    }
    for (int p = 0; p < 4; p++) fr[p][3] = -(fr[p][0] * x + fr[p][1] * y + fr[p][2] * z);
    fcx = x; fcy = y; fcz = z;
}
static int box_visible(float x0, float y0, float z0, float sx, float sy, float sz)
{
    for (int p = 0; p < 4; p++) {
        float px = fr[p][0] > 0 ? x0 + sx : x0, py = fr[p][1] > 0 ? y0 + sy : y0, pz = fr[p][2] > 0 ? z0 + sz : z0;
        if (fr[p][0] * px + fr[p][1] * py + fr[p][2] * pz + fr[p][3] < 0) return 0;
    }
    return 1;
}
typedef struct { const Sec *s; float x, y, z; } Vis;
#define MAXVIS 3000
static Vis vis[MAXVIS];
static int nvis;
static float view_far = 200, vox_r = 40;
static int cam_under;   /* the camera is below the ground: caves and everything under the surface are drawn */
/* a section more than 6 m under the natural ground: nothing to see from outside, so it is neither drawn nor meshed */
static int sec_hidden(const Col *c, int k, int sy) { return !cam_under && cell_y(sy * 16 + 16) < c->gmin[k] - 6; }
static int stat_tiles, stat_secs, stat_tri_cube, stat_tri_shape, stat_tri_cube_sum, stat_tri_shape_sum, stat_frames;
static int is_voxel(int cx, int cz)
{
    float dx = cx * 16 + 8 - fcx, dz = cz * 16 + 8 - fcz;
    if (dx * dx + dz * dz >= vox_r * vox_r) return 0;
    const Col *c = col_find(cx, cz);
    return c && c->ready;
}
static void draw_tile_tree(int level, int tx, int tz)
{
    float size = 16.0f * (1 << level), cx = (tx + 0.5f) * size, cz = (tz + 0.5f) * size, dx = cx - fcx, dz = cz - fcz, d = sqrtf(dx * dx + dz * dz);
    float rad = size * 0.72f;
    if (d - rad > view_far) return;
    if (d > rad) for (int p = 0; p < 4; p++) if (fr[p][0] * cx + fr[p][2] * cz + fr[p][1] * (fcy - 20) + fr[p][3] < -rad - 40) return;
    if (level == 0) {
        if (is_voxel(tx, tz)) return;
    } else if (d < 2.0f * size) {
        draw_tile_tree(level - 1, tx * 2, tz * 2); draw_tile_tree(level - 1, tx * 2 + 1, tz * 2); draw_tile_tree(level - 1, tx * 2, tz * 2 + 1); draw_tile_tree(level - 1, tx * 2 + 1, tz * 2 + 1);
        return;
    }
    Tile *t = tile_get(level, tx, tz, builds_left > 0);
    if (!t) return;
    glCallList((GLuint)t->list);
    if (level <= 1 && d < 130) glCallList((GLuint)t->tri_list);
    stat_tiles++;
}
static void draw_terrain(float aspect_unused)
{
    (void)aspect_unused;
    /* near sections: columns nearest first */
    static Col *order[NCOLP];
    static float dist[NCOLP];
    int n = 0;
    for (int i = 0; i < NCOLP; i++) {
        Col *c = &colpool[i];
        if (!c->used || !c->ready) continue;
        if (!is_voxel(c->cx, c->cz)) continue;
        float dx = c->cx * 16 + 8 - fcx, dz = c->cz * 16 + 8 - fcz, d = dx * dx + dz * dz;
        int k = n++;
        while (k > 0 && dist[k - 1] > d) { dist[k] = dist[k - 1]; order[k] = order[k - 1]; k--; }
        dist[k] = d; order[k] = c;
    }
    nvis = 0;
    for (int i = 0; i < n; i++) {
        Col *c = order[i];
        if (!box_visible(c->cx * 16.0f, WORLD_BOTTOM + c->lo * 4.0f, c->cz * 16.0f, 16, (c->hi - c->lo + 1) * 4.0f, 16)) continue;
        for (int sy = c->hi; sy >= c->lo; sy--) for (int k = 0; k < 16; k++) {
            const Sec *s = &c->sec[sy][k];
            if (!s->list || sec_hidden(c, k, sy)) continue;
            float x = c->cx * 16.0f + (k & 3) * 4, y = WORLD_BOTTOM + sy * 4.0f, z = c->cz * 16.0f + (k >> 2) * 4;
            if (nvis < MAXVIS && box_visible(x, y, z, 4, 4, 4)) { vis[nvis].s = s; vis[nvis].x = x; vis[nvis].y = y; vis[nvis].z = z; nvis++; }
        }
    }
    stat_secs = nvis; stat_tri_cube = stat_tri_shape = 0;
    for (int i = 0; i < nvis; i++) { stat_tri_cube += vis[i].s->tri_cube; stat_tri_shape += vis[i].s->tri_shape; }
    stat_tri_cube_sum += stat_tri_cube; stat_tri_shape_sum += stat_tri_shape; stat_frames++;
    glEnable(GL_TEXTURE_2D);
    for (int t = 0; t < NTEX; t++) {
        if (t == TX_WATER) continue;
#ifdef NO_LEAVES
        if (t == TX_LEAVES) continue;
#endif
        glBindTexture(GL_TEXTURE_2D, tex_name[t]);
        for (int i = 0; i < nvis; i++) {
            const Sec *s = vis[i].s;
            if (!(s->texmask >> t & 1)) continue;
            glPushMatrix(); glTranslatef(vis[i].x, vis[i].y, vis[i].z);
            glCallList((GLuint)(s->list + __builtin_popcount(s->texmask & ((1u << t) - 1))));
            glPopMatrix();
        }
    }
    glDisable(GL_TEXTURE_2D);
    stat_tiles = 0;
    glDisable(GL_CULL_FACE);
    int rl = 3;   /* roots: 128 m tiles around the camera */
    int rs = 128, rtx = (int)floorf(fcx / rs), rtz = (int)floorf(fcz / rs);
#ifndef NO_TILES
    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) draw_tile_tree(rl, rtx + dx, rtz + dz);
#endif
    glEnable(GL_CULL_FACE);
    /* water last, blended */
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tex_name[TX_WATER]);
    glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    for (int i = nvis - 1; i >= 0; i--) {
        const Sec *s = vis[i].s;
        if (!(s->texmask >> TX_WATER & 1)) continue;
        glPushMatrix(); glTranslatef(vis[i].x, vis[i].y, vis[i].z);
        glCallList((GLuint)(s->list + __builtin_popcount(s->texmask & ((1u << TX_WATER) - 1))));
        glPopMatrix();
    }
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glEnable(GL_CULL_FACE); glDisable(GL_TEXTURE_2D);
}
