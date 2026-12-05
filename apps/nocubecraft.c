/* NoCubeCraft for Barnix: a port of the sandbox NoCubeCraft to the BDK OpenGL. A world of 25 cm blocks in cubes, slabs, slopes
 * and corners, streamed around the player: near the player shaped blocks, farther out smooth height-field tiles. Biomes, caves,
 * ores, trees, day and night; digging and building at 1 m, 50 cm and 25 cm; hotbar, inventory and crafting.
 *
 *   nocubecraft [low|mid|high] [far|near]     render size and view distance; F3 shows frame rate and position
 * WASD walk, Ctrl sprint, Shift sneak, Space jump or swim, mouse look, LMB dig, RMB build, R size, F shape, 1-9 or the wheel
 * select, E inventory, Esc pause. */
#include "command.h"
#include <barnix_opengl.h>
#include <barnix_sound.h>
#include <stdarg.h>
#include <stdint.h>
#ifdef BREACH_HOST
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
void *plat_gl_memory(uint32_t *bytes);
#endif
void *memset(void *destination, int value, size_t size);
void *memcpy(void *destination, const void *source, size_t size);

__asm__(".section .rodata\n.balign 4\n.global ncc_atlas\nncc_atlas:\n.incbin \"apps/ncc_atlas.bin\"\n.previous");
extern const unsigned char ncc_atlas[];
#include "ncc_data.inc"
#include "ncc_world.inc"
#include "ncc_mesh.inc"
#define PI_F 3.14159265f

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
static int iabs(int v) { return v < 0 ? -v : v; }
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static int signed_number(const char *a) { return *a == '-' ? -number(a + 1) : number(a); }
static unsigned int rng_state = 12345;
static unsigned int rnd(void) { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5; return rng_state; }
static float frand(void) { return (rnd() & 0xffffff) / 16777216.0f; }

/* ---------------------------------------------------------------- state */
typedef struct { int id, n, dur; } Slot;
#define NSLOTS 36
static Slot inv[NSLOTS], held, craft[9];
static int sel, craft_mode;                   /* 0 inventory 2x2, 1 table 3x3 */
static float px_, py_, pz_, vx_, vy_, vz_, yaw = 0.7f, pitch = -0.25f, cam_x, cam_y, cam_z;
static int on_ground, in_water, head_water, sneaking, sprinting, health = 20, hunger = 20, dead;
static float tod = 0.3f, hurt_t, hunger_t, regen_t, step_t, bob_t, mine_t, mine_need;
static int view_w, view_h, ui = 1, show_fps, state, paused_menu, inv_open, cfg_fov = 70, cfg_sens = 5, cfg_far = 1;
static int size_cells = 4, shape_sel;         /* 4 = 1 m, 2 = 50 cm, 1 = 25 cm */
static int target, hit_c[3], place_c[3], hit_n[3];
enum { TITLE, PLAY };
static const char *const shape_names[6] = {"куб", "плита", "плита сверху", "скос", "ступени", "столб"};
static unsigned int icons[NTEX + NSPRITE][256];

/* ---------------------------------------------------------------- sound (a few synthesized effects) */
#define SND_RATE 22050
enum { SD_DIG, SD_BREAK, SD_PLACE, SD_STEP, SD_HURT, SD_PICK, SD_CLICK, SD_COUNT };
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
    snd_make(SD_DIG, BSND_NOISE, 500, 250, 50, 90); snd_make(SD_BREAK, BSND_NOISE, 700, 150, 110, 140); snd_make(SD_PLACE, BSND_NOISE, 500, 250, 70, 110);
    snd_make(SD_STEP, BSND_NOISE, 400, 200, 40, 60); snd_make(SD_HURT, BSND_SAW, 300, 100, 120, 150); snd_make(SD_PICK, BSND_SINE, 800, 1400, 70, 110);
    snd_make(SD_CLICK, BSND_SQUARE, 900, 700, 25, 80);
    snd_ready = 1;
}
static void sfx(int id, int vol) { if (snd_ready) bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, vol, 0); }

