/* Generals for Barnix: a real-time strategy game on the BDK OpenGL, a port of the Godot RTS "Generals"
 * (in the spirit of Command & Conquer: Generals). Three factions (USA, China, GLA) against one to three AI
 * opponents: supply piles and harvesters, power, construction with dozers, production queues, tanks, helicopters
 * and jets, armor classes, veterancy, general ranks and powers, superweapons, fog of war, minimap.
 *
 *   generals [low|mid|high]     render size
 * LMB selects (drag for a box), RMB gives orders, A attack-move, S stop, WASD / arrows pan, Q E turn, wheel zooms,
 * Ctrl+1..9 / 1..9 groups, Del sells, G general powers, Space jumps to the last alert, Esc menu, F1 help. */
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
static int abs(int v) { return v < 0 ? -v : v; }
static char pak_arg[96];

static int view_w, view_h, ui = 1;
static float cam_x = 160, cam_z = 160, cam_yaw, cam_dist = 60;

#include "gen_defs.inc"
#include "gen_sim.inc"
#include "gen_game.inc"
#include "bpak.inc"
#include "gen_models.inc"

/* ---------------------------------------------------------------- sound */
#define SND_RATE 22050
static short snd_pcm[SD_COUNT][SND_RATE / 3];
static unsigned int snd_frames[SD_COUNT];
static int snd_ready;
static float snd_gap[SD_COUNT];
static void snd_make(int id, int wave, unsigned int hz, unsigned int hz_end, unsigned int ms, int vol)
{
    BsndTone t = {wave, hz, hz_end, ms, 0, ms / 2, vol};
    snd_frames[id] = bsnd_synth(snd_pcm[id], SND_RATE / 3, SND_RATE, &t);
}
static void snd_init(void)
{
    if (bsnd_device(0, 0) != BARNIX_SOUND_CARD) return;
    snd_make(SD_RIFLE, BSND_NOISE, 1800, 900, 40, 50); snd_make(SD_MG, BSND_NOISE, 1500, 800, 30, 45);
    snd_make(SD_CANNON, BSND_NOISE, 500, 120, 160, 100); snd_make(SD_BIGCANNON, BSND_NOISE, 350, 70, 240, 120);
    snd_make(SD_ROCKET, BSND_NOISE, 900, 300, 200, 80); snd_make(SD_BOOM, BSND_NOISE, 400, 80, 260, 110);
    snd_make(SD_BIGBOOM, BSND_NOISE, 300, 50, 480, 130); snd_make(SD_CLICK, BSND_SQUARE, 900, 700, 25, 60);
    snd_make(SD_READY, BSND_SINE, 600, 1100, 220, 100); snd_make(SD_ALERT, BSND_SAW, 400, 300, 280, 90); snd_make(SD_ERR, BSND_SAW, 220, 140, 120, 80);
    snd_ready = 1;
}
/* sound files of the original (the pack) for the effects it played from samples; weapon shots stay synthesized, as in the original */
static const char *sfx_files[SD_COUNT][5] = {
    [SD_BOOM] = {"sfx_explosionCrunch_000", "sfx_explosionCrunch_001", "sfx_explosionCrunch_002", "sfx_explosionCrunch_003", "sfx_explosionCrunch_004"},
    [SD_BIGBOOM] = {"sfx_lowFrequency_explosion_000", "sfx_lowFrequency_explosion_001"},
    [SD_CLICK] = {"ui_click_001", "ui_click_002", "ui_click_003"},
    [SD_READY] = {"voice_f_ready", "ui_confirmation_001"},
    [SD_ALERT] = {"voice_war_look_out", "voice_war_call_for_backup", "voice_war_get_down"},
    [SD_ERR] = {"ui_error_001", "ui_error_002"},
};
static void sfx(int id, float x, float z)
{
    if (!snd_ready || snd_gap[id] > 0) return;
    int vol = 100;
    if (x >= 0) {
        float d = dist2d(x, z, cam_x, cam_z);
        vol = (int)(100 - d * 0.9f); if (vol < 8) return;
    }
    snd_gap[id] = id == SD_RIFLE || id == SD_MG ? 0.08f : 0.05f;
    if (pak_dir && sfx_files[id][0]) {
        int n = 0; while (n < 5 && sfx_files[id][n]) n++;
        char name[64]; msg(name, sizeof(name), "s/%s.bsnd", sfx_files[id][rnd() % (unsigned)n]);
        if (snd_play_pak(name, vol * 2 > 256 ? 256 : vol * 2, 0) >= 0) return;
    }
    bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, vol, 0);
}
static void voice_say(const char *name)             /* a voice line of the pack */
{
    if (!snd_ready || !pak_dir) return;
    char full[64]; msg(full, sizeof(full), "s/voice_%s.bsnd", name);
    snd_play_pak(full, 256, 0);
}

