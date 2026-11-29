/* Barnocraft 3D for Barnix: a voxel sandbox on the BDK OpenGL, a port of the NASM/Vulkan game
 * Barnocraft-asm: 256x256x32 world with caves, ores, trees, lakes and snow; mining with tools, placing,
 * inventory with 2x2 and 3x3 crafting, a furnace, torches, beds, sheep and dyes, pigs and zombies,
 * hearts, day and night, saving. Near chunks are detailed, far ones are drawn as a coarse surface.
 *
 *   barnocraft3 [low|mid|high|ultra]     render size; F3 shows the frame rate
 * WASD move, Space jump, mouse look, LMB mine or hit, RMB place or use, 1-9 or the wheel select,
 * E inventory, Esc pause. */
#include "command.h"
#include <barnix_opengl.h>
#include <barnix_sound.h>
#include <stdarg.h>
#include <stdint.h>
#ifdef BREACH_HOST
#include <unistd.h>
void *plat_gl_memory(uint32_t *bytes);
#endif
void *memset(void *destination, int value, size_t size);
void *memcpy(void *destination, const void *source, size_t size);

__asm__(".section .rodata\n.balign 4\n.global bc3_atlas\nbc3_atlas:\n.incbin \"apps/bc3_atlas.bin\"\n.previous");
extern const unsigned char bc3_atlas[];
#include "bc3_data.inc"

#define WX 256
#define WZ 256
#define WY 32
#define SEA 9
#define SNOWH 24
#define CH 16
#define NCH 16
#define PI_F 3.14159265f
static int abs(int v) { return v < 0 ? -v : v; }

/* ---------------------------------------------------------------- helpers */
static void msg(char *out, int size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = 0;
    for (; *fmt && n < size - 1; fmt++) {
        if (*fmt != '%') { out[n++] = *fmt; continue; }
        fmt++;
        if (*fmt == 's') { const char *s = va_arg(ap, const char *); while (*s && n < size - 1) out[n++] = *s++; }
        else if (*fmt == 'd') {
            int v = va_arg(ap, int);
            char d[12]; int m = 0;
            if (v < 0) { out[n++] = '-'; v = -v; }
            do d[m++] = (char)('0' + v % 10); while (v /= 10);
            while (m && n < size - 1) out[n++] = d[--m];
        } else if (*fmt == '%') out[n++] = '%';
    }
    out[n] = 0;
    va_end(ap);
}
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned int rng_state = 12345;
static unsigned int rnd(void) { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5; return rng_state; }
static float frand(void) { return (rnd() & 0xffffff) / 16777216.0f; }
static unsigned int hash3(int x, int y, int z, int salt)
{
    unsigned int h = (unsigned int)x * 374761393U + (unsigned int)y * 668265263U + (unsigned int)z * 2147483647U + (unsigned int)salt * 1274126177U;
    h = (h ^ (h >> 13)) * 1274126177U;
    return h ^ (h >> 16);
}
static float sstep(float t) { return t * t * (3 - 2 * t); }
static float vnoise2(float x, float z, int salt)
{
    int ix = (int)floorf(x), iz = (int)floorf(z);
    float fx = sstep(x - ix), fz = sstep(z - iz);
    float a = (hash3(ix, 0, iz, salt) & 1023) / 1023.0f, b = (hash3(ix + 1, 0, iz, salt) & 1023) / 1023.0f;
    float c = (hash3(ix, 0, iz + 1, salt) & 1023) / 1023.0f, d = (hash3(ix + 1, 0, iz + 1, salt) & 1023) / 1023.0f;
    return (a + (b - a) * fx) * (1 - fz) + (c + (d - c) * fx) * fz;
}
static float vnoise3(float x, float y, float z, int salt)
{
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float fx = sstep(x - ix), fy = sstep(y - iy), fz = sstep(z - iz), v[2][2][2];
    for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) v[k][j][i] = (hash3(ix + i, iy + j, iz + k, salt) & 1023) / 1023.0f;
    float c[2];
    for (int k = 0; k < 2; k++) {
        float a = v[k][0][0] + (v[k][0][1] - v[k][0][0]) * fx, b = v[k][1][0] + (v[k][1][1] - v[k][1][0]) * fx;
        c[k] = a + (b - a) * fy;
    }
    return c[0] + (c[1] - c[0]) * fz;
}

/* ---------------------------------------------------------------- the world */
static unsigned char *world;           /* [(y * WZ + z) * WX + x] */
static unsigned char *top_y;           /* highest block that is not clear, per column */
static int seed_value = 1337;
static int get_block(int x, int y, int z)
{
    if (y < 0) return BEDROCK;
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y >= WY) return AIR;
    return world[((unsigned int)y * WZ + z) * WX + x];
}
static void set_raw(int x, int y, int z, int b) { if (x >= 0 && z >= 0 && x < WX && z < WZ && y >= 0 && y < WY) world[((unsigned int)y * WZ + z) * WX + x] = (unsigned char)b; }
static void recompute_top(int x, int z)
{
    int y = WY - 1;
    while (y > 0 && is_clear(get_block(x, y, z)) && get_block(x, y, z) != LEAVES) y--;
    top_y[z * WX + x] = (unsigned char)y;
}

static int terrain_height(int x, int z)
{
    float n = vnoise2(x / 60.0f, z / 60.0f, seed_value) * 0.55f + vnoise2(x / 28.0f, z / 28.0f, seed_value + 1) * 0.3f + vnoise2(x / 11.0f, z / 11.0f, seed_value + 2) * 0.15f;
    float edge = 1.0f;
    int h = (int)(5 + n * 26 * edge - 4);
    return clampi(h, 2, WY - 4);
}
static void leaves_layer(int x, int y, int z, int r)
{
    for (int dz = -r; dz <= r; dz++) for (int dx = -r; dx <= r; dx++) {
        if (r == 2 && abs(dx) == 2 && abs(dz) == 2) continue;
        if (get_block(x + dx, y, z + dz) == AIR) set_raw(x + dx, y, z + dz, LEAVES);
    }
}
static void gen_world(void)
{
    memset(world, AIR, (size_t)WX * WZ * WY);
    for (int z = 0; z < WZ; z++) for (int x = 0; x < WX; x++) {
        int h = terrain_height(x, z);
        for (int y = 0; y <= h; y++) {
            int b = y == 0 ? BEDROCK : y == h ? (h <= SEA ? SAND : h >= SNOWH ? SNOW : GRASS) : y >= h - 3 ? DIRT : STONE;
            set_raw(x, y, z, b);
        }
        for (int y = h + 1; y <= SEA; y++) set_raw(x, y, z, WATER);
    }
    /* ores */
    for (int i = 0; i < 900; i++) {
        int x = rnd() % WX, z = rnd() % WZ, y = 2 + rnd() % 14, ore = (rnd() % 3 == 0) ? IRON_ORE : COAL_ORE;
        for (int k = 0; k < 6; k++) {
            int ox = x + (int)(rnd() % 3) - 1, oy = y + (int)(rnd() % 3) - 1, oz = z + (int)(rnd() % 3) - 1;
            if (get_block(ox, oy, oz) == STONE) set_raw(ox, oy, oz, ore);
        }
    }
    /* caves: where two 3D noises are both near their middle */
    for (int y = 2; y < WY - 4; y++) for (int z = 0; z < WZ; z++) for (int x = 0; x < WX; x++) {
        int b = get_block(x, y, z);
        if (b != STONE && b != DIRT && b != COAL_ORE && b != IRON_ORE) continue;
        int h = terrain_height(x, z);
        if (y >= h - 1) continue;
        float width = 0.07f + 0.05f * (1.0f - (float)(h - y) / (float)(h + 1));
        float a = vnoise3(x / 16.0f, y / 8.0f, z / 16.0f, 77) - 0.5f, c = vnoise3(x / 16.0f, y / 8.0f, z / 16.0f, 78) - 0.5f;
        if (fabsf(a) < width && fabsf(c) < width && y < h - 3 + (int)(width * 20)) set_raw(x, y, z, AIR);
    }
    for (int z = 0; z < WZ; z++) for (int x = 0; x < WX; x++) {
        top_y[z * WX + x] = 0;
        recompute_top(x, z);
    }
    /* trees and flowers on grass */
    for (int z = 3; z < WZ - 3; z++) for (int x = 3; x < WX - 3; x++) {
        int h = top_y[z * WX + x];
        if (get_block(x, h, z) != GRASS || get_block(x, h + 1, z) != AIR) continue;
        unsigned int t = hash3(x, 777, z, seed_value);
        if ((t & 63) == 0) {
            for (int k = 1; k <= 4; k++) set_raw(x, h + k, z, WOOD);
            leaves_layer(x, h + 3, z, 2); leaves_layer(x, h + 4, z, 2); leaves_layer(x, h + 5, z, 1); leaves_layer(x, h + 6, z, 1);
        } else if ((hash3(x, 913, z, seed_value) & 127) < 2) set_raw(x, h + 1, z, FLOWER0 + (int)(t % 4));
    }
    for (int z = 0; z < WZ; z++) for (int x = 0; x < WX; x++) recompute_top(x, z);
}

