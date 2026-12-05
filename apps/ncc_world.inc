/* NoCubeCraft for Barnix: the world. Noise, terrain generator (NoCubeCraft's height map, biomes, caves, ores, trees), 25 cm
 * cells with shapes in 16x16x16 sections, 16 m columns streamed around the player, edits kept apart from the generated
 * terrain. Included by nocubecraft.c; needs bxgl_alloc/bxgl_free. */

static inline float ffloor(float x) { int i = (int)x; return (float)(i - (x < (float)i)); }
#define floorf(x) ffloor(x)

/* ---------------------------------------------------------------- noise */
typedef struct { unsigned char p[512]; } Perm;
static void perm_init(Perm *n, unsigned int seed)
{
    unsigned char t[256];
    unsigned int s = seed * 2654435761U + 12345;
    for (int i = 0; i < 256; i++) t[i] = (unsigned char)i;
    for (int i = 255; i > 0; i--) { s = s * 1664525U + 1013904223U; int j = (int)((s >> 8) % (unsigned)(i + 1)); unsigned char x = t[i]; t[i] = t[j]; t[j] = x; }
    for (int i = 0; i < 512; i++) n->p[i] = t[i & 255];
}
static float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float grad2(int h, float x, float y)
{
    switch (h & 7) { case 0: return x + y; case 1: return y - x; case 2: return x - y; case 3: return -x - y; case 4: return x; case 5: return -x; case 6: return y; default: return -y; }
}
static float perlin2(const Perm *n, float x, float y)
{
    float fx = floorf(x), fy = floorf(y);
    int xi = (int)fx & 255, yi = (int)fy & 255;
    x -= fx; y -= fy;
    float u = fade(x), v = fade(y);
    int a = n->p[xi] + yi, b = n->p[xi + 1] + yi;
    return lerpf(lerpf(grad2(n->p[a], x, y), grad2(n->p[b], x - 1, y), u), lerpf(grad2(n->p[a + 1], x, y - 1), grad2(n->p[b + 1], x - 1, y - 1), u), v);
}
static float grad3(int h, float x, float y, float z)
{
    h &= 15;
    float u = h < 8 ? x : y, v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}
static float perlin3(const Perm *n, float x, float y, float z)
{
    float fx = floorf(x), fy = floorf(y), fz = floorf(z);
    int xi = (int)fx & 255, yi = (int)fy & 255, zi = (int)fz & 255;
    x -= fx; y -= fy; z -= fz;
    float u = fade(x), v = fade(y), w = fade(z);
    int a = n->p[xi] + yi, aa = n->p[a] + zi, ab = n->p[a + 1] + zi, b = n->p[xi + 1] + yi, ba = n->p[b] + zi, bb = n->p[b + 1] + zi;
    return lerpf(lerpf(lerpf(grad3(n->p[aa], x, y, z), grad3(n->p[ba], x - 1, y, z), u), lerpf(grad3(n->p[ab], x, y - 1, z), grad3(n->p[bb], x - 1, y - 1, z), u), v),
                 lerpf(lerpf(grad3(n->p[aa + 1], x, y, z - 1), grad3(n->p[ba + 1], x - 1, y, z - 1), u), lerpf(grad3(n->p[ab + 1], x, y - 1, z - 1), grad3(n->p[bb + 1], x - 1, y - 1, z - 1), u), v), w);
}
static float fbm2(const Perm *n, float x, float z, int oct, float freq)
{
    float s = 0, a = 1;
    x *= freq; z *= freq;
    for (int o = 0; o < oct; o++) { s += a * perlin2(n, x + o * 31.7f, z + o * 17.9f); a *= 0.5f; x *= 2; z *= 2; }
    return s;
}
static float ridged2(const Perm *n, float x, float z, int oct, float freq)
{
    float s = 0, a = 1, wsum = 0, weight = 1;
    x *= freq; z *= freq;
    for (int o = 0; o < oct; o++) {
        float g = 1 - fabsf(perlin2(n, x + o * 31.7f, z + o * 17.9f));
        g *= g; g *= weight;
        weight = g * 2 > 1 ? 1 : g * 2;
        s += g * a; wsum += a; a *= 0.5f; x *= 2; z *= 2;
    }
    return s / wsum * 1.25f - 1;
}
static unsigned int hash3(int x, int y, int z, unsigned int salt)
{
    unsigned int h = (unsigned int)x * 374761393U + (unsigned int)y * 668265263U + (unsigned int)z * 2147483647U + salt * 1274126177U;
    h = (h ^ (h >> 13)) * 1274126177U;
    return h ^ (h >> 16);
}
static float hash_f(int x, int y, int z, unsigned int salt) { return (hash3(x, y, z, salt) & 0xffffff) / 16777216.0f; }
static float value_noise(float x, float y, float z, unsigned int seed)
{
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float tx = x - ix, ty = y - iy, tz = z - iz;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty); tz = tz * tz * (3 - 2 * tz);
    float s = 0;
    for (int c = 0; c < 8; c++) {
        int ox = c & 1, oy = c >> 1 & 1, oz = c >> 2;
        s += hash_f(ix + ox, iy + oy, iz + oz, seed) * (ox ? tx : 1 - tx) * (oy ? ty : 1 - ty) * (oz ? tz : 1 - tz);
    }
    return s;
}
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static float ramp(float a, float b, float v) { float k = clampf((v - a) / (b - a), 0, 1); return k * k * (3 - 2 * k); }