/* ---------------------------------------------------------------- camera */
static float eye[3], right_[3], upv[3], fwd[3];
static float lit_now = 1, clock_t_rot;
static void set_camera(void)
{
    float pitch = 0.95f, cy = cosf(cam_yaw), sy = sinf(cam_yaw), cp = cosf(pitch), sp = sinf(pitch);
    float ty = gheight(cam_x, cam_z);
    float sx = shake > 0 ? (rndf() - 0.5f) * shake : 0, sz = shake > 0 ? (rndf() - 0.5f) * shake : 0;
    eye[0] = cam_x + sy * cp * cam_dist + sx; eye[1] = ty + sp * cam_dist; eye[2] = cam_z + cy * cp * cam_dist + sz;
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(50, (double)view_w / view_h, 1.0, 700);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glRotatef(pitch * 57.2958f, 1, 0, 0);
    glRotatef(-cam_yaw * 57.2958f, 0, 1, 0);
    glTranslatef(-eye[0], -eye[1], -eye[2]);
    fwd[0] = -sy * cp; fwd[1] = -sp; fwd[2] = -cy * cp;
    right_[0] = cy; right_[1] = 0; right_[2] = -sy;
    upv[0] = -sp * sy; upv[1] = cp; upv[2] = -sp * cy;
}
static int project(float x, float y, float z, int *sx, int *sy)
{
    float d[3] = {x - eye[0], y - eye[1], z - eye[2]};
    float zc = d[0] * fwd[0] + d[1] * fwd[1] + d[2] * fwd[2];
    if (zc < 1) return 0;
    float t = tanf(50 * 0.5f * PI_F / 180);
    float rx = d[0] * right_[0] + d[1] * right_[1] + d[2] * right_[2], uy = d[0] * upv[0] + d[1] * upv[1] + d[2] * upv[2];
    *sx = (int)((rx / zc / (t * view_w / view_h) * 0.5f + 0.5f) * view_w);
    *sy = (int)((0.5f - uy / zc / t * 0.5f) * view_h);
    return 1;
}
static int pick_ground(int mx, int my, float *wx, float *wz)
{
    float t = tanf(50 * 0.5f * PI_F / 180);
    float nx = ((mx + 0.5f) / view_w * 2 - 1) * t * view_w / view_h, ny = (1 - (my + 0.5f) / view_h * 2) * t;
    float d[3], p[3], q[3], l = 0;
    for (int i = 0; i < 3; i++) { d[i] = fwd[i] + right_[i] * nx + upv[i] * ny; l += d[i] * d[i]; }
    l = sqrtf(l); for (int i = 0; i < 3; i++) { d[i] /= l; p[i] = eye[i]; }
    for (int n = 0; n < 500; n++) {
        for (int i = 0; i < 3; i++) { q[i] = p[i]; p[i] += d[i] * 1.5f; }
        if (p[0] < 0 || p[0] > MAPSZ || p[2] < 0 || p[2] > MAPSZ) { if (d[1] > 0) return 0; continue; }
        if (p[1] <= gheight(p[0], p[2])) {
            for (int k = 0; k < 8; k++) {
                float m[3]; for (int i = 0; i < 3; i++) m[i] = (p[i] + q[i]) * 0.5f;
                if (m[1] <= gheight(m[0], m[2])) for (int i = 0; i < 3; i++) p[i] = m[i]; else for (int i = 0; i < 3; i++) q[i] = m[i];
            }
            *wx = clampf(p[0], 0, MAPSZ - 0.01f); *wz = clampf(p[2], 0, MAPSZ - 0.01f); return 1;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- drawing */
static void quad(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3)
{
    glVertex3f(x0, y0, z0); glVertex3f(x1, y1, z1); glVertex3f(x2, y2, z2); glVertex3f(x3, y3, z3);
}
static void box(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    float l = lit_now;
    glColor3f(r * l, g * l, b * l); quad(x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0);
    glColor3f(r * l * 0.82f, g * l * 0.82f, b * l * 0.82f); quad(x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1); quad(x1, y0, z0, x0, y0, z0, x0, y1, z0, x1, y1, z0);
    glColor3f(r * l * 0.68f, g * l * 0.68f, b * l * 0.68f); quad(x1, y0, z1, x1, y0, z0, x1, y1, z0, x1, y1, z1); quad(x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0);
}
static void boxc(unsigned int c, float x0, float y0, float z0, float x1, float y1, float z1) { box(x0, y0, z0, x1, y1, z1, (c >> 16 & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c & 255) / 255.0f); }
static unsigned int shade(unsigned int c, float k) { int r = (int)((c >> 16 & 255) * k), g = (int)((c >> 8 & 255) * k), b = (int)((c & 255) * k); return (unsigned)(clampi(r, 0, 255) << 16 | clampi(g, 0, 255) << 8 | clampi(b, 0, 255)); }

/* ---------------------------------------------------------------- Kenney kit models of the original */
static Mesh *kit[KIT_COUNT]; static char kit_tried[KIT_COUNT];
static int kit_find(const char *name) { for (int i = 0; i < KIT_COUNT; i++) if (same(kit_name[i], name)) return i; return -1; }
static Mesh *kit_get(int i) { if (i < 0 || !pak_dir) return 0; if (!kit_tried[i]) { kit_tried[i] = 1; kit[i] = mesh_load(kit_name[i]); } return kit[i]; }
static void m34_mul(const float *a, const float *b, float *o)
{
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) o[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c] + (c == 3 ? a[r * 4 + 3] : 0);
}
/* Assets.model(path, fit, scale): centred on XZ with its base at y = 0; fit is the target of the largest horizontal extent */
static void kit_local(const Mesh *m, float fit, float scale_v, float height, float px, float py, float pz, float yaw, float *o)
{
    float sx = m->bbox[3] - m->bbox[0], sz = m->bbox[5] - m->bbox[2], sy = m->bbox[4] - m->bbox[1];
    float sc = scale_v;
    if (fit > 0) sc = fit / fmaxf_(fmaxf_(sx, sz), 1e-3f); else if (height > 0) sc = height / fmaxf_(sy, 1e-3f);
    float cx = (m->bbox[0] + m->bbox[3]) * 0.5f, cz = (m->bbox[2] + m->bbox[5]) * 0.5f, c = cosf(yaw) * sc, sn = sinf(yaw) * sc;
    float tx = -cx, ty = -m->bbox[1], tz = -cz;
    o[0] = c; o[1] = 0; o[2] = sn; o[3] = px + c * tx + sn * tz;
    o[4] = 0; o[5] = sc; o[6] = 0; o[7] = py + sc * ty;
    o[8] = -sn; o[9] = 0; o[10] = c; o[11] = pz - sn * tx + c * tz;
}
static void kit_draw(int idx, float fit, float scale_v, float height, float x, float y, float z, float yaw, int clip, float t, float tint_k, unsigned int tc)
{
    Mesh *m = kit_get(idx); if (!m) return;
    float mat[12]; kit_local(m, fit, scale_v, height, x, y, z, yaw, mat);
    mesh_tint[0] = 1 + ((tc >> 16 & 255) / 255.0f - 1) * tint_k; mesh_tint[1] = 1 + ((tc >> 8 & 255) / 255.0f - 1) * tint_k; mesh_tint[2] = 1 + ((tc & 255) / 255.0f - 1) * tint_k;
    mesh_draw(m, mat, clip, t);
    mesh_tint[0] = mesh_tint[1] = mesh_tint[2] = 1;
}
static const KitRecipe *recipe_of(const char *id) { for (int i = 0; i < KIT_RECIPES; i++) if (same(kit_recipes[i].id, id)) return &kit_recipes[i]; return 0; }

static void draw_terrain(void)
{
    const int S = 2;                                  /* cells per drawn quad */
    glBegin(GL_QUADS);
    for (int z = 0; z < GN; z += S) for (int x = 0; x < GN; x += S) {
        int seen = fog_seen[z][x] || reveal_all, vis = fog_vis[z][x] || reveal_all;
        float h0 = H[z][x], h1 = H[z][x + S], h2 = H[z + S][x + S], h3 = H[z + S][x];
        float hv = (h0 + h1 + h2 + h3) * 0.25f, slope = fabsf(h0 - h2) + fabsf(h1 - h3);
        float r = 0.55f + hv * 0.025f - slope * 0.04f, g = 0.5f + hv * 0.02f - slope * 0.03f, b = 0.34f + hv * 0.01f - slope * 0.02f;
        if (hv < -1.2f) { r *= 0.85f; g *= 0.95f; }
        float f = vis ? 1.0f : seen ? 0.55f : 0.12f;
        if (blk[z][x] == 2) { r *= 0.7f; g *= 0.7f; b *= 0.7f; }
        glColor3f(r * f * lit_now, g * f * lit_now, b * f * lit_now);
        quad(x * CELL, h0, z * CELL, x * CELL, h3, (z + S) * CELL, (x + S) * CELL, h2, (z + S) * CELL, (x + S) * CELL, h1, z * CELL);
    }
    glEnd();
}
static void draw_props(void)
{
    static const char *tree_models[7] = {"nature_tree_palm", "nature_tree_palmTall", "nature_tree_palmBend", "nature_tree_palmShort", "nature_tree_default", "nature_tree_oak", "nature_tree_fat"};
    static const char *rock_models[6] = {"nature_rock_largeA", "nature_rock_largeB", "nature_rock_largeC", "nature_stone_largeA", "nature_stone_largeB", "td_detail_rocks_large"};
    if (pak_dir) {
        for (int i = 0; i < ntrees; i++) {
            int cx = cellof(tree_x[i]), cz = cellof(tree_z[i]);
            if (!fog_seen[cz][cx] && !reveal_all) continue;
            float dx = tree_x[i] - eye[0], dz = tree_z[i] - eye[2];
            if (dx * dx + dz * dz > (cam_dist * 2.4f + 30) * (cam_dist * 2.4f + 30) || dx * fwd[0] + dz * fwd[2] < -6) continue;
            int ki = kit_find(tree_k[i] ? rock_models[i % 6] : tree_models[i % 7]);
            float f = fog_vis[cz][cx] || reveal_all ? 1.0f : 0.5f; mesh_ambient = 0.45f * f;
            if (tree_k[i]) kit_draw(ki, tree_s[i] * 1.5f, 0, 0, tree_x[i], gheight(tree_x[i], tree_z[i]) - 0.05f, tree_z[i], (float)(i * 53 % 628) * 0.01f, -1, 0, 0, 0xffffff);
            else kit_draw(ki, 0, 4.5f + (tree_s[i] - 2.6f) * 1.5f, 0, tree_x[i], gheight(tree_x[i], tree_z[i]), tree_z[i], (float)(i * 53 % 628) * 0.01f, -1, 0, 0, 0xffffff);
        }
        mesh_ambient = 0.45f;
        return;
    }
    glBegin(GL_QUADS);
    for (int i = 0; i < ntrees; i++) {
        int cx = cellof(tree_x[i]), cz = cellof(tree_z[i]);
        if (!fog_seen[cz][cx] && !reveal_all) continue;
        float f = fog_vis[cz][cx] || reveal_all ? 1.0f : 0.5f, s = tree_s[i], y = gheight(tree_x[i], tree_z[i]);
        if (tree_k[i]) boxc(shade(0x888880, f), tree_x[i] - s * 0.6f, y, tree_z[i] - s * 0.5f, tree_x[i] + s * 0.6f, y + s * 0.8f, tree_z[i] + s * 0.5f);
        else {
            boxc(shade(0x6a4a2a, f), tree_x[i] - 0.25f, y, tree_z[i] - 0.25f, tree_x[i] + 0.25f, y + s * 0.5f, tree_z[i] + 0.25f);
            boxc(shade(0x2f7a2a, f), tree_x[i] - s * 0.45f, y + s * 0.45f, tree_z[i] - s * 0.45f, tree_x[i] + s * 0.45f, y + s, tree_z[i] + s * 0.45f);
        }
    }
    glEnd();
}

static int selected[MAXE], nsel;
static int is_sel(int i) { for (int k = 0; k < nsel; k++) if (selected[k] == i) return 1; return 0; }
static int ent_visible(const Ent *e)
{
    if (e->player == local_pl || reveal_all) return 1;
    int cx = cellof(e->x), cz = cellof(e->z);
    if (e->type == E_BLD || e->type == E_DERRICK || e->type == E_PILE) return fog_seen[cz][cx];
    return fog_vis[cz][cx];
}
static unsigned int team_color(const Ent *e) { return e->player >= 0 ? pl[e->player].color : 0xd8d8d8; }

/* unit models, built from boxes in the local frame (z forward) */
static void draw_unit(const Ent *e)
{
    const UnitDef *d = &udef[e->def];
    unsigned int tc = team_color(e), dark = 0x303030, body = shade(tc, 0.9f);
    float rad = d->radius;
    float flash = e->hit_t > 0 ? 1.0f : 0;
    (void)flash;
    if (pak_dir && (e->kind == K_INF || d->dozer || e->def == U_CHINA_TRUCK || e->def == U_GLA_TECHNICAL)) {
        const char *mname = 0; float fit = 0, sc = 0, hgt = 0; int clip = -1;
        switch (e->def) {
        case U_USA_RANGER: mname = "chars_character_m"; break; case U_USA_MISSILE: mname = "chars_character_j"; break;
        case U_CHINA_REDGUARD: mname = "chars_character_b"; break; case U_CHINA_HUNTER: mname = "chars_character_k"; break;
        case U_GLA_REBEL: mname = "chars_character_p"; break; case U_GLA_RPG: mname = "chars_character_a"; break;
        case U_GLA_WORKER: mname = "chars_character_c"; break; case U_GLA_TERRORIST: mname = "chars_character_r"; break;
        case U_USA_DOZER: case U_CHINA_DOZER: mname = "car_tractor_shovel"; fit = 4.2f; break;
        case U_CHINA_TRUCK: mname = "car_truck"; sc = 1.6f; break; case U_GLA_TECHNICAL: mname = "car_truck_flat"; sc = 1.55f; break;
        }
        int ki = mname ? kit_find(mname) : -1; Mesh *km = kit_get(ki);
        if (km) {
            float t = game_time + (float)(e - E) * 0.37f;
            if (e->kind == K_INF) { sc = 0; hgt = 1.7f; clip = mesh_clip(km, e->moving ? (d->speed > 6.9f ? "sprint" : "walk") : "idle"); }
            kit_draw(ki, fit, sc ? sc : 0, hgt, e->x, e->y, e->z, e->hd, clip, t, e->kind == K_INF ? 0.35f : 0.15f, tc);
            if (e->def == U_GLA_TECHNICAL) { glPushMatrix(); glTranslatef(e->x, e->y, e->z); glRotatef(e->hd * 57.2958f, 0, 1, 0); glBegin(GL_QUADS); boxc(dark, -0.1f, 1.3f, -0.9f, 0.1f, 1.6f, -0.7f); boxc(dark, -0.06f, 1.4f, -0.8f, 0.06f, 1.55f, 0.6f); glEnd(); glPopMatrix(); }
            return;
        }
    }
    glPushMatrix();
    glTranslatef(e->x, e->y, e->z);
    glRotatef(e->hd * 57.2958f, 0, 1, 0);
    glBegin(GL_QUADS);
    switch (e->kind) {
    case K_INF:
        boxc(0x2c2c26, -0.22f, 0, -0.12f, -0.06f, 0.5f, 0.12f); boxc(0x2c2c26, 0.06f, 0, -0.12f, 0.22f, 0.5f, 0.12f);
        boxc(body, -0.3f, 0.5f, -0.18f, 0.3f, 1.2f, 0.18f);
        boxc(0xd8b090, -0.14f, 1.2f, -0.12f, 0.14f, 1.45f, 0.12f); boxc(shade(tc, 0.6f), -0.16f, 1.38f, -0.14f, 0.16f, 1.52f, 0.14f);
        boxc(dark, 0.18f, 0.7f, 0.1f, 0.3f, 0.95f, 0.85f);
        break;
    case K_VEH: {
        boxc(dark, -rad * 0.7f, 0, -rad * 1.1f, -rad * 0.4f, 0.55f, rad * 1.1f); boxc(dark, rad * 0.4f, 0, -rad * 1.1f, rad * 0.7f, 0.55f, rad * 1.1f);
        boxc(body, -rad * 0.6f, 0.4f, -rad * 1.0f, rad * 0.6f, 1.0f, rad * 1.0f);
        int has_gun = d->w[0] >= 0;
        if (has_gun) {
            float len = rad * (d->w[0] == W_OVERLORD_GUN || d->w[0] == W_CRUSADER_GUN ? 1.9f : 1.4f);
            boxc(shade(tc, 0.75f), -rad * 0.4f, 1.0f, -rad * 0.5f, rad * 0.4f, 1.55f, rad * 0.5f);
            boxc(dark, -0.1f, 1.15f, rad * 0.3f, 0.1f, 1.35f, len);
        } else if (d->dozer) { boxc(0xe0b020, -rad * 0.8f, 0.2f, rad * 0.9f, rad * 0.8f, 0.8f, rad * 1.3f); boxc(shade(tc, 0.8f), -rad * 0.3f, 1.0f, -rad * 0.2f, rad * 0.3f, 1.5f, rad * 0.4f); }
        else if (d->harvester) { boxc(shade(tc, 0.7f), -rad * 0.55f, 1.0f, -rad * 0.9f, rad * 0.55f, 1.6f, rad * 0.1f); }
        break;
    }
    case K_HELI: {
        float a = clock_t_rot;
        boxc(body, -rad * 0.35f, -0.5f, -rad * 0.7f, rad * 0.35f, 0.5f, rad * 0.8f);
        boxc(body, -0.12f, 0.1f, -rad * 1.8f, 0.12f, 0.4f, -rad * 0.6f);
        boxc(dark, -0.05f, 0.5f, -0.05f, 0.05f, 0.9f, 0.05f);
        glEnd(); glPushMatrix(); glTranslatef(0, 0.9f, 0); glRotatef(a, 0, 1, 0); glBegin(GL_QUADS);
        boxc(0x202020, -rad * 1.6f, 0, -0.1f, rad * 1.6f, 0.05f, 0.1f); boxc(0x202020, -0.1f, 0, -rad * 1.6f, 0.1f, 0.05f, rad * 1.6f);
        glEnd(); glPopMatrix(); glBegin(GL_QUADS);
        break;
    }
    case K_JET:
        boxc(body, -0.3f, -0.2f, -rad * 1.5f, 0.3f, 0.3f, rad * 1.5f);
        boxc(shade(tc, 0.8f), -rad * 1.4f, -0.05f, -rad * 0.5f, rad * 1.4f, 0.1f, rad * 0.4f);
        boxc(shade(tc, 0.7f), -rad * 0.6f, 0, -rad * 1.5f, rad * 0.6f, 0.08f, -rad * 1.1f);
        boxc(0x202830, -0.15f, 0.3f, rad * 0.3f, 0.15f, 0.55f, rad * 0.9f);
        break;
    }
    glEnd();
    glPopMatrix();
}

static void draw_building(const Ent *e)
{
    const BuildingDef *d = &bdef[e->def];
    unsigned int tc = team_color(e);
    const KitRecipe *rc = pak_dir && e->built ? recipe_of(d->id) : 0;
    if (rc) {                                           /* the original's composition of Kenney pieces on a team-coloured slab */
        float facing = pl[e->player].start_z < MAPSZ / 2 ? 0.0f : PI_F, hw = d->sx * CELL * 0.5f - 0.4f, hd = d->sz * CELL * 0.5f - 0.4f;
        glPushMatrix(); glTranslatef(e->x, e->y, e->z); glRotatef(facing * 57.2958f, 0, 1, 0);
        glBegin(GL_QUADS); boxc(d->faction == F_GLA ? 0x8c7854 : shade(tc, 0.55f), -hw, 0, -hd, hw, 0.3f, hd); boxc(tc, hw - 1.0f, 0.3f, -hd + 0.2f, hw - 0.9f, 4.0f, -hd + 0.3f); boxc(tc, hw - 1.0f, 3.0f, -hd + 0.3f, hw + 0.6f, 4.0f, -hd + 0.4f); glEnd();
        glPopMatrix();
        for (int k = 0; k < rc->count; k++) {
            const KitPart *kp = &kit_parts[rc->first + k];
            float fy = facing, c = cosf(fy), sn = sinf(fy);
            kit_draw(kp->model, kp->fit, kp->scale, 0, e->x + c * kp->x + sn * kp->z, e->y + kp->y, e->z - sn * kp->x + c * kp->z, fy + kp->rot * PI_F / 180.0f, -1, 0, 0.25f, tc);
        }
        return;
    }
    float hw = d->sx * CELL * 0.5f - 0.3f, hd = d->sz * CELL * 0.5f - 0.3f, y = e->y;
    float prog = e->built ? 1.0f : e->prog;
    float ht = 2.5f + (d->cc ? 4.5f : d->airfield ? 1.0f : d->superweapon >= 0 ? 3.0f : d->nprod ? 2.0f : d->defense ? 0.5f : 1.5f);
    float h = ht * (0.25f + 0.75f * prog);
    glPushMatrix();
    glTranslatef(e->x, y, e->z);
    glBegin(GL_QUADS);
    unsigned int base = d->faction == F_USA ? 0x9aa0a8 : d->faction == F_CHINA ? 0xa8938a : 0xa89a78;
    if (e->selling) base = shade(base, 0.6f);
    if (!e->built) {                                   /* scaffolding */
        boxc(0x6a5a40, -hw, -0.3f, -hd, hw, 0.15f, hd);
        boxc(shade(base, 0.8f), -hw * 0.9f, 0.1f, -hd * 0.9f, hw * 0.9f, h, hd * 0.9f);
        boxc(0xd0b040, -hw, 0, -hd, -hw + 0.25f, ht + 1, -hd + 0.25f); boxc(0xd0b040, hw - 0.25f, 0, -hd, hw, ht + 1, -hd + 0.25f);
        boxc(0xd0b040, -hw, 0, hd - 0.25f, -hw + 0.25f, ht + 1, hd); boxc(0xd0b040, hw - 0.25f, 0, hd - 0.25f, hw, ht + 1, hd);
    } else if (d->defense) {
        boxc(0x606468, -hw, 0, -hd, hw, 0.8f, hd);
        boxc(shade(tc, 0.8f), -hw * 0.6f, 0.8f, -hd * 0.6f, hw * 0.6f, 1.8f, hd * 0.6f);
        glEnd(); glPushMatrix(); glTranslatef(0, 1.8f, 0); glRotatef(e->hd * 57.2958f, 0, 1, 0); glBegin(GL_QUADS);
        boxc(0x303030, -0.15f, 0, 0, 0.15f, 0.3f, hd + 1.2f);
        if (d->weapon == W_PATRIOT || d->weapon == W_STINGER) boxc(0x404850, -0.6f, 0.1f, -0.5f, 0.6f, 0.9f, 0.9f);
        glEnd(); glPopMatrix(); glBegin(GL_QUADS);
    } else {
        boxc(shade(base, 0.7f), -hw - 0.2f, 0, -hd - 0.2f, hw + 0.2f, 0.3f, hd + 0.2f);
        boxc(base, -hw, 0.3f, -hd, hw, ht * 0.8f, hd);
        boxc(shade(tc, 0.9f), -hw * 0.9f, ht * 0.8f, -hd * 0.9f, hw * 0.9f, ht * 0.8f + 0.35f, hd * 0.9f);
        if (d->cc) { boxc(shade(base, 0.9f), -hw * 0.5f, ht * 0.8f + 0.35f, -hd * 0.5f, hw * 0.5f, ht * 1.1f, hd * 0.5f); boxc(tc, -0.1f, ht * 1.1f, -0.1f, 0.1f, ht * 1.1f + 2.2f, 0.1f); boxc(tc, 0.1f, ht * 1.1f + 1.4f, -0.1f, 1.4f, ht * 1.1f + 2.2f, 0.1f); }
        else if (d->power > 0) { boxc(0x3a5a70, -hw * 0.5f, ht * 0.8f, -hd * 0.5f, hw * 0.5f, ht * 1.5f, hd * 0.5f); boxc(0x60d0ff, -hw * 0.3f, ht * 1.5f, -hd * 0.3f, hw * 0.3f, ht * 1.6f, hd * 0.3f); }
        else if (d->airfield) { boxc(0x44484c, -hw * 0.9f, 0.32f, -hd * 0.1f, hw * 0.9f, 0.4f, hd * 0.9f); boxc(0xe0e0e0, -0.2f, 0.4f, -hd * 0.1f, 0.2f, 0.45f, hd * 0.9f); }
        else if (d->superweapon >= 0) { boxc(0x404850, -hw * 0.5f, ht * 0.8f, -hd * 0.5f, hw * 0.5f, ht * 1.8f, hd * 0.5f); if (e->sw_ready) boxc(0xff4040, -0.4f, ht * 1.8f, -0.4f, 0.4f, ht * 1.8f + 1.4f, 0.4f); else boxc(0x808890, -0.3f, ht * 1.8f, -0.3f, 0.3f, ht * 1.8f + 0.8f, 0.3f); }
        else if (d->nprod) { boxc(shade(base, 0.85f), -hw * 0.6f, ht * 0.8f + 0.35f, -hd * 0.6f, hw * 0.6f, ht * 1.0f, hd * 0.6f); boxc(0x303438, -hw * 0.5f, 0.3f, hd - 0.1f, hw * 0.5f, ht * 0.5f, hd + 0.05f); }
        else if (d->dropoff) { boxc(0xb8a050, -hw * 0.5f, ht * 0.8f, -hd * 0.5f, hw * 0.5f, ht * 1.1f, hd * 0.5f); }
        else if (d->income) { boxc(0x602a2a, -hw * 0.5f, ht * 0.8f, -hd * 0.5f, hw * 0.5f, ht * 1.2f, hd * 0.5f); }
    }
    glEnd();
    glPopMatrix();
}
static void draw_other(const Ent *e)
{
    glPushMatrix(); glTranslatef(e->x, e->y, e->z); glBegin(GL_QUADS);
    if (e->type == E_PILE && pak_dir && kit_find("car_box") >= 0) {
        glEnd(); glPopMatrix();
        int shown = clampi((int)(e->amount / 30000.0f * 18) + 1, 3, 18), kb = kit_find("car_box"), n = 0;
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) for (int k = 0; k < 2; k++, n++) if (n < shown) kit_draw(kb, 2.0f, 0, 0, e->x - 2.4f + i * 2.4f, e->y + 0.2f + k * 2.0f, e->z - 2.4f + j * 2.4f, ((n * 37) % 11 - 5) * 0.04f, -1, 0, 0, 0xffffff);
        return;
    }
    if (e->type == E_PILE) {
        float k = clampf(e->amount / 30000.0f, 0.2f, 1.0f);
        for (int i = 0; i < 6; i++) { float a = i * 1.0472f; boxc(0xc8a838, cosf(a) * 1.4f - 0.9f, 0, sinf(a) * 1.4f - 0.9f, cosf(a) * 1.4f + 0.9f, 0.8f + k * 1.3f, sinf(a) * 1.4f + 0.9f); }
        boxc(0xe8c848, -1.1f, 0, -1.1f, 1.1f, 1.0f + k * 1.8f, 1.1f);
    } else {
        boxc(0x585858, -2.3f, 0, -2.3f, 2.3f, 0.5f, 2.3f); boxc(0x303030, -0.8f, 0.5f, -0.8f, 0.8f, 3.6f, 0.8f);
        boxc(e->player >= 0 ? shade(team_color(e), 1.0f) : 0xe0e0e0, 0.8f, 2.6f, -0.1f, 1.8f, 3.4f, 0.1f);
        boxc(0x202020, -1.6f, 3.2f, -0.2f, 1.6f, 3.5f, 0.2f);
    }
    glEnd(); glPopMatrix();
}
static void draw_entities(void)
{
    for (int i = 0; i < MAXE; i++) {
        const Ent *e = &E[i]; if (!e->alive || !ent_visible(e)) continue;
        float d = dist2d(e->x, e->z, cam_x, cam_z);
        if (d > cam_dist * 2.6f + 40) continue;
        if (e->type == E_UNIT) draw_unit(e);
        else if (e->type == E_BLD) draw_building(e);
        else draw_other(e);
    }
}
static void draw_selection_rings(void)
{
    for (int k = 0; k < nsel; k++) {
        const Ent *e = &E[selected[k]]; if (!e->alive) continue;
        float r = e->type == E_BLD ? e->rad * 1.15f : e->rad * 1.4f + 0.3f, y = gheight(e->x, e->z) + 0.15f;
        glBegin(GL_QUADS);
        glColor3f(0.3f, 1, 0.4f);
        for (int s = 0; s < 16; s++) {
            float a0 = s * 0.3927f, a1 = a0 + 0.3927f, c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1), t = 0.18f;
            quad(e->x + c0 * r, y, e->z + s0 * r, e->x + c1 * r, y, e->z + s1 * r, e->x + c1 * (r + t), y, e->z + s1 * (r + t), e->x + c0 * (r + t), y, e->z + s0 * (r + t));
        }
        glEnd();
    }
}
static void draw_effects(float t)
{
    glBegin(GL_QUADS);
    for (int i = 0; i < MAXPR; i++) if (pr[i].active) {
        const Proj *p = &pr[i];
        if (p->type == 1) { float d = 0.06f; glColor3f(1, 0.95f, 0.5f); quad(p->x, p->y, p->z, p->tx, p->ty, p->tz, p->tx + d, p->ty, p->tz, p->x + d, p->y, p->z); }
        else boxc(p->proj == PJ_SHELL ? 0xffd070 : 0xe0e0e0, p->x - 0.2f, p->y - 0.2f, p->z - 0.2f, p->x + 0.2f, p->y + 0.2f, p->z + 0.2f);
    }
    for (int i = 0; i < MAXFX; i++) if (fxs[i].active) {
        const Fx *f = &fxs[i];
        float k = f->t / f->life;
        if (f->kind == 0) { float s = f->size * (0.4f + k * 0.8f); unsigned int c = k < 0.5f ? f->c : shade(f->c, 0.5f); boxc(c, f->x - s, f->y - s * 0.4f, f->z - s, f->x + s, f->y + s, f->z + s); }
        else if (f->kind == 1) { float s = f->size; boxc(0x181818, f->x - s, gheight(f->x, f->z), f->z - s, f->x + s, gheight(f->x, f->z) + s * 0.4f, f->z + s); }
        else if (f->kind == 2) { float s = f->size * 0.3f; boxc(f->c, f->x - s, f->y - s, f->z - s, f->x + s, f->y + s, f->z + s); }
        else if (f->kind == 3 || f->kind == 5) { float s = f->size * (0.5f + k); boxc(shade(f->c, 1 - k * 0.6f), f->x - s * 0.5f, f->y + k * 2, f->z - s * 0.5f, f->x + s * 0.5f, f->y + k * 2 + s, f->z + s * 0.5f); }
    }
    /* strikes in the air: planes, ion beam, nuke missile */
    for (int i = 0; i < MAXSTRIKE; i++) if (strikes[i].active) {
        const Strike *s = &strikes[i];
        if (s->kind == 5 && s->t > 3.0f) boxc(0xa0d8ff, s->x - 2.5f, gheight(s->x, s->z), s->z - 2.5f, s->x + 2.5f, gheight(s->x, s->z) + 200, s->z + 2.5f);
        else if (s->kind == 5) boxc(0x60a0ff, s->x - 0.5f, gheight(s->x, s->z), s->z - 0.5f, s->x + 0.5f, gheight(s->x, s->z) + 1.5f + s->t * 10, s->z + 0.5f);
        if (s->kind == 6) { float h = 120 - s->t * 20; if (h < 0) h = 0; boxc(0xe8e8e8, s->x - 0.6f, gheight(s->x, s->z) + h, s->z - 0.6f, s->x + 0.6f, gheight(s->x, s->z) + h + 5, s->z + 0.6f); }
        if (s->kind == 2 || s->kind == 3) {
            float u = s->t / 4.0f; float px = s->x + s->dx * (u - 0.5f) * 200, pz = s->z + s->dz * (u - 0.5f) * 200;
            if (u >= 0 && u <= 1) boxc(0x707880, px - 1.5f, gheight(px, pz) + 30, pz - 1.5f, px + 1.5f, gheight(px, pz) + 31.5f, pz + 1.5f);
        }
    }
    glEnd();
    (void)t;
}
static void draw_zone_marks(void)
{
    glBegin(GL_QUADS);
    for (int i = 0; i < MAXZONE; i++) if (zones[i].active) {
        const Zone *z = &zones[i]; float y = gheight(z->x, z->z) + 0.1f, r = z->r;
        glColor3f(z->kind == 1 ? 0.4f : 0.9f, z->kind == 1 ? 0.8f : 0.3f, 0.1f);
        for (int s = 0; s < 24; s++) { float a0 = s * 0.2618f, a1 = a0 + 0.2618f; quad(z->x + cosf(a0) * r, y, z->z + sinf(a0) * r, z->x + cosf(a1) * r, y, z->z + sinf(a1) * r, z->x + cosf(a1) * (r - 0.3f), y, z->z + sinf(a1) * (r - 0.3f), z->x + cosf(a0) * (r - 0.3f), y, z->z + sinf(a0) * (r - 0.3f)); }
    }
    glEnd();
}