/* ---------------------------------------------------------------- torches (light) */
#define MAXTORCH 96
static int torch_xyz[MAXTORCH][3], torch_count;
static void torch_add(int x, int y, int z) { if (torch_count < MAXTORCH) { torch_xyz[torch_count][0] = x; torch_xyz[torch_count][1] = y; torch_xyz[torch_count][2] = z; torch_count++; } }
static void torch_remove(int x, int y, int z)
{
    for (int i = 0; i < torch_count; i++) if (torch_xyz[i][0] == x && torch_xyz[i][1] == y && torch_xyz[i][2] == z) { torch_xyz[i][0] = torch_xyz[torch_count - 1][0]; torch_xyz[i][1] = torch_xyz[torch_count - 1][1]; torch_xyz[i][2] = torch_xyz[torch_count - 1][2]; torch_count--; return; }
}
static float torch_light(float x, float y, float z)
{
    float best = 0;
    for (int i = 0; i < torch_count; i++) {
        float dx = x - torch_xyz[i][0] - 0.5f, dy = y - torch_xyz[i][1] - 0.5f, dz = z - torch_xyz[i][2] - 0.5f, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > 144) continue;
        float l = 1.0f - sqrtf(d2) / 12.0f;
        if (l > best) best = l;
    }
    return best;
}

/* ---------------------------------------------------------------- meshing */
static const float cube_v[6][4][3] = {
    {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}, {{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}},
    {{1, -1, 1}, {1, -1, -1}, {1, 1, -1}, {1, 1, 1}}, {{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}},
    {{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}}, {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}};
