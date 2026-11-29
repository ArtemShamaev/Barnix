/* BS Racing for Barnix: arcade circuit racing with a part-by-part damage model, on the BDK OpenGL.
 * Rewritten in C from the Godot game BS Racing. Start it from the shell: bsracing [low|mid|high]
 * W/Up gas, S/Down brake, A D/Left Right steer, Space handbrake, C camera, R reset, P or Esc pause, F3 fps.
 * Cars: Kenney Car Kit and Starter Kit Racing (CC0). Data: /usr/share/bsracing/bsracing.bpk (make assets-bsracing). */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "command.h"
#include <barnix_opengl.h>
#include <barnix_sound.h>
#include <stdint.h>
#include <stdarg.h>
#ifdef BREACH_HOST
#include <unistd.h>
void *plat_gl_memory(uint32_t *bytes);
#endif
void *memset(void *destination, int value, size_t size);
void *memcpy(void *destination, const void *source, size_t size);

/* ---------------------------------------------------------------- helpers */
static void msg(char *out, int size, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int n = 0;
    for (; *fmt && n < size - 1; fmt++) {
        if (*fmt != '%') { out[n++] = *fmt; continue; }
        fmt++;
        int zero = 0, width = 0, prec = -1;
        if (*fmt == '0') { zero = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + *fmt++ - '0';
        if (*fmt == '.') { fmt++; prec = 0; while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + *fmt++ - '0'; }
        char d[24]; int m = 0;
        if (*fmt == 's') { const char *s = va_arg(ap, const char *); while (*s && n < size - 1) out[n++] = *s++; continue; }
        if (*fmt == 'd') {
            int v = va_arg(ap, int); int neg = v < 0; unsigned u = neg ? (unsigned)-v : (unsigned)v;
            do d[m++] = (char)('0' + u % 10); while (u /= 10);
            if (neg) d[m++] = '-';
            while (m < width && m < 20) d[m++] = zero ? '0' : ' ';
            while (m && n < size - 1) out[n++] = d[--m];
        } else if (*fmt == 'f') {
            double v = va_arg(ap, double); if (prec < 0) prec = 1;
            if (v < 0) { out[n++] = '-'; v = -v; }
            double scale = 1; for (int i = 0; i < prec; i++) scale *= 10;
            unsigned long long all = (unsigned long long)(v * scale + 0.5);
            unsigned long long ip = all / (unsigned long long)scale, fp = all % (unsigned long long)scale;
            char t[24]; int tm = 0; do t[tm++] = (char)('0' + ip % 10); while (ip /= 10);
            int total = tm + (prec ? prec + 1 : 0);
            for (int i = total; i < width && n < size - 1; i++) out[n++] = zero ? '0' : ' ';
            while (tm && n < size - 1) out[n++] = t[--tm];
            if (prec) { out[n++] = '.'; char f[24]; int fm = 0; for (int i = 0; i < prec; i++) { f[fm++] = (char)('0' + fp % 10); fp /= 10; } while (fm && n < size - 1) out[n++] = f[--fm]; }
        }
    }
    out[n] = 0; va_end(ap);
}
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }

#include "bpak.inc"
#include "bsr_sim.inc"
#include "bsr_city.inc"

/* ---------------------------------------------------------------- state */
static BgxCanvas *g_screen;
static int view_w, view_h, ui = 1;
enum { S_MENU, S_GARAGE, S_SETTINGS, S_RACE, S_RESULTS, S_SHOP };
static int ring_mode;
static int screen_state = S_MENU, menu_sel;
typedef struct { int car, track, laps, volume, music, quality, fps, damage; float best[3]; Career career; } Settings;
static Settings cfg = {0, 0, 3, 80, 1, 1, 0, 1, {1e9f, 1e9f, 1e9f}, {300, 1, 0, 0, 0, 0}};
static char cfg_path[140];
static unsigned char key_down[256], key_hit[256];
static int mouse_x, mouse_y, mouse_click, mouse_down;
#define MAXCARS 6
static Car cars[MAXCARS]; static int ncars;
static Car preview; static int preview_type = -1; static float preview_yaw;
static int mode;          /* 0 quick race, 1 time trial, 2 free drive */
static int paused, cam_mode;
static float race_time, countdown, finish_timer, cam_pos[3], repair_timer, game_time;
static int race_state;    /* 0 countdown, 1 go */
static int laps_total;
static V3 pit_pos;
static char toast[64]; static float toast_t; static char repair_line[80];
static const char *const driver_names[6] = {"Rossi", "Kane", "Ivanov", "Sato", "Mueller", "Novak"};
static V3 scen_pos[170]; static float scen_yaw[170], scen_scale[170]; static unsigned char scen_kind[170]; static int nscen;
static Mesh *mesh_tree, *mesh_house, *mesh_cone;
static int have_pack;
static int voice_engine = -1, voice_skid = -1, voice_music = -1; static unsigned int engine_rate;
static Snd *snd_engine, *snd_skid, *snd_music;