/* ---------------------------------------------------------------- the terrain function (metres) */
#define SEA_M 15.5f
#define BEACH_M (SEA_M + 2.5f)
#define SNOW_M 82.0f
#define PINE_M 50.0f
#define BEDROCK_M (-64.0f)
#define WORLD_BOTTOM (-68.0f)   /* metres at cell row 0 */
static struct { Perm cont, hill, mount, cave_a, cave_b, cavern, ent, coal, iron, forest, snow, temp, humid; } N;
static unsigned int world_seed;
static void noise_init(unsigned int seed)
{
    world_seed = seed;
    perm_init(&N.cont, seed); perm_init(&N.hill, seed + 1); perm_init(&N.mount, seed + 2); perm_init(&N.cave_a, seed + 3); perm_init(&N.cave_b, seed + 4);
    perm_init(&N.coal, seed + 5); perm_init(&N.iron, seed + 6); perm_init(&N.forest, seed + 7); perm_init(&N.snow, seed + 8); perm_init(&N.cavern, seed + 9);
    perm_init(&N.ent, seed + 10); perm_init(&N.temp, seed + 11); perm_init(&N.humid, seed + 12);
}
static float terrain_h(float x, float z)
{
    float continent = fbm2(&N.cont, x, z, 4, 1 / 700.0f), hills = fbm2(&N.hill, x, z, 5, 1 / 140.0f) * 12;
    float mask = clampf((continent - 0.0f) / 0.3f, 0, 1);
    float m = ridged2(&N.mount, x, z, 5, 1 / 400.0f) * 0.5f + 0.5f;
    return 24 + continent * 28 + hills + m * m * 90 * mask;
}
enum { B_PLAINS, B_FOREST, B_TAIGA, B_SNOWY, B_DESERT, B_SAVANNA, B_SWAMP };
static float climate_t(float x, float z) { return fbm2(&N.temp, x, z, 3, 1 / 900.0f) * (1.6f / 1.65f) + 0.1f; }
static float climate_h(float x, float z) { return fbm2(&N.humid, x, z, 3, 1 / 700.0f) * (1.6f / 1.65f); }
static int biome_of(float t0, float hu, float h)
{
    float t = t0 - fmaxf((h - 40) / 90, 0);
    if (t < -0.4f) return B_SNOWY;
    if (t < -0.12f) return B_TAIGA;
    if (t > 0.35f) return hu < -0.05f ? B_DESERT : B_SAVANNA;
    if (hu > 0.3f && h < 26) return B_SWAMP;
    return hu > -0.05f ? B_FOREST : B_PLAINS;
}
/* grass and leaf colour: lush, dry, cold or swampy */
static void foliage_tint(float t0, float hu, float h, float *out)
{
    float t = t0 - fmaxf((h - 40) / 90, 0);
    static const float dry[3] = {1.45f, 1.1f, 0.55f}, cold[3] = {0.75f, 0.92f, 0.9f}, swamp[3] = {0.55f, 0.62f, 0.32f};
    float kd = ramp(0.15f, 0.45f, t), kc = ramp(-0.05f, -0.4f, t), ks = ramp(0.2f, 0.35f, hu) * ramp(0.35f, 0.15f, fabsf(t));
    for (int i = 0; i < 3; i++) { float c = lerpf(1, dry[i], kd); c = lerpf(c, cold[i], kc); out[i] = lerpf(c, swamp[i], ks); }
}

/* ---------------------------------------------------------------- blocks and shapes */
typedef unsigned short blk;              /* material << 4 | shape */
#define BK(m, s) ((blk)((m) << 4 | (s)))
#define BMAT(b) ((b) >> 4)
#define BSHP(b) ((b) & 15)
#define UNKNOWN 0xffff
enum { SH_CUBE, SH_SLAB, SH_TOP, SH_SLOPE /* 3..6: rising to +X, +Z, -X, -Z */, SH_OUTER = 7 /* 7..10 */, SH_INNER = 11 /* 11..14 */, NSHAPE = 15 };
static int is_water(blk b) { return BMAT(b) == M_WATER; }
static int is_opaque_mat(int m) { return m != M_AIR && m != M_WATER; }
static int is_solid(blk b) { return b != UNKNOWN && is_opaque_mat(BMAT(b)); }   /* collision and occlusion */