/* face index in cube_v for +X, -X, +Y, -Y, +Z, -Z and the neighbor offset */
static const int face_of[6] = {2, 3, 4, 5, 0, 1};
static const int face_off[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
static const float face_shade[6] = {0.82f, 0.82f, 1.0f, 0.55f, 0.7f, 0.7f};
static const float ao_tab[4] = {0.55f, 0.72f, 0.88f, 1.0f};

static float cell_light(int x, int y, int z)
{
    float l;
    if (x < 0 || z < 0 || x >= WX || z >= WZ) return 1.0f;
    l = y > top_y[z * WX + x] ? 1.0f : 0.3f;
    float t = torch_light((float)x, (float)y, (float)z);
    return t > l ? t : l;
}
static void tile_uv(int tile, int corner_u, int corner_v, float *u, float *v)
{
    const float e = 0.0006f;
    *u = (tile % 16 + (corner_u ? 1.0f - e : e)) / 16.0f;
    *v = (tile / 16 + (corner_v ? 1.0f - e : e)) / 16.0f;
}
static void emit_face(int x, int y, int z, int f, int tile, float shade_mul, float x0, float y0, float z0, float x1, float y1, float z1, int ao_on)
{
    int cf = face_of[f];
    int fx = x + face_off[f][0], fy = y + face_off[f][1], fz = z + face_off[f][2];
    float base = cell_light(fx, fy, fz) * face_shade[f] * shade_mul;
    int axis = f / 2;
    for (int k = 0; k < 4; k++) {
        const float *v = cube_v[cf][k];
        float px = v[0] > 0 ? x1 : x0, py = v[1] > 0 ? y1 : y0, pz = v[2] > 0 ? z1 : z0;
        float ao = 1.0f;
        if (ao_on) {
            int d[3] = {v[0] > 0 ? 1 : -1, v[1] > 0 ? 1 : -1, v[2] > 0 ? 1 : -1};
            int t1 = (axis + 1) % 3, t2 = (axis + 2) % 3, a[3] = {fx, fy, fz};
            int s1p[3] = {a[0], a[1], a[2]}, s2p[3] = {a[0], a[1], a[2]}, cp[3] = {a[0], a[1], a[2]};
            s1p[t1] += d[t1]; s2p[t2] += d[t2]; cp[t1] += d[t1]; cp[t2] += d[t2];
            int s1 = is_solid(get_block(s1p[0], s1p[1], s1p[2])), s2 = is_solid(get_block(s2p[0], s2p[1], s2p[2])), c = is_solid(get_block(cp[0], cp[1], cp[2]));
            ao = ao_tab[s1 && s2 ? 0 : 3 - (s1 + s2 + c)];
        }
        float cu = axis == 0 ? v[2] : v[0], cvv = axis == 1 ? v[2] : v[1];
        float u, vv;
        tile_uv(tile, cu > 0, axis == 1 ? cvv > 0 : cvv <= 0, &u, &vv);
        float c = base * ao;
        glColor3f(c, c, c);
        glTexCoord2f(u, vv);
        glVertex3f((float)px, (float)py, (float)pz);
    }
}

typedef struct { GLuint solid, cut, water, coarse; int built, dirty, coarse_built; } Chunk;
static Chunk chunks[NCH][NCH];

static void emit_cube_faces(int x, int y, int z, int b, int cut_pass)
{
    for (int f = 0; f < 6; f++) {
        int nb = get_block(x + face_off[f][0], y + face_off[f][1], z + face_off[f][2]);
        if (!is_clear(nb) || (nb == b && is_cutout(b)) || (nb == WATER && b == WATER)) continue;
        if (is_clear(nb) == 0) continue;
        int tile = block_tiles[b][f == 2 ? 0 : f == 3 ? 2 : 1];
        if (b == FURNACE || b == FURNACE_ON) tile = f == 4 ? (b == FURNACE ? 29 : 30) : 28;
        (void)cut_pass;
        emit_face(x, y, z, f, tile, 1.0f, (float)x, (float)y, (float)z, x + 1.0f, y + 1.0f, z + 1.0f, 1);
    }
}
static void emit_box_faces(int x, int y, int z, float sx, float sy, float sz, float ox, float oy, float oz, int tile_top, int tile_side, int tile_bottom)
{
    for (int f = 0; f < 6; f++) emit_face(x, y, z, f, f == 2 ? tile_top : f == 3 ? tile_bottom : tile_side, 1.0f, x + ox, y + oy, z + oz, x + ox + sx, y + oy + sy, z + oz + sz, 0);
}
static void emit_cross(int x, int y, int z, int tile)
{
    float c = cell_light(x, y, z);
    glColor3f(c, c, c);
    static const float pts[2][4][3] = {{{0.15f, 0, 0.15f}, {0.85f, 0, 0.85f}, {0.85f, 0.85f, 0.85f}, {0.15f, 0.85f, 0.15f}}, {{0.15f, 0, 0.85f}, {0.85f, 0, 0.15f}, {0.85f, 0.85f, 0.15f}, {0.15f, 0.85f, 0.85f}}};
    static const int uvc[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    for (int q = 0; q < 2; q++) for (int s = 0; s < 2; s++) for (int k = 0; k < 4; k++) {
        int kk = s ? 3 - k : k;
        float u, v;
        tile_uv(tile, uvc[kk][0], uvc[kk][1] ? 1 : 0, &u, &v);
        glTexCoord2f(u, v);
        glVertex3f(x + pts[q][kk][0], y + pts[q][kk][1], z + pts[q][kk][2]);
    }
}

static void build_chunk(int cx, int cz)
{
    Chunk *c = &chunks[cz][cx];
    if (!c->solid) { c->solid = glGenLists(1); c->cut = glGenLists(1); c->water = glGenLists(1); }
    int x0 = cx * CH, z0 = cz * CH;
    for (int pass = 0; pass < 3; pass++) {
        glNewList(pass == 0 ? c->solid : pass == 1 ? c->cut : c->water, GL_COMPILE);
        glBegin(GL_QUADS);
        for (int y = 0; y < WY; y++) for (int z = z0; z < z0 + CH; z++) for (int x = x0; x < x0 + CH; x++) {
            int b = world[((unsigned int)y * WZ + z) * WX + x];
            if (b == AIR) continue;
            if (pass == 2) {
                if (b != WATER) continue;
                if (get_block(x, y + 1, z) == WATER) continue;
                emit_face(x, y, z, 2, 17, 1.0f, (float)x, y + 0.88f, (float)z, x + 1.0f, y + 0.88f, z + 1.0f, 0);
                continue;
            }
            int cut = is_cutout(b) || (b >= BED0 && b < BED0 + 5);
            if (b == WATER) continue;
            if ((pass == 1) != (cut != 0)) continue;
            if (b == TORCH) { emit_box_faces(x, y, z, 0.125f, 0.62f, 0.125f, 0.4375f, 0, 0.4375f, 25, 24, 24); continue; }
            if (b >= FLOWER0 && b < FLOWER0 + 4) { emit_cross(x, y, z, block_tiles[b][1]); continue; }
            if (b >= BED0 && b < BED0 + 5) { emit_box_faces(x, y, z, 1, 0.5625f, 1, 0, 0, 0, block_tiles[b][0], block_tiles[b][1], block_tiles[b][2]); continue; }
            emit_cube_faces(x, y, z, b, 0);
        }
        glEnd();
        glEndList();
    }
    c->built = 1; c->dirty = 0;
}
/* a coarse flat surface for far chunks: 4x4 columns per quad */
static void top_color(int b, float *r, float *g, float *bl)
{
    switch (b) {
    case GRASS: *r = 0.3f; *g = 0.55f; *bl = 0.2f; break; case SAND: *r = 0.85f; *g = 0.8f; *bl = 0.55f; break; case SNOW: *r = 0.95f; *g = 0.96f; *bl = 1.0f; break;
    case STONE: *r = 0.5f; *g = 0.5f; *bl = 0.5f; break; case WOOD: case LEAVES: *r = 0.15f; *g = 0.4f; *bl = 0.12f; break; case WATER: *r = 0.2f; *g = 0.4f; *bl = 0.7f; break;
    default: *r = 0.4f; *g = 0.33f; *bl = 0.22f; break;
    }
}
static void build_coarse(int cx, int cz)
{
    Chunk *c = &chunks[cz][cx];
    if (!c->coarse) c->coarse = glGenLists(1);
    glNewList(c->coarse, GL_COMPILE);
    glBegin(GL_QUADS);
    for (int j = 0; j < CH; j += 4) for (int i = 0; i < CH; i += 4) {
        int x = cx * CH + i, z = cz * CH + j, hs = 0, b = GRASS;
        for (int q = 0; q < 16; q++) { int xx = x + q % 4, zz = z + q / 4, h = top_y[zz * WX + xx]; if (h > hs) { hs = h; b = get_block(xx, h, zz); } }
        float wl = 0;
        if (hs < SEA) { b = WATER; hs = SEA; wl = 0.12f; }
        float r, g, bl;
        top_color(b, &r, &g, &bl);
        float sh = 0.9f + 0.1f * (float)((hash3(x, 0, z, 5) & 255) / 255.0f);
        glColor3f(r * sh, g * sh, bl * sh);
        float y = hs + 1.0f - wl;
        glVertex3f((float)x, y, (float)z); glVertex3f((float)x, y, (float)(z + 4)); glVertex3f((float)(x + 4), y, (float)(z + 4)); glVertex3f((float)(x + 4), y, (float)z);
        glColor3f(r * sh * 0.7f, g * sh * 0.7f, bl * sh * 0.7f);   /* skirt toward -z so cracks stay closed */
        glVertex3f((float)x, y, (float)z); glVertex3f((float)(x + 4), y, (float)z); glVertex3f((float)(x + 4), y - 8, (float)z); glVertex3f((float)x, y - 8, (float)z);
    }
    glEnd();
    glEndList();
    c->coarse_built = 1;
}
static void mark_dirty(int x, int z)
{
    int cx = x / CH, cz = z / CH;
    if (cx >= 0 && cz >= 0 && cx < NCH && cz < NCH) { chunks[cz][cx].dirty = 1; chunks[cz][cx].coarse_built = 0; }
}
static void set_block(int x, int y, int z, int b)
{
    int old = get_block(x, y, z);
    if (old == TORCH) torch_remove(x, y, z);
    set_raw(x, y, z, b);
    if (b == TORCH) torch_add(x, y, z);
    recompute_top(x, z);
    mark_dirty(x, z);
    if (x % CH == 0) mark_dirty(x - 1, z);
    if (x % CH == CH - 1) mark_dirty(x + 1, z);
    if (z % CH == 0) mark_dirty(x, z - 1);
    if (z % CH == CH - 1) mark_dirty(x, z + 1);
    if (old == TORCH || b == TORCH)   /* the light changed: remesh around it */
        for (int dz = -12; dz <= 12; dz += 12) for (int dx = -12; dx <= 12; dx += 12) mark_dirty(x + dx, z + dz);
}

/* ---------------------------------------------------------------- state */
typedef struct { int id, n, dur; } Slot;
#define NSLOTS 36
static Slot inv[NSLOTS], held, craft[10];
static int sel, craft_mode;     /* 0 inventory 2x2, 1 table 3x3, 2 furnace */
typedef struct { int x, y, z, in_id, in_n, fuel_id, fuel_n, out_id, out_n; float burn, cook; } Furnace;
static Furnace furnaces[16];
static int furnace_count, cur_furnace = -1;
static float px_ = 128.5f, py_ = 28, pz_ = 128.5f, vx_, vy_, vz_;
static float yaw = 0.7f, pitch = -0.2f;
static int on_ground, in_water, health = 20, hurt_flash, dead;
static float tod = 0.3f, hurt_t, mine_t, mine_need, step_t, bob_t;
static int mine_x = -1, mine_y, mine_z;
static int target, hit_b[3], prev_b[3];
static float spawn_x = 128.5f, spawn_z = 128.5f, spawn_y = 30;

typedef struct { int type, hp, color; float x, y, z, vx, vz, yaw, ai, swing, hurt; int alive; } Mob;
enum { PIG, ZOMBIE, SHEEP };
#define MAXMOB 24
static Mob mobs[MAXMOB];

static int add_item(int id, int n, int dur)
{
    for (int i = 0; i < NSLOTS && n > 0; i++) if (inv[i].id == id && inv[i].n < max_stack(id) && max_stack(id) > 1) { int t = max_stack(id) - inv[i].n; if (t > n) t = n; inv[i].n += t; n -= t; }
    for (int i = 0; i < NSLOTS && n > 0; i++) if (!inv[i].id) {
        int t = max_stack(id); if (t > n) t = n;
        inv[i].id = id; inv[i].n = t; inv[i].dur = dur; n -= t;
    }
    return n;
}
static int tool_max_dur(int id) { return id >= TOOL0 && id < TOOL0 + 12 ? tier_dur[tool_tier_of(id)] : 0; }

/* ---------------------------------------------------------------- sound */
#define SND_RATE 22050
enum { SD_STEP, SD_BREAK, SD_PLACE, SD_HIT, SD_HURT, SD_PICK, SD_CLICK, SD_EAT, SD_COUNT };
static short snd_pcm[SD_COUNT][SND_RATE / 8];
static unsigned int snd_frames[SD_COUNT];
static int snd_ready;
static void snd_make(int id, int wave, unsigned int hz, unsigned int hz_end, unsigned int ms, int vol)
{
    BsndTone t = {wave, hz, hz_end, ms, 0, ms / 2, vol};
    snd_frames[id] = bsnd_synth(snd_pcm[id], SND_RATE / 8, SND_RATE, &t);
}
static void snd_init(void)
{
    if (bsnd_device(0, 0) != BARNIX_SOUND_CARD) return;
    snd_make(SD_STEP, BSND_NOISE, 400, 200, 40, 60); snd_make(SD_BREAK, BSND_NOISE, 700, 150, 110, 140); snd_make(SD_PLACE, BSND_NOISE, 500, 250, 70, 110);
    snd_make(SD_HIT, BSND_SQUARE, 200, 90, 80, 130); snd_make(SD_HURT, BSND_SAW, 300, 100, 120, 150); snd_make(SD_PICK, BSND_SINE, 800, 1400, 70, 110);
    snd_make(SD_CLICK, BSND_SQUARE, 900, 700, 25, 80); snd_make(SD_EAT, BSND_NOISE, 900, 500, 60, 100);
    snd_ready = 1;
}
static void sfx(int id, int vol) { if (snd_ready) bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, vol, 0); }

/* ---------------------------------------------------------------- icons and atlas */
static unsigned int icons[96][256];
static GLuint atlas_tex;
static int view_w, view_h, ui = 1, show_fps, state, paused_menu, inv_open, view_level = 1, creative;
enum { TITLE, PLAY };

static void atlas_init(void)
{
    for (int t = 0; t < 96; t++) for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        const unsigned char *p = bc3_atlas + (((t / 16) * 16 + y) * 256 + (t % 16) * 16 + x) * 4;
        icons[t][y * 16 + x] = (unsigned int)p[3] << 24 | (unsigned int)p[0] << 16 | (unsigned int)p[1] << 8 | p[2];
    }
    glGenTextures(1, &atlas_tex);
    glBindTexture(GL_TEXTURE_2D, atlas_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, bc3_atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

/* ---------------------------------------------------------------- collisions and picking */
#define PW 0.3f
#define PH 1.8f
static int box_hits(float x, float y, float z)
{
    for (int by = (int)floorf(y); by <= (int)floorf(y + PH - 0.001f); by++)
        for (int bz = (int)floorf(z - PW); bz <= (int)floorf(z + PW); bz++)
            for (int bx = (int)floorf(x - PW); bx <= (int)floorf(x + PW); bx++)
                if (is_solid(get_block(bx, by, bz))) return 1;
    return 0;
}
static void pick_block(float ox, float oy, float oz, float dx, float dy, float dz)
{
    target = 0;
    int bx = (int)floorf(ox), by = (int)floorf(oy), bz = (int)floorf(oz);
    int stx = dx > 0 ? 1 : -1, sty = dy > 0 ? 1 : -1, stz = dz > 0 ? 1 : -1;
    float tdx = dx != 0 ? fabsf(1.0f / dx) : 1e9f, tdy = dy != 0 ? fabsf(1.0f / dy) : 1e9f, tdz = dz != 0 ? fabsf(1.0f / dz) : 1e9f;
    float tx = dx != 0 ? ((dx > 0 ? bx + 1 - ox : ox - bx) * tdx) : 1e9f, ty = dy != 0 ? ((dy > 0 ? by + 1 - oy : oy - by) * tdy) : 1e9f, tz = dz != 0 ? ((dz > 0 ? bz + 1 - oz : oz - bz) * tdz) : 1e9f;
    int pxx = bx, pyy = by, pzz = bz;
    for (int i = 0; i < 40; i++) {
        int b = get_block(bx, by, bz);
        if (b != AIR && b != WATER) { target = 1; hit_b[0] = bx; hit_b[1] = by; hit_b[2] = bz; prev_b[0] = pxx; prev_b[1] = pyy; prev_b[2] = pzz; return; }
        pxx = bx; pyy = by; pzz = bz;
        float tmin = tx < ty ? (tx < tz ? tx : tz) : (ty < tz ? ty : tz);
        if (tmin > 5.0f) return;
        if (tx <= ty && tx <= tz) { bx += stx; tx += tdx; } else if (ty <= tz) { by += sty; ty += tdy; } else { bz += stz; tz += tdz; }
    }
}

/* ---------------------------------------------------------------- mobs */
static void mob_spawn(int type, float x, float z)
{
    for (int i = 0; i < MAXMOB; i++) if (!mobs[i].alive) {
        Mob *m = &mobs[i];
        memset(m, 0, sizeof(*m));
        m->alive = 1; m->type = type; m->x = x; m->z = z; m->y = top_y[(int)z * WX + (int)x] + 1.0f;
        m->hp = type == ZOMBIE ? 20 : 10; m->color = type == SHEEP ? (int)(rnd() % 5) : 0; m->yaw = frand() * 6.28f;
        return;
    }
}
static int mob_count_of(int type) { int n = 0; for (int i = 0; i < MAXMOB; i++) n += mobs[i].alive && mobs[i].type == type; return n; }
static float daylight(void)
{
    float s = sinf((tod - 0.0f) * 2 * PI_F);   /* 0.25 noon, 0.75 midnight */
    return clampf(0.5f + s * 0.9f, 0.0f, 1.0f);
}
static void hurt_player(int dmg, float kx, float kz)
{
    if (creative || dead || hurt_t > 0) return;
    health -= dmg; hurt_t = 0.6f; hurt_flash = 1;
    vx_ += kx; vz_ += kz; vy_ = 5;
    sfx(SD_HURT, 200);
    if (health <= 0) { health = 0; dead = 1; }
}
static void mobs_update(float dt)
{
    float day = daylight();
    static float spawn_timer;
    spawn_timer -= dt;
    if (spawn_timer <= 0) {
        spawn_timer = 2.0f;
        int type = day > 0.5f ? (rnd() % 2 ? PIG : SHEEP) : ZOMBIE;
        int cap = type == PIG ? 10 : type == SHEEP ? 8 : 6;
        if (mob_count_of(type) < cap) {
            float a = frand() * 6.28f, d = 18 + frand() * 22, x = px_ + cosf(a) * d, z = pz_ + sinf(a) * d;
            if (x > 2 && z > 2 && x < WX - 2 && z < WZ - 2) {
                int h = top_y[(int)z * WX + (int)x];
                if (h > SEA && get_block((int)x, h, (int)z) != WATER) mob_spawn(type, x, z);
            }
        }
    }
    for (int i = 0; i < MAXMOB; i++) {
        Mob *m = &mobs[i];
        if (!m->alive) continue;
        float dx = px_ - m->x, dz = pz_ - m->z, d = sqrtf(dx * dx + dz * dz);
        if (d > 60 || (m->type == ZOMBIE && day > 0.6f && m->ai > 20)) { m->alive = 0; continue; }
        if (m->hurt > 0) m->hurt -= dt;
        m->ai -= dt;
        float speed = 0;
        if (m->type == ZOMBIE && d < 24 && !dead) { m->yaw = atan2f(-dx, -dz); speed = 3.2f; }
        else {
            if (m->ai <= 0) { m->ai = 1.5f + frand() * 3; m->yaw = frand() * 6.28f; m->vx = frand() < 0.5f ? 0.0f : 1.0f; }
            speed = m->vx * 1.8f;
        }
        float nx = m->x - sinf(m->yaw) * speed * dt, nz = m->z - cosf(m->yaw) * speed * dt;
        int h = top_y[(int)nz * WX + (int)nx];
        int curh = (int)(m->y - 0.5f);
        if (nx > 1 && nz > 1 && nx < WX - 1 && nz < WZ - 1 && h <= curh + 1 && get_block((int)nx, h, (int)nz) != WATER) { m->x = nx; m->z = nz; m->swing += dt * speed * 5; }
        else m->ai = 0;
        float gy = top_y[(int)m->z * WX + (int)m->x] + 1.0f;
        m->y += (gy - m->y) * clampf(dt * 12, 0, 1);
        if (m->type == ZOMBIE && d < 1.0f && !dead) hurt_player(3, dx / (d + 0.01f) * 3, dz / (d + 0.01f) * 3);
        if (m->type == ZOMBIE && day > 0.7f) m->hp -= (int)(dt * 4 + 0.5f) * 0;
    }
}

/* ---------------------------------------------------------------- crafting */
static int recipe_match(const Slot *grid, int gw, int *out_n)
{
    int minx = 9, maxx = -1, miny = 9, maxy = -1;
    for (int y = 0; y < gw; y++) for (int x = 0; x < gw; x++) if (grid[y * gw + x].id) { if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; if (y > maxy) maxy = y; }
    if (maxx < 0) return 0;
    int w = maxx - minx + 1, h = maxy - miny + 1;
    for (int r = 0; r < NRECIPES; r++) {
        const Recipe *rc = &recipes[r];
        if (rc->w != w || rc->h != h) continue;
        int ok = 1;
        for (int y = 0; y < h && ok; y++) for (int x = 0; x < w; x++) if (grid[(miny + y) * gw + minx + x].id != rc->pat[y * 3 + x]) { ok = 0; break; }
        if (ok) { *out_n = rc->n; return rc->out; }
    }
    return 0;
}
static void craft_take(Slot *grid, int gw)
{
    for (int i = 0; i < gw * gw; i++) if (grid[i].id && --grid[i].n <= 0) { grid[i].id = 0; grid[i].n = 0; }
}
static void furnaces_update(float dt)
{
    for (int i = 0; i < furnace_count; i++) {
        Furnace *f = &furnaces[i];
        int res = smelt_result(f->in_id);
        int can = res && f->in_n > 0 && (f->out_id == 0 || (f->out_id == res && f->out_n < 64));
        if (f->burn <= 0 && can && f->fuel_n > 0 && fuel_time(f->fuel_id)) { f->burn = (float)fuel_time(f->fuel_id); if (--f->fuel_n == 0) f->fuel_id = 0; }
        if (f->burn > 0) {
            f->burn -= dt;
            if (can) { f->cook += dt; if (f->cook >= 10.0f) { f->cook = 0; if (--f->in_n == 0) f->in_id = 0; f->out_id = res; f->out_n++; } }
            else f->cook = 0;
            if (get_block(f->x, f->y, f->z) == FURNACE) set_raw(f->x, f->y, f->z, FURNACE_ON);
        } else { f->cook = 0; if (get_block(f->x, f->y, f->z) == FURNACE_ON) set_raw(f->x, f->y, f->z, FURNACE); }
    }
}
static int furnace_at(int x, int y, int z, int create)
{
    for (int i = 0; i < furnace_count; i++) if (furnaces[i].x == x && furnaces[i].y == y && furnaces[i].z == z) return i;
    if (!create || furnace_count >= 16) return -1;
    memset(&furnaces[furnace_count], 0, sizeof(Furnace));
    furnaces[furnace_count].x = x; furnaces[furnace_count].y = y; furnaces[furnace_count].z = z;
    return furnace_count++;
}

/* ---------------------------------------------------------------- saving */
static char save_path[160];
static void save_locate(void)
{
#ifdef BREACH_HOST
    save_path[0] = 0;
#else
    BarnixDirEntry entry; unsigned int cursor = 0;
    const char *user = barnix->current_user();
    int at = 0;
    const char *prefix = "/home/";
    while (*prefix) save_path[at++] = *prefix++;
    while (*user && at < 125) save_path[at++] = *user++;
    save_path[at] = 0;
    if (barnix->directory(save_path, &cursor, &entry) < 0) at = 0;
    const char *suffix = at ? "/.barnocraft3.sav" : "/barnocraft3.sav";
    while (*suffix && at < (int)sizeof(save_path) - 1) save_path[at++] = *suffix++;
    save_path[at] = 0;
#endif
}
typedef struct { unsigned int magic; float px, py, pz, yaw, pitch, tod, sx, sz; int health, seed, furnace_count; Slot inv[NSLOTS]; Furnace furnaces[16]; } SaveHead;
static void world_save(void)
{
#ifndef BREACH_HOST
    static SaveHead head;
    head.magic = 0x33434e42; head.px = px_; head.py = py_; head.pz = pz_; head.yaw = yaw; head.pitch = pitch; head.tod = tod; head.sx = spawn_x; head.sz = spawn_z;
    head.health = health; head.seed = seed_value; head.furnace_count = furnace_count;
    memcpy(head.inv, inv, sizeof(inv)); memcpy(head.furnaces, furnaces, sizeof(furnaces));
    unsigned int total = sizeof(head) + (unsigned int)WX * WZ * WY;
    unsigned char *buf = bxgl_alloc(total);
    if (!buf) return;
    memcpy(buf, &head, sizeof(head)); memcpy(buf + sizeof(head), world, (size_t)WX * WZ * WY);
    barnix->write(save_path, buf, total);
#endif
}
static int world_load(void)
{
#ifdef BREACH_HOST
    return 0;
#else
    static SaveHead head;
    if (barnix->size(save_path) < (int)(sizeof(head) + (unsigned int)WX * WZ * WY)) return 0;
    if (barnix->read(save_path, 0, (char *)&head, sizeof(head)) != (int)sizeof(head) || head.magic != 0x33434e42) return 0;
    if (barnix->read(save_path, sizeof(head), (char *)world, WX * WZ * WY) != WX * WZ * WY) return 0;
    px_ = head.px; py_ = head.py; pz_ = head.pz; yaw = head.yaw; pitch = head.pitch; tod = head.tod; spawn_x = head.sx; spawn_z = head.sz;
    health = head.health; seed_value = head.seed; furnace_count = head.furnace_count;
    memcpy(inv, head.inv, sizeof(inv)); memcpy(furnaces, head.furnaces, sizeof(furnaces));
    return 1;
#endif
}

static void world_reset_entities(void)
{
    memset(mobs, 0, sizeof(mobs)); memset(&held, 0, sizeof(held)); memset(craft, 0, sizeof(craft));
    torch_count = 0;
    for (int z = 0; z < WZ; z++) for (int x = 0; x < WX; x++) for (int y = 0; y < WY; y++) if (world[((unsigned int)y * WZ + z) * WX + x] == TORCH) torch_add(x, y, z);
    for (int z = 0; z < NCH; z++) for (int x = 0; x < NCH; x++) { chunks[z][x].built = 0; chunks[z][x].dirty = 0; chunks[z][x].coarse_built = 0; }
}
static void new_world(void)
{
    gen_world();
    memset(inv, 0, sizeof(inv)); furnace_count = 0;
    px_ = 128.5f; pz_ = 128.5f;
    for (int r = 0; r < 40; r++) { int h = top_y[(int)pz_ * WX + (int)px_]; if (h > SEA) break; px_ += 3; pz_ += 2; }
    py_ = top_y[(int)pz_ * WX + (int)px_] + 1.2f;
    spawn_x = px_; spawn_z = pz_; spawn_y = py_;
    health = 20; tod = 0.3f; dead = 0; vx_ = vy_ = vz_ = 0;
    add_item(WOOD, 8, 0); add_item(CTABLE, 1, 0); add_item(TORCH, 8, 0);
    world_reset_entities();
}

/* ---------------------------------------------------------------- camera and drawing */
static float cam_x, cam_y, cam_z;
static const float view_dist_blocks[3] = {110, 170, 240}, near_dist_blocks[3] = {34, 52, 76};
static int cfg_fov = 70, cfg_sens = 5;
static void set_camera3(float fov)
{
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(fov, (double)view_w / view_h, 0.1, 400);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glRotatef(-pitch * 57.2958f, 1, 0, 0);
    glRotatef(-yaw * 57.2958f, 0, 1, 0);
    glTranslatef(-cam_x, -cam_y, -cam_z);
}
static void sky_colors(float zen[3], float hor[3])
{
    float d = daylight();
    float zn[3] = {0.02f, 0.03f, 0.09f}, hn[3] = {0.06f, 0.07f, 0.14f}, zd[3] = {0.3f, 0.52f, 0.92f}, hd[3] = {0.66f, 0.8f, 0.96f};
    for (int i = 0; i < 3; i++) { zen[i] = zn[i] + (zd[i] - zn[i]) * d; hor[i] = hn[i] + (hd[i] - hn[i]) * d; }
    float dusk = expf(-powf((daylight() - 0.45f) * 6, 2));
    hor[0] += dusk * 0.3f; hor[1] += dusk * 0.08f;
}
static void draw_sky(void)
{
    float zen[3], hor[3];
    sky_colors(zen, hor);
    glDisable(GL_FOG); glDisable(GL_CULL_FACE); glDisable(GL_TEXTURE_2D); glDepthMask(GL_FALSE);
    glPushMatrix();
    glTranslatef(cam_x, cam_y, cam_z);
    static const float el[5] = {-0.3f, 0.0f, 0.2f, 0.7f, 1.5f};
    for (int r = 0; r + 1 < 5; r++) {
        glBegin(GL_QUAD_STRIP);
        for (int i = 0; i <= 16; i++) {
            float an = i * 6.2831853f / 16;
            for (int k = 1; k >= 0; k--) {
                float e = el[r + k], t = e <= 0 ? 0 : sqrtf(e / 1.5f);
                glColor3f(hor[0] + (zen[0] - hor[0]) * t, hor[1] + (zen[1] - hor[1]) * t, hor[2] + (zen[2] - hor[2]) * t);
                glVertex3f(cosf(an) * cosf(e) * 300, sinf(e) * 300, sinf(an) * cosf(e) * 300);
            }
        }
        glEnd();
    }
    /* sun and moon travel in the x-y plane */
    float a = (tod - 0.0f) * 2 * PI_F;
    float sx = cosf(a) * 250, sy = sinf(a) * 250;
    glBegin(GL_QUADS);
    glColor3f(1.0f, 0.95f, 0.7f);
    glVertex3f(sx - 14, sy - 14, 0); glVertex3f(sx + 14, sy - 14, 0); glVertex3f(sx + 14, sy + 14, 0); glVertex3f(sx - 14, sy + 14, 0);
    glVertex3f(sx, sy - 14, -14); glVertex3f(sx, sy + 14, -14); glVertex3f(sx, sy + 14, 14); glVertex3f(sx, sy - 14, 14);
    glColor3f(0.85f, 0.88f, 1.0f);
    glVertex3f(-sx - 10, -sy - 10, 0); glVertex3f(-sx + 10, -sy - 10, 0); glVertex3f(-sx + 10, -sy + 10, 0); glVertex3f(-sx - 10, -sy + 10, 0);
    glEnd();
    if (daylight() < 0.5f) {
        glPointSize(2);
        glBegin(GL_POINTS);
        for (int i = 0; i < 120; i++) { unsigned int h = hash3(i, 5, 7, 3); float an = (h & 1023) / 1023.0f * 6.28f, e = 0.1f + (h >> 10 & 1023) / 1023.0f * 1.3f, b = 1.0f - daylight() * 2; glColor3f(b, b, b); glVertex3f(cosf(an) * cosf(e) * 280, sinf(e) * 280, sinf(an) * cosf(e) * 280); }
        glEnd();
    }
    glPopMatrix();
    glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE); glEnable(GL_FOG);
}
static int build_budget;
static void draw_world3(void)
{
    float fx = -sinf(yaw), fz = -cosf(yaw), vd = view_dist_blocks[view_level], nd = near_dist_blocks[view_level];
    int order[NCH * NCH], count = 0;
    float dist[NCH * NCH];
    float half = atanf(tanf(cfg_fov * 0.5f * PI_F / 180.0f) * (float)view_w / view_h) + 0.08f;
    for (int cz = 0; cz < NCH; cz++) for (int cx = 0; cx < NCH; cx++) {
        float mx = cx * CH + 8 - cam_x, mz = cz * CH + 8 - cam_z, d = sqrtf(mx * mx + mz * mz);
        if (d > vd) continue;
        if (d > 14) {   /* outside the view cone (with the chunk's radius as a margin) */
            float margin = asinf(clampf(12.0f / d, 0, 1)), cosang = (mx * fx + mz * fz) / d;
            if (cosang < cosf(clampf(half + margin, 0, 3.0f))) continue;
        }
        int k = count++;
        while (k > 0 && dist[k - 1] > d) { dist[k] = dist[k - 1]; order[k] = order[k - 1]; k--; }   /* near to far: early depth rejection */
        dist[k] = d; order[k] = cz * NCH + cx;
    }
    for (int i = 0; i < count; i++) {   /* opaque geometry */
        int cx = order[i] % NCH, cz = order[i] / NCH;
        Chunk *c = &chunks[cz][cx];
        if (dist[i] < nd && ((!c->built || c->dirty) && (build_budget > 0 || (c->dirty && c->built)))) { build_chunk(cx, cz); build_budget--; }
        if (dist[i] < nd && c->built) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, atlas_tex); glCallList(c->solid); }
        else {
            glDisable(GL_TEXTURE_2D);
            if (!c->coarse_built) build_coarse(cx, cz);
            glDisable(GL_CULL_FACE); glCallList(c->coarse); glEnable(GL_CULL_FACE);
        }
    }
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, atlas_tex);
    glDisable(GL_CULL_FACE); glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f);
    for (int i = 0; i < count; i++) { Chunk *c = &chunks[order[i] / NCH][order[i] % NCH]; if (dist[i] < nd && c->built) glCallList(c->cut); }
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    for (int i = count - 1; i >= 0; i--) { Chunk *c = &chunks[order[i] / NCH][order[i] % NCH]; if (dist[i] < nd && c->built) glCallList(c->water); }
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glEnable(GL_CULL_FACE);
}
static void tile_quad(int tile, float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3)
{
    float u0, v0, u1, v1;
    tile_uv(tile, 0, 0, &u0, &v0); tile_uv(tile, 1, 1, &u1, &v1);
    glTexCoord2f(u0, v1); glVertex3f(x0, y0, z0); glTexCoord2f(u1, v1); glVertex3f(x1, y1, z1); glTexCoord2f(u1, v0); glVertex3f(x2, y2, z2); glTexCoord2f(u0, v0); glVertex3f(x3, y3, z3);
}
/* a textured box in the current local frame; front is the -z face */
static void mob_box(float x0, float y0, float z0, float x1, float y1, float z1, int side, int front, int top, float shade)
{
    glBegin(GL_QUADS);
    glColor3f(shade * 0.8f, shade * 0.8f, shade * 0.8f); tile_quad(side, x1, y0, z1, x1, y0, z0, x1, y1, z0, x1, y1, z1); tile_quad(side, x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0);
    glColor3f(shade * 0.7f, shade * 0.7f, shade * 0.7f); tile_quad(side, x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1);
    glColor3f(shade * 0.75f, shade * 0.75f, shade * 0.75f); tile_quad(front, x1, y0, z0, x0, y0, z0, x0, y1, z0, x1, y1, z0);
    glColor3f(shade, shade, shade); tile_quad(top, x0, y1, z1, x1, y1, z1, x1, y1, z0, x0, y1, z0);
    glEnd();
}
static void draw_mobs(void)
{
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, atlas_tex);
    glDisable(GL_CULL_FACE);
    for (int i = 0; i < MAXMOB; i++) {
        Mob *m = &mobs[i];
        if (!m->alive) continue;
        float dx = m->x - cam_x, dz = m->z - cam_z;
        if (dx * dx + dz * dz > 70 * 70) continue;
        float light = cell_light((int)m->x, (int)m->y + 1, (int)m->z) * (m->hurt > 0 ? 1.6f : 1.0f);
        if (light > 1) light = 1;
        glPushMatrix();
        glTranslatef(m->x, m->y, m->z);
        glRotatef(m->yaw * 57.2958f, 0, 1, 0);
        float sw = sinf(m->swing) * 0.5f;
        if (m->type == PIG) {
            mob_box(-0.3f, 0.35f, -0.45f, 0.3f, 0.8f, 0.45f, 18, 18, 18, light);
            mob_box(-0.25f, 0.45f, -0.8f, 0.25f, 0.9f, -0.45f, 18, 19, 18, light);
            for (int l = 0; l < 4; l++) { float lx = (l & 1) ? 0.12f : -0.28f, lz = (l & 2) ? 0.2f : -0.35f; glPushMatrix(); glTranslatef(0, 0.35f, lz + 0.08f); glRotatef(((l == 0 || l == 3) ? sw : -sw) * 57.0f, 1, 0, 0); mob_box(lx, -0.35f, -0.08f, lx + 0.16f, 0, 0.08f, 18, 18, 18, light); glPopMatrix(); }
        } else if (m->type == SHEEP) {
            int wt = 31 + m->color;
            mob_box(-0.35f, 0.4f, -0.5f, 0.35f, 0.95f, 0.5f, wt, wt, wt, light);
            mob_box(-0.2f, 0.65f, -0.8f, 0.2f, 1.1f, -0.5f, 45, 46, 45, light);
            for (int l = 0; l < 4; l++) { float lx = (l & 1) ? 0.12f : -0.26f, lz = (l & 2) ? 0.25f : -0.4f; glPushMatrix(); glTranslatef(0, 0.4f, lz + 0.07f); glRotatef(((l == 0 || l == 3) ? sw : -sw) * 57.0f, 1, 0, 0); mob_box(lx, -0.4f, -0.07f, lx + 0.14f, 0, 0.07f, 47, 47, 47, light); glPopMatrix(); }
        } else {
            mob_box(-0.25f, 1.3f, -0.25f, 0.25f, 1.8f, 0.25f, 20, 21, 20, light);
            mob_box(-0.25f, 0.65f, -0.15f, 0.25f, 1.3f, 0.15f, 22, 22, 22, light);
            for (int l = 0; l < 2; l++) { glPushMatrix(); glTranslatef(0, 0.65f, 0); glRotatef((l ? sw : -sw) * 57.0f, 1, 0, 0); mob_box(l ? 0.0f : -0.25f, -0.65f, -0.13f, l ? 0.25f : 0.0f, 0, 0.13f, 23, 23, 23, light); glPopMatrix(); }
            for (int a = 0; a < 2; a++) { glPushMatrix(); glTranslatef(0, 1.25f, 0); glRotatef(-80 + (a ? sw : -sw) * 20, 1, 0, 0); mob_box(a ? 0.25f : -0.5f, -0.6f, -0.12f, a ? 0.5f : -0.25f, 0, 0.12f, 20, 20, 20, light); glPopMatrix(); }
        }
        glPopMatrix();
    }
    glEnable(GL_CULL_FACE);
}
static void draw_hand(void)
{
    Slot *s = &inv[sel];
    glClear(GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(60, (double)view_w / view_h, 0.05, 5);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_FOG); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, atlas_tex);
    float swing = mine_x >= 0 ? sinf(bob_t * 14) * 0.15f : 0;
    float light = cell_light((int)px_, (int)(py_ + 1), (int)pz_);
    glPushMatrix();
    glTranslatef(0.38f, -0.32f + swing * 0.3f + sinf(step_t * 8) * 0.01f, -0.6f);
    if (s->id == 0) {
        glRotatef(-20, 1, 0, 0);
        mob_box(-0.08f, -0.3f, -0.1f, 0.08f, 0.2f, 0.1f, 20, 20, 20, light);
    } else if (s->id < 64) {
        glRotatef(25 - swing * 100, 1, 0, 0); glRotatef(30, 0, 1, 0);
        int b = s->id;
        mob_box(-0.12f, -0.12f, -0.12f, 0.12f, 0.12f, 0.12f, block_tiles[b][1], block_tiles[b][1], block_tiles[b][0], light);
    } else {
        glRotatef(-30 + swing * 120, 1, 0, 0); glRotatef(40, 0, 0, 1); glDisable(GL_CULL_FACE);
        glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f);
        glBegin(GL_QUADS); glColor3f(light, light, light);
        tile_quad(item_tile(s->id), -0.15f, -0.15f, 0, 0.15f, -0.15f, 0, 0.15f, 0.15f, 0, -0.15f, 0.15f, 0);
        glEnd();
        glDisable(GL_ALPHA_TEST); glEnable(GL_CULL_FACE);
    }
    glPopMatrix();
    glEnable(GL_FOG);
}
static void draw_target_box(void)
{
    if (!target) return;
    glDisable(GL_TEXTURE_2D); glDepthMask(GL_FALSE);
    float x = (float)hit_b[0], y = (float)hit_b[1], z = (float)hit_b[2], e = 0.004f;
    glBegin(GL_LINES);
    glColor3f(0, 0, 0);
    static const int ed[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int k = 0; k < 12; k++) for (int p = 0; p < 2; p++) { int v = ed[k][p]; glVertex3f(x - e + (v & 1) * (1 + 2 * e), y - e + ((v >> 1) & 1) * (1 + 2 * e), z - e + ((v >> 2) & 1) * (1 + 2 * e)); }
    glEnd();
    glDepthMask(GL_TRUE);
}