static void say(const char *t, float s) { int n = 0; while (t[n] && n < 63) { toast[n] = t[n]; n++; } toast[n] = 0; toast_t = s; }
static void cfg_locate(void)
{
    BarnixDirEntry entry; unsigned int cursor = 0; const char *user = barnix->current_user(); int at = 0; const char *prefix = "/home/";
    while (*prefix) cfg_path[at++] = *prefix++;
    while (*user && at < 100) cfg_path[at++] = *user++;
    cfg_path[at] = 0;
    if (barnix->directory(cfg_path, &cursor, &entry) < 0) at = 0;
    const char *suffix = at ? "/.bsracing" : "/bsracing.cfg";
    while (*suffix) cfg_path[at++] = *suffix++;
    cfg_path[at] = 0;
}
static void cfg_save(void) { Settings s = cfg; barnix->write(cfg_path, (const char *)&s, (int)sizeof s); }
static void cfg_load(void)
{
    Settings s;
    if (barnix->size(cfg_path) == (int)sizeof s && barnix->read(cfg_path, 0, (char *)&s, sizeof s) == (int)sizeof s &&
        s.car >= 0 && s.car < NCAR_TYPES && s.track >= 0 && s.track < 3 && s.laps >= 1 && s.laps <= 10 && s.volume >= 0 && s.volume <= 100) cfg = s;
}

/* ---------------------------------------------------------------- assets */
static void load_assets(void)
{
    car_mesh[0][0] = 0;
    unsigned int size = 0; unsigned char *tbl = pak_load("d/cars.bin", &size);
    char name[48];
    for (int c = 0; c < NCAR_TYPES; c++) for (int p = 0; p < 6; p++) {
        car_part[c][p].has = 0; car_mesh[c][p] = 0;
        if (tbl) {
            const unsigned char *q = tbl + 4 + c * (4 + 6 * 52) + 4 + p * 52;
            car_part[c][p].has = (int)le32(q);
            for (int k = 0; k < 12; k++) car_part[c][p].m[k] = lef(q + 4 + k * 4);
        }
        msg(name, sizeof name, "car%d_%d", c, p);
        if (car_part[c][p].has) { car_mesh[c][p] = mesh_load(name); if (!car_mesh[c][p]) car_part[c][p].has = 0; }
    }
    for (int i = 0; i < CITY_MODELS; i++) { msg(name, sizeof name, "city%d", i); city_mesh[i] = mesh_load(name); }
    mesh_tree = mesh_load("tree"); mesh_house = mesh_load("building"); mesh_cone = mesh_load("cone");
    snd_engine = snd_get("s/engine.bsnd"); snd_skid = snd_get("s/skid.bsnd"); snd_music = snd_get("s/music.bsnd");
}