/* the four top corners of a cell, high or low (+X+Z, -X+Z, -X-Z, +X-Z) to a shape; -1 for none */
static int corner_shape(const int *hi)
{
    int n = hi[0] + hi[1] + hi[2] + hi[3];
    if (n == 0) return -1;
    if (n == 4) return SH_CUBE;
    if (n == 1) { for (int i = 0; i < 4; i++) if (hi[i]) return SH_OUTER + i; }
    if (n == 3) { for (int i = 0; i < 4; i++) if (!hi[i]) return SH_INNER + (i + 2) % 4; }
    for (int i = 0; i < 4; i++) if (hi[i] && hi[(i + 1) % 4]) return SH_SLOPE + (i + 1) % 4;
    return SH_CUBE;
}

/* ---------------------------------------------------------------- column generator */
#define NSY 57                                   /* sections high: -68 m to 160 m */
#define CELLS_Y (NSY * 16)
static float cell_y(int yi) { return WORLD_BOTTOM + yi * 0.25f; }
typedef struct { float h, t, hu, snow, bed, ent; } Lat;
typedef struct { float x, y, z, scale; int kind; unsigned int seed; } Tree;
enum { T_BROAD, T_PINE, T_ACACIA, T_CACTUS };
#define MAXTREE 48
static struct {
    int cx, cz, valid, ntrees;
    float hmin, hmax;
    Lat lat[17][17];
    float cor[65][65];
    unsigned char surf[4096], sub[4096], capt[4096];   /* per cell column: surface, subsoil, cave start depth (1/8 m) */
    Tree trees[MAXTREE];
} G;

static int tree_at(int ix, int iz, Tree *t)
{
    unsigned int h = hash3(ix, 7, iz, world_seed);
    float x = ix * 7 + (h % 1000) / 1000.0f * 7, z = iz * 7 + ((h >> 10) % 1000) / 1000.0f * 7;
    float ground = terrain_h(x, z), t0 = climate_t(x, z), hu = climate_h(x, z);
    int b = biome_of(t0, hu, ground), kind = T_BROAD;
    float density = 1;
    switch (b) {
    case B_FOREST: break; case B_PLAINS: density = 0.1f; break; case B_SWAMP: density = 0.55f; break;
    case B_TAIGA: density = 0.9f; kind = T_PINE; break; case B_SNOWY: density = 0.15f; kind = T_PINE; break;
    case B_SAVANNA: density = 0.12f; kind = T_ACACIA; break; default: density = 0.06f; kind = T_CACTUS; break;
    }
    float chance = kind == T_CACTUS ? density : clampf((fbm2(&N.forest, x, z, 3, 1 / 220.0f) + 0.1f) * 2.5f, 0, 0.8f) * density;
    if ((hash3(ix, 8, iz, world_seed) >> 20) / 4096.0f > chance) return 0;
    if (ground < BEACH_M + 0.5f || ground > SNOW_M - 8) return 0;
    float s1 = fabsf(terrain_h(x + 1, z) - terrain_h(x - 1, z)), s2 = fabsf(terrain_h(x, z + 1) - terrain_h(x, z - 1));
    if (s1 > 1 || s2 > 1) return 0;
    t->x = x; t->y = ground; t->z = z;
    t->seed = hash3(ix, 9, iz, world_seed);
    t->scale = 0.8f + (t->seed % 1000) / 1000.0f * 0.5f;
    t->kind = kind == T_BROAD && ground > PINE_M ? T_PINE : kind;
    return 1;
}
static void gen_begin(int cx, int cz)
{
    if (G.valid && G.cx == cx && G.cz == cz) return;
    G.cx = cx; G.cz = cz; G.valid = 1;
    G.hmin = 1e9f; G.hmax = -1e9f;
    for (int j = 0; j < 17; j++) for (int i = 0; i < 17; i++) {
        float x = (float)(cx * 16 + i), z = (float)(cz * 16 + j);
        Lat *l = &G.lat[j][i];
        l->h = terrain_h(x, z); l->t = climate_t(x, z); l->hu = climate_h(x, z);
        l->snow = perlin2(&N.snow, x / 30, z / 30); l->bed = perlin2(&N.snow, x / 9, z / 9); l->ent = perlin2(&N.ent, x / 70, z / 70);
        if (l->h < G.hmin) G.hmin = l->h;
        if (l->h > G.hmax) G.hmax = l->h;
    }
    for (int b = 0; b < 65; b++) for (int a = 0; a < 65; a++) {
        int i = a >> 2, j = b >> 2;
        if (i > 15) i = 15;
        if (j > 15) j = 15;
        float fx = (a - i * 4) / 4.0f, fz = (b - j * 4) / 4.0f;
        G.cor[b][a] = lerpf(lerpf(G.lat[j][i].h, G.lat[j][i + 1].h, fx), lerpf(G.lat[j + 1][i].h, G.lat[j + 1][i + 1].h, fx), fz);
    }
    for (int z = 0; z < 64; z++) for (int x = 0; x < 64; x++) {
        int i = x >> 2, j = z >> 2;
        float fx = ((x & 3) + 0.5f) / 4, fz = ((z & 3) + 0.5f) / 4;
#define BL(f) lerpf(lerpf(G.lat[j][i].f, G.lat[j][i + 1].f, fx), lerpf(G.lat[j + 1][i].f, G.lat[j + 1][i + 1].f, fx), fz)
        float t0 = BL(t), hu = BL(hu), snow = BL(snow), bed = BL(bed), ent = BL(ent);
#undef BL
        float h = (G.cor[z][x] + G.cor[z][x + 1] + G.cor[z + 1][x] + G.cor[z + 1][x + 1]) * 0.25f;
        float dx = (G.cor[z][x + 1] + G.cor[z + 1][x + 1] - G.cor[z][x] - G.cor[z + 1][x]) * 0.5f / 0.25f / 2;
        float dz = (G.cor[z + 1][x] + G.cor[z + 1][x + 1] - G.cor[z][x] - G.cor[z][x + 1]) * 0.5f / 0.25f / 2;
        float slope = fmaxf(fabsf(dx), fabsf(dz));
        int bi = biome_of(t0, hu, h), surf, sub;
        float snow_line = SNOW_M + snow * 8;
        if (bi == B_SNOWY) snow_line = -1e9f; else if (bi == B_TAIGA) snow_line -= 30;
        if (h < SEA_M - 1) { surf = sub = bed > 0.35f ? M_CLAY : bed < -0.4f ? M_GRAVEL : M_SAND; }
        else if (bi == B_DESERT) { surf = M_SAND; sub = M_SANDSTONE; }
        else if (h < BEACH_M) surf = sub = M_SAND;
        else if (slope > 1.3f) surf = sub = M_STONE;
        else if (h > snow_line) { surf = M_SNOW; sub = h > SNOW_M + 10 ? M_ICE : M_STONE; }
        else if (bi == B_SWAMP) { surf = M_GRASS; sub = M_CLAY; }
        else { surf = M_GRASS; sub = M_DIRT; }
        float open = clampf((ent - 0.38f) / 0.12f, 0, 1);
        G.surf[z * 64 + x] = (unsigned char)surf; G.sub[z * 64 + x] = (unsigned char)sub;
        G.capt[z * 64 + x] = (unsigned char)((4 + (0.2f - 4) * open) * 8);
    }
    G.ntrees = 0;
    for (int iz = (int)floorf((cz * 16 - 3.5f) / 7); iz <= (int)floorf((cz * 16 + 19.5f) / 7); iz++)
        for (int ix = (int)floorf((cx * 16 - 3.5f) / 7); ix <= (int)floorf((cx * 16 + 19.5f) / 7); ix++)
            if (G.ntrees < MAXTREE && tree_at(ix, iz, &G.trees[G.ntrees])) G.ntrees++;
}