/* ---------------------------------------------------------------- interface state */
enum { ST_TITLE, ST_PLAY };
static int state = ST_TITLE, menu, mouse_x, mouse_y, show_fps, help_open, show_powers;
static int place_def = -1, tmode, tpower = -1, tbuild = -1;     /* tmode: 1 attack-move, 2 power target, 3 superweapon target */
static int groups[10][64], gcount[10];
static int menu_faction, menu_opp = 1, menu_diff = 1, menu_seed;
static float fps_val;
static int last_click_ent = -1; static float last_click_t;
static int drag_active, drag_x0, drag_y0;
static float hov_wx, hov_wz; static int hov_ok;
static unsigned int mini_img[128 * 128];
static float mini_t;

static void text(BgxCanvas *c, int x, int y, const char *s, unsigned int color) { bgx_text_shadow(c, x, y, s, color, ui); }
static int tw(const char *s) { return bgx_text_width(s, ui); }
static int lh(void) { return 18 * ui; }
static int tbh(void) { return 20 * ui; }
static int panel_h(void) { return 110 * ui; }
static int mini_size(void) { return 100 * ui; }
static int hit(int x, int y, int w, int h) { return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h; }
static int button(BgxCanvas *c, int x, int y, int w, int h, const char *label, unsigned int col, int active, int lclick)
{
    int over = hit(x, y, w, h);
    bgx_fill(c, x, y, w, h, active ? 0xffffff : 0x101418);
    bgx_fill(c, x + 1, y + 1, w - 2, h - 2, over ? col + 0x303030 : col);
    text(c, x + (w - tw(label)) / 2, y + (h - 16 * ui) / 2, label, 0xffffff);
    return lclick && over;
}
static int over_ui(int mx, int my)
{
    if (state != ST_PLAY) return 1;
    if (menu || help_open) return 1;
    if (my < tbh()) return 1;
    if (my >= view_h - panel_h()) return 1;
    if (show_powers && mx >= view_w - 230 * ui && my < tbh() + 200 * ui) return 1;
    return 0;
}
static void sel_clear(void) { nsel = 0; }
static void sel_add(int i) { if (nsel < MAXE && !is_sel(i)) selected[nsel++] = i; }
static void sel_prune(void) { int k = 0; for (int i = 0; i < nsel; i++) if (E[selected[i]].alive) selected[k++] = selected[i]; nsel = k; }
static int sel_has_dozer(void) { for (int i = 0; i < nsel; i++) if (E[selected[i]].type == E_UNIT && udef[E[selected[i]].def].dozer && E[selected[i]].player == local_pl) return selected[i]; return -1; }
static int sel_building(void) { if (nsel == 1 && E[selected[0]].type == E_BLD && E[selected[0]].player == local_pl) return selected[0]; return -1; }