/* ---------------------------------------------------------------- drawing helpers */
static float eye[3], look[3], view_right[3], view_up[3], view_fwd[3];
static float fog_rgb[3] = {0.52f, 0.70f, 0.90f};
static void set_camera(const float *e, const float *l, float fov, float far)
{
    for (int i = 0; i < 3; i++) { eye[i] = e[i]; look[i] = l[i]; }
    float f[3] = {l[0] - e[0], l[1] - e[1], l[2] - e[2]}; float n = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]); for (int i = 0; i < 3; i++) f[i] /= n;
    float r[3] = {f[1] * 0 - f[2] * 1, f[2] * 0 - f[0] * 0, f[0] * 1 - f[1] * 0};   /* f x up(0,1,0) */
    n = sqrtf(r[0] * r[0] + r[2] * r[2]); if (n < 1e-5f) { r[0] = 1; r[2] = 0; n = 1; } for (int i = 0; i < 3; i++) r[i] /= n;
    float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    for (int i = 0; i < 3; i++) { view_fwd[i] = f[i]; view_right[i] = r[i]; view_up[i] = u[i]; }
    glViewport(0, 0, view_w, view_h);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(fov, (double)view_w / view_h, 0.3, far);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity(); gluLookAt(e[0], e[1], e[2], l[0], l[1], l[2], 0, 1, 0);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDisable(GL_LIGHTING); glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
    glEnable(GL_FOG); glFogi(GL_FOG_MODE, GL_LINEAR); glFogf(GL_FOG_START, far * 0.45f); glFogf(GL_FOG_END, far * 0.97f);
    float fc[4] = {fog_rgb[0], fog_rgb[1], fog_rgb[2], 1}; glFogfv(GL_FOG_COLOR, fc);
}
static void quad3(V3 a, V3 b, V3 c, V3 d)
{
    glVertex3f(a.x, a.y, a.z); glVertex3f(b.x, b.y, b.z); glVertex3f(c.x, c.y, c.z); glVertex3f(d.x, d.y, d.z);
}
static void col3(float r, float g, float b, float k) { glColor3f(clampf(r * k, 0, 1), clampf(g * k, 0, 1), clampf(b * k, 0, 1)); }
static void box_draw(V3 c, V3 s, float r, float g, float b)
{
    float x0 = c.x - s.x, x1 = c.x + s.x, y0 = c.y - s.y, y1 = c.y + s.y, z0 = c.z - s.z, z1 = c.z + s.z;
    glBegin(GL_QUADS);
    col3(r, g, b, 1.0f); quad3(v3(x0, y1, z0), v3(x0, y1, z1), v3(x1, y1, z1), v3(x1, y1, z0));
    col3(r, g, b, 0.75f); quad3(v3(x0, y0, z1), v3(x1, y0, z1), v3(x1, y1, z1), v3(x0, y1, z1)); quad3(v3(x1, y0, z0), v3(x0, y0, z0), v3(x0, y1, z0), v3(x1, y1, z0));
    col3(r, g, b, 0.6f); quad3(v3(x1, y0, z1), v3(x1, y0, z0), v3(x1, y1, z0), v3(x1, y1, z1)); quad3(v3(x0, y0, z0), v3(x0, y0, z1), v3(x0, y1, z1), v3(x0, y1, z0));
    glEnd();
}
static float sun_dir[3] = {0.45f, 0.75f, 0.35f};
static float *part_out;
/* draws one car part: vertices v (the mesh's own, or a dented copy), world matrix, optional per-vertex darkening */
static void part_draw(Mesh *m, const MeshVert *v, const float *W, const unsigned char *dark)
{
    if (!m) return;
    for (unsigned i = 0; i < m->nv; i++) {
        const MeshVert *s = &v[i]; float *o = part_out + i * 6;
        o[0] = W[0] * s->p[0] + W[1] * s->p[1] + W[2] * s->p[2] + W[3]; o[1] = W[4] * s->p[0] + W[5] * s->p[1] + W[6] * s->p[2] + W[7]; o[2] = W[8] * s->p[0] + W[9] * s->p[1] + W[10] * s->p[2] + W[11];
        float nx = W[0] * s->n[0] + W[1] * s->n[1] + W[2] * s->n[2], ny = W[4] * s->n[0] + W[5] * s->n[1] + W[6] * s->n[2], nz = W[8] * s->n[0] + W[9] * s->n[1] + W[10] * s->n[2];
        float l = sqrtf(nx * nx + ny * ny + nz * nz); if (l > 1e-6f) { nx /= l; ny /= l; nz /= l; }
        o[3] = nx; o[4] = ny; o[5] = nz;
    }
    for (unsigned pi = 0; pi < m->nparts; pi++) {
        const MeshPartRaw *p = &m->parts[pi];
        if (m->tex[pi]) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, m->tex[pi]); } else glDisable(GL_TEXTURE_2D);
        glBegin(GL_TRIANGLES);
        for (unsigned t3 = 0; t3 < p->tri_count * 3; t3++) {
            unsigned vi = m->idx[p->tri_start * 3 + t3]; const float *o = part_out + vi * 6;
            float d = o[3] * sun_dir[0] + o[4] * sun_dir[1] + o[5] * sun_dir[2], k = 0.5f + (d > 0 ? d : 0) * 0.55f;
            if (dark) k *= dark[vi] * (1.0f / 255.0f);
            glColor3f(clampf(p->rgba[0] * k, 0, 1), clampf(p->rgba[1] * k, 0, 1), clampf(p->rgba[2] * k, 0, 1));
            glTexCoord2f(v[vi].uv[0], v[vi].uv[1]);
            glVertex3f(o[0], o[1], o[2]);
        }
        glEnd();
    }
    glDisable(GL_TEXTURE_2D);
}
static void draw_car(const Car *c)
{
    float M[12];
    for (int p = 0; p < 6; p++) {
        if (!car_part[c->type][p].has || !car_mesh[c->type][p]) continue;
        if (p >= 1 && p <= 4 && !c->wheel_on[p - 1]) continue;
        if (p == 5 && !c->spoiler_on) continue;
        car_part_matrix(c, p, M);
        Mesh *m = car_mesh[c->type][p];
        part_draw(m, p == 0 && c->bv ? c->bv : m->v, M, p == 0 ? c->dark : 0);
    }
}
static void draw_debris(void)
{
    for (int i = 0; i < NDEBRIS; i++) {
        Debris *d = &debris[i]; if (d->life <= 0) continue;
        float cx = cosf(d->rot[0]), sx = sinf(d->rot[0]), cy = cosf(d->rot[1]), sy = sinf(d->rot[1]), cz = cosf(d->rot[2]), sz = sinf(d->rot[2]);
        float s = d->kind ? 0.12f * d->size : C_SCALE[d->type];
        float R[12] = {(cy * cz + sy * sx * sz) * s, (-cy * sz + sy * sx * cz) * s, sy * cx * s, d->pos.x, cx * sz * s, cx * cz * s, -sx * s, d->pos.y, (-sy * cz + cy * sx * sz) * s, (sy * sz + cy * sx * cz) * s, cy * cx * s, d->pos.z};
        if (d->kind) { box_draw(d->pos, v3(0.14f * d->size, 0.06f * d->size, 0.1f * d->size), body_color[0], body_color[1], body_color[2]); continue; }
        Mesh *m = car_mesh[d->type][d->part]; if (!m) continue;
        part_draw(m, m->v, R, 0);
    }
}
static void draw_fx(void)
{
    glDepthMask(GL_FALSE); glEnable(GL_BLEND); glDisable(GL_CULL_FACE);
    for (int i = 0; i < NSKID; i++) {
        const Skid *s = &skids[i]; if (s->life <= 0) continue;
        float a = s->a * clampf(s->life / 6.0f, 0, 1), cy = cosf(s->yaw), sy = sinf(s->yaw);
        V3 f = v3(-sy, 0, -cy), r = v3(cy, 0, -sy);
        V3 p0 = vsub(s->p, vmul(f, s->len * 0.5f)), p1 = vadd(s->p, vmul(f, s->len * 0.5f));
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glBegin(GL_QUADS); glColor4f(0.02f, 0.02f, 0.02f, a);
        quad3(vsub(p0, vmul(r, 0.13f)), vadd(p0, vmul(r, 0.13f)), vadd(p1, vmul(r, 0.13f)), vsub(p1, vmul(r, 0.13f))); glEnd();
    }
    for (int pass = 0; pass < 2; pass++) {
        glBlendFunc(GL_SRC_ALPHA, pass ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        glBegin(GL_QUADS);
        for (int i = 0; i < NPUFF; i++) {
            const Puff *q = &puffs[i]; if (q->life <= 0) continue;
            int additive = q->kind != 0; if (additive != pass) continue;
            float t = 1.0f - q->life / q->max, size = q->size * (q->kind == 0 ? 1 + t * 2.4f : q->kind == 1 ? 1 - t * 0.6f : 1) * 0.5f;
            float a = q->a * (q->kind == 2 ? 1 : (1 - t)) * (q->kind == 0 ? clampf(t * 8, 0, 1) : 1);
            glColor4f(q->c[0], q->kind == 1 ? 0.75f - t * 0.5f : q->c[1], q->c[2], a);
            V3 r = vmul(v3(view_right[0], view_right[1], view_right[2]), size), u = vmul(v3(view_up[0], view_up[1], view_up[2]), size);
            quad3(vsub(vsub(q->p, r), u), vsub(vadd(q->p, r), u), vadd(vadd(q->p, r), u), vadd(vsub(q->p, r), u));
        }
        glEnd();
    }
    glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE);
}
static void fx_update(float dt)
{
    for (int i = 0; i < NPUFF; i++) {
        Puff *q = &puffs[i]; if (q->life <= 0) continue;
        q->life -= dt;
        if (q->kind == 0) q->v.y += dt * 0.6f; else if (q->kind == 2) { q->v.y -= 14 * dt; if (q->p.y < 0.02f) { q->p.y = 0.02f; q->v.y = fabsf(q->v.y) * 0.35f; } }
        q->p = vadd(q->p, vmul(q->v, dt));
    }
    for (int i = 0; i < NSKID; i++) if (skids[i].life > 0) skids[i].life -= dt;
    for (int i = 0; i < NDEBRIS; i++) {
        Debris *d = &debris[i]; if (d->life <= 0) continue;
        d->life -= dt; d->vel.y -= 22 * dt; d->pos = vadd(d->pos, vmul(d->vel, dt));
        float floor_y = d->kind ? 0.05f : 0.2f;
        if (d->pos.y < floor_y) { d->pos.y = floor_y; d->vel.y = fabsf(d->vel.y) * 0.4f; d->vel.x *= 0.82f; d->vel.z *= 0.82f; for (int k = 0; k < 3; k++) d->spin[k] *= 0.8f; }
        for (int k = 0; k < 3; k++) d->rot[k] += d->spin[k] * dt;
    }
}