static int tree_leaf(const Tree *t, float px, float py, float pz, float cx, float cy, float cz)
{
    float s = t->scale, lump = value_noise(px * 1.3f, py * 1.3f, pz * 1.3f, t->seed) - 0.5f;
    if (t->kind == T_CACTUS) return 0;
    if (t->kind == T_ACACIA) {
        float a = (px - cx) / (3 * s), b = (py - cy) / (0.75f * s), c = (pz - cz) / (3 * s);
        return a * a + b * b + c * c < 1 + lump * 0.7f;
    }
    if (t->kind == T_PINE) {
        float k = (py - (t->y + 1.6f * s)) / (7.6f * s);
        if (k < 0 || k >= 1) return 0;
        float tier = 0.8f + 0.2f * sinf(k * 22), radius = 2.3f * s * (1 - k) * tier;
        float dx = px - t->x, dz = pz - t->z;
        return sqrtf(dx * dx + dz * dz) < radius + lump * 0.6f;
    }
    float a = (px - cx) / (2.4f * s), b = (py - cy) / (1.9f * s), c = (pz - cz) / (2.4f * s);
    return a * a + b * b + c * c < 1 + lump * 0.9f;
}
/* a tree into the section whose low corner is (ox, oy, oz) metres */
static void tree_raster(const Tree *t, blk *out, float ox, float oy, float oz)
{
    float s = t->scale, th, tr;
    switch (t->kind) { case T_PINE: th = 7 * s; tr = 0.26f * s; break; case T_BROAD: th = 4.2f * s; tr = 0.32f * s; break; case T_ACACIA: th = 3.6f * s; tr = 0.24f * s; break; default: th = 1.4f + s * 1.2f; tr = 0.26f; }
    int trunk = t->kind == T_CACTUS ? M_CACTUS : M_WOOD;
    float ccx = t->x, ccy = t->y + th + 0.4f * s, ccz = t->z;
    int x0 = (int)floorf((t->x - 3.5f - ox) * 4), x1 = (int)ceilf((t->x + 3.5f - ox) * 4), z0 = (int)floorf((t->z - 3.5f - oz) * 4), z1 = (int)ceilf((t->z + 3.5f - oz) * 4);
    int y0 = (int)floorf((t->y - 1 - oy) * 4), y1 = (int)ceilf((t->y + 12 - oy) * 4);
    x0 = clampi(x0, 0, 15); x1 = clampi(x1, 0, 15); z0 = clampi(z0, 0, 15); z1 = clampi(z1, 0, 15); y0 = clampi(y0, 0, 15); y1 = clampi(y1, 0, 15);
    if (t->x + 3.5f < ox || t->x - 3.5f > ox + 4 || t->z + 3.5f < oz || t->z - 3.5f > oz + 4) return;
    for (int z = z0; z <= z1; z++) for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float px = ox + (x + 0.5f) * 0.25f, py = oy + (y + 0.5f) * 0.25f, pz = oz + (z + 0.5f) * 0.25f;
        blk *c = &out[(y * 16 + z) * 16 + x];
        float dx = px - t->x, dz = pz - t->z, up = py - t->y;
        if (sqrtf(dx * dx + dz * dz) < fmaxf(tr, 0.125f) && up > -0.8f && up < th) *c = BK(trunk, SH_CUBE);
        else if (BMAT(*c) == M_AIR && tree_leaf(t, px, py, pz, ccx, ccy, ccz)) *c = BK(M_LEAVES, SH_CUBE);
    }
}