/* the entity under the cursor (screen proximity), or -1 */
static int ent_at(int mx, int my, int only_units)
{
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < MAXE; i++) {
        const Ent *e = &E[i]; if (!e->alive || !ent_visible(e)) continue;
        if (only_units && e->type != E_UNIT) continue;
        int sx, sy; if (!project(e->x, e->y + (e->type == E_BLD ? 2 : 1), e->z, &sx, &sy)) continue;
        int sx2, sy2; project(e->x + e->rad, e->y + 1, e->z, &sx2, &sy2);
        float pr_ = fmaxf_(10.0f * ui, fabsf((float)(sx2 - sx)) * (e->type == E_BLD ? 1.3f : 1.0f) + 4);
        float dx = (float)(mx - sx), dy = (float)(my - sy), d = sqrtf(dx * dx + dy * dy);
        if (d < pr_ && d < bd) { bd = d; best = i; }
    }
    return best;
}

/* ---------------------------------------------------------------- HUD */
static void draw_minimap(BgxCanvas *c)
{
    int s = mini_size(), x0 = 6, y0 = view_h - panel_h() + (panel_h() - s) / 2;
    mini_t -= 0.0f;
    for (int j = 0; j < 100; j++) for (int i = 0; i < 100; i++) {
        int cx = i * GN / 100, cz = j * GN / 100;
        float h = H[cz][cx];
        int g = clampi((int)(100 + h * 14), 40, 230);
        unsigned int col = (unsigned)(g * 90 / 100 << 16 | g << 8 | g * 55 / 100);
        if (blk[cz][cx] == 1) col = 0x305830;
        if (!fog_seen[cz][cx] && !reveal_all) col = 0x080808; else if (!fog_vis[cz][cx] && !reveal_all) col = (col >> 1) & 0x7f7f7f;
        mini_img[j * 100 + i] = 0xff000000u | col;
    }
    for (int i = 0; i < MAXE; i++) {
        const Ent *e = &E[i]; if (!e->alive || !ent_visible(e)) continue;
        int mx = (int)(e->x / MAPSZ * 100), mz = (int)(e->z / MAPSZ * 100);
        unsigned int col = e->player >= 0 ? pl[e->player].color : e->type == E_PILE ? 0xe8c848 : 0xffffff;
        int sz = e->type == E_BLD ? 2 : 1;
        for (int a = 0; a < sz; a++) for (int b = 0; b < sz; b++) { int px = mx + a, pz = mz + b; if (px >= 0 && pz >= 0 && px < 100 && pz < 100) mini_img[pz * 100 + px] = 0xff000000u | col; }
    }
    bgx_fill(c, x0 - 2, y0 - 2, s + 4, s + 4, 0x303840);
    bgx_image(c, x0, y0, mini_img, 100, 100, ui);
    int vx = x0 + (int)(cam_x / MAPSZ * s), vz = y0 + (int)(cam_z / MAPSZ * s), r = (int)(cam_dist * 0.5f / MAPSZ * s) + 2;
    bgx_fill(c, vx - r, vz - r, r * 2, 1, 0xffffff); bgx_fill(c, vx - r, vz + r, r * 2, 1, 0xffffff); bgx_fill(c, vx - r, vz - r, 1, r * 2, 0xffffff); bgx_fill(c, vx + r, vz - r, 1, r * 2 + 1, 0xffffff);
}
static const char *kind_name(const Ent *e)
{
    if (e->type != E_UNIT) return "";
    return e->kind == K_INF ? "пехота" : e->kind == K_VEH ? "техника" : e->kind == K_HELI ? "вертолёт" : "самолёт";
}
static void draw_hud(BgxCanvas *c, int lclick, int *consumed)
{
    char t[160];
    int l = lh(), bar = tbh(), ph = panel_h();
    Player *me = &pl[local_pl];
    /* top bar */
    bgx_fill(c, 0, 0, view_w, bar, 0x1c2128);
    msg(t, sizeof(t), "$%m", me->money); text(c, 6, 2 * ui, t, 0x80ff80);
    int x = 6 + tw(t) + 14 * ui;
    int low = low_power(local_pl);
    if (me->faction == F_GLA) msg(t, sizeof(t), "Энергия: не нужна"); else msg(t, sizeof(t), "Энергия %d/%d", me->power_prod, me->power_use);
    text(c, x, 2 * ui, t, low ? 0xff5050 : 0xffe060); x += tw(t) + 14 * ui;
    static const char *rank_name[5] = {"Рядовой", "Капитан", "Полковник", "Генерал", "Маршал"};
    msg(t, sizeof(t), "Ранг: %s  очки %d", rank_name[clampi(me->rank - 1, 0, 4)], me->points); text(c, x, 2 * ui, t, 0xc0c0ff); x += tw(t) + 14 * ui;
    int sec = (int)game_time; msg(t, sizeof(t), "%d:%d%d", sec / 60, sec % 60 / 10, sec % 10);
    if (game_time < peace_time) { char t2[40]; int left = (int)(peace_time - game_time); msg(t2, sizeof(t2), "  перемирие %d:%d%d", left / 60, left % 60 / 10, left % 10); int n = slen(t); memcpy(t + n, t2, slen(t2) + 1); }
    text(c, view_w - tw(t) - 8 * ui, 2 * ui, t, 0xffffff);
    /* bottom panel */
    int py = view_h - ph;
    bgx_fill(c, 0, py, view_w, ph, 0x141820);
    draw_minimap(c);
    int mx0 = mini_size() + 16, cmdx = mx0, cw = 128 * ui, chh = 30 * ui;
    int b = sel_building(), dz = sel_has_dozer();
    if (b >= 0 && E[b].built) {                                    /* production building */
        const BuildingDef *d = &bdef[E[b].def];
        msg(t, sizeof(t), "%s  (%d/%d)", d->name, (int)E[b].hp, (int)E[b].maxhp); text(c, cmdx, py + 4, t, 0xffffff);
        for (int k = 0; k < d->nprod; k++) {
            const UnitDef *u = &udef[d->prod[k]];
            msg(t, sizeof(t), "%s $%d", u->name, u->cost);
            const char *why = can_queue(&E[b], d->prod[k]);
            int bx = cmdx + (k % 3) * (cw + 4), by = py + 4 + l + (k / 3) * (chh + 3);
            if (button(c, bx, by, cw, chh, t, why ? 0x403030 : 0x2a4a6a, 0, lclick)) { *consumed = 1; if (!why) { enqueue(&E[b], d->prod[k]); sfx(SD_CLICK, -1, -1); } else { news_add(why); sfx(SD_ERR, -1, -1); } }
            if (hit(bx, by, cw, chh)) { text(c, view_w - 330 * ui, py + 4, u->desc, 0xc0c0c0); }
        }
        int qx = cmdx + 3 * (cw + 4) + 8;
        for (int k = 0; k < E[b].nq; k++) {
            msg(t, sizeof(t), "%d. %s%s", k + 1, udef[E[b].q[k]].name, k == 0 ? "" : "");
            if (k == 0) { int pct = (int)(E[b].qt / udef[E[b].q[0]].time * 100); char t2[24]; msg(t2, sizeof(t2), " %d%%", pct); int n = slen(t); memcpy(t + n, t2, slen(t2) + 1); }
            if (button(c, qx, py + 4 + l + k * (lh() - 2), 190 * ui, lh() - 3, t, 0x2a2a30, 0, lclick)) { *consumed = 1; dequeue(&E[b], k); sfx(SD_CLICK, -1, -1); }
            if (k >= 3) break;
        }
        if (d->superweapon >= 0) {
            if (E[b].sw_ready) { if (button(c, qx, py + ph - 34 * ui, 190 * ui, 28 * ui, "ЗАПУСК!", 0xa02020, 0, lclick)) { *consumed = 1; tmode = 3; tbuild = b; } }
            else { msg(t, sizeof(t), "%s: %d%%", sdef[d->superweapon].name, (int)(E[b].sw_charge / sdef[d->superweapon].charge * 100)); text(c, qx, py + ph - 24 * ui, t, 0xffc060); }
        }
    } else if (dz >= 0) {                                          /* dozer: the build menu */
        text(c, cmdx, py + 4, "Строительство (выберите здание, затем место):", 0xffffff);
        const FactionDef *f = &fdef[me->faction];
        for (int k = 0; k < f->nbuild; k++) {
            int bd = f->build[k]; const BuildingDef *d = &bdef[bd];
            const char *why = can_build(local_pl, bd);
            msg(t, sizeof(t), "%s $%d", d->name, d->cost);
            int bx = cmdx + (k % 4) * (cw + 4), by = py + 4 + l + (k / 4) * (chh + 3);
            if (button(c, bx, by, cw, chh, t, why ? 0x403030 : 0x2a6a4a, place_def == bd, lclick)) {
                *consumed = 1;
                if (!why) { place_def = bd; tmode = 0; sfx(SD_CLICK, -1, -1); } else { char m2[96]; msg(m2, sizeof(m2), "Требуется: %s", why); news_add(same(why, "Недостаточно средств") ? why : m2); sfx(SD_ERR, -1, -1); }
            }
            if (hit(bx, by, cw, chh)) { text(c, view_w - 330 * ui, py + 4, d->desc, 0xc0c0c0); if (d->power) { msg(t, sizeof(t), "Энергия: %d", d->power); text(c, view_w - 330 * ui, py + 4 + l, t, 0xffe060); } }
        }
    } else if (nsel > 0) {                                         /* units */
        int cnt = 0; for (int i = 0; i < nsel; i++) if (E[selected[i]].alive) cnt++;
        Ent *e = &E[selected[0]];
        msg(t, sizeof(t), "%s%s", ent_name(e), cnt > 1 ? "  (группа)" : ""); text(c, cmdx, py + 4, t, 0xffffff);
        if (e->type == E_UNIT) {
            msg(t, sizeof(t), "Здоровье %d/%d  %s", (int)e->hp, (int)e->maxhp, e->vet ? (e->vet == 1 ? "Ветеран" : e->vet == 2 ? "Элита" : "Герой") : kind_name(e)); text(c, cmdx, py + 4 + l, t, 0xc0ffc0);
            if (udef[e->def].w[0] >= 0) { msg(t, sizeof(t), "Урон %d, дальность %d", (int)wdef[udef[e->def].w[0]].dmg, (int)wdef[udef[e->def].w[0]].range); text(c, cmdx, py + 4 + 2 * l, t, 0xc0c0c0); }
            if (udef[e->def].harvester) { msg(t, sizeof(t), "Груз %d/%d", (int)e->cargo, udef[e->def].harvester); text(c, cmdx, py + 4 + 2 * l, t, 0xe8c848); }
            text(c, cmdx, py + 4 + 3 * l, udef[e->def].desc, 0x9098a0);
            text(c, cmdx, py + 4 + 4 * l, "ПКМ - приказ, A - атака с ходу, S - стоп", 0x707880);
        } else if (e->type == E_BLD) {
            msg(t, sizeof(t), "Здоровье %d/%d%s", (int)e->hp, (int)e->maxhp, e->built ? "" : "  (строится)"); text(c, cmdx, py + 4 + l, t, 0xc0ffc0);
            text(c, cmdx, py + 4 + 2 * l, bdef[e->def].desc, 0x9098a0);
            if (e->player == local_pl && button(c, cmdx, py + ph - 30 * ui, 110 * ui, 26 * ui, "Продать (Del)", 0x6a3a2a, 0, lclick)) { *consumed = 1; e->selling = 1; }
        }
    } else {
        text(c, cmdx, py + 4, "Выберите бульдозер для строительства или здание для производства.", 0x9098a0);
        text(c, cmdx, py + 4 + l, "Сначала постройте реактор, затем казармы и центр снабжения.", 0x707880);
    }
    /* powers panel */
    if (button(c, view_w - 100 * ui, py - 24 * ui, 96 * ui, 22 * ui, show_powers ? "Закрыть" : "Генерал (G)", 0x4a3a6a, 0, lclick)) { *consumed = 1; show_powers = !show_powers; }
    if (show_powers) {
        int px = view_w - 230 * ui, pw0 = 226 * ui, y = bar + 2;
        bgx_fill(c, px, y, pw0, 200 * ui, 0x10141a);
        msg(t, sizeof(t), "Очки генерала: %d", me->points); text(c, px + 6, y + 4, t, 0xffe060); y += l + 6;
        for (int k = 0; k < 3; k++) {
            int pw = fdef[me->faction].powers[k]; const PowerDef *d = &pdef[pw];
            if (!me->unlocked[pw]) {
                msg(t, sizeof(t), "Открыть: %s%s", d->name, pw == PW_ARTILLERY ? " (ранг 3)" : "");
                if (button(c, px + 4, y, pw0 - 8, 26 * ui, t, me->points > 0 ? 0x5a4a2a : 0x2a2a30, 0, lclick)) { *consumed = 1; if (power_unlock(local_pl, pw)) sfx(SD_READY, -1, -1); else { news_add("Нужны очки генерала или ранг"); sfx(SD_ERR, -1, -1); } }
            } else {
                if (me->power_cd[pw] > 0) msg(t, sizeof(t), "%s %ds", d->name, (int)me->power_cd[pw]); else msg(t, sizeof(t), "%s", d->name);
                if (button(c, px + 4, y, pw0 - 8, 26 * ui, t, me->power_cd[pw] > 0 ? 0x2a2a30 : 0x2a6a3a, tpower == pw, lclick)) {
                    *consumed = 1;
                    if (me->power_cd[pw] <= 0) { if (d->target) { tmode = 2; tpower = pw; place_def = -1; } else { power_execute(local_pl, pw, 0, 0); } }
                }
            }
            if (hit(px + 4, y, pw0 - 8, 26 * ui)) text(c, px + 6, y + 28 * ui + 4, d->desc, 0xa0a8b0);
            y += 30 * ui; if (hit(px + 4, y - 30 * ui, pw0 - 8, 26 * ui)) y += l;
        }
    }
    /* enemy superweapons that everyone sees */
    int sy = bar + 4;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && bdef[E[i].def].superweapon >= 0 && E[i].built) {
        int sw = bdef[E[i].def].superweapon; float left = sdef[sw].charge - E[i].sw_charge;
        if (E[i].sw_ready) msg(t, sizeof(t), "%s: ГОТОВО (%s)", sdef[sw].name, pl[E[i].player].name); else msg(t, sizeof(t), "%s: %d:%d%d (%s)", sdef[sw].name, (int)left / 60, (int)left % 60 / 10, (int)left % 10, pl[E[i].player].name);
        if (E[i].player == local_pl && E[i].sw_ready) {
            if (button(c, 4, sy, tw(t) + 12, 20 * ui, t, 0xa02020, 0, lclick)) { *consumed = 1; tmode = 3; tbuild = i; }
        } else text(c, 6, sy + 2, t, E[i].player == local_pl ? 0x80ff80 : E[i].sw_ready ? 0xff5050 : 0xffc060);
        sy += 22 * ui;
    }
    /* news */
    int ny = py - 6 - l;
    for (int i = news_n - 1; i >= 0; i--) { if (news_age[i] > 12) continue; text(c, 8, ny, news[i], news_age[i] > 9 ? 0x909090 : 0xffffff); ny -= l; }
    if (tmode == 1) text(c, view_w / 2 - 100 * ui, bar + 6, "Атака с ходу: выберите цель (ЛКМ)", 0xff9060);
    if (tmode == 2) { msg(t, sizeof(t), "%s: выберите цель (ЛКМ), Esc - отмена", pdef[tpower].name); text(c, view_w / 2 - tw(t) / 2, bar + 6, t, 0xff9060); }
    if (tmode == 3) text(c, view_w / 2 - 130 * ui, bar + 6, "Супероружие: выберите цель (ЛКМ), Esc - отмена", 0xff6060);
    if (place_def >= 0) { msg(t, sizeof(t), "Размещение: %s (ЛКМ - построить, ПКМ - отмена)", bdef[place_def].name); text(c, view_w / 2 - tw(t) / 2, bar + 6, t, 0x80ff80); }
    if (show_fps) { msg(t, sizeof(t), "%d fps", (int)fps_val); text(c, view_w - tw(t) - 6, bar + 2, t, 0xffff80); }
    /* health bars and selection overlays */
    for (int i = 0; i < MAXE; i++) {
        const Ent *e = &E[i]; if (!e->alive || !ent_visible(e) || e->type == E_PILE) continue;
        if (!(is_sel(i) || e->hit_t > 0 || (e->type == E_BLD && !e->built))) continue;
        int sx, sy2; if (!project(e->x, e->y + (e->type == E_BLD ? 6 : 2.5f), e->z, &sx, &sy2)) continue;
        int w = (e->type == E_BLD ? 40 : 20) * ui; float f = clampf(e->hp / e->maxhp, 0, 1);
        bgx_fill(c, sx - w / 2, sy2, w, 3 * ui, 0x300000); bgx_fill(c, sx - w / 2, sy2, (int)(w * f), 3 * ui, f > 0.5f ? 0x40d040 : f > 0.25f ? 0xe0c030 : 0xe03030);
        if (e->type == E_UNIT && e->vet) text(c, sx + w / 2 + 2, sy2 - 4, e->vet == 1 ? "*" : e->vet == 2 ? "**" : "***", 0xffe060);
    }
    for (int i = 0; i < MAXFX; i++) if (fxs[i].active && fxs[i].kind == 4 && fxs[i].size > 0) { int sx, sy2; if (project(fxs[i].x, fxs[i].y + fxs[i].t * 3, fxs[i].z, &sx, &sy2)) { msg(t, sizeof(t), "+$%d", (int)fxs[i].size); text(c, sx - 16, sy2, t, 0x60ff60); } }
    if (drag_active) {
        int x0 = drag_x0 < mouse_x ? drag_x0 : mouse_x, x1 = drag_x0 < mouse_x ? mouse_x : drag_x0, y0 = drag_y0 < mouse_y ? drag_y0 : mouse_y, y1 = drag_y0 < mouse_y ? mouse_y : drag_y0;
        bgx_fill(c, x0, y0, x1 - x0, 1, 0x60ff60); bgx_fill(c, x0, y1, x1 - x0, 1, 0x60ff60); bgx_fill(c, x0, y0, 1, y1 - y0, 0x60ff60); bgx_fill(c, x1, y0, 1, y1 - y0 + 1, 0x60ff60);
    }
}

