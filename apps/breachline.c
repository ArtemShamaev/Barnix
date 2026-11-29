/* Breachline for Barnix: a tactical 5v5 shooter on the BDK software OpenGL.
 * A port of the Godot game: the same 12 maps, weapons, economy and modes
 * (Bomb Defusal, Elimination, Team Deathmatch, Arms Race) with bots.
 *
 *   breachline [low|mid|high|ultra]   render size; F3 shows the frame rate
 * Menu: arrows / mouse, Enter. Game: WASD, mouse, LMB fire, RMB scope,
 * R reload, 1-4 weapons, B buy, E plant/defuse/pick up bomb, G drop nothing,
 * Space jump, C/Ctrl crouch, Shift walk, Tab scores, Esc pause. */
#include "command.h"
#include <barnix_opengl.h>
#include <barnix_sound.h>
#ifdef BREACH_HOST
#include <stdint.h>
#include <unistd.h>
void *plat_gl_memory(uint32_t *bytes);
#endif
void *memset(void *destination, int value, size_t size);
void *memcpy(void *destination, const void *source, size_t size);

typedef struct { const char *name; int theme, w, h; int a[4], b[4], ct[4], t[4]; const char *const *rows; } BlMap;
#include "breachline_maps.h"
#include "breachline_textures.h"
static BlMap all_maps[BL_MAP_COUNT + 2];
static int map_total = BL_MAP_COUNT;
#include "breachline_data.inc"
#include "breachline_game.inc"
#include "breachline_ai.inc"
#include "breachline_models.inc"
#include "breachline_bigmaps.inc"

/* ---------------------------------------------------------------- palette */
typedef struct { float sky[3], fog; unsigned int floor_a, floor_b, wall, top; } Theme;
static const Theme themes[] = {
    {{0.62f, 0.74f, 0.88f}, 70, 0xc9b27c, 0xbfa670, 0x9a7e52, 0xb89a68},   /* desert */
    {{0.44f, 0.48f, 0.54f}, 60, 0x70757a, 0x666b70, 0x5a5f66, 0x80868c},   /* industrial */
    {{0.86f, 0.52f, 0.36f}, 60, 0x7a6a62, 0x706058, 0x6a5048, 0x8a726a},   /* dusk */
    {{0.80f, 0.86f, 0.92f}, 70, 0xe4eaf0, 0xd8e0e8, 0x9aa8b8, 0xf0f4f8},   /* snow */
    {{0.04f, 0.06f, 0.12f}, 50, 0x3a4048, 0x343a42, 0x2a3040, 0x4a5262},   /* night */
    {{0.50f, 0.72f, 0.52f}, 55, 0x4e6a3a, 0x486234, 0x6a5a42, 0x7a8a50},   /* jungle */
};
static const unsigned int container_colors[4] = {0xa83a2a, 0x2a5aa8, 0x2a8a4a, 0xc8a02a};
static const Theme *theme;
#define RC(c) (((c) >> 16 & 255) / 255.0f), (((c) >> 8 & 255) / 255.0f), (((c) & 255) / 255.0f)
static void color_shade(unsigned int c, float shade) { glColor3f((c >> 16 & 255) / 255.0f * shade, (c >> 8 & 255) / 255.0f * shade, (c & 255) / 255.0f * shade); }

/* ------------------------------------------------------------ settings */
typedef struct { int sens, fov, dist, textures, volume, fps; } Settings;
static Settings cfg = {5, 75, 1, 1, 8, 0};
static const char *const dist_names[] = {"Near", "Normal", "Far"};
static const float dist_scale[] = {0.6f, 1.0f, 1.55f};
static char cfg_path[160];

static void cfg_locate(void)
{
#ifdef BREACH_HOST
    cfg_path[0] = 0;
#else
    BarnixDirEntry entry; unsigned int cursor = 0;
    const char *user = barnix->current_user();
    int at = 0;
    const char *prefix = "/home/";
    while (*prefix) cfg_path[at++] = *prefix++;
    while (*user && at < 125) cfg_path[at++] = *user++;
    cfg_path[at] = 0;
    if (barnix->directory(cfg_path, &cursor, &entry) < 0) at = 0;
    const char *suffix = at ? "/.breachline.cfg" : "/breachline.cfg";
    while (*suffix && at < (int)sizeof(cfg_path) - 1) cfg_path[at++] = *suffix++;
    cfg_path[at] = 0;
#endif
}
static void cfg_load(void)
{
#ifndef BREACH_HOST
    char data[64];
    int n = barnix->read(cfg_path, 0, data, sizeof(data) - 1);
    if (n <= 0) return;
    data[n] = 0;
    int v[6] = {cfg.sens, cfg.fov, cfg.dist, cfg.textures, cfg.volume, cfg.fps}, k = 0;
    for (int i = 0; i < n && k < 6; ) {
        while (i < n && (data[i] < '0' || data[i] > '9')) i++;
        if (i >= n) break;
        int x = 0;
        while (i < n && data[i] >= '0' && data[i] <= '9') x = x * 10 + data[i++] - '0';
        v[k++] = x;
    }
    cfg = (Settings){clampi(v[0], 1, 10), clampi(v[1], 60, 100), clampi(v[2], 0, 2), v[3] != 0, clampi(v[4], 0, 10), v[5] != 0};
#endif
}
static void cfg_save(void)
{
#ifndef BREACH_HOST
    char text[64];
    msg(text, sizeof(text), "%d %d %d %d %d %d\n", cfg.sens, cfg.fov, cfg.dist, cfg.textures, cfg.volume, cfg.fps);
    barnix->write(cfg_path, text, (unsigned int)strlen(text));
#endif
}

/* ------------------------------------------------------------ textures */
static GLuint tex_id[TX_COUNT];
static void textures_init(void)
{
    glGenTextures(TX_COUNT, tex_id);
    for (int i = 0; i < TX_COUNT; i++) {
        glBindTexture(GL_TEXTURE_2D, tex_id[i]);
        gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGB, bl_textures[i].size, bl_textures[i].size, GL_RGB, GL_UNSIGNED_BYTE, bl_textures[i].rgb);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

/* ------------------------------------------------------------------ boxes */
static const float cube_v[6][4][3] = {
    {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}, {{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}},
    {{1, -1, 1}, {1, -1, -1}, {1, 1, -1}, {1, 1, 1}}, {{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}},
    {{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}}, {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}};
static const float face_shade[6] = {0.74f, 0.74f, 0.86f, 0.62f, 1.0f, 0.5f};
/* Vertices of face f of a box. uv: 0 none, 1 once over the face, 2 world scale (a tile every 4 m). */
static void face_vertices(int f, float x0, float y0, float z0, float x1, float y1, float z1, int uv)
{
    for (int k = 0; k < 4; k++) {
        const float *v = cube_v[f][k];
        float x = v[0] > 0 ? x1 : x0, y = v[1] > 0 ? y1 : y0, z = v[2] > 0 ? z1 : z0;
        if (uv == 1) {
            float a = f < 2 ? v[0] : f < 4 ? v[2] : v[0], b = f < 4 ? v[1] : v[2];
            glTexCoord2f(a > 0 ? 1.0f : 0.0f, b > 0 ? 1.0f : 0.0f);
        } else if (uv == 2) {
            float a = f < 2 ? x : f < 4 ? z : x, b = f < 4 ? y : z;
            glTexCoord2f(a * 0.25f, b * 0.25f);
        }
        glVertex3f(x, y, z);
    }
}
static int textures_on = 1;
/* A box, flat colored (tx < 0) or textured and tinted by color. */
static void boxt(float x0, float y0, float z0, float x1, float y1, float z1, unsigned int color, int tx)
{
    int use = tx >= 0 && textures_on;
    if (use) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tex_id[tx]); } else glDisable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    for (int f = 0; f < 6; f++) { color_shade(color, face_shade[f]); face_vertices(f, x0, y0, z0, x1, y1, z1, use); }
    glEnd();
}
static void box(float x0, float y0, float z0, float x1, float y1, float z1, unsigned int color) { boxt(x0, y0, z0, x1, y1, z1, color, -1); }

/* ------------------------------------------------------------ map geometry */
#define CHUNK 8
#define MAXCX ((MAXW + CHUNK - 1) / CHUNK)
#define MAXCZ ((MAXH + CHUNK - 1) / CHUNK)
static GLuint chunk_list[MAXCZ][MAXCX];
static int chunks_x, chunks_z, lists_built;
#define MAP_TEXTURES 18

#include "breachline_world.inc"