/* ---------------------------------------------------------------- the world */
static void world_scenery(void)
{
    nscen = 0; rng_state = 777u + (unsigned)track_id * 31u;
    for (int k = 0; k < 90 && nscen < 168; k++) {
        int i = (int)(frand() * NPT) % NPT; float side = frand() < 0.5f ? -1.f : 1.f, off = HALF_W + CURB_W + WALL_GAP + frange(5, 45);
        scen_pos[nscen] = vadd(tp[i], vmul(tr[i], side * off)); scen_yaw[nscen] = frand() * 6.28f; scen_scale[nscen] = frange(2.0f, 3.6f); scen_kind[nscen++] = 0;
    }
    for (int k = 0; k < 34 && nscen < 168; k++) {
        int i = (int)(frand() * NPT) % NPT; float side = frand() < 0.5f ? -1.f : 1.f, off = HALF_W + 55 + frange(0, 60);
        scen_pos[nscen] = vadd(tp[i], vmul(tr[i], side * off)); scen_yaw[nscen] = atan2f(-tt[i].x, -tt[i].z) + (side < 0 ? 0 : 3.14159f); scen_scale[nscen] = frange(4, 7); scen_kind[nscen++] = 1;
    }
    for (int k = 0; k < 36 && nscen < 168; k++) {
        int i = (k * 6) % NPT; float side = k % 2 == 0 ? -1.f : 1.f;
        scen_pos[nscen] = vadd(tp[i], vmul(tr[i], side * (HALF_W + CURB_W + 0.4f))); scen_yaw[nscen] = 0; scen_scale[nscen] = 1.6f; scen_kind[nscen++] = 2;
    }
}
static float road_range = 340, scen_range = 260;
static void draw_track(V3 cam)
{
    /* ground in tiles: fog is per vertex, one huge quad would be all fog */
    glBegin(GL_QUADS);
    float tile = 120; int gx = (int)floorf(cam.x / tile), gz = (int)floorf(cam.z / tile);
    for (int a = -6; a <= 6; a++) for (int b = -6; b <= 6; b++) {
        float x0 = (gx + a) * tile, z0 = (gz + b) * tile, shade = ((gx + a + gz + b) & 1) ? 0.96f : 1.0f;
        col3(0.23f, 0.42f, 0.26f, shade);
        glVertex3f(x0, -0.08f, z0); glVertex3f(x0, -0.08f, z0 + tile); glVertex3f(x0 + tile, -0.08f, z0 + tile); glVertex3f(x0 + tile, -0.08f, z0);
    }
    glEnd();
    glDisable(GL_CULL_FACE);
    glBegin(GL_QUADS);
    for (int i = 0; i < NPT; i++) {
        float dx = tp[i].x - cam.x, dz = tp[i].z - cam.z; if (dx * dx + dz * dz > road_range * road_range) continue;
        int j = tidx(i + 1); V3 up = v3(0, 0.03f, 0);
        V3 l0 = vsub(tp[i], vmul(tr[i], HALF_W)), r0 = vadd(tp[i], vmul(tr[i], HALF_W)), l1 = vsub(tp[j], vmul(tr[j], HALF_W)), r1 = vadd(tp[j], vmul(tr[j], HALF_W));
        float sh = (i & 1) ? 0.96f : 1.0f; col3(0.2f, 0.21f, 0.23f, sh); quad3(l0, r0, r1, l1);
        if (i % 4 < 2) { col3(0.92f, 0.92f, 0.88f, 1); V3 c0 = vadd(tp[i], v3(0, 0.02f, 0)), c1 = vadd(tp[j], v3(0, 0.02f, 0)); quad3(vsub(c0, vmul(tr[i], 0.18f)), vadd(c0, vmul(tr[i], 0.18f)), vadd(c1, vmul(tr[j], 0.18f)), vsub(c1, vmul(tr[j], 0.18f))); }
        if (i % 2 == 0) col3(0.82f, 0.16f, 0.18f, 1); else col3(0.92f, 0.92f, 0.9f, 1);
        V3 lo0 = vsub(l0, vmul(tr[i], CURB_W)), lo1 = vsub(l1, vmul(tr[j], CURB_W)), ro0 = vadd(r0, vmul(tr[i], CURB_W)), ro1 = vadd(r1, vmul(tr[j], CURB_W));
        quad3(vadd(lo0, up), vadd(l0, up), vadd(l1, up), vadd(lo1, up)); quad3(vadd(r0, up), vadd(ro0, up), vadd(ro1, up), vadd(r1, up));
        V3 wl0 = vsub(lo0, vmul(tr[i], WALL_GAP)), wl1 = vsub(lo1, vmul(tr[j], WALL_GAP)), wr0 = vadd(ro0, vmul(tr[i], WALL_GAP)), wr1 = vadd(ro1, vmul(tr[j], WALL_GAP));
        if (ring_mode && in_ring_gap(i)) continue;
        V3 top = v3(0, 1.1f, 0); col3(0.62f, 0.65f, 0.68f, 1); quad3(wl0, wl1, vadd(wl1, top), vadd(wl0, top)); quad3(wr0, wr1, vadd(wr1, top), vadd(wr0, top));
        col3(0.45f, 0.48f, 0.5f, 1); quad3(vadd(wl0, top), vadd(wl1, top), vadd(vadd(wl1, top), vmul(tr[j], -0.0f)), vadd(wl0, top));
    }
    /* start line */
    for (int row = 0; row < (ring_mode ? 0 : 2); row++) for (int c = 0; c < 10; c++) {
        float x0 = -HALF_W + 2 * HALF_W * c / 10.0f, x1 = -HALF_W + 2 * HALF_W * (c + 1) / 10.0f, z0 = row * 0.9f - 0.9f, z1 = z0 + 0.9f;
        if ((c + row) % 2 == 0) col3(0.95f, 0.95f, 0.95f, 1); else col3(0.05f, 0.05f, 0.06f, 1);
        V3 p = vadd(tp[0], v3(0, 0.04f, 0));
        quad3(vadd(vadd(p, vmul(tr[0], x0)), vmul(tt[0], z0)), vadd(vadd(p, vmul(tr[0], x1)), vmul(tt[0], z0)), vadd(vadd(p, vmul(tr[0], x1)), vmul(tt[0], z1)), vadd(vadd(p, vmul(tr[0], x0)), vmul(tt[0], z1)));
    }
    /* repair pad */
    col3(0.2f, 0.9f, 0.4f, 1);
    if (!ring_mode) { V3 p = vadd(pit_pos, v3(0, 0.05f, 0)), f = tt[14], r = tr[14]; quad3(vsub(vsub(p, vmul(r, 2.3f)), vmul(f, 3.5f)), vadd(vsub(p, vmul(f, 3.5f)), vmul(r, 2.3f)), vadd(vadd(p, vmul(r, 2.3f)), vmul(f, 3.5f)), vsub(vadd(p, vmul(f, 3.5f)), vmul(r, 2.3f))); }
    glEnd();
    glEnable(GL_CULL_FACE);
    /* gantry and pad post */
    if (!ring_mode) for (int s = -1; s <= 1; s += 2) box_draw(vadd(vadd(tp[0], vmul(tr[0], s * (HALF_W + 2.5f))), v3(0, 3.5f, 0)), v3(0.3f, 3.5f, 0.3f), 0.75f, 0.78f, 0.82f);
    if (!ring_mode) box_draw(vadd(tp[0], v3(0, 7.0f, 0)), v3(HALF_W + 2.8f, 0.8f, 0.25f), 0.9f, 0.2f, 0.2f);
    if (!ring_mode) box_draw(vadd(vadd(pit_pos, vmul(tr[14], 2.6f)), v3(0, 1.6f, 0)), v3(0.15f, 1.6f, 0.15f), 0.2f, 0.9f, 0.4f);
    /* scenery */
    for (int i = 0; i < (ring_mode ? 0 : nscen); i++) {
        float dx = scen_pos[i].x - cam.x, dz = scen_pos[i].z - cam.z; if (dx * dx + dz * dz > scen_range * scen_range) continue;
        Mesh *m = scen_kind[i] == 0 ? mesh_tree : scen_kind[i] == 1 ? mesh_house : mesh_cone; float W[12];
        if (m) { mat_yaw(W, scen_pos[i].x, 0, scen_pos[i].z, scen_yaw[i], scen_scale[i]); mesh_draw(m, W, -1, 0); }
        else if (scen_kind[i] == 0) { box_draw(vadd(scen_pos[i], v3(0, 1.0f, 0)), v3(0.25f, 1.0f, 0.25f), 0.4f, 0.28f, 0.15f); box_draw(vadd(scen_pos[i], v3(0, 3.0f, 0)), v3(1.2f, 1.2f, 1.2f), 0.15f, 0.45f, 0.2f); }
        else if (scen_kind[i] == 1) box_draw(vadd(scen_pos[i], v3(0, 3, 0)), v3(4, 3, 4), 0.6f, 0.6f, 0.65f);
    }
}
static void draw_shadow(const Car *c)
{
    V3 f = car_fwd(c), r = car_right(c), p = v3(c->pos.x, 0.045f, c->pos.z);
    glDepthMask(GL_FALSE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDisable(GL_CULL_FACE);
    glBegin(GL_QUADS); glColor4f(0, 0, 0, 0.42f);
    quad3(vadd(vsub(p, vmul(r, 1.3f)), vmul(f, 2.3f)), vadd(vadd(p, vmul(r, 1.3f)), vmul(f, 2.3f)), vsub(vadd(p, vmul(r, 1.3f)), vmul(f, 2.3f)), vsub(vsub(p, vmul(r, 1.3f)), vmul(f, 2.3f)));
    glEnd(); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE);
}