static void draw_menu(BgxCanvas *c, int lclick, int *start_game, int *quit)
{
    int w = 420 * ui, bh = 28 * ui, x = view_w / 2 - w / 2, y = view_h / 2 - 150 * ui, l = lh();
    bgx_fill(c, x - 10, y - 14, w + 20, 320 * ui, 0x0c1016);
    const char *title = state == ST_TITLE ? "GENERALS" : game_over ? (game_won ? "ПОБЕДА!" : "ПОРАЖЕНИЕ") : "ПАУЗА";
    text(c, view_w / 2 - tw(title) / 2, y, title, state == ST_TITLE ? 0xffd060 : game_over ? (game_won ? 0x80ff80 : 0xff6060) : 0xffffff); y += l + 8;
    if (state == ST_TITLE) {
        text(c, x, y, "Выберите армию:", 0xc0c0c0); y += l;
        for (int f = 0; f < 3; f++) {
            unsigned int col = f == 0 ? 0x2a4a8a : f == 1 ? 0x8a2a2a : 0x3a6a2a;
            if (button(c, x + f * (w / 3), y, w / 3 - 4, bh, fdef[f].name, col, menu_faction == f, lclick)) menu_faction = f;
        }
        y += bh + 8; text(c, x, y, "Противники ИИ:", 0xc0c0c0); y += l;
        for (int n = 1; n <= 3; n++) { char t[8]; msg(t, sizeof(t), "%d", n); if (button(c, x + (n - 1) * (w / 3), y, w / 3 - 4, bh, t, 0x2a3a4a, menu_opp == n, lclick)) menu_opp = n; }
        y += bh + 8; text(c, x, y, "Сложность ИИ:", 0xc0c0c0); y += l;
        static const char *dn[3] = {"Лёгкая", "Средняя", "Тяжёлая"};
        for (int n = 0; n < 3; n++) if (button(c, x + n * (w / 3), y, w / 3 - 4, bh, dn[n], 0x4a3a2a, menu_diff == n, lclick)) menu_diff = n;
        y += bh + 12;
        if (button(c, x, y, w, bh + 6, "В БОЙ", 0x2a6a3a, 0, lclick)) *start_game = 1;
        y += bh + 12;
        if (button(c, x, y, w, bh, "Справка (F1)", 0x2a3a6a, 0, lclick)) help_open = 1;
        y += bh + 6;
        if (button(c, x, y, w, bh, "Выход", 0x6a3a2a, 0, lclick)) *quit = 1;
    } else {
        if (!game_over && button(c, x, y, w, bh, "Продолжить", 0x2a6a3a, 0, lclick)) menu = 0;
        y += bh + 6;
        if (button(c, x, y, w, bh, "Справка (F1)", 0x2a3a6a, 0, lclick)) help_open = 1;
        y += bh + 6;
        if (button(c, x, y, w, bh, "В главное меню", 0x6a3a2a, 0, lclick)) { state = ST_TITLE; menu = 1; game_over = 0; }
        if (game_over) { y += bh + 6; char t[96]; msg(t, sizeof(t), "Построено %d, уничтожено %d, потеряно %d, добыто $%d", pl[0].built, pl[0].killed, pl[0].lost, pl[0].earned); text(c, x, y, t, 0xc0c0c0); }
    }
}
static const char *help_lines[] = {
    "Управление", "",
    "ЛКМ / рамка - выбор; двойной клик - все юниты этого типа",
    "ПКМ - приказ: движение, атака, сбор припасов, ремонт, захват",
    "A - атака с ходу, S - стоп, Q - вся армия, E - все такого типа (в бою)",
    "WASD / стрелки / края экрана - камера, колесо - зум, Q E - поворот (камера)",
    "Ctrl+1..9 - запомнить группу, 1..9 - выбрать группу",
    "G - способности генерала, Del - продать здание, Пробел - к тревоге",
    "H - к базе, F1 - справка, F3 - частота кадров, Esc - меню", "",
    "Как играть", "",
    "Выберите бульдозер: внизу появится меню зданий. Постройте реактор,",
    "казармы и центр снабжения, затем завод, аэродром и оборону.",
    "Сборщики (Чинук / грузовик / рабочий) возят припасы. Нехватка энергии",
    "замедляет производство и отключает ПВО и супероружие.", 0,
};
static void draw_help(BgxCanvas *c, int lclick)
{
    int w = 560 * ui, x = view_w / 2 - w / 2, y = 40 * ui, l = lh(), n = 0; while (help_lines[n]) n++;
    bgx_fill(c, x - 10, y - 10, w + 20, (n + 3) * l, 0x0c1016);
    for (int i = 0; i < n; i++) text(c, x, y + i * l, help_lines[i], i == 0 || i == 10 ? 0xffd060 : 0xd0d0d0);
    if (button(c, x, y + n * l + 4, 120 * ui, 24 * ui, "Закрыть", 0x2a3a6a, 0, lclick)) help_open = 0;
}