/* fills one 16^3 section; sx, sz: its cell offset in the column (0..3) */
static void gen_section(int cx, int cz, int sx, int sz, int sy, blk *out)
{
    gen_begin(cx, cz);
    float oy = cell_y(sy * 16), ox = cx * 16 + sx * 4.0f, oz = cz * 16 + sz * 4.0f;
    if (sy == 0) { for (int i = 0; i < 4096; i++) out[i] = BK(M_BEDROCK, SH_CUBE); return; }
    /* noise lattice for caves and ores: 1 m points over the section plus one */
    static float lat[5][5][5][5];
    int need_lat = oy < G.hmax;
    if (need_lat)
        for (int k = 0; k < 5; k++) for (int j = 0; j < 5; j++) for (int i = 0; i < 5; i++) {
            float x = ox + i, y = oy + j, z = oz + k;
            lat[k][j][i][0] = perlin3(&N.cave_a, x / 48, y / 32, z / 48); lat[k][j][i][1] = perlin3(&N.cave_b, x / 48, y / 32, z / 48);
            lat[k][j][i][2] = perlin3(&N.coal, x / 5, y / 5, z / 5); lat[k][j][i][3] = perlin3(&N.iron, x / 5, y / 5, z / 5);
            lat[k][j][i][4] = perlin3(&N.cavern, x / 34, y / 18, z / 34);
        }
    for (int z = 0; z < 16; z++) for (int x = 0; x < 16; x++) {
        int gx = sx * 16 + x, gz = sz * 16 + z, ci = gz * 64 + gx;
        float c[4] = {G.cor[gz + 1][gx + 1], G.cor[gz + 1][gx], G.cor[gz][gx], G.cor[gz][gx + 1]};
        float top = fmaxf(fmaxf(c[0], c[1]), fmaxf(c[2], c[3])), bot = fminf(fminf(c[0], c[1]), fminf(c[2], c[3])), h = (c[0] + c[1] + c[2] + c[3]) * 0.25f;
        int surf = G.surf[ci], sub = G.sub[ci];
        float cap = G.capt[ci] / 8.0f, rough = floorf(hash_f((int)floorf(ox + x * 0.25f), 0, (int)floorf(oz + z * 0.25f), 0xbed) * 1.5f);
        for (int y = 0; y < 16; y++) {
            float y0 = oy + y * 0.25f;
            blk *o = &out[(y * 16 + z) * 16 + x];
            if (y0 >= top) { *o = y0 + 0.125f < SEA_M ? BK(M_WATER, SH_CUBE) : 0; continue; }
            int shape;
            if (bot >= y0 + 0.25f) shape = SH_CUBE;
            else {
                int hi[4];
                for (int k = 0; k < 4; k++) hi[k] = (c[k] - y0) / 0.25f >= 0.5f;
                shape = corner_shape(hi);
                if (shape < 0) { *o = y0 + 0.125f < SEA_M ? BK(M_WATER, SH_CUBE) : 0; continue; }
            }
            float cy = y0 + 0.125f, depth = h - cy;
            int m = surf;
            if (y0 + 0.25f < h - 0.3f) m = depth < 3 ? sub : M_STONE;
            if (cy < BEDROCK_M + rough) { *o = BK(M_BEDROCK, SH_CUBE); continue; }
            if (need_lat && depth > cap) {
                float fx = ((x & 3) + 0.5f) / 4, fy = ((y & 3) + 0.5f) / 4, fz = ((z & 3) + 0.5f) / 4;
                int i0 = x >> 2, j0 = y >> 2, k0 = z >> 2;
                float a = 0, b = 0, cv = 0;
                for (int q = 0; q < 8; q++) {
                    int qi = q & 1, qj = q >> 1 & 1, qk = q >> 2;
                    float w = (qi ? fx : 1 - fx) * (qj ? fy : 1 - fy) * (qk ? fz : 1 - fz);
                    const float *v = lat[k0 + qk][j0 + qj][i0 + qi];
                    a += v[0] * w; b += v[1] * w; cv += v[4] * w;
                }
                float deep = clampf((depth - 10) / 8, 0, 1);
                if (deep > 0 && cv > 0.56f + 0.2f * (1 - deep)) { *o = 0; continue; }
                float fade_k = clampf((depth - cap) / (16 - cap), 0, 1);
                if (fmaxf(fabsf(a), fabsf(b)) < 0.085f * sqrtf(fade_k)) { *o = 0; continue; }
            }
            if (m == M_STONE && need_lat) {
                const float *v = lat[(z >> 2)][(y >> 2)][(x >> 2)];
                if (cy < -8 && v[3] < -0.62f) m = M_DIAMOND;
                else if (cy < 10 && v[3] > 0.55f) m = M_IRON;
                else if (v[2] > 0.5f) m = M_COAL;
                else if (v[2] < -0.62f) m = M_GRAVEL;
            }
            *o = BK(m, shape);
        }
    }
    for (int i = 0; i < G.ntrees; i++) tree_raster(&G.trees[i], out, ox, oy, oz);
}