/* ---------------------------------------------------------------- 2D */
static void text(int x, int y, const char *t, unsigned col, int scale) { bgx_text_shadow(g_screen, x, y, t, col, scale * ui > 3 ? 3 : scale * ui); }
static int text_w(const char *t, int scale) { return bgx_text_width(t, scale * ui > 3 ? 3 : scale * ui); }
static void panel(int x, int y, int w, int h, unsigned bg, int alpha, unsigned border)
{
    bgx_blend(g_screen, x, y, w, h, bg, alpha);
    if (border != 0xffffffff) bgx_frame(g_screen, x, y, w, h, 1, border);
}
static int button(int x, int y, int w, int h, const char *label, int selected, int click)
{
    int hover = mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h;
    panel(x, y, w, h, (selected || hover) ? 0x2a4560 : 0x14202c, 235, (selected || hover) ? 0xe8b846 : 0x4a5a6c);
    int tw = text_w(label, 1) ;
    text(x + (w - tw) / 2, y + (h - 16 * ui) / 2, label, (selected || hover) ? 0xfff0b0 : 0xe8eef4, 1);
    return hover && click;
}
static void time_text(float t, char *out)
{
    if (t >= 1e8f || t < 0) { msg(out, 16, "--:--.---"); return; }
    int m = (int)(t / 60); float s = t - m * 60; msg(out, 16, "%d:%06.3f", m, (double)s);
}
static unsigned hp_color(float hp) { float t = clampf(hp / 100, 0, 1); return ((unsigned)((0.9f - t * 0.7f) * 255) << 16) | ((unsigned)((0.15f + t * 0.7f) * 255) << 8) | 0x20; }