/* ---------------------------------------------------------------- orders from the mouse */
static void issue_order(int mx, int my, int ctrl)
{
    sel_prune();
    if (!nsel) return;
    float wx, wz; int have = pick_ground(mx, my, &wx, &wz);
    int t = ent_at(mx, my, 0);
    int own_units = 0; for (int i = 0; i < nsel; i++) if (E[selected[i]].type == E_UNIT && E[selected[i]].player == local_pl) own_units++;
    int b = sel_building();
    if (b >= 0 && !own_units) { if (have) { E[b].has_rally = 1; E[b].rx = wx; E[b].rz = wz; } return; }
    if (!own_units) return;
    int n = 0;
    for (int i = 0; i < nsel; i++) {
        Ent *e = &E[selected[i]]; if (e->type != E_UNIT || e->player != local_pl) continue;
        const UnitDef *d = &udef[e->def];
        if (t >= 0 && E[t].alive) {
            Ent *te = &E[t];
            if (te->type == E_PILE && d->harvester) { cmd_harvest(e, t); continue; }
            if (te->type == E_DERRICK && d->capture && te->player != local_pl) { cmd_capture(e, t); continue; }
            if (te->type == E_BLD && te->player == local_pl && d->dozer) { cmd_build(e, t, te->built ? 1 : 0); continue; }
            if (ent_enemy_of(te, local_pl) && d->w[0] >= 0 && !(te->type == E_DERRICK && te->player < 0)) { cmd_attack(e, t); continue; }
        }
        if (!have) continue;
        if (ctrl && d->w[0] >= 0) { cmd_move(e, wx, wz, 1); continue; }
        float ox = (n % 5 - 2) * 2.2f, oz = (n / 5) * 2.2f;
        cmd_move(e, wx + ox, wz + oz, 0); n++;
    }
    sfx(SD_CLICK, -1, -1);
}
static void select_box(int x0, int y0, int x1, int y1, int add)
{
    if (!add) sel_clear();
    int found = 0;
    for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i]; if (!e->alive || e->type != E_UNIT || e->player != local_pl) continue;
        int sx, sy; if (!project(e->x, e->y + 1, e->z, &sx, &sy)) continue;
        if (sx >= x0 && sx <= x1 && sy >= y0 && sy <= y1) { sel_add(i); found = 1; }
    }
    if (!found && !add) for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i]; if (!e->alive || e->type != E_BLD || e->player != local_pl) continue;
        int sx, sy; if (!project(e->x, e->y + 1, e->z, &sx, &sy)) continue;
        if (sx >= x0 && sx <= x1 && sy >= y0 && sy <= y1) { sel_add(i); break; }
    }
}
static void select_same_type(int def, int type, int visible_only)
{
    sel_clear();
    for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i]; if (!e->alive || e->player != local_pl || e->type != type || e->def != def) continue;
        int sx, sy; if (visible_only && (!project(e->x, e->y, e->z, &sx, &sy) || sx < 0 || sx > view_w || sy < 0 || sy > view_h)) continue;
        sel_add(i);
    }
}