/* ---------------------------------------------------------------- columns and sections */
typedef struct { blk *cells; blk uni; unsigned char gen, dirty, edited, fake; unsigned short tri_cube, tri_shape; unsigned int texmask; int list; } Sec;
typedef struct Col {
    int cx, cz, stamp;
    unsigned char used, done, ready, lo, hi;
    int next_sy;
    unsigned char tint[17][17][3];            /* foliage colour at 1 m points, x 170 */
    short cor[65][65];                        /* natural ground height at 25 cm points, 1/128 m */
    float gmin[16];                           /* lowest natural ground under each 4 m x 4 m section footprint */
    unsigned short top[4096];                 /* highest cell that blocks the sky (+1), per cell column */
    Sec sec[NSY][16];
} Col;
#define NCOLP 160
static Col *colpool, *colmap[1024];
static int col_count;
static void gl_drop_lists(Sec *s);
static Col *col_find(int cx, int cz)
{
    Col *c = colmap[(cx & 31) * 32 + (cz & 31)];
    return c && c->used && c->cx == cx && c->cz == cz ? c : 0;
}
static void col_free(Col *c)
{
    for (int sy = 0; sy < NSY; sy++) for (int i = 0; i < 16; i++) {
        Sec *s = &c->sec[sy][i];
        gl_drop_lists(s);
        if (s->cells && !s->edited) bxgl_free(s->cells);
    }
    if (colmap[(c->cx & 31) * 32 + (c->cz & 31)] == c) colmap[(c->cx & 31) * 32 + (c->cz & 31)] = 0;
    c->used = 0; col_count--;
}
/* the edits: sections the player changed, kept for good (saved with the world) */
typedef struct { int sx, sy, sz; blk *cells; } Edit;
#define MAXEDIT 3072
static Edit edits[MAXEDIT];
static int edit_hash[8192], edit_count;
static int edit_slot(int sx, int sy, int sz) { return (int)(hash3(sx, sy, sz, 77) & 8191); }
static Edit *edit_find(int sx, int sy, int sz)
{
    for (int i = edit_slot(sx, sy, sz); edit_hash[i]; i = (i + 1) & 8191) {
        Edit *e = &edits[edit_hash[i] - 1];
        if (e->sx == sx && e->sy == sy && e->sz == sz) return e;
    }
    return 0;
}
static Edit *edit_add(int sx, int sy, int sz, blk *cells)
{
    if (edit_count >= MAXEDIT) return 0;
    Edit *e = &edits[edit_count];
    e->sx = sx; e->sy = sy; e->sz = sz; e->cells = cells;
    int i = edit_slot(sx, sy, sz);
    while (edit_hash[i]) i = (i + 1) & 8191;
    edit_hash[i] = ++edit_count;
    return e;
}
static int blocks_sky(blk b) { int m = BMAT(b); return m != M_AIR && m != M_WATER && m != M_LEAVES; }
/* raises the sky-blocking heights of the column cells a generated section covers */
static void col_top_from(Col *c, int sxi, int szi, int sy, const blk *cells, blk uni)
{
    for (int z = 0; z < 16; z++) for (int x = 0; x < 16; x++) {
        int ci = (szi * 16 + z) * 64 + sxi * 16 + x, t = 0;
        if (!cells) { if (blocks_sky(uni)) t = sy * 16 + 16; }
        else for (int y = 15; y >= 0; y--) if (blocks_sky(cells[(y * 16 + z) * 16 + x])) { t = sy * 16 + y + 1; break; }
        if (t > c->top[ci]) c->top[ci] = (unsigned short)t;
    }
}
static void sec_generate(Col *c, int sxi, int szi, int sy, int force)
{
    Sec *s = &c->sec[sy][szi * 4 + sxi];
    if (s->gen && !(force && s->fake)) return;
    s->fake = 0;
    if (!force && sy > 0 && !edit_find(c->cx * 4 + sxi, sy, c->cz * 4 + szi)) {   /* deep below the surface: solid rock until someone gets near */
        gen_begin(c->cx, c->cz);
        float low = 1e9f;
        for (int k = 0; k < 4; k++) for (int i = 0; i < 4; i++) { float h = G.lat[szi * 4 + k][sxi * 4 + i].h; if (h < low) low = h; }
        if (cell_y(sy * 16 + 16) < low - 10 && cell_y(sy * 16) > BEDROCK_M + 3) { s->gen = 1; s->fake = 1; s->dirty = 1; s->uni = BK(M_STONE, 0); s->cells = 0; return; }
    }
    static blk tmp[4096];
    int gsx = c->cx * 4 + sxi, gsz = c->cz * 4 + szi;
    Edit *e = edit_find(gsx, sy, gsz);
    s->gen = 1; s->dirty = 1;
    if (e) { s->cells = e->cells; s->edited = 1; col_top_from(c, sxi, szi, sy, s->cells, 0); return; }
    gen_section(c->cx, c->cz, sxi, szi, sy, tmp);
    int uniform = 1;
    for (int i = 1; i < 4096; i++) if (tmp[i] != tmp[0]) { uniform = 0; break; }
    if (uniform) { s->uni = tmp[0]; s->cells = 0; }
    else {
        s->cells = bxgl_alloc(8192);
        if (!s->cells) { s->uni = 0; return; }
        for (int i = 0; i < 4096; i++) s->cells[i] = tmp[i];
    }
    col_top_from(c, sxi, szi, sy, s->cells, s->uni);
}
static void col_row(Col *c, int sy, int force)
{
    if (sy < 0 || sy >= NSY) return;
    for (int i = 0; i < 16; i++) sec_generate(c, i & 3, i >> 2, sy, force);
    for (int d = -1; d <= 1; d += 2) if (sy + d >= 0 && sy + d < NSY) for (int i = 0; i < 16; i++) if (c->sec[sy + d][i].gen) c->sec[sy + d][i].dirty = 1;
}
static Col *col_create(int cx, int cz)
{
    int slot = (cx & 31) * 32 + (cz & 31);
    if (colmap[slot] && colmap[slot]->used) col_free(colmap[slot]);
    Col *c = 0;
    for (int i = 0; i < NCOLP; i++) if (!colpool[i].used) { c = &colpool[i]; break; }
    if (!c) return 0;
    unsigned char *b = (unsigned char *)c;
    for (unsigned int i = 0; i < sizeof(Col); i++) b[i] = 0;
    c->used = 1; c->cx = cx; c->cz = cz;
    colmap[slot] = c; col_count++;
    gen_begin(cx, cz);
    for (int b2 = 0; b2 < 65; b2++) for (int a = 0; a < 65; a++) c->cor[b2][a] = (short)(G.cor[b2][a] * 128);
    for (int j = 0; j < 17; j++) for (int i = 0; i < 17; i++) {
        float t[3], *l = &G.lat[j][i].t;
        foliage_tint(l[0], l[1], G.lat[j][i].h, t);
        for (int k = 0; k < 3; k++) c->tint[j][i][k] = (unsigned char)clampf(t[k] * 170, 0, 255);
    }
    for (int k = 0; k < 16; k++) {
        float m = 1e9f;
        for (int j = 0; j <= 16; j += 4) for (int i = 0; i <= 16; i += 4) { float h = G.cor[(k >> 2) * 16 + j][(k & 3) * 16 + i]; if (h < m) m = h; }
        c->gmin[k] = m;
    }
    int lo = (int)floorf((G.hmin - 8 - WORLD_BOTTOM) / 4), hi = (int)floorf((G.hmax + 14 - WORLD_BOTTOM) / 4), sea = (int)floorf((SEA_M - WORLD_BOTTOM) / 4);
    if (hi < sea) hi = sea;
    c->lo = (unsigned char)clampi(lo, 1, NSY - 1); c->hi = (unsigned char)clampi(hi, 1, NSY - 1);
    c->next_sy = c->hi;
    return c;
}
/* a section as seen from a neighbour: its cells, or a uniform value (UNKNOWN if not generated yet) */
static int sec_ref(int gsx, int gsy, int gsz, const blk **cells, blk *uni)
{
    *cells = 0;
    if (gsy < 0) { *uni = BK(M_BEDROCK, 0); return 1; }
    if (gsy >= NSY) { *uni = 0; return 1; }
    Col *c = col_find(gsx >> 2, gsz >> 2);
    if (!c) { *uni = UNKNOWN; return 0; }
    Sec *s = &c->sec[gsy][(gsz & 3) * 4 + (gsx & 3)];
    if (s->gen) { *cells = s->cells; *uni = s->uni; return 1; }
    if (gsy > c->hi) { *uni = 0; return 1; }
    if (gsy < c->lo) { *uni = BK(M_STONE, 0); return 1; }
    *uni = UNKNOWN;
    return 0;
}
static blk cell_get(int gx, int gy, int gz)
{
    const blk *cells; blk uni;
    if (gy < 0) return BK(M_BEDROCK, 0);
    if (gy >= CELLS_Y) return 0;
    sec_ref(gx >> 4, gy >> 4, gz >> 4, &cells, &uni);
    return cells ? cells[((gy & 15) * 16 + (gz & 15)) * 16 + (gx & 15)] : uni;
}
static void sec_dirty(int gsx, int gsy, int gsz)
{
    Col *c = col_find(gsx >> 2, gsz >> 2);
    if (c && gsy >= 0 && gsy < NSY) c->sec[gsy][(gsz & 3) * 4 + (gsx & 3)].dirty = 1;
}
static int world_edited;
static void cell_set(int gx, int gy, int gz, blk b)
{
    if (gy < 1 || gy >= CELLS_Y) return;
    Col *c = col_find(gx >> 6, gz >> 6);
    if (!c) return;
    int sxi = (gx >> 4) & 3, szi = (gz >> 4) & 3, sy = gy >> 4;
    Sec *s = &c->sec[sy][szi * 4 + sxi];
    if (!s->gen) return;
    if (!s->edited) {
        blk *cells = s->cells;
        if (!cells) {
            cells = bxgl_alloc(8192);
            if (!cells) return;
            for (int i = 0; i < 4096; i++) cells[i] = s->uni;
        }
        if (!edit_add(c->cx * 4 + sxi, sy, c->cz * 4 + szi, cells)) { if (!s->cells) bxgl_free(cells); return; }
        s->cells = cells; s->edited = 1;
    }
    s->cells[((gy & 15) * 16 + (gz & 15)) * 16 + (gx & 15)] = b;
    world_edited = 1;
    int ci = (gz & 63) * 64 + (gx & 63);
    if (blocks_sky(b)) { if (gy + 1 > c->top[ci]) c->top[ci] = (unsigned short)(gy + 1); }
    else if (gy + 1 == c->top[ci]) {
        int y = gy;
        while (y > 0 && !blocks_sky(cell_get(gx, y - 1, gz))) y--;
        c->top[ci] = (unsigned short)(y > 0 ? y : 0);
    }
    int gsx = gx >> 4, gsz = gz >> 4;
    s->dirty = 1;
    int lx = gx & 15, ly = gy & 15, lz = gz & 15;
    if (lx == 0) sec_dirty(gsx - 1, sy, gsz);
    if (lx == 15) sec_dirty(gsx + 1, sy, gsz);
    if (lz == 0) sec_dirty(gsx, sy, gsz - 1);
    if (lz == 15) sec_dirty(gsx, sy, gsz + 1);
    if (ly == 0) sec_dirty(gsx, sy - 1, gsz);
    if (ly == 15) sec_dirty(gsx, sy + 1, gsz);
}