/* ------------------------------------------------------------ gun models */
#define STEEL 0xc8ccd4
static unsigned int bright(unsigned int c)
{
    unsigned int r = (c >> 16 & 255) * 3 / 2 + 50, g = (c >> 8 & 255) * 3 / 2 + 50, b = (c & 255) * 3 / 2 + 50;
    return (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}__attribute__((unused)) static void gun_model(const Weapon *w, int flash)
{
    float bl = w->body, hl = bl * 0.5f, t = w->tall;
    unsigned int c = bright(w->color), a = bright(w->accent);
    switch (w->kind) {
    case GUN_KNIFE:
        boxt(-0.005f, -0.012f, -0.27f, 0.005f, 0.03f, -0.05f, 0xe0e4ea, TX_STEEL);       /* blade */
        boxt(-0.003f, 0.02f, -0.27f, 0.003f, 0.032f, -0.1f, 0xffffff, TX_STEEL);          /* edge */
        box(-0.02f, -0.025f, -0.06f, 0.02f, 0.015f, -0.04f, 0x30302c);                   /* guard */
        boxt(-0.013f, -0.05f, -0.04f, 0.013f, 0.012f, 0.08f, 0x806040, TX_WOOD);         /* handle */
        box(-0.014f, -0.052f, 0.075f, 0.014f, 0.014f, 0.09f, 0x30302c);
        return;
    case GUN_NADE:
        boxt(-0.032f, -0.05f, -0.032f, 0.032f, 0.06f, 0.032f, c, TX_STEEL);
        box(-0.034f, -0.02f, -0.034f, 0.034f, -0.005f, 0.034f, a);
        box(-0.014f, 0.06f, -0.014f, 0.014f, 0.08f, 0.014f, 0x909090);
        box(0.014f, 0.062f, -0.004f, 0.045f, 0.072f, 0.004f, 0xc0c0c0);                  /* lever */
        return;
    case GUN_PISTOL:
        boxt(-0.015f, 0.0f, -bl * 0.55f, 0.015f, 0.036f, 0.02f, c, TX_STEEL);            /* slide */
        box(-0.011f, 0.036f, -bl * 0.55f, 0.011f, 0.044f, -bl * 0.5f, a);                /* front sight */
        box(-0.011f, 0.036f, 0.0f, 0.011f, 0.044f, 0.018f, a);                           /* rear sight */
        box(-0.013f, -0.012f, -bl * 0.45f, 0.013f, 0.0f, 0.02f, a);                      /* frame */
        boxt(-0.014f, -t * 0.95f, 0.0f, 0.014f, -0.005f, 0.045f, a, TX_BAKELITE);       /* grip */
        box(-0.006f, -0.03f, -0.02f, 0.006f, -0.012f, -0.012f, 0x202020);               /* trigger guard */
        if (flash) box(-0.02f, 0.004f, -bl * 0.55f - 0.1f, 0.02f, 0.03f, -bl * 0.55f, 0xffd060);
        return;
    case GUN_ROCKET:
        boxt(-0.045f, -0.045f, -bl * 0.6f, 0.045f, 0.045f, bl * 0.4f, c, TX_STEEL);
        boxt(-0.058f, -0.058f, -bl * 0.64f, 0.058f, 0.058f, -bl * 0.5f, a, TX_STEEL);    /* warhead cone base */
        box(-0.035f, -0.035f, -bl * 0.7f, 0.035f, 0.035f, -bl * 0.64f, 0x808080);
        box(-0.05f, -0.05f, bl * 0.4f, 0.05f, 0.05f, bl * 0.46f, 0x202020);              /* rear flare */
        box(-0.012f, -0.16f, -0.05f, 0.012f, -0.045f, 0.03f, a);                         /* grip */
        box(-0.01f, 0.045f, -bl * 0.3f, 0.01f, 0.08f, -bl * 0.25f, a);                   /* sight */
        if (flash) box(-0.06f, -0.06f, bl * 0.46f, 0.06f, 0.06f, bl * 0.46f + 0.2f, 0xff9030);
        return;
    default: break;
    }
    int wooden = w->kind == GUN_RIFLE && w->color == 0x4a3a26;   /* KR-47 */
    int sniper = w->kind == GUN_SNIPER, shot = w->kind == GUN_SHOTGUN;
    float muzzle = -hl - w->barrel;
    boxt(-0.022f, -0.03f, -hl * 0.7f, 0.022f, 0.036f, hl * 0.8f, wooden ? STEEL : c, TX_STEEL);   /* receiver */
    boxt(-0.026f, -0.026f, muzzle * 0.55f - hl * 0.1f, 0.026f, 0.026f, -hl * 0.7f, wooden ? 0xffffff : c, wooden ? TX_WOOD : TX_STEEL);   /* handguard */
    boxt(-0.01f, 0.0f, muzzle, 0.01f, 0.022f, muzzle * 0.55f - hl * 0.1f, 0x707078, TX_STEEL);    /* barrel */
    box(-0.016f, -0.004f, muzzle - 0.04f, 0.016f, 0.026f, muzzle, 0x202024);                       /* muzzle brake */
    box(-0.004f, 0.022f, muzzle + 0.03f, 0.004f, 0.05f, muzzle + 0.045f, 0x202020);                /* front sight */
    boxt(-0.017f, -0.034f, hl * 0.8f, 0.017f, 0.032f, hl + w->stock, wooden ? 0xffffff : c, wooden ? TX_WOOD : TX_STEEL);   /* stock */
    box(-0.018f, -0.034f, hl + w->stock - 0.012f, 0.018f, 0.032f, hl + w->stock, 0x202020);       /* butt pad */
    boxt(-0.014f, -0.035f - t * 0.65f, hl * 0.35f, 0.014f, -0.03f, hl * 0.35f + 0.05f, a, TX_BAKELITE);   /* grip */
    if (!shot) {
        float mag = w->kind == GUN_LMG ? 0.075f : t;
        boxt(-0.015f, -0.034f - mag, -0.05f, 0.015f, -0.03f, -0.0f, a, TX_BAKELITE);                 /* magazine */
        if (w->kind == GUN_RIFLE) boxt(-0.015f, -0.034f - mag - 0.02f, -0.075f, 0.015f, -0.034f - mag, -0.04f, a, TX_BAKELITE);   /* curve */
    } else boxt(-0.014f, -0.04f, muzzle * 0.7f, 0.014f, -0.014f, -hl * 0.3f, a, TX_STEEL);          /* magazine tube */
    if (w->kind == GUN_LMG) {
        box(-0.04f, -0.12f, -0.08f, 0.04f, -0.032f, 0.0f, a);                                        /* ammo box */
        box(-0.008f, -0.07f, muzzle * 0.6f, 0.008f, -0.03f, muzzle * 0.6f + 0.02f, 0x303030);       /* bipod */
    }
    if (sniper) {
        box(-0.016f, 0.036f, -hl * 0.4f, 0.016f, 0.07f, hl * 0.6f, 0x151518);                        /* scope tube */
        box(-0.022f, 0.04f, -hl * 0.4f - 0.03f, 0.022f, 0.084f, -hl * 0.4f, 0x101014);               /* objective */
        box(-0.02f, 0.04f, hl * 0.6f, 0.02f, 0.078f, hl * 0.6f + 0.025f, 0x101014);                 /* eyepiece */
        box(-0.004f, 0.03f, -hl * 0.2f, 0.004f, 0.04f, hl * 0.4f, 0x303030);                         /* mount */
    } else if (w->kind != GUN_RIFLE || !wooden) {
        box(-0.012f, 0.036f, -hl * 0.3f, 0.012f, 0.05f, hl * 0.5f, 0x2a2a2e);                        /* rail */
        box(-0.012f, 0.05f, -hl * 0.1f, 0.012f, 0.085f, hl * 0.1f, 0x181818);                        /* optic */
        box(-0.006f, 0.058f, -hl * 0.1f - 0.003f, 0.006f, 0.076f, -hl * 0.1f, 0xff2020);             /* red dot */
    } else box(-0.005f, 0.036f, -hl * 0.3f, 0.005f, 0.056f, -hl * 0.3f + 0.02f, 0x202020);           /* iron sight */
    if (flash) box(-0.03f, -0.012f, muzzle - 0.15f, 0.03f, 0.04f, muzzle, 0xffd060);
}

/* ---------------------------------------------------------- soldiers */
static float cam_world_x, cam_world_z;
static void draw_soldier(const Actor *a, int self_view)
{
    if (self_view) return;
    double dx = a->x - cam_world_x, dz = a->z - cam_world_z, d2 = dx * dx + dz * dz;
    int lod = d2 < 14 * 14 ? 0 : d2 < 38 * 38 ? 1 : 2;
    int speed_on = a->vx * a->vx + a->vz * a->vz > 0.5f;
    int frame = a->crouch ? 10 : a->fire_anim > 0.5f ? 9 : speed_on ? 1 + ((int)(a->walk * 1.2732f) & 7) : 0;
    Model *md = &models[(a->team == TEAM_T ? MODEL_SOLDIER_T : MODEL_SOLDIER_CT) + lod];
    glDisable(GL_TEXTURE_2D);
    /* a soft blob shadow on the ground */
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glBegin(GL_TRIANGLE_FAN);
    glColor4f(0, 0, 0, 0.45f); glVertex3f(a->x, height_at(a->x, a->z) + 0.04f, a->z);
    glColor4f(0, 0, 0, 0.0f);
    for (int k = 0; k <= 10; k++) glVertex3f(a->x + cosf(k * 0.628f) * 0.8f, height_at(a->x, a->z) + 0.04f, a->z + sinf(k * 0.628f) * 0.8f);
    glEnd();
    glEnable(GL_CULL_FACE); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glPushMatrix();
    glTranslatef(a->x, a->y, a->z);
    glRotatef(a->yaw * 57.2958f, 0, 1, 0);
    glCallList(model_list(md, frame));
    glPopMatrix();
}

/* ------------------------------------------------------------ the frame */
static int view_w, view_h, show_fps, paused, buying, show_scores, buy_group;
static float bob_t, anim_time;
static int cam_actor;

static void set_camera(float x, float eye, float z, float yaw, float pitch, float fov)
{
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(fov, (double)view_w / view_h, 0.12, 175);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glRotatef(-pitch * 57.2958f, 1, 0, 0);
    glRotatef(-yaw * 57.2958f, 0, 1, 0);
    glTranslatef(-x, -eye, -z);
}
static void draw_world(float cx, float cz, float yaw)
{
    float fx = -sinf(yaw), fz = -cosf(yaw), reach = 105.0f * dist_scale[cfg.dist];
    if (textures_on) glEnable(GL_TEXTURE_2D); else glDisable(GL_TEXTURE_2D);
    for (int z = 0; z < chunks_z; z++) for (int x = 0; x < chunks_x; x++) {
        float mx = (x + 0.5f) * CHUNK * CELL - cx, mz = (z + 0.5f) * CHUNK * CELL - cz, d = sqrtf(mx * mx + mz * mz);
        if (d > reach) continue;
        if (d > 18 && (mx * fx + mz * fz) / d < 0.2f) continue;
        glCallList(chunk_list[z][x]);
    }
}
static void draw_effects(void)
{
    glDisable(GL_TEXTURE_2D);
    /* grenades and rockets */
    for (int i = 0; i < MAXPROJ; i++) {
        const Proj *p = &projs[i];
        if (!p->active) continue;
        if (p->type == W_ROCKET) box(p->x - 0.07f, p->y - 0.07f, p->z - 0.07f, p->x + 0.07f, p->y + 0.07f, p->z + 0.07f, 0xff9030);
        else box(p->x - 0.07f, p->y - 0.07f, p->z - 0.07f, p->x + 0.07f, p->y + 0.1f, p->z + 0.07f, weapons[p->type].color);
    }
    for (int i = 0; i < MAXPART; i++) {
        const Particle *p = &parts[i];
        if (p->life <= 0) continue;
        float s = p->size;
        if (p->kind == 1) { float k = p->life / 0.7f; unsigned int c = p->color; box(p->x - s, p->y - s, p->z - s, p->x + s, p->y + s, p->z + s, (unsigned int)((c >> 16 & 255) * k) << 16 | (unsigned int)((c >> 8 & 255) * k) << 8 | (unsigned int)((c & 255) * k)); }
        else box(p->x - s, p->y - s, p->z - s, p->x + s, p->y + s, p->z + s, p->color);
    }
    /* bomb */
    if (bomb_planted || bomb_dropped) {
        int blink = bomb_planted && ((int)(bomb_t * (bomb_t < 10 ? 4.0f : 1.5f)) & 1);
        box(bomb_x - 0.2f, 0, bomb_z - 0.15f, bomb_x + 0.2f, 0.12f, bomb_z + 0.15f, 0x3a3a34);
        box(bomb_x - 0.05f, 0.12f, bomb_z - 0.05f, bomb_x + 0.05f, 0.17f, bomb_z + 0.05f, blink ? 0xff2020 : 0x601010);
    }
    /* tracers */
    glDisable(GL_CULL_FACE);
    for (int i = 0; i < 32; i++) {
        const Tracer *t = &tracers[i];
        if (t->life <= 0) continue;
        glBegin(GL_LINES);
        glColor3f(1.0f, 0.9f, 0.5f);
        glVertex3f(t->x0, t->y0, t->z0); glVertex3f(t->x1, t->y1, t->z1);
        glEnd();
        box(t->x1 - 0.05f, t->y1 - 0.05f, t->z1 - 0.05f, t->x1 + 0.05f, t->y1 + 0.05f, t->z1 + 0.05f, 0xffe090);
    }
    glEnable(GL_CULL_FACE);
    /* smoke and fire */
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    for (int i = 0; i < MAXZONE; i++) {
        const Zone *z = &zones[i];
        if (!z->active) continue;
        glDisable(GL_CULL_FACE);
        glBegin(GL_QUADS);
        for (int n = 0; n < 6; n++) {
            float ang = n * 1.047f + anim_time * (z->type ? 2.0f : 0.15f), rr = z->r * 0.55f;
            float px = z->x + cosf(ang) * rr * (n & 1 ? 0.5f : 1), pz = z->z + sinf(ang) * rr * (n & 1 ? 0.5f : 1);
            float s = z->r * 0.7f, top = z->type ? 1.4f + (n & 1) * 0.5f : 3.4f;
            if (z->type) glColor4f(1.0f, 0.4f + 0.2f * sinf(anim_time * 9 + n), 0.1f, 0.55f);
            else glColor4f(0.72f, 0.74f, 0.78f, z->life < 2 ? z->life * 0.45f : 0.9f);
            for (int f = 0; f < 6; f += 2) face_vertices(f, px - s, 0, pz - s, px + s, top, pz + s, 0);
        }
        glEnd();
        glEnable(GL_CULL_FACE);
    }
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}
/* Where the Godot port shifts the gun (and so its hands) against the body: aim_modifier.gd gun_offset, in the weapon's
 * own frame (x right, y muzzle, z up). Long guns hold {0, 0, 0}. */
static int id_is(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void viewmodel_hold(const Weapon *w, float h[3])
{
    static const struct { const char *id; float v[3]; } table[] = {
        {"m5", {0, -0.01f, 0}}, {"mpx", {0, 0.03f, 0}}, {"wasp", {0, 0.03f, 0}}, {"lb338", {0, -0.02f, -0.01f}},
        {"dmr", {0, -0.01f, 0}}, {"sg12", {0, -0.02f, 0}}, {"hmg", {0, -0.04f, -0.01f}}, {"rocket", {0.02f, -0.05f, 0}},
        {"p9", {-0.03f, 0.2f, 0.035f}}, {"viper", {-0.03f, 0.2f, 0.035f}}, {"hc50", {-0.03f, 0.18f, 0.03f}},
        {"knife", {-0.07f, 0.16f, 0.05f}}, {"he", {-0.06f, 0.14f, 0.06f}}, {"smoke", {-0.06f, 0.14f, 0.06f}},
        {"flash", {-0.06f, 0.14f, 0.06f}}, {"molly", {-0.06f, 0.14f, 0.06f}},
    };
    h[0] = h[1] = h[2] = 0;
    for (unsigned i = 0; i < sizeof(table) / sizeof(table[0]); i++)
        if (id_is(w->id, table[i].id)) { h[0] = table[i].v[0]; h[1] = table[i].v[1]; h[2] = table[i].v[2]; }
}
static void draw_viewmodel(const Actor *a, float aim)
{
    const Weapon *w = &weapons[a->cur];
    glClear(GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(68, (double)view_w / view_h, 0.02, 5);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_FOG);
    float bob = sinf(bob_t * 2) * 0.006f * (1 - aim), sway = cosf(bob_t) * 0.005f * (1 - aim);
    float kick = a->fire_anim > 0 ? a->fire_anim * (w->slot == SLOT_MELEE ? 0.0f : 0.035f) : 0;
    float dip = a->reload_t > 0 ? sinf(clampf((1 - a->reload_t / (w->reload + 0.01f)) * 3.1416f, 0, 3.1416f)) * 0.18f : 0;
    float sw = a->switch_t > 0 ? a->switch_t * 0.4f : 0;
    /* the camera sits where the Godot port's eye is against the gun bone (Aim pose, gun pitched 8 degrees below the view) */
    float hold[3];
    viewmodel_hold(w, hold);
    glTranslatef(sway, 0.11f - dip - sw + bob, kick);   /* 0.11: raises the gun into the lower frame like the Godot view */
    if (a->reload_t > 0) glRotatef(dip * 100, 1, 0, 0);
    if (w->slot == SLOT_MELEE) glRotatef(a->fire_anim * -50, 1, 0, 0);
    glRotatef(-8, 1, 0, 0);
    glTranslatef(0.193f + hold[0], -(0.24f - hold[2]), -(0.249f + hold[1]));
    {
        Model *md = &models[MODEL_WEAPON + (int)(w - weapons)];
        glDisable(GL_TEXTURE_2D);
        glCallList(model_list(md, 0));
        /* the hands of the Godot port: baked in the weapon's own frame, so they ride with the gun */
        Model *arms = &models[MODEL_ARMS + a->team * 3 + (w->kind == GUN_PISTOL ? 1 : (w->slot == SLOT_MELEE || w->slot == SLOT_GRENADE) ? 2 : 0)];
        if (arms->nv) glCallList(model_list(arms, 0));
        if (a->fire_anim > 0.7f && w->slot != SLOT_MELEE && w->slot != SLOT_GRENADE) {
            float top = md->bmin[1] + md->bsize[1], mz = md->bmin[2];
            box(-0.03f, top - 0.04f, mz - 0.18f, 0.03f, top + 0.03f, mz, 0xffd060);
        }
    }
    glEnable(GL_FOG);
}

/* ------------------------------------------------------------ 2D drawing */
static void text(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { bgx_text_shadow(c, x, y, s, color, scale); }
static void text_center(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { text(c, x - bgx_text_width(s, scale) / 2, y, s, color, scale); }
static void text_right(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { text(c, x - bgx_text_width(s, scale), y, s, color, scale); }
/* Word-wrapped text; returns the y below the last line. */
static int text_wrap(BgxCanvas *c, int x, int y, int max_w, const char *s, unsigned int color, int scale)
{
    char line[96];
    int n = 0;
    while (*s) {
        int e = 0;
        while (s[e] && s[e] != ' ') e++;
        if (n && bgx_text_width(line, scale) + (e + 1) * 8 * scale > max_w) { line[n] = 0; text(c, x, y, line, color, scale); y += 18 * scale; n = 0; }
        if (n) line[n++] = ' ';
        for (int i = 0; i < e && n < 94; i++) line[n++] = s[i];
        s += e;
        while (*s == ' ') s++;
    }
    if (n) { line[n] = 0; text(c, x, y, line, color, scale); y += 18 * scale; }
    return y;
}
static unsigned int team_color(int team) { return team == TEAM_T ? 0xe8a050 : 0x60a0f0; }
static int ui;   /* pixel scale of the interface */

static unsigned int (*radar)[MAXW * 3];
static void build_radar(void)
{
    for (int z = 0; z < map_h; z++) for (int x = 0; x < map_w; x++) {
        float h = hmap[z][x];
        unsigned int c = h < 0.05f ? 0x30404a : h < 1.3f ? 0x607080 : 0xa0b0c0;
        for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) radar[z * 3 + j][x * 3 + i] = c;
    }
}
static void draw_radar(BgxCanvas *c, const Actor *me, int x0, int y0, int size)
{
    int half = size / 2, cx = (int)(me->x / CELL * 3), cz = (int)(me->z / CELL * 3);
    for (int j = 0; j < size; j++) for (int i = 0; i < size; i++) {
        int mx = cx - half + i, mz = cz - half + j;
        unsigned int col = 0x101820;
        if (mx >= 0 && mz >= 0 && mx < map_w * 3 && mz < map_h * 3) col = radar[mz][mx];
        int px = x0 + i, py = y0 + j;
        if (px >= 0 && py >= 0 && px < c->width && py < c->height) {
            unsigned int old = c->pixels[py * c->width + px];
            c->pixels[py * c->width + px] = (((col & 0xfefefe) >> 1) + ((old & 0xfefefe) >> 1)) | 0;
        }
    }
    for (int i = 0; i < actor_count; i++) {
        const Actor *a = &actors[i];
        if (!a->alive) continue;
        if (a->team != me->team && !line_of_sight(me, a)) continue;
        int px = x0 + half + (int)((a->x - me->x) / CELL * 3), py = y0 + half + (int)((a->z - me->z) / CELL * 3);
        if (px < x0 + 1 || py < y0 + 1 || px >= x0 + size - 2 || py >= y0 + size - 2) continue;
        bgx_fill(c, px - 1, py - 1, a == me ? 4 : 3, a == me ? 4 : 3, a == me ? 0xffffff : team_color(a->team));
    }
    if (mode == MODE_BOMB && (bomb_planted || bomb_dropped)) {
        int px = x0 + half + (int)((bomb_x - me->x) / CELL * 3), py = y0 + half + (int)((bomb_z - me->z) / CELL * 3);
        if (px > x0 + 2 && py > y0 + 2 && px < x0 + size - 4 && py < y0 + size - 4) bgx_fill(c, px - 2, py - 2, 5, 5, bomb_planted ? 0xff3030 : 0xffd040);
    }
    bgx_frame(c, x0, y0, size, size, 1, 0x8090a0);
}

static void draw_bar(BgxCanvas *c, int x, int y, int w, int h, float frac, unsigned int color)
{
    bgx_fill(c, x, y, w, h, 0x101418);
    bgx_fill(c, x + 1, y + 1, (int)((w - 2) * clampf(frac, 0, 1)), h - 2, color);
}

static void draw_hud(BgxCanvas *c, const Actor *me)
{
    int W = c->width, H = c->height;
    char s[96];
    const Weapon *w = &weapons[me->cur];
    /* damage and flash */
    if (damage_flash > 0) bgx_blend(c, 0, 0, W, H, 0xc00000, (int)(damage_flash * 150));
    if (flash_screen > 0) bgx_blend(c, 0, 0, W, H, 0xffffff, (int)clampf(flash_screen * 120, 0, 250));
    if (me->alive) {
        /* crosshair */
        int cx = W / 2, cy = H / 2;
        float speed = sqrtf(me->vx * me->vx + me->vz * me->vz);
        int gap = 3 + (int)((w->spread + (speed > 0.5f ? w->move_spread : 0)) * 220) + (me->grounded ? 0 : 6);
        int scoped = w->scope && P->alive && (bgx_key_held(0) , 0);
        (void)scoped;
        if (w->slot != SLOT_MELEE) {
            bgx_fill(c, cx - gap - 6, cy - 1, 6, 2, 0x40ff80); bgx_fill(c, cx + gap, cy - 1, 6, 2, 0x40ff80);
            bgx_fill(c, cx - 1, cy - gap - 6, 2, 6, 0x40ff80); bgx_fill(c, cx - 1, cy + gap, 2, 6, 0x40ff80);
        } else bgx_fill(c, cx - 1, cy - 1, 3, 3, 0x40ff80);
        if (hit_marker > 0) {
            unsigned int hc = hit_marker > 0.25f ? 0xff4040 : 0xffffff;
            for (int i = 4; i < 11; i += 2) { bgx_fill(c, cx - i, cy - i, 2, 2, hc); bgx_fill(c, cx + i, cy - i, 2, 2, hc); bgx_fill(c, cx - i, cy + i, 2, 2, hc); bgx_fill(c, cx + i, cy + i, 2, 2, hc); }
        }
    }
    /* health, armor */
    int bx = 16 * ui, by = H - 58 * ui;
    bgx_blend(c, bx - 8, by - 8, 230 * ui, 60 * ui, 0x000000, 120);
    msg(s, sizeof(s), "%d", me->hp);
    text(c, bx, by, s, me->hp > 30 ? 0xffffff : 0xff5050, 2 * ui);
    draw_bar(c, bx + 70 * ui, by + 2, 110 * ui, 8 * ui, me->hp / 100.0f, me->hp > 30 ? 0x40d060 : 0xe04040);
    msg(s, sizeof(s), me->helmet ? "%d + helmet" : "%d armor", me->armor);
    text(c, bx + 70 * ui, by + 14 * ui, s, 0xa0c0ff, ui);
    if (me->kit) text(c, bx, by + 32 * ui, "defuse kit", 0x80e0ff, ui);
    if (me->has_bomb) text(c, bx + 70 * ui, by + 32 * ui, "BOMB: hold E in a site", 0xffd040, ui);
    /* ammo */
    if (w->mag > 0) msg(s, sizeof(s), "%d / %d", me->mag[me->cur], me->res[me->cur]);
    else if (w->slot == SLOT_GRENADE) msg(s, sizeof(s), "x%d", me->nades[me->cur]);
    else s[0] = 0;
    bgx_blend(c, W - 220 * ui, H - 62 * ui, 208 * ui, 52 * ui, 0x000000, 120);
    text_right(c, W - 20 * ui, H - 58 * ui, s, me->mag[me->cur] > 0 || w->mag == 0 ? 0xffffff : 0xff5050, 2 * ui);
    text_right(c, W - 20 * ui, H - 24 * ui, w->name, 0xc0c8d0, ui);
    if (me->reload_t > 0) text_center(c, W / 2, H / 2 + 40 * ui, "reloading...", 0xffd040, ui);
    /* money */
    msg(s, sizeof(s), "$%d", me->money);
    text(c, 16 * ui, 150 * ui + 12, s, 0x80ff80, 2 * ui);
    /* round info */
    int cxm = W / 2;
    msg(s, sizeof(s), "%d", score[TEAM_CT]);
    text_right(c, cxm - 56 * ui, 8, s, team_color(TEAM_CT), 2 * ui);
    msg(s, sizeof(s), "%d", score[TEAM_T]);
    text(c, cxm + 56 * ui, 8, s, team_color(TEAM_T), 2 * ui);
    if (mode == MODE_BOMB || mode == MODE_ELIM) {
        float t = phase == PH_BUY ? phase_t : round_t;
        if (bomb_planted) t = bomb_t;
        int sec = (int)(t < 0 ? 0 : t);
        char tm[16];
        msg(tm, sizeof(tm), "%d:%d%d", sec / 60, sec % 60 / 10, sec % 10);
        text_center(c, cxm, 8, tm, bomb_planted ? 0xff4040 : phase == PH_BUY ? 0xffd040 : 0xffffff, 2 * ui);
        msg(s, sizeof(s), "%s  round %d  (first to %d)", phase == PH_BUY ? "BUY TIME" : bomb_planted ? "BOMB PLANTED" : "", round_no, win_score);
        text_center(c, cxm, 8 + 36 * ui, s, 0xc0c8d0, ui);
    } else {
        msg(s, sizeof(s), mode == MODE_TDM ? "first to %d kills" : "ladder %d / %d", mode == MODE_TDM ? kill_limit : P->ladder + 1, LADDER_STEPS);
        text_center(c, cxm, 8 + 36 * ui, s, 0xc0c8d0, ui);
    }
    int alive_ct = team_alive(TEAM_CT), alive_t = team_alive(TEAM_T);
    msg(s, sizeof(s), "%d alive", alive_ct); text_right(c, cxm - 100 * ui, 8 + 8 * ui, s, team_color(TEAM_CT), ui);
    msg(s, sizeof(s), "%d alive", alive_t); text(c, cxm + 100 * ui, 8 + 8 * ui, s, team_color(TEAM_T), ui);
    /* kill feed */
    for (int i = 0; i < 5; i++) {
        if (feed[i].life <= 0) continue;
        int tw = bgx_text_width(feed[i].text, ui);
        bgx_blend(c, W - tw - 22 * ui, 8 + i * 18 * ui, tw + 12 * ui, 16 * ui, 0x000000, 140);
        text(c, W - tw - 16 * ui, 10 + i * 18 * ui, feed[i].text, team_color(feed[i].team_a), ui);
    }
    if (banner_t > 0) text_center(c, W / 2, H / 3, banner, 0xffffff, 2 * ui);
    draw_radar(c, me, 12 * ui, 12 * ui, 62 * ui + 20);
    if (!P->alive && phase != PH_OVER) {
        if (mode == MODE_TDM || mode == MODE_ARMS) { msg(s, sizeof(s), "You died - respawn in %d", (int)P->respawn_t + 1); text_center(c, W / 2, H - 100 * ui, s, 0xff6060, 2 * ui); }
        else text_center(c, W / 2, H - 100 * ui, "You are dead - spectating", 0xff6060, 2 * ui);
    }
    if (show_fps) {
        msg(s, sizeof(s), "fps %d  %dx%d", bxgl_fps(), view_w, view_h);
        text(c, W - 150 * ui, H - 80 * ui, s, 0xffff80, ui);
    }
}

static void draw_scores(BgxCanvas *c)
{
    int W = c->width, H = c->height, pw = 420 * ui, ph = 200 * ui, x0 = (W - pw) / 2, y0 = (H - ph) / 2 - 20 * ui;
    bgx_blend(c, x0, y0, pw, ph, 0x000000, 190);
    bgx_frame(c, x0, y0, pw, ph, 1, 0x607080);
    char s[96];
    for (int team = 0; team < 2; team++) {
        int y = y0 + 8 * ui + team * 90 * ui;
        msg(s, sizeof(s), "%s  %d", team == TEAM_CT ? "DEFENDERS (CT)" : "ATTACKERS (T)", score[team]);
        text(c, x0 + 12 * ui, y, s, team_color(team), ui);
        text_right(c, x0 + pw - 140 * ui, y, "K", 0x909aa4, ui); text_right(c, x0 + pw - 90 * ui, y, "D", 0x909aa4, ui); text_right(c, x0 + pw - 12 * ui, y, "$", 0x909aa4, ui);
        int row = 0;
        for (int i = 0; i < actor_count; i++) {
            const Actor *a = &actors[i];
            if (a->team != team) continue;
            int ry = y + 18 * ui + row++ * 14 * ui;
            unsigned int col = a->alive ? (a == P ? 0xffffff : 0xc8d0d8) : 0x707880;
            text(c, x0 + 12 * ui, ry, actor_name(a), col, ui);
            msg(s, sizeof(s), "%d", a->kills); text_right(c, x0 + pw - 140 * ui, ry, s, col, ui);
            msg(s, sizeof(s), "%d", a->deaths); text_right(c, x0 + pw - 90 * ui, ry, s, col, ui);
            msg(s, sizeof(s), "%d", a->money); text_right(c, x0 + pw - 12 * ui, ry, s, col, ui);
        }
    }
}

/* ----------------------------------------------------------- buy menu */
static int buy_message_item = -100, buy_result;
static float buy_message_t;
static int hit_box(int mx, int my, int x, int y, int w, int h) { return mx >= x && my >= y && mx < x + w && my < y + h; }
static void draw_buy(BgxCanvas *c, int mx, int my, int clicked)
{
    int W = c->width, H = c->height, colw = 128 * ui, rowh = 38 * ui, pw = colw * BUY_GROUPS + 12 * ui, ph = rowh * 5 + 86 * ui;
    int x0 = (W - pw) / 2, y0 = (H - ph) / 2;
    bgx_blend(c, x0, y0, pw, ph, 0x0a1018, 215);
    bgx_frame(c, x0, y0, pw, ph, 1, 0x607080);
    char s[96];
    msg(s, sizeof(s), "BUY MENU     $%d", P->money);
    text(c, x0 + 10 * ui, y0 + 8 * ui, s, 0x80ff80, 2 * ui);
    text_right(c, x0 + pw - 10 * ui, y0 + 12 * ui, mode == MODE_ARMS ? "no buying in Arms Race" : (mode == MODE_BOMB || mode == MODE_ELIM) && phase != PH_BUY ? "buy time is over" : "click or press group digit, then item digit", 0xa0a8b0, ui);
    for (int g = 0; g < BUY_GROUPS; g++) {
        int gx = x0 + 6 * ui + g * colw;
        msg(s, sizeof(s), "%d  %s", g + 1, buy_groups[g].title);
        text(c, gx + 4 * ui, y0 + 40 * ui, s, buy_group == g ? 0xffe080 : 0xc0c8d0, ui);
        for (int k = 0; k < 5; k++) {
            int item = buy_groups[g].items[k];
            if (item == -100) break;
            int ry = y0 + 62 * ui + k * rowh;
            const char *name; int price, team = -1;
            if (item >= 0) { name = weapons[item].name; price = weapons[item].price; team = weapons[item].team; }
            else { name = item == -1 ? "Kevlar Vest" : item == -2 ? "Kevlar + Helmet" : "Defuse Kit"; price = item == -1 ? 650 : item == -2 ? 1000 : 400; if (item == -3) team = TEAM_CT; }
            int allowed = team < 0 || team == P->team;
            int afford = P->money >= price;
            int own = item >= 0 ? owned(P, item) && weapons[item].slot != SLOT_GRENADE : (item == -1 ? P->armor >= 100 : item == -2 ? P->armor >= 100 && P->helmet : P->kit);
            int hover = hit_box(mx, my, gx, ry, colw - 6 * ui, rowh - 4 * ui);
            unsigned int bg = hover ? 0x304050 : 0x182028;
            bgx_fill(c, gx, ry, colw - 6 * ui, rowh - 4 * ui, bg);
            unsigned int col = !allowed ? 0x585e66 : own ? 0x60a080 : afford ? 0xffffff : 0xb06060;
            text(c, gx + 4 * ui, ry + 2 * ui, name, col, ui);
            msg(s, sizeof(s), own ? "owned" : "$%d", price);
            text(c, gx + 4 * ui, ry + 17 * ui, s, col, ui);
            if (hover && clicked) { buy_result = buy_item(P, item); buy_message_item = item; buy_message_t = 1.5f; }
        }
    }
    if (buy_message_t > 0) {
        const char *r = buy_result == 0 ? "purchased" : buy_result == 1 ? "not for your team" : buy_result == 2 ? "not enough money" : buy_result == 3 ? "you already have that" : "can't buy now";
        text_center(c, W / 2, y0 + ph - 18 * ui, r, buy_result == 0 ? 0x80ff80 : 0xff8080, ui);
    }
}

/* ---------------------------------------------------------- input state */
typedef struct { float dx, dy; int fire, alt, fire_pressed, wheel; } Pointer;
static unsigned char key_down[256], key_hit[256];
static int mouse_px, mouse_py;

static void player_update(float dt, const Pointer *ptr)
{
    Actor *a = P;
    if (!a->alive) return;
    float sens = 0.0022f * cfg.sens / 5.0f;
    int scoped = weapons[a->cur].scope && ptr->alt;
    float zoom = scoped ? (weapons[a->cur].scope == 2 ? 0.25f : 0.5f) : 1.0f;
    if (!buying && !paused) {
        a->yaw -= ptr->dx * sens * zoom;
        a->pitch = clampf(a->pitch - ptr->dy * sens * zoom, -1.45f, 1.45f);
    }
    int frozen = phase == PH_BUY || phase == PH_END;
    float fwd = (key_down[BGX_KEY_W] ? 1.0f : 0) - (key_down[BGX_KEY_S] ? 1.0f : 0);
    float side = (key_down[BGX_KEY_D] ? 1.0f : 0) - (key_down[BGX_KEY_A] ? 1.0f : 0);
    a->crouch = key_down[BGX_KEY_CTRL] || key_down[BGX_KEY_C];
    float speed = 7.6f * weapons[a->cur].speed * (a->crouch ? 0.45f : key_down[BGX_KEY_SHIFT] ? 0.55f : 1.0f) * (scoped ? 0.6f : 1.0f);
    float l = sqrtf(fwd * fwd + side * side);
    if (l > 1) { fwd /= l; side /= l; }
    float tx = (-sinf(a->yaw) * fwd + cosf(a->yaw) * side) * speed, tz = (-cosf(a->yaw) * fwd - sinf(a->yaw) * side) * speed;
    if (frozen || buying || paused) { tx = tz = 0; }
    float k = clampf(dt * (a->grounded ? 14.0f : 3.0f), 0, 1);
    a->vx += (tx - a->vx) * k; a->vz += (tz - a->vz) * k;
    if (key_down[BGX_KEY_SPACE] && a->grounded && !frozen && !buying && !paused) { a->vy = 8.2f; a->grounded = 0; }
    if (a->grounded && (a->vx * a->vx + a->vz * a->vz) > 1.0f) bob_t += dt * 9; else bob_t += dt * 1.5f;
    /* weapons */
    if (key_hit[BGX_KEY_1] && a->primary >= 0) select_weapon(a, a->primary);
    if (key_hit[BGX_KEY_1 + 1] && a->secondary >= 0) select_weapon(a, a->secondary);
    if (key_hit[BGX_KEY_1 + 2]) select_weapon(a, W_KNIFE);
    if (key_hit[BGX_KEY_1 + 3]) {
        int cur = a->grenade_sel, found = -1;
        for (int n = 1; n <= 4; n++) { int g = W_HE + (cur - W_HE + n) % 4; if (a->nades[g] > 0 && (found < 0)) found = g; }
        if (a->nades[cur] > 0 && a->cur != cur) found = cur;
        if (found >= 0) { a->grenade_sel = found; select_weapon(a, found); }
    }
    if (ptr->wheel) {
        int order[4] = {a->primary, a->secondary, W_KNIFE, -1}, at = 0, n = 0, list[4];
        for (int i = 0; i < 3; i++) if (order[i] >= 0) { if (order[i] == a->cur) at = n; list[n++] = order[i]; }
        if (n) select_weapon(a, list[(at + n + (ptr->wheel > 0 ? -1 : 1)) % n]);
    }
    if (key_hit[BGX_KEY_R]) start_reload(a);
    const Weapon *w = &weapons[a->cur];
    if (a->fire_t <= 0 && a->switch_t <= 0 && !buying && !paused && !frozen && phase != PH_OVER) {
        if (w->slot == SLOT_GRENADE) { if (ptr->fire_pressed && a->nades[a->cur] > 0) throw_grenade(a, a->cur); }
        else if (w->automatic ? ptr->fire : ptr->fire_pressed) { if (a->reload_t <= 0) fire_weapon(a); }
    }
    /* use: plant, defuse, pick up */
    int use = key_down[BGX_KEY_E] && !buying && !paused && phase == PH_LIVE;
    int did = 0;
    if (use && mode == MODE_BOMB) {
        if (a->has_bomb && !bomb_planted) {
            for (int s = 0; s < 2; s++) {
                const int *r = s ? map->b : map->a;
                if (a->x >= r[0] * CELL && a->x <= (r[0] + r[2]) * CELL && a->z >= r[1] * CELL && a->z <= (r[1] + r[3]) * CELL) {
                    did = 1; a->plant_t += dt;
                    if (a->plant_t >= 3.2f) { a->plant_t = 0; a->has_bomb = 0; bomb_planted = 1; bomb_site = s; bomb_x = a->x; bomb_z = a->z; bomb_t = 40; give_money(a, 300); say("Bomb has been planted", 3); sfx(SND_BEEP, a->x, a->z); }
                }
            }
        }
        if (bomb_planted && a->team == TEAM_CT && !did) {
            float dx = bomb_x - a->x, dz = bomb_z - a->z;
            if (dx * dx + dz * dz < 6.0f) {
                did = 2; a->defuse_t += dt;
                if (a->defuse_t >= (a->kit ? 3.0f : 5.0f)) { a->defuse_t = 0; bomb_planted = 0; give_money(a, 300); win_round(TEAM_CT, "Bomb defused"); }
            }
        }
        if (bomb_dropped && a->team == TEAM_T) {
            float dx = bomb_x - a->x, dz = bomb_z - a->z;
            if (dx * dx + dz * dz < 4.0f) { bomb_dropped = 0; a->has_bomb = 1; bomb_carrier = 0; did = 3; }
        }
    }
    if (did != 1) a->plant_t = 0;
    if (did != 2) a->defuse_t = 0;
}

/* ------------------------------------------------------------- the menu */
enum { MS_MENU, MS_PLAY };
static int settings_open, set_row;
static int state = MS_MENU, menu_row, sel_map, sel_mode, sel_team = 1, sel_diff = 1;
static const char *const diff_names[] = {"Easy", "Normal", "Hard"};
static const char *const team_names[] = {"Attackers (T)", "Defenders (CT)"};

static void start_game(void)
{
    new_match(sel_map, sel_mode, sel_team, sel_diff);
    build_map(); build_radar();
    state = MS_PLAY; buying = 0; paused = 0; show_scores = 0;
    if (mode == MODE_BOMB || mode == MODE_ELIM) buying = 1;
    buy_group = 0;
}

static int button(BgxCanvas *c, int x, int y, int w, int h, const char *label, int hover, int selected)
{
    bgx_fill(c, x, y, w, h, selected ? 0x3a5a7a : hover ? 0x2a4058 : 0x18222e);
    bgx_frame(c, x, y, w, h, 1, selected ? 0xe0c060 : 0x506070);
    text_center(c, x + w / 2, y + (h - 16 * (ui > 1 ? 2 : 1)) / 2, label, 0xffffff, ui > 1 ? 2 : 1);
    return hover;
}

/* ------------------------------------------------------------ settings screen */
static void settings_apply(void)
{
    int rebuild = textures_on != cfg.textures;
    textures_on = cfg.textures;
    show_fps = cfg.fps;
    if (snd_ready) bsnd_volume(cfg.volume * 256 / 10);
    if (rebuild) build_map();
}
static void settings_panel(BgxCanvas *c, int clicked, int dir, int updown, int enter, int esc)
{
    int W = c->width, H = c->height, pw = 420 * ui, rowh = 30 * ui, ph = rowh * 7 + 60 * ui, x0 = (W - pw) / 2, y0 = (H - ph) / 2;
    bgx_blend(c, 0, 0, W, H, 0x000000, 120);
    bgx_fill(c, x0, y0, pw, ph, 0x101820);
    bgx_frame(c, x0, y0, pw, ph, 1, 0x607080);
    text_center(c, W / 2, y0 + 10 * ui, "SETTINGS", 0xffe080, 2 * ui);
    static char r[7][64];
    msg(r[0], 64, "Mouse sensitivity: %d / 10", cfg.sens);
    msg(r[1], 64, "Field of view: %d", cfg.fov);
    msg(r[2], 64, "View distance: %s", dist_names[cfg.dist]);
    msg(r[3], 64, "Textures: %s", cfg.textures ? "On" : "Off");
    msg(r[4], 64, "Volume: %d / 10", cfg.volume);
    msg(r[5], 64, "Show FPS: %s", cfg.fps ? "On" : "Off");
    msg(r[6], 64, "Back");
    for (int i = 0; i < 7; i++) {
        int y = y0 + 40 * ui + i * rowh, hover = hit_box(mouse_px, mouse_py, x0 + 10 * ui, y, pw - 20 * ui, rowh - 4 * ui);
        button(c, x0 + 10 * ui, y, pw - 20 * ui, rowh - 4 * ui, r[i], hover, set_row == i);
        if (hover && clicked) { set_row = i; if (i == 6) enter = 1; else dir = mouse_px > x0 + pw / 2 ? 1 : -1; }
    }
    if (updown) set_row = (set_row + 7 + updown) % 7;
    if (dir) {
        switch (set_row) {
        case 0: cfg.sens = clampi(cfg.sens + dir, 1, 10); break;
        case 1: cfg.fov = clampi(cfg.fov + dir * 5, 60, 100); break;
        case 2: cfg.dist = (cfg.dist + 3 + dir) % 3; break;
        case 3: cfg.textures = !cfg.textures; break;
        case 4: cfg.volume = clampi(cfg.volume + dir, 0, 10); sfx(SND_BEEP, listener_x, listener_z); break;
        case 5: cfg.fps = !cfg.fps; break;
        }
        settings_apply();
    }
    if (enter && set_row != 6) { dir = 1; if (set_row == 3 || set_row == 5 || set_row == 2) { if (set_row == 3) cfg.textures = !cfg.textures; else if (set_row == 5) cfg.fps = !cfg.fps; else cfg.dist = (cfg.dist + 1) % 3; settings_apply(); } }
    else if (enter || esc) { settings_open = 0; cfg_save(); }
    text_center(c, W / 2, y0 + ph - 20 * ui, "Up/Down: select   Left/Right: change   Esc: back", 0xa0a8b0, ui);
    bgx_cursor(c, mouse_px, mouse_py);
}

static void menu_frame(BgxCanvas *c, float dt, int clicked, int dir, int enter, int updown)
{
    static float orbit;
    orbit += dt * 0.12f;
    int W = c->width, H = c->height;
    if (!lists_built || sel_map != map_index) { map_load(sel_map); build_map(); build_radar(); }
    glClearColor(theme->sky[0], theme->sky[1], theme->sky[2], 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    GLfloat fc[4] = {theme->sky[0], theme->sky[1], theme->sky[2], 1};
    glFogfv(GL_FOG_COLOR, fc); glFogf(GL_FOG_START, 60); glFogf(GL_FOG_END, 220);
    float mx = map_w * CELL * 0.5f, mz = map_h * CELL * 0.5f, rad = (map_w < map_h ? map_w : map_h) * CELL * 0.42f;
    set_camera(mx + cosf(orbit) * rad, 22.0f, mz + sinf(orbit) * rad, -orbit - 1.5708f + 3.14159f, -0.55f, 68);
    draw_backdrop(mx + cosf(orbit) * rad, 22.0f, mz + sinf(orbit) * rad);
    if (textures_on) glEnable(GL_TEXTURE_2D); else glDisable(GL_TEXTURE_2D);
    for (int cz = 0; cz < chunks_z; cz++) for (int cx = 0; cx < chunks_x; cx++) glCallList(chunk_list[cz][cx]);
    glDisable(GL_TEXTURE_2D);
    glFinish();
    bgx_blend(c, 0, 0, W, H, 0x000000, 90);
    int pw = 330 * ui, x0 = 40 * ui, y0 = 110 * ui, rowh = 30 * ui;
    text(c, x0, 30 * ui, "BREACHLINE", 0xffe080, 4 * ui);
    text(c, x0, 30 * ui + 66 * ui, "tactical shooter for Barnix", 0xc0c8d0, ui);
    char label[80];
    const char *rows[7];
    msg(label, sizeof(label), "< %s >", mode_names[sel_mode]);
    static char l1[80], l2[80], l3[80], l4[80];
    msg(l1, sizeof(l1), "Mode: %s", mode_names[sel_mode]);
    msg(l2, sizeof(l2), "Map: %s", all_maps[sel_map].name);
    msg(l3, sizeof(l3), "Side: %s", team_names[sel_team]);
    msg(l4, sizeof(l4), "Bots: %s", diff_names[sel_diff]);
    rows[0] = "PLAY"; rows[1] = l1; rows[2] = l2; rows[3] = l3; rows[4] = l4; rows[5] = "SETTINGS"; rows[6] = "QUIT";
    for (int i = 0; i < 7; i++) {
        int y = y0 + i * rowh, hover = hit_box(mouse_px, mouse_py, x0, y, pw, rowh - 4 * ui);
        if (hover && (mouse_px != -1) && updown == 0 && !dir) { /* hover highlight only */ }
        button(c, x0, y, pw, rowh - 4 * ui, rows[i], hover, menu_row == i);
        if (hover && clicked) {
            menu_row = i;
            if (i == 0) enter = 1; else if (i == 5) enter = 3; else if (i == 6) enter = 2;
            else dir = (mouse_px > x0 + pw / 2) ? 1 : -1;
        }
    }
    if (updown) menu_row = (menu_row + 7 + updown) % 7;
    if (dir) {
        if (menu_row == 1) sel_mode = (sel_mode + MODE_COUNT + dir) % MODE_COUNT;
        else if (menu_row == 2) sel_map = (sel_map + map_total + dir) % map_total;
        else if (menu_row == 3) sel_team = 1 - sel_team;
        else if (menu_row == 4) sel_diff = (sel_diff + 3 + dir) % 3;
    }
    if (enter == 4 && menu_row == 5) settings_open = 1;
    else if (enter == 4 && menu_row == 6) state = -1;
    else if (enter == 1 || enter == 4) start_game();
    else if (enter == 2) state = -1;
    else if (enter == 3) settings_open = 1;
    int ix = x0 + pw + 30 * ui;
    text(c, ix, y0, mode_names[sel_mode], 0xffe080, 2 * ui);
    int by = text_wrap(c, ix, y0 + 30 * ui, W - ix - 20 * ui, mode_blurbs[sel_mode], 0xd0d8e0, ui);
    msg(label, sizeof(label), "%s  -  %s, %dx%d cells", all_maps[sel_map].name, theme_names[all_maps[sel_map].theme], all_maps[sel_map].w, all_maps[sel_map].h);
    text(c, ix, by + 14 * ui, label, 0xffe080, ui);
    text(c, 40 * ui, H - 30 * ui, "Up/Down: select   Left/Right: change   Enter: play   mouse: click arrows", 0xa0a8b0, ui);
    text(c, 40 * ui, H - 50 * ui, "WASD move  mouse aim  LMB fire  RMB scope  R reload  B buy  E bomb  Tab scores  Esc pause", 0xa0a8b0, ui);
    bgx_cursor(c, mouse_px, mouse_py);
}

/* ---------------------------------------------------------- play frame */
static void render_play(int scoped_zoom)
{
    const Actor *cam = &actors[cam_actor];
    cam_world_x = cam->x; cam_world_z = cam->z;
    float eye = cam->y + eye_height(cam);
    float yaw = cam->yaw, pitch = cam->pitch;
    if (shake > 0 && cam == P) { yaw += (frand() - 0.5f) * shake * 0.08f; pitch += (frand() - 0.5f) * shake * 0.08f; }
    glClearColor(theme->sky[0], theme->sky[1], theme->sky[2], 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    float fov = scoped_zoom == 2 ? 16.0f : scoped_zoom == 1 ? 36.0f : (float)cfg.fov;
    set_camera(cam->x, eye, cam->z, yaw, pitch, fov);
    GLfloat fc[4] = {theme->sky[0], theme->sky[1], theme->sky[2], 1};
    glFogfv(GL_FOG_COLOR, fc); glFogf(GL_FOG_START, theme->fog * 0.45f * dist_scale[cfg.dist]); glFogf(GL_FOG_END, theme->fog * dist_scale[cfg.dist]);
    draw_backdrop(cam->x, eye, cam->z);
    draw_world(cam->x, cam->z, yaw);
    for (int i = 0; i < actor_count; i++) if (actors[i].alive) draw_soldier(&actors[i], &actors[i] == cam);
    draw_effects();
    if (cam->alive && !scoped_zoom) draw_viewmodel(cam, 0);
    glFinish();
}
static void draw_scope(BgxCanvas *c)
{
    int W = c->width, H = c->height, r = H * 2 / 5;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int dx = x - W / 2, dy = y - H / 2;
        if (dx * dx + dy * dy > r * r) c->pixels[y * W + x] = 0;
    }
    bgx_fill(c, W / 2 - r, H / 2, 2 * r, 1, 0x000000);
    bgx_fill(c, W / 2, H / 2 - r, 1, 2 * r, 0x000000);
    bgx_fill(c, W / 2 - 3, H / 2 - 3, 7, 7, 0xff2020);
}

static void game_over_screen(BgxCanvas *c)
{
    int W = c->width, H = c->height;
    bgx_blend(c, 0, 0, W, H, 0x000000, 150);
    char s[64];
    msg(s, sizeof(s), "%s WIN", over_winner == TEAM_CT ? "DEFENDERS" : "ATTACKERS");
    text_center(c, W / 2, H / 2 - 50 * ui, s, team_color(over_winner), 4 * ui);
    msg(s, sizeof(s), "%d : %d", score[TEAM_CT], score[TEAM_T]);
    text_center(c, W / 2, H / 2 + 10 * ui, s, 0xffffff, 2 * ui);
    text_center(c, W / 2, H / 2 + 50 * ui, over_winner == player_team ? "Victory!" : "Defeat", over_winner == player_team ? 0x80ff80 : 0xff8080, 2 * ui);
    text_center(c, W / 2, H / 2 + 90 * ui, "Enter: back to the menu", 0xc0c8d0, ui);
}

static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }

/* The render size: the display size divided down to about target_w pixels wide. */
static int bl_open(int target_w)
{
#ifdef BREACH_HOST
    int w = target_w, h = target_w * 9 / 16;
    uint32_t bytes = 0;
    unsigned char *memory = plat_gl_memory(&bytes);
    unsigned int *color = (unsigned int *)memory;
    float *depth = (float *)(memory + (uint32_t)w * h * 4);
    if (bxgl_context(color, depth, w, h, memory + (uint32_t)w * h * 8, bytes - (uint32_t)w * h * 8)) return -1;
    return bgx_open(bxgl_canvas(), color, w, h);
#else
    int dw = 640, dh = 400;
    if (bgx_display(&dw, &dh)) return bxgl_open(0, 0);
    int w = dw < target_w ? dw : target_w, h = (int)((long long)w * dh / dw) & ~1;
    return bxgl_open(w, h);
#endif
}
static void bl_close(void)
{
#ifndef BREACH_HOST
    bxgl_close();
    barnix->clear();
#endif
}

int main(int argc, const char *const *argv)
{
    int target_w = 800, auto_play = 0, stairs_test = 0, max_frames = 0, sim = 1, arg_map = 0, arg_mode = MODE_BOMB;
    for (int i = 1; i < argc; i++) {
        if (same(argv[i], "low")) target_w = 560;
        else if (same(argv[i], "mid")) target_w = 800;
        else if (same(argv[i], "high")) target_w = 1024;
        else if (same(argv[i], "ultra")) target_w = 4096;   /* the display size: sharp, no upscaling */
        else if (same(argv[i], "auto")) auto_play = 1;
        else if (same(argv[i], "stairs")) stairs_test = 1;   /* the player walks up the first staircase: used by the tests */   /* the bots play for you: used by the tests */
        else if (starts(argv[i], "frames=")) max_frames = number(argv[i] + 7);
        else if (starts(argv[i], "sim=")) sim = number(argv[i] + 4);
        else if (starts(argv[i], "map=")) arg_map = number(argv[i] + 4) % (BL_MAP_COUNT + 2);
        else if (starts(argv[i], "mode=")) arg_mode = number(argv[i] + 5) % MODE_COUNT;
        else return fail("breachline [low|mid|high|ultra]");
    }
    if (bl_open(target_w)) return fail("breachline: this display has no graphics mode");
    BgxCanvas *screen = bxgl_canvas();
    view_w = bxgl_width(); view_h = bxgl_height();
    ui = view_h >= 700 ? 2 : 1;
    snd_init();
    cfg_locate(); cfg_load();
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glViewport(0, 0, view_w, view_h);
    textures_init();
    models_load();
    hmap = bxgl_alloc(MAXH * sizeof(*hmap)); kind = bxgl_alloc(MAXH * sizeof(*kind)); rbase = bxgl_alloc(MAXH * sizeof(*rbase));
    field = bxgl_alloc(FIELDS * sizeof(*field)); radar = bxgl_alloc(MAXH * 3 * sizeof(*radar));
    for (int i = 0; i < BL_MAP_COUNT; i++) all_maps[i] = bl_maps[i];
    gen_metropolis(&all_maps[BL_MAP_COUNT]); gen_port(&all_maps[BL_MAP_COUNT + 1]);
    map_total = BL_MAP_COUNT + 2;
    textures_on = cfg.textures; show_fps = cfg.fps;
    if (snd_ready) bsnd_volume(cfg.volume * 256 / 10);
    map_load(0); build_map(); build_radar();
    mouse_px = view_w / 2; mouse_py = view_h / 2;
    if (auto_play || stairs_test) { sel_map = arg_map; sel_mode = arg_mode; start_game(); buying = 0; phase = PH_LIVE; }
    if (stairs_test) {
        for (int z = 1; z < map_h && !(P->x < 0); z++) for (int x = 1; x < map_w; x++) {
            char ch = kind[z][x];
            if (ch < '1' || ch > '4' || kind[z - (ch == '3' ? 1 : 0) + (ch == '4' ? 1 : 0)][x - (ch == '1' ? 1 : 0) + (ch == '2' ? 1 : 0)] == ch) continue;
            /* the lowest cell of a run: stand two metres before it, looking up the slope */
            float dx = ch == '1' ? 1.0f : ch == '2' ? -1.0f : 0, dz = ch == '3' ? 1.0f : ch == '4' ? -1.0f : 0;
            P->x = (x + 0.5f) * CELL - dx * 3; P->z = (z + 0.5f) * CELL - dz * 3; P->y = 0; P->yaw = atan2f(-dx, -dz); P->pitch = 0; P->vx = P->vz = 0;
            P->x = -P->x; break;
        }
        if (P->x < 0) P->x = -P->x;
#ifdef BREACH_HOST
        { int n = 0; for (int z = 0; z < map_h; z++) for (int x = 0; x < map_w; x++) n += kind[z][x] >= '1' && kind[z][x] <= '4'; char t3[60]; msg(t3, sizeof(t3), "ramp cells: %d\n", n); write(2, t3, strlen(t3)); }
#endif
    }

    unsigned int last = bgx_millis();
#ifndef BREACH_HOST
    unsigned int started = last;
#endif
    int frame = 0;
    for (;;) {
        unsigned int now = bgx_millis();
        float dt = (now - last) * 0.001f;
        last = now;
        if (dt > 0.25f) dt = 0.25f;
        if (dt < 0.0005f) dt = 0.0005f;
        dt *= sim;
        if (dt > 0.25f) dt = 0.25f;
        anim_time += dt;
        memset(key_hit, 0, sizeof(key_hit));
        BgxEvent e;
        while (bgx_poll(&e)) if (e.type == BGX_PRESS && !e.repeat) key_hit[e.code] = 1;
        for (int i = 0; i < 256; i++) key_down[i] = (unsigned char)bgx_key_held(i);
        BgxMouse m;
        bgx_mouse(&m);
        Pointer ptr = {(float)m.dx, (float)m.dy, (m.buttons & 1) != 0, (m.buttons & 2) != 0, (m.pressed & 1) != 0, m.wheel};
        int clicked = (m.pressed & 1) != 0;
        mouse_px = clampi(mouse_px + m.dx, 0, view_w - 1); mouse_py = clampi(mouse_py + m.dy, 0, view_h - 1);
        if (key_hit[0x3d]) show_fps = !show_fps;
        if (stairs_test) { key_down[BGX_KEY_W] = 1; P->is_bot = 0; }
        int s_dir = (key_hit[BGX_KEY_RIGHT] ? 1 : 0) - (key_hit[BGX_KEY_LEFT] ? 1 : 0);
        int s_ud = (key_hit[BGX_KEY_DOWN] ? 1 : 0) - (key_hit[BGX_KEY_UP] ? 1 : 0);
        int s_enter = key_hit[BGX_KEY_ENTER] ? 1 : 0, s_esc = key_hit[BGX_KEY_ESC];
        int panel = settings_open;   /* the settings panel owns the keys this frame */
        if (panel) { key_hit[BGX_KEY_ESC] = 0; key_hit[BGX_KEY_ENTER] = 0; key_hit[0x1f] = 0; }
        if (state == MS_MENU) {
            int dir = panel ? 0 : s_dir, ud = panel ? 0 : s_ud, enter = panel ? 0 : s_enter * 4;
            if (key_hit[BGX_KEY_ESC]) break;
            menu_frame(screen, dt, panel ? 0 : clicked, dir, enter, ud);
            if (state == -1) break;
            if (settings_open) settings_panel(screen, panel ? clicked : 0, panel ? s_dir : 0, panel ? s_ud : 0, panel ? s_enter : 0, panel ? s_esc : 0);
        } else {
            if (auto_play) {   /* let a bot drive the player */
                P->is_bot = 1; P->skill = 0.7f;
                if (phase == PH_BUY) { bot_buy(P); }
                if (phase == PH_OVER) break;
            }
            if (key_hit[BGX_KEY_ESC]) { if (buying) buying = 0; else if (phase == PH_OVER) state = MS_MENU; else paused = !paused; }
            if (key_hit[0x30]) { buying = !buying; buy_group = 0; }
            if (paused && key_hit[BGX_KEY_Q]) { state = MS_MENU; paused = 0; }
            show_scores = key_down[BGX_KEY_TAB];
            if (phase == PH_OVER && key_hit[BGX_KEY_ENTER]) state = MS_MENU;
            if (buying) {
                for (int d = 0; d < 6; d++) if (key_hit[BGX_KEY_1 + d]) {
                    if (buy_group < 0 || buy_group >= 6 || !key_down[BGX_KEY_SHIFT]) { /* handled below */ }
                }
                static int stage;
                for (int d = 0; d < 6; d++) if (key_hit[BGX_KEY_1 + d]) {
                    if (stage == 0 && d < BUY_GROUPS) { buy_group = d; stage = 1; }
                    else if (stage == 1) {
                        int item = buy_group >= 0 && d < 5 ? buy_groups[buy_group].items[d] : -100;
                        if (item != -100) { buy_result = buy_item(P, item); buy_message_item = item; buy_message_t = 1.5f; }
                        stage = 0;
                    }
                }
            }
            float scoped_dt = dt;
            if (!paused && phase != PH_OVER) {
                /* a slow frame is simulated in small steps, so the game never runs in slow motion */
                int steps = (int)(dt / 0.04f) + 1;
                for (int st = 0; st < steps; st++) {
                    Pointer sub = ptr;
                    if (st) { sub.dx = sub.dy = 0; sub.fire_pressed = 0; sub.wheel = 0; }
                    if (!P->is_bot) player_update(scoped_dt / steps, &sub);
                    game_update(dt / steps);
                }
            } else if (phase == PH_OVER) game_update(dt);
            if (buy_message_t > 0) buy_message_t -= dt;
            /* spectate when dead */
            cam_actor = 0;
            if (!P->alive) for (int i = 0; i < actor_count; i++) if (actors[i].alive && actors[i].team == P->team) { cam_actor = i; break; }
            int scoped = P->alive && weapons[P->cur].scope && ptr.alt && !buying && !paused ? weapons[P->cur].scope : 0;
            render_play(scoped);
            if (scoped) draw_scope(screen);
            draw_hud(screen, &actors[cam_actor]);
            if (show_scores || phase == PH_OVER) draw_scores(screen);
            if (buying && P->alive) draw_buy(screen, mouse_px, mouse_py, clicked);
            if (buying) bgx_cursor(screen, mouse_px, mouse_py);
            if (paused) {
                bgx_blend(screen, 0, 0, view_w, view_h, 0x000000, 150);
                text_center(screen, view_w / 2, view_h / 2 - 30 * ui, "PAUSED", 0xffffff, 3 * ui);
                text_center(screen, view_w / 2, view_h / 2 + 20 * ui, "Esc: resume    S: settings    Q: quit to the menu", 0xc0c8d0, ui);
                if (key_down[BGX_KEY_S] && !panel) { settings_open = 1; key_down[BGX_KEY_S] = 0; }
                if (settings_open) settings_panel(screen, panel ? clicked : 0, panel ? s_dir : 0, panel ? s_ud : 0, panel ? s_enter : 0, panel ? s_esc : 0);
            }
            if (phase == PH_OVER) game_over_screen(screen);
        }
        bxgl_swap();
        frame++;
        if (max_frames && frame >= max_frames) break;
    }
#ifdef BREACH_HOST
    {
        char t[256];
        msg(t, sizeof(t), "breachline: round %d  CT %d  T %d  phase %d  bomb %d  player y %d\n", round_no, score[TEAM_CT], score[TEAM_T], phase, bomb_planted, (int)(P->y * 10));
        { char t2[80]; msg(t2, sizeof(t2), "  cell %d,%d kind %d height %d\n", (int)(P->x / CELL), (int)(P->z / CELL), kind[(int)(P->z / CELL)][(int)(P->x / CELL)], (int)(height_at(P->x, P->z) * 10)); write(2, t2, strlen(t2)); }
        write(2, t, strlen(t));
        for (int i = 0; i < actor_count; i++) {
            msg(t, sizeof(t), "  %s team %d alive %d hp %d kills %d deaths %d money %d weapon %s primary %d armor %d\n", actor_name(&actors[i]), actors[i].team, actors[i].alive, actors[i].hp, actors[i].kills, actors[i].deaths, actors[i].money, weapons[actors[i].cur].name, actors[i].primary, actors[i].armor);
            write(2, t, strlen(t));
        }
    }
#endif
    bl_close();
#ifndef BREACH_HOST
    if (max_frames) {
        char t[80];
        unsigned int ms = bgx_millis() - started;
        msg(t, sizeof(t), "breachline: %d frames in %d ms = %d fps at %dx%d", frame, (int)ms, ms ? (int)((unsigned long long)frame * 1000 / ms) : 0, view_w, view_h);
        barnix->println(15, t);
    }
#endif
    return 0;
}