static void hud_ex(const Car *p, int career_mode)
{
    char b[64], t1[16], t2[16];
    int u = ui;
    int y = 14 * u;
    if (!career_mode) {
    /* lap box */
    panel(10 * u, 10 * u, 150 * u, (mode == 0 ? 84 : 66) * u, 0x07101a, 160, 0x4a5a6c);
    if (mode == 2) msg(b, sizeof b, "LAP %d", p->lap < 1 ? 1 : p->lap); else msg(b, sizeof b, "LAP %d / %d", clampf((float)p->lap, 1, (float)laps_total) > 0 ? (int)clampf((float)p->lap, 1, (float)laps_total) : 1, laps_total);
    text(14 * u, y, b, 0xe8b846, 1); y += 18 * u;
    if (mode == 0) { msg(b, sizeof b, "POS %d / %d", p->race_pos, ncars); text(14 * u, y, b, 0xffffff, 1); y += 18 * u; }
    float shown = race_state == 0 ? 0 : (p->lap >= 1 ? race_time - p->lap_start : race_time);
    time_text(shown, t1); text(14 * u, y, t1, 0xffffff, 1); y += 18 * u;
    time_text(cfg.best[track_id], t2); msg(b, sizeof b, "Best %s", t2); text(14 * u, y, b, 0xa0d8a8, 1);
    }
    /* damage diagram */
    int ox = 14 * u, oy = career_mode ? view_h - 130 * u : 108 * u; float s = 0.62f * u;
    panel(ox - 6 * u, oy - 6 * u, 60 * u, 96 * u, 0x07101a, 160, 0x4a5a6c);
#define R(x, yy, w, h, col) bgx_fill(g_screen, ox + (int)((x) * s), oy + (int)((yy) * s), (int)((w) * s), (int)((h) * s), col)
    R(14, 0, 52, 16, hp_color(p->hp_front)); R(14, 94, 52, 16, hp_color(p->hp_rear)); R(8, 20, 10, 70, hp_color(p->hp_left)); R(62, 20, 10, 70, hp_color(p->hp_right));
    R(24, 22, 32, 26, hp_color(p->engine_hp)); R(24, 52, 32, 26, hp_color(p->radiator_hp));
    R(-4, 14, 10, 22, p->wheel_on[0] ? hp_color(p->tire_hp[0]) : 0x181818); R(70, 14, 10, 22, p->wheel_on[1] ? hp_color(p->tire_hp[1]) : 0x181818);
    R(-4, 74, 10, 22, p->wheel_on[2] ? hp_color(p->tire_hp[2]) : 0x181818); R(70, 74, 10, 22, p->wheel_on[3] ? hp_color(p->tire_hp[3]) : 0x181818);
    bgx_fill(g_screen, ox, oy + (int)(116 * s), (int)(80 * s), 4 * u, 0x222a33); bgx_fill(g_screen, ox, oy + (int)(116 * s), (int)(80 * s * clampf(p->temp / 1.4f, 0, 1)), 4 * u, p->temp > 1.0f ? 0xe05030 : 0xe0a030);
#undef R
    /* speed box */
    int bw = 150 * u, bh = 62 * u, bx = view_w - bw - 10 * u, by = view_h - bh - 10 * u;
    panel(bx, by, bw, bh, 0x07101a, 170, 0xe8b846);
    msg(b, sizeof b, "%d", (int)(car_speed(p) * 3.6f)); text(bx + 8 * u, by + 6 * u, b, 0xffffff, 2);
    text(bx + 78 * u, by + 10 * u, "km/h", 0xa0b0c0, 1);
    msg(b, sizeof b, p->gear < 0 ? "R" : "%d", p->gear); text(bx + bw - 22 * u, by + 6 * u, b, 0xe8b846, 2);
    float rp = clampf((p->rpm - 1000) / 7000, 0, 1);
    bgx_fill(g_screen, bx + 8 * u, by + bh - 14 * u, bw - 16 * u, 6 * u, 0x1a232c); bgx_fill(g_screen, bx + 8 * u, by + bh - 14 * u, (int)((bw - 16 * u) * rp), 6 * u, rp > 0.85f ? 0xe05030 : 0xe8b846);
    /* minimap */
    if (!career_mode) {
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (int i = 0; i < NPT; i++) { if (tp[i].x < lo[0]) lo[0] = tp[i].x; if (tp[i].z < lo[1]) lo[1] = tp[i].z; if (tp[i].x > hi[0]) hi[0] = tp[i].x; if (tp[i].z > hi[1]) hi[1] = tp[i].z; }
    float ms = fminf(84.0f * u / (hi[0] - lo[0]), 60.0f * u / (hi[1] - lo[1])); int mx0 = view_w - 100 * u, my0 = 12 * u;
    panel(mx0 - 4 * u, my0 - 2 * u, 96 * u, 72 * u, 0x07101a, 160, 0x4a5a6c);
    float cx = (lo[0] + hi[0]) * 0.5f, cz = (lo[1] + hi[1]) * 0.5f;
    for (int i = 0; i < NPT; i += 2) bgx_fill(g_screen, mx0 + 44 * u + (int)((tp[i].x - cx) * ms), my0 + 34 * u + (int)((tp[i].z - cz) * ms), 2, 2, 0xc8ced8);
    for (int i = 0; i < ncars; i++) { int sz = &cars[i] == p ? 4 : 3; bgx_fill(g_screen, mx0 + 44 * u + (int)((cars[i].pos.x - cx) * ms) - 1, my0 + 34 * u + (int)((cars[i].pos.z - cz) * ms) - 1, sz, sz, &cars[i] == p ? 0xe8b846 : 0xe04040); }
    }
    /* countdown and messages */
    if (race_state == 0 && !career_mode) { int n = (int)ceilf(countdown - 0.4f); msg(b, sizeof b, n > 0 ? "%d" : "GO!", n); text(view_w / 2 - text_w(b, 3) / 2, view_h / 5, b, 0xe8b846, 3); }
    else if (race_time < 0.8f && !career_mode) text(view_w / 2 - text_w("GO!", 3) / 2, view_h / 5, "GO!", 0xe8b846, 3);
    if (toast_t > 0) text(view_w / 2 - text_w(toast, 1) / 2, view_h / 2, toast, 0xffe080, 1);
    if (repair_line[0]) text(view_w / 2 - text_w(repair_line, 1) / 2, view_h * 62 / 100, repair_line, 0x80ff98, 1);
    if (cfg.fps) { msg(b, sizeof b, "%d fps", bxgl_fps()); text(view_w / 2 - 20, 4, b, 0xa0ffa0, 1); }
}

static void hud(const Car *p) { hud_ex(p, 0); }
#include "bsr_main.inc"