/* ---------------------------------------------------------------- 2D */
static void text(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { bgx_text_shadow(c, x, y, s, color, scale); }
static void text_center(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { text(c, x - bgx_text_width(s, scale) / 2, y, s, color, scale); }
static int mouse_px, mouse_py;
static int hit_box(int mx, int my, int x, int y, int w, int h) { return mx >= x && my >= y && mx < x + w && my < y + h; }
static void draw_icon(BgxCanvas *c, int id, int x, int y, int size)
{
    if (!id) return;
    int tile = item_tile(id);
    if (id < 64 && id != TORCH && !(id >= FLOWER0 && id < FLOWER0 + 4)) {   /* blocks: a small cube from three tiles */
        int t_top = block_tiles[id][0], t_side = block_tiles[id][1], s2 = size / 16 > 0 ? size / 16 : 1;
        for (int j = 0; j < 8 * s2; j++) for (int i = 0; i < 16 * s2; i++) {
            int u = i / s2, v = j / s2;
            int sx = (v < 4 + (u < 8 ? u / 2 : (15 - u) / 2)) ? 1 : 0;   /* the top rhombus */
            const unsigned int *src = sx ? icons[t_top] : icons[t_side];
            unsigned int p = src[(sx ? (v * 2 > 15 ? 15 : v * 2) : 0) * 16 + (sx ? u : u)];
            if (!sx) p = icons[t_side][((j + 8 * s2) / s2 > 15 ? 15 : (j + 8 * s2) / s2 - 4 > 15 ? 15 : (j + 8 * s2) / s2 - 4 < 0 ? 0 : (j + 8 * s2) / s2 - 4) * 16 + u];
            if (p >> 24 > 128) bgx_fill(c, x + i, y + j, 1, 1, p & 0xffffff);
        }
        for (int j = 8 * s2; j < 16 * s2; j++) for (int i = 0; i < 16 * s2; i++) {
            int u = i / s2, v = j / s2;
            unsigned int p = icons[t_side][(v - 4 > 15 ? 15 : v - 4 < 0 ? 0 : v - 4) * 16 + u];
            float sh = u < 8 ? 0.75f : 0.55f;
            if (p >> 24 > 128) bgx_fill(c, x + i, y + j, 1, 1, ((unsigned int)((p >> 16 & 255) * sh) << 16) | ((unsigned int)((p >> 8 & 255) * sh) << 8) | (unsigned int)((p & 255) * sh));
        }
        return;
    }
    bgx_image(c, x, y, icons[tile], 16, 16, size / 16 > 0 ? size / 16 : 1);
}
static void draw_slot_icon(BgxCanvas *c, const Slot *s, int x, int y, int size)
{
    if (!s->id) return;
    draw_icon(c, s->id, x + (size - 16 * (size / 16 > 0 ? size / 16 : 1)) / 2, y + (size - 16 * (size / 16 > 0 ? size / 16 : 1)) / 2, size - 6 > 16 ? 32 : 16);
    char t[8];
    if (s->n > 1) { msg(t, sizeof(t), "%d", s->n); text(c, x + size - bgx_text_width(t, 1) - 2, y + size - 14, t, 0xffffff, 1); }
    int md = tool_max_dur(s->id);
    if (md && s->dur < md) { int w = (size - 4) * (md - s->dur) / md; bgx_fill(c, x + 2, y + size - 5, size - 4, 3, 0x202020); bgx_fill(c, x + 2, y + size - 5, w, 3, w > (size - 4) / 2 ? 0x40d040 : 0xe0c030); }
}
static void draw_hearts(BgxCanvas *c, int x, int y)
{
    for (int i = 0; i < 10; i++) {
        int full = health >= (i + 1) * 2, half = health == i * 2 + 1;
        int hx = x + i * 9 * ui;
        bgx_fill(c, hx, y, 8 * ui, 7 * ui, 0x300808);
        if (full) bgx_fill(c, hx + 1, y + 1, 8 * ui - 2, 7 * ui - 2, 0xe02828);
        else if (half) bgx_fill(c, hx + 1, y + 1, 4 * ui - 1, 7 * ui - 2, 0xe02828);
    }
}
#include "bc3_play.inc"