/* ---------------------------------------------------------------- textures */
static void textures_init(void)
{
    for (int t = 0; t < NTEX; t++) {
        glGenTextures(1, &tex_name[t]);
        glBindTexture(GL_TEXTURE_2D, tex_name[t]);
        glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TEXELS, TEXELS, 0, GL_RGBA, GL_UNSIGNED_BYTE, ncc_atlas + t * TEXELS * TEXELS * 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
            const unsigned char *p = ncc_atlas + ((t * TEXELS + y * 2) * TEXELS + x * 2) * 4;
            icons[t][y * 16 + x] = 0xff000000U | (unsigned int)p[0] << 16 | (unsigned int)p[1] << 8 | p[2];
        }
    }
    for (int t = 0; t < NSPRITE; t++) for (int i = 0; i < 256; i++) {
        const unsigned char *p = ncc_atlas + (NTEX * TEXELS * TEXELS + t * 256 + i) * 4;
        icons[NTEX + t][i] = (unsigned int)p[3] << 24 | (unsigned int)p[0] << 16 | (unsigned int)p[1] << 8 | p[2];
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

/* ---------------------------------------------------------------- sky */
static float sun_light(void) { return clampf(0.5f + sinf(tod * 2 * PI_F) * 0.9f, 0, 1); }
static void sky_colors(float *zen, float *hor)
{
    float d = sun_light();
    static const float zn[3] = {0.005f, 0.01f, 0.04f}, hn[3] = {0.04f, 0.05f, 0.1f}, zd[3] = {0.24f, 0.46f, 0.84f}, hd[3] = {0.62f, 0.77f, 0.93f};
    for (int i = 0; i < 3; i++) { zen[i] = zn[i] + (zd[i] - zn[i]) * d; hor[i] = hn[i] + (hd[i] - hn[i]) * d; }
    float dusk = expf(-powf((d - 0.45f) * 6, 2));
    hor[0] += dusk * 0.35f; hor[1] += dusk * 0.12f;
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
        for (int i = 0; i <= 12; i++) {
            float an = i * 6.2831853f / 12;
            for (int k = 1; k >= 0; k--) {
                float e = el[r + k], t = e <= 0 ? 0 : sqrtf(e / 1.5f);
                glColor3f(hor[0] + (zen[0] - hor[0]) * t, hor[1] + (zen[1] - hor[1]) * t, hor[2] + (zen[2] - hor[2]) * t);
                glVertex3f(cosf(an) * cosf(e) * 380, sinf(e) * 380, sinf(an) * cosf(e) * 380);
            }
        }
        glEnd();
    }
    float a = tod * 2 * PI_F, sx = cosf(a) * 330, sy = sinf(a) * 330;
    glBegin(GL_QUADS);
    glColor3f(1.0f, 0.95f, 0.7f);
    glVertex3f(sx - 18, sy - 18, 0); glVertex3f(sx + 18, sy - 18, 0); glVertex3f(sx + 18, sy + 18, 0); glVertex3f(sx - 18, sy + 18, 0);
    glVertex3f(sx, sy - 18, -18); glVertex3f(sx, sy + 18, -18); glVertex3f(sx, sy + 18, 18); glVertex3f(sx, sy - 18, 18);
    glColor3f(0.85f, 0.88f, 1.0f);
    glVertex3f(-sx - 12, -sy - 12, 0); glVertex3f(-sx + 12, -sy - 12, 0); glVertex3f(-sx + 12, -sy + 12, 0); glVertex3f(-sx - 12, -sy + 12, 0);
    glEnd();
    if (sun_light() < 0.5f) {
        glPointSize(2);
        glBegin(GL_POINTS);
        for (int i = 0; i < 100; i++) {
            unsigned int h = hash3(i, 5, 7, 3);
            float an = (h & 1023) / 1023.0f * 6.28f, e = 0.1f + (h >> 10 & 1023) / 1023.0f * 1.3f, b = 1.0f - sun_light() * 2;
            glColor3f(b, b, b); glVertex3f(cosf(an) * cosf(e) * 360, sinf(e) * 360, sinf(an) * cosf(e) * 360);
        }
        glEnd();
    }
    glPopMatrix();
    /* clouds: a flat layer of white patches drifting with the wind */
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    float d = sun_light(), cl = 0.12f + 0.88f * d, drift = tod * 600 * 2.0f;
    glBegin(GL_QUADS);
    const float cs = 48, cy = 190;
    int ox = (int)floorf((cam_x + drift) / cs), oz = (int)floorf(cam_z / cs);
    for (int j = -7; j <= 7; j++) {
        int run = -99;
        for (int i = -8; i <= 9; i++) {
            int on = i <= 8 && value_noise((ox + i) * 0.3f, 3, (oz + j) * 0.3f, 41) > 0.58f;
            if (on && run == -99) run = i;
            if (!on && run != -99) {
                float x0 = (ox + run) * cs - drift, x1 = (ox + i) * cs - drift, z0 = (oz + j) * cs, z1 = z0 + cs;
                glColor4f(cl, cl, cl, 0.8f);
                glVertex3f(x0, cy, z0); glVertex3f(x0, cy, z1); glVertex3f(x1, cy, z1); glVertex3f(x1, cy, z0);
                run = -99;
            }
        }
    }
    glEnd();
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE); glEnable(GL_FOG);
}