/* ---------------------------------------------------------------- shapes as solids */
/* vertical extent of a shape's solid at (u, v) in the cell, 0..1 */
static void shape_span(int shape, float u, float v, float *lo, float *hi)
{
    *lo = 0; *hi = 1;
    if (shape == SH_CUBE) return;
    if (shape == SH_SLAB) { *hi = 0.5f; return; }
    if (shape == SH_TOP) { *lo = 0.5f; return; }
    int turns = shape >= SH_INNER ? shape - SH_INNER : shape >= SH_OUTER ? shape - SH_OUTER : shape - SH_SLOPE;
    for (int i = 0; i < turns; i++) { float t = u; u = v; v = 1 - t; }   /* back to the unrotated shape */
    *hi = shape >= SH_INNER ? fminf(1, u + v) : shape >= SH_OUTER ? fminf(u, v) : u;
}
static int point_solid(float x, float y, float z)
{
    int gx = (int)floorf(x * 4), gy = (int)floorf((y - WORLD_BOTTOM) * 4), gz = (int)floorf(z * 4);
    blk b = cell_get(gx, gy, gz);
    if (b == UNKNOWN) return 1;
    int m = BMAT(b);
    if (!is_opaque_mat(m)) return 0;
    if (BSHP(b) == SH_CUBE) return 1;
    float lo, hi, w = (y - WORLD_BOTTOM) * 4 - gy;
    shape_span(BSHP(b), x * 4 - gx, z * 4 - gz, &lo, &hi);
    return w >= lo && w < hi;
}
/* the top of the highest solid at (x, z) at or below y, within 3 m */
static float surface_below(float x, float z, float y)
{
    int gx = (int)floorf(x * 4), gz = (int)floorf(z * 4), gy = (int)floorf((y - WORLD_BOTTOM) * 4);
    for (int i = 0; i < 14 && gy >= 0; i++, gy--) {
        blk b = cell_get(gx, gy, gz);
        if (b == UNKNOWN) return y + 100;
        if (!is_opaque_mat(BMAT(b))) continue;
        float lo, hi;
        shape_span(BSHP(b), x * 4 - gx, z * 4 - gz, &lo, &hi);
        if (hi <= lo) continue;
        float top = WORLD_BOTTOM + (gy + hi) * 0.25f, bot = WORLD_BOTTOM + (gy + lo) * 0.25f;
        if (bot <= y || i > 0) return top;
    }
    return -1000;
}