static int open_screen(int target_w)
{
    int w = target_w, h = target_w * 10 / 16;
    uint32_t bytes = 0;
#ifdef BREACH_HOST
    unsigned char *memory = plat_gl_memory(&bytes);
#else
    int dw = 640, dh = 400;
    if (!bgx_display(&dw, &dh)) { w = dw < target_w ? dw : target_w; h = (int)((long long)w * dh / dw) & ~1; }
    bytes = 160U << 20;                                   /* the pool of the asset pack comes out of what is granted */
    unsigned char *memory = barnix->memory(&bytes);
#endif
    uint32_t buffers = (uint32_t)w * h * 8;
    uint32_t pool_b = bytes >= (120U << 20) ? (48U << 20) : bytes >= (80U << 20) ? (24U << 20) : 0;
    if (!memory || bytes < buffers + pool_b + (12U << 20)) return -1;
    if (pool_b) { pool = memory + bytes - pool_b; pool_size = pool_b; bytes -= pool_b; }
    unsigned int *color = (unsigned int *)memory;
    float *depth = (float *)(memory + (uint32_t)w * h * 4);
    if (bxgl_context(color, depth, w, h, memory + buffers, bytes - buffers)) return -1;
    return bgx_open(bxgl_canvas(), color, w, h);
}