/* ---------------------------------------------------------------- streaming */
static int vox_cols;
static int col_dist2(const Col *c, float x, float z) { float dx = c->cx * 16 + 8 - x, dz = c->cz * 16 + 8 - z; return (int)(dx * dx + dz * dz); }
static int row_needs(const Col *c, int sy) { for (int i = 0; i < 16; i++) if (!c->sec[sy][i].gen || c->sec[sy][i].fake) return 1; return 0; }
/* work done per call: generate columns, their rows, then mesh dirty sections, nearest first */
#ifdef BREACH_HOST
static double now_ms(void);
static double prof_gen, prof_mesh;
static int prof_secs, prof_rows;
#define PROF(x) x
#else
#define PROF(x)
#endif
static void world_update(int gen_budget, int mesh_budget)
{
    PROF(double t0 = now_ms());
    int pcx = (int)floorf(px_ / 16), pcz = (int)floorf(pz_ / 16);
    int rl = (int)(vox_r / 16) + 2;
    float rr = (rl + 0.5f) * 16;
    for (int i = 0; i < NCOLP; i++) {
        Col *c = &colpool[i];
        if (c->used && col_dist2(c, px_, pz_) > (int)((rr + 24) * (rr + 24))) col_free(c);
    }
    int made = 0;
    for (int r = 0; r <= rl && made < gen_budget; r++)
        for (int dz = -r; dz <= r && made < gen_budget; dz++) for (int dx = -r; dx <= r && made < gen_budget; dx++) {
            if ((dx < 0 ? -dx : dx) != r && (dz < 0 ? -dz : dz) != r) continue;
            float ddx = (pcx + dx) * 16 + 8 - px_, ddz = (pcz + dz) * 16 + 8 - pz_;
            if (ddx * ddx + ddz * ddz > rr * rr || col_find(pcx + dx, pcz + dz)) continue;
            if (col_create(pcx + dx, pcz + dz)) made++;
        }
    int rows = gen_budget;
    static Col *order[NCOLP];
    static int dist[NCOLP];
    int n = 0;
    for (int i = 0; i < NCOLP; i++) {
        Col *c = &colpool[i];
        if (!c->used) continue;
        int d = col_dist2(c, px_, pz_), k = n++;
        while (k > 0 && dist[k - 1] > d) { dist[k] = dist[k - 1]; order[k] = order[k - 1]; k--; }
        dist[k] = d; order[k] = c;
    }
    for (int i = 0; i < n && rows > 0; i++) {
        Col *c = order[i];
        if (!c->done) {
            while (rows > 0 && c->next_sy >= c->lo) { col_row(c, c->next_sy--, 0); rows--; PROF(prof_rows++); }
            if (c->next_sy < c->lo) c->done = 1;
        } else if (dist[i] < 40 * 40) {   /* the rows around the player's height, for digging and caves */
            int lo = (int)floorf((py_ - 14 - WORLD_BOTTOM) / 4), hi = (int)floorf((py_ + 8 - WORLD_BOTTOM) / 4);
            for (int sy = clampi(lo, 1, NSY - 1); sy <= clampi(hi, 1, NSY - 1) && rows > 0; sy++)
                if (row_needs(c, sy)) { col_row(c, sy, 1); rows--; }
        }
    }
    PROF(prof_gen += now_ms() - t0; t0 = now_ms());
    vox_cols = 0;
    for (int i = 0; i < n; i++) {
        Col *c = order[i];
        if (!c->done || dist[i] > (int)(vox_r * vox_r) + 400) continue;
        Col *nb[4] = {col_find(c->cx - 1, c->cz), col_find(c->cx + 1, c->cz), col_find(c->cx, c->cz - 1), col_find(c->cx, c->cz + 1)};
        if (!nb[0] || !nb[1] || !nb[2] || !nb[3] || !nb[0]->done || !nb[1]->done || !nb[2]->done || !nb[3]->done) continue;
        int pending = 0;
        for (int sy = c->hi; sy >= c->lo; sy--) for (int k = 0; k < 16; k++) {
            Sec *s = &c->sec[sy][k];
            if (!s->gen || !s->dirty || sec_hidden(c, k, sy)) continue;
            if (mesh_budget > 0) { sec_build(c, k & 3, k >> 2, sy); mesh_budget--; PROF(prof_secs++); } else pending = 1;
        }
        if (!pending) c->ready = 1;
    }
    PROF(prof_mesh += now_ms() - t0);
}
/* every column near the player generated and meshed? */
static int world_ready(void)
{
    int pcx = (int)floorf(px_ / 16), pcz = (int)floorf(pz_ / 16);
    for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) {
        Col *c = col_find(pcx + dx, pcz + dz);
        if (!c || !c->done) return 0;
        for (int sy = c->lo; sy <= c->hi; sy++) for (int k = 0; k < 16; k++) if (c->sec[sy][k].dirty && !sec_hidden(c, k, sy)) return 0;
    }
    return 1;
}

#include "ncc_play.inc"