int main(int argc, const char *const *argv)
{
    int target_w = 800, max_frames = 0, auto_play = 0;
    for (int i = 1; i < argc; i++) {
        if (same(argv[i], "low")) target_w = 560;
        else if (same(argv[i], "mid")) target_w = 800;
        else if (same(argv[i], "high")) target_w = 1024;
        else if (same(argv[i], "auto")) auto_play = 1;
        else if (starts(argv[i], "frames=")) max_frames = number(argv[i] + 7);
        else if (starts(argv[i], "pak=")) { int n = 0; while (argv[i][4 + n] && n < 90) { pak_arg[n] = argv[i][4 + n]; n++; } pak_arg[n] = 0; }
        else return fail("generals [low|mid|high]");
    }
    if (open_screen(target_w)) return fail("generals: this display has no graphics mode or not enough memory");
    BgxCanvas *screen = bxgl_canvas();
    view_w = bxgl_width(); view_h = bxgl_height();
    ui = view_h >= 700 ? 2 : 1;
    rng_state = bgx_millis() | 1; menu_seed = (int)(rng_state & 0xffff);
    snd_init();
#ifdef BREACH_HOST
    if (pak_open(pak_arg[0] ? pak_arg : "build/generals.bpk")) pak_dir = 0;
#else
    if (pak_open("/usr/share/generals/generals.bpk")) pak_dir = 0;
#endif
    glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glViewport(0, 0, view_w, view_h);
    new_match(0, 1, 1, menu_seed);
    reveal_all = 1; cam_dist = 110;
    state = ST_TITLE; menu = 1;
    if (auto_play) {                     /* AI against AI for the test run */
        new_match(0, 1, 2, 7);
        pl[0].ai = 1; peace_time = 0; state = ST_PLAY; menu = 0; reveal_all = 1;
        pl[0].ai_think = 0.5f; pl[0].ai_wave = 30; pl[0].wave_size = 6; pl[0].harv_want = 2; cam_dist = 55;
    }
    mouse_x = view_w / 2; mouse_y = view_h / 2;
    unsigned int last = bgx_millis(), fps_start = last;
    int frame = 0, fps_frames = 0, speed_mult = 1;
    float clock_rot = 0;
    if (auto_play) speed_mult = 4;
    for (;;) {
        unsigned int now = bgx_millis();
        float dt = clampf((now - last) * 0.001f, 0.0005f, 0.12f);
        last = now; fps_frames++;
        if (auto_play) dt = 0.05f;
        if (now - fps_start >= 1000) { fps_val = fps_frames * 1000.0f / (now - fps_start); fps_frames = 0; fps_start = now; }
        BgxEvent e; int k_esc = 0, k_a = 0, k_s = 0, k_g = 0, k_del = 0, k_space = 0, k_h = 0, k_f1 = 0, k_f3 = 0, k_q = 0, k_e = 0, k_num = -1;
        int ctrl_down = bgx_key_held(BGX_KEY_CTRL), shift_down = bgx_key_held(BGX_KEY_SHIFT);
        while (bgx_poll(&e)) if (e.type == BGX_PRESS && !e.repeat) {
            switch (e.code) {
            case BGX_KEY_ESC: k_esc = 1; break; case BGX_KEY_A: k_a = 1; break; case BGX_KEY_S: k_s = 1; break; case 0x22: k_g = 1; break;
            case 0xd3: k_del = 1; break; case BGX_KEY_SPACE: k_space = 1; break; case 0x23: k_h = 1; break; case BGX_KEY_F1: k_f1 = 1; break; case BGX_KEY_F3: k_f3 = 1; break;
            case BGX_KEY_Q: k_q = 1; break; case BGX_KEY_E: k_e = 1; break;
            default: if (e.code >= BGX_KEY_1 && e.code <= BGX_KEY_9) k_num = (int)(e.code - BGX_KEY_1 + 1);
            }
        }
        BgxMouse m; bgx_mouse(&m);
        mouse_x = clampi(mouse_x + m.dx, 0, view_w - 1); mouse_y = clampi(mouse_y + m.dy, 0, view_h - 1);
#ifdef BREACH_HOST
        if (m.pressed) { mouse_x = m.x * view_w / 640; mouse_y = m.y * view_h / 400; }
#endif
        int lclick = (m.pressed & 1) != 0, rclick = (m.pressed & 2) != 0, held = (m.buttons & 1) != 0, lrel = (m.released & 1) != 0;
        for (int i = 0; i < SD_COUNT; i++) if (snd_gap[i] > 0) snd_gap[i] -= dt;
        if (k_f3) show_fps = !show_fps;
        if (k_f1) help_open = !help_open;
        int start_game = 0, quit = 0;
        if (state == ST_PLAY && !menu && !help_open) {
            float gdt = dt * speed_mult;
            for (int s = 0; s < speed_mult; s++) game_tick(dt);
            (void)gdt;
        } else if (state == ST_TITLE) {
            cam_yaw += dt * 0.1f; cam_x = MAPSZ / 2; cam_z = MAPSZ / 2;
            for (int s = 0; s < 1; s++) game_tick(dt);
        }
        clock_rot += dt * 900; if (clock_rot > 360) clock_rot -= 360;
        clock_t_rot = clock_rot;
        if (state == ST_PLAY && !menu && !help_open) {                                   /* camera */
            if (m.wheel) cam_dist = clampf(cam_dist - (m.wheel > 0 ? 6.0f : -6.0f), 22, 150);
            float mv = dt * cam_dist * 1.1f, cy = cosf(cam_yaw), sy = sinf(cam_yaw), dx = 0, dz = 0;
            if (bgx_key_held(BGX_KEY_W) || bgx_key_held(BGX_KEY_UP) || mouse_y == 0) dz -= 1;
            if (bgx_key_held(BGX_KEY_S) && 0) dz += 1;
            if (bgx_key_held(BGX_KEY_DOWN) || (mouse_y >= view_h - 1)) dz += 1;
            if (bgx_key_held(BGX_KEY_D) || bgx_key_held(BGX_KEY_RIGHT) || mouse_x >= view_w - 1) dx += 1;
            if (bgx_key_held(BGX_KEY_LEFT) || mouse_x == 0) dx -= 1;
            cam_x += (dx * cy + dz * sy) * mv; cam_z += (-dx * sy + dz * cy) * mv;
            if (bgx_key_held(BGX_KEY_Z)) cam_yaw -= dt * 1.5f;
            if (bgx_key_held(BGX_KEY_X)) cam_yaw += dt * 1.5f;
            cam_x = clampf(cam_x, 0, MAPSZ); cam_z = clampf(cam_z, 0, MAPSZ);
            if (k_h) { cam_x = pl[local_pl].base_x; cam_z = pl[local_pl].base_z; }
            if (k_space && alert_t > 0) { cam_x = alert_x; cam_z = alert_z; }
        }
        if (state == ST_PLAY) {
            if (k_esc) { if (help_open) help_open = 0; else if (tmode || place_def >= 0) { tmode = 0; place_def = -1; tpower = -1; } else if (show_powers) show_powers = 0; else menu = !menu; }
            if (k_g) show_powers = !show_powers;
        } else if (k_esc) { if (help_open) help_open = 0; else break; }
        glClearColor(0.55f, 0.72f, 0.9f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        set_camera();
        /* the mouse in the world */
        hov_ok = 0;
        if (state == ST_PLAY && !over_ui(mouse_x, mouse_y)) hov_ok = pick_ground(mouse_x, mouse_y, &hov_wx, &hov_wz);
        int consumed = 0;
        draw_terrain(); draw_props(); draw_zone_marks(); draw_entities(); draw_selection_rings(); draw_effects(game_time);
        /* the placement ghost */
        if (state == ST_PLAY && place_def >= 0 && hov_ok) {
            float gx = hov_wx, gz = hov_wz; snap_pos(&gx, &gz, bdef[place_def].sx, bdef[place_def].sz);
            int ok = placement_ok(place_def, gx, gz);
            float y = gheight(gx, gz) + 0.25f, hw = bdef[place_def].sx * CELL * 0.5f, hd = bdef[place_def].sz * CELL * 0.5f;
            glBegin(GL_QUADS); glColor3f(ok ? 0.2f : 0.9f, ok ? 0.9f : 0.2f, 0.2f);
            quad(gx - hw, y, gz - hd, gx - hw, y, gz + hd, gx + hw, y, gz + hd, gx + hw, y, gz - hd);
            glEnd();
        }
        glFinish();
        if (state == ST_PLAY) {
            draw_hud(screen, lclick && !menu && !help_open, &consumed);
            if (menu) draw_menu(screen, lclick, &start_game, &quit);
            if (game_over && !menu) { menu = 1; voice_say(game_won ? "f_mission_completed" : "f_mission_failed"); }
        } else draw_menu(screen, lclick, &start_game, &quit);
        if (help_open) draw_help(screen, lclick);
        /* mouse actions in the world */
        if (state == ST_PLAY && !menu && !help_open) {
            sel_prune();
            int in_world = !over_ui(mouse_x, mouse_y);
            if (k_s) for (int i = 0; i < nsel; i++) if (E[selected[i]].type == E_UNIT && E[selected[i]].player == local_pl) cmd_stop(&E[selected[i]]);
            if (k_a && nsel) { tmode = 1; place_def = -1; }
            if (k_del) { for (int i = 0; i < nsel; i++) if (E[selected[i]].type == E_BLD && E[selected[i]].player == local_pl && E[selected[i]].built && !bdef[E[selected[i]].def].cc) E[selected[i]].selling = 1; }
            if (k_q) { sel_clear(); for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_UNIT && E[i].player == local_pl && is_combat(&E[i])) sel_add(i); }
            if (k_e && nsel && E[selected[0]].type == E_UNIT) select_same_type(E[selected[0]].def, E_UNIT, 0);
            if (k_num > 0 && k_num <= 9) {
                if (ctrl_down) { gcount[k_num] = 0; for (int i = 0; i < nsel && i < 64; i++) groups[k_num][gcount[k_num]++] = selected[i]; }
                else if (gcount[k_num]) { sel_clear(); for (int i = 0; i < gcount[k_num]; i++) if (E[groups[k_num][i]].alive) sel_add(groups[k_num][i]); }
            }
            if (in_world && !consumed) {
                if (lclick) {
                    if (tmode == 2 && hov_ok) { power_execute(local_pl, tpower, hov_wx, hov_wz); tmode = 0; tpower = -1; sfx(SD_READY, -1, -1); }
                    else if (tmode == 3 && hov_ok) { if (superweapon_fire(tbuild, hov_wx, hov_wz)) sfx(SD_ALERT, -1, -1); tmode = 0; }
                    else if (tmode == 1 && hov_ok) {
                        int t = ent_at(mouse_x, mouse_y, 0);
                        for (int i = 0; i < nsel; i++) { Ent *u = &E[selected[i]]; if (u->type != E_UNIT || u->player != local_pl || udef[u->def].w[0] < 0) continue; if (t >= 0 && ent_enemy_of(&E[t], local_pl)) cmd_attack(u, t); else cmd_move(u, hov_wx, hov_wz, 1); }
                        tmode = 0;
                    } else if (place_def >= 0 && hov_ok) {
                        int d = sel_has_dozer();
                        if (place_building(local_pl, place_def, hov_wx, hov_wz, d) >= 0) { sfx(SD_CLICK, -1, -1); if (!shift_down) place_def = -1; } else { news_add("Здесь строить нельзя"); sfx(SD_ERR, -1, -1); }
                    } else { drag_active = 1; drag_x0 = mouse_x; drag_y0 = mouse_y; }
                }
                if (rclick) {
                    if (tmode || place_def >= 0) { tmode = 0; place_def = -1; tpower = -1; }
                    else issue_order(mouse_x, mouse_y, ctrl_down);
                }
            }
            if (drag_active && lrel) {
                int dx = abs(mouse_x - drag_x0), dy = abs(mouse_y - drag_y0);
                if (dx < 5 && dy < 5) {
                    int t = ent_at(mouse_x, mouse_y, 0);
                    if (!shift_down) sel_clear();
                    if (t >= 0) {
                        if (last_click_ent == t && game_time - last_click_t < 0.5f && E[t].type == E_UNIT && E[t].player == local_pl) select_same_type(E[t].def, E_UNIT, 1);
                        else if (E[t].type != E_PILE) sel_add(t);
                        last_click_ent = t; last_click_t = game_time;
                    }
                } else select_box(drag_x0 < mouse_x ? drag_x0 : mouse_x, drag_y0 < mouse_y ? drag_y0 : mouse_y, drag_x0 < mouse_x ? mouse_x : drag_x0, drag_y0 < mouse_y ? mouse_y : drag_y0, shift_down);
                drag_active = 0;
            }
            if (!held) drag_active = drag_active && 0;
            /* the minimap: click to look, right click to send the army */
            int ms = mini_size(), mx0 = 6, my0 = view_h - panel_h() + (panel_h() - ms) / 2;
            if (hit(mx0, my0, ms, ms)) {
                float wx = (mouse_x - mx0) * MAPSZ / ms, wz = (mouse_y - my0) * MAPSZ / ms;
                if (held && !tmode && !drag_active) { cam_x = wx; cam_z = wz; }
                if (rclick && nsel) for (int i = 0; i < nsel; i++) if (E[selected[i]].type == E_UNIT && E[selected[i]].player == local_pl) cmd_move(&E[selected[i]], wx, wz, ctrl_down);
            }
        }
        if (start_game) {
            help_open = 0;
            new_match(menu_faction, menu_opp, menu_diff, (int)(bgx_millis() & 0xffff));
            peace_time = 300; reveal_all = 0; state = ST_PLAY; menu = 0; cam_dist = 60; nsel = 0; place_def = -1; tmode = 0;
            fog_update(); voice_say("go");
        }
        if (quit) break;
        bgx_fill(screen, mouse_x - 5, mouse_y, 11, 1, 0xffffff); bgx_fill(screen, mouse_x, mouse_y - 5, 1, 11, 0xffffff);
        bxgl_swap();
        frame++;
        if (max_frames && frame >= max_frames) break;
    }
#ifdef BREACH_HOST
    {
        char t[200]; int u0 = 0, u1 = 0, b0 = 0, b1 = 0;
        for (int i = 0; i < MAXE; i++) if (E[i].alive) { if (E[i].type == E_UNIT) { if (E[i].player == 0) u0++; else u1++; } else if (E[i].type == E_BLD) { if (E[i].player == 0) b0++; else b1++; } }
        msg(t, sizeof(t), "generals: t %d units %d/%d buildings %d/%d money %d/%d killed %d/%d over %d\n", (int)game_time, u0, u1, b0, b1, pl[0].money, pl[1].money, pl[0].killed, pl[1].killed, game_over);
        write(2, t, slen(t));
    }
#else
    bxgl_close();
    barnix->clear();
#endif
    return 0;
}
