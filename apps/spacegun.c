/* Silence of Cassiopeia for Barnix: chapters I and II of the Godot space horror shooter "SpaceGun" ("Тишина Кассиопеи")
 * on the BDK OpenGL. Chapter I: a rescue boat flies through an asteroid field towards the silent station "Cassiopeia-7"
 * (laser guns, glowing parasites, radio chatter, docking). Chapter II: first person inside the dark station (flashlight
 * with a battery, plasma pistol, reborn crew that back off from light and hunt by sound, six notes, doctor Lanskaya,
 * three power cells, the reactor, the escape to the shuttle).
 *
 *   spacegun [low|mid|high]     render size
 * Flight: mouse - heading, W/S - thrust, Shift - afterburner, A/D - roll, LMB - lasers, E - dock.
 * Station: mouse - look, WASD - move, Shift - run (loud!), Ctrl/C - crouch, LMB - plasma pistol, F - flashlight, E - use, Esc - menu. */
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

#include "sg_common.inc"
#include "sg_space.inc"
#include "sg_station.inc"

enum { ST_TITLE, ST_CARD, ST_SPACE, ST_STATION };
static char pak_arg[96]; static int dbg_at, dbg_cx, dbg_cy, dbg_yaw;
static int state = ST_TITLE, chapter_next, menu, help_open;
static float card_t, fps_val;
static int show_fps;
static const char *chapter_name[2] = {"Подлёт", "Станция"};
static const char *chapter_sub[2] = {"Орбита Тифона. \"Кассиопея-7\" молчит девятнадцать суток.", "\"Кассиопея-7\". Внутри."};

static void start_chapter(int ch)
{
    chapter_next = ch; state = ST_CARD; card_t = 0; menu = 0; subs_clear();
}
static void begin_chapter(int ch)
{
    if (ch == 1) { space_init(); state = ST_SPACE; }
    else { station_init(1); state = ST_STATION; if (dbg_at) { pc.x = wx(dbg_cx); pc.z = wx(dbg_cy); pc.yaw = dbg_yaw * PI_F / 180; } }
}
static const char *help_lines[] = {
    "Тишина Кассиопеи - главы I и II", "",
    "Глава I. Полёт: мышь - курс, W / S - тяга, Shift - форсаж,",
    "A / D - крен, ЛКМ - лазеры, E - стыковка (у зелёных огней).",
    "Паразиты светятся и бросаются на катер: сбивайте их лазерами.", "",
    "Глава II. Станция: мышь - обзор, WASD - ходьба, Shift - бег (шумно!),",
    "Ctrl или C - присесть, ЛКМ - плазменный пистолет, F - фонарь, E - действие.",
    "Тварей жжёт свет: пока светите - они пятятся. Они слышат шаги.", "",
    "Найдите терминал, три энергоячейки (медотсек, лаборатория, каюты),",
    "вставьте их в пульт реактора и бегите к катеру. Esc - меню.", 0,
};
static void draw_card(BgxCanvas *c)
{
    bgx_fill(c, 0, 0, view_w, view_h, 0x000000);
    float a = clampf(card_t < 0.6f ? card_t / 0.6f : card_t > 2.4f ? (3.0f - card_t) / 0.6f : 1, 0, 1);
    unsigned int k = (unsigned)(a * 255);
    char t[60]; msg(t, sizeof(t), "ГЛАВА %s", chapter_next == 1 ? "I" : "II");
    text(c, view_w / 2 - tw(t) / 2, view_h / 2 - 50 * ui, t, k << 16 | (k * 200 / 255) << 8 | (k * 120 / 255));
    text(c, view_w / 2 - tw(chapter_name[chapter_next - 1]) / 2, view_h / 2 - 20 * ui, chapter_name[chapter_next - 1], k << 16 | k << 8 | k);
    text(c, view_w / 2 - tw(chapter_sub[chapter_next - 1]) / 2, view_h / 2 + 10 * ui, chapter_sub[chapter_next - 1], (k * 150 / 255) << 16 | (k * 160 / 255) << 8 | (k * 170 / 255));
}
static void draw_title_bg(BgxCanvas *c)
{
    for (int y = 0; y < view_h; y += 4 * ui) bgx_fill(c, 0, y, view_w, 4 * ui, 0x030408 + ((y * 12 / view_h) << 8 | (y * 20 / view_h)));
    unsigned int s = 99;
    for (int i = 0; i < 90; i++) { s = s * 1664525u + 1013904223u; int x = (s >> 8) % view_w; s = s * 1664525u + 1013904223u; int y = (s >> 8) % view_h; bgx_fill(c, x, y, ui, ui, 0x909098); }
    bgx_fill(c, view_w - 220 * ui, view_h - 140 * ui, 180 * ui, 110 * ui, 0x6a4a30); bgx_fill(c, view_w - 210 * ui, view_h - 130 * ui, 160 * ui, 90 * ui, 0x8a6240);
}
static void draw_menu(BgxCanvas *c, int lclick, int *go_ch, int *quit)
{
    int w = 420 * ui, bh = 28 * ui, x = view_w / 2 - w / 2, y = state == ST_TITLE ? view_h / 2 - 130 * ui : view_h / 2 - 90 * ui, l = lh();
    if (state == ST_TITLE) draw_title_bg(c);
    bgx_fill(c, x - 10, y - 14, w + 20, (state == ST_TITLE ? 330 : 220) * ui, 0x0a0e14);
    const char *title = state == ST_TITLE ? "ТИШИНА КАССИОПЕИ" : "ПАУЗА";
    text(c, view_w / 2 - tw(title) / 2, y, title, 0xffd060); y += l + 8;
    if (state == ST_TITLE) {
        text(c, view_w / 2 - tw("Космический хоррор-шутер. Главы I и II") / 2, y, "Космический хоррор-шутер. Главы I и II", 0x9098a0); y += l + 6;
        if (button(c, x, y, w, bh + 4, "Новая игра (глава I - Подлёт)", 0x2a6a3a, 0, lclick)) *go_ch = 1; y += bh + 10;
        if (button(c, x, y, w, bh, "Глава II - Станция", 0x2a4a6a, 0, lclick)) *go_ch = 2; y += bh + 8;
        text(c, x, y, "Сложность:", 0xc0c0c0); y += l;
        static const char *dn[3] = {"Сюжет", "Нормально", "Кошмар"};
        for (int n = 0; n < 3; n++) if (button(c, x + n * (w / 3), y, w / 3 - 4, bh, dn[n], 0x4a3a2a, difficulty == n, lclick)) difficulty = n;
        y += bh + 10;
        if (button(c, x, y, w, bh, "Справка (F1)", 0x2a3a6a, 0, lclick)) help_open = 1; y += bh + 6;
        if (button(c, x, y, w, bh, "Выход", 0x6a3a2a, 0, lclick)) *quit = 1;
    } else {
        if (button(c, x, y, w, bh, "Продолжить", 0x2a6a3a, 0, lclick)) menu = 0; y += bh + 6;
        if (button(c, x, y, w, bh, "Начать главу заново", 0x2a4a6a, 0, lclick)) *go_ch = state == ST_SPACE ? 1 : 2; y += bh + 6;
        if (button(c, x, y, w, bh, "Справка (F1)", 0x2a3a6a, 0, lclick)) help_open = 1; y += bh + 6;
        if (button(c, x, y, w, bh, "В главное меню", 0x6a3a2a, 0, lclick)) { state = ST_TITLE; menu = 1; subs_clear(); }
    }
}
static void draw_help(BgxCanvas *c, int lclick)
{
    int w = 600 * ui, x = view_w / 2 - w / 2, y = 40 * ui, l = lh(), n = 0; while (help_lines[n]) n++;
    bgx_fill(c, x - 10, y - 10, w + 20, (n + 3) * l, 0x0a0e14);
    for (int i = 0; i < n; i++) text(c, x, y + i * l, help_lines[i], i == 0 ? 0xffd060 : 0xd0d0d0);
    if (button(c, x, y + n * l + 4, 120 * ui, 24 * ui, "Закрыть", 0x2a3a6a, 0, lclick)) help_open = 0;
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
    int target_w = 800, max_frames = 0, auto_ch = 0, start_ch = 0;
    for (int i = 1; i < argc; i++) {
        if (same(argv[i], "low")) target_w = 560;
        else if (same(argv[i], "mid")) target_w = 800;
        else if (same(argv[i], "high")) target_w = 1024;
        else if (same(argv[i], "auto1")) auto_ch = 1;
        else if (same(argv[i], "auto2")) auto_ch = 2;
        else if (same(argv[i], "ch1")) start_ch = 1;
        else if (same(argv[i], "ch2")) start_ch = 2;
        else if (starts(argv[i], "frames=")) max_frames = number(argv[i] + 7);
        else if (starts(argv[i], "at=")) { const char *a = argv[i] + 3; dbg_cx = number(a); while (*a && *a != ',') a++; if (*a) a++; dbg_cy = number(a); while (*a && *a != ',') a++; if (*a) a++; dbg_yaw = number(a); dbg_at = 1; }
        else if (starts(argv[i], "pak=")) { int n = 0; while (argv[i][4 + n] && n < 90) { pak_arg[n] = argv[i][4 + n]; n++; } pak_arg[n] = 0; }
        else return fail("spacegun [low|mid|high]");
    }
    if (open_screen(target_w)) return fail("spacegun: this display has no graphics mode or not enough memory");
    BgxCanvas *screen = bxgl_canvas();
    view_w = bxgl_width(); view_h = bxgl_height();
    ui = view_h >= 700 ? 2 : 1;
    rng_state = bgx_millis() | 1;
    snd_init();
#ifdef BREACH_HOST
    if (pak_open(pak_arg[0] ? pak_arg : "build/spacegun.bpk")) pak_dir = 0;
#else
    if (pak_open("/usr/share/spacegun/spacegun.bpk")) pak_dir = 0;
#endif
    glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glViewport(0, 0, view_w, view_h);
    if (pak_dir) {                                          /* models, animations and textures of the original */
        mesh_ship = mesh_load("ship"); mesh_monster = mesh_load("monster"); mesh_doctor = mesh_load("doctor"); mesh_engineer = mesh_load("engineer");
        tx_hull = tex_get("hull"); tx_rock = tex_get("rock_dark");
        tx_floor = tex_get("metal_plate"); tx_wall = tex_get("metal_plate_02"); tx_ceil = tex_get("painted_metal_shutter");
    }
    mouse_x = view_w / 2; mouse_y = view_h / 2;
    if (auto_ch) { begin_chapter(auto_ch); }
    else if (start_ch) { begin_chapter(start_ch); }
    else { menu = 1; }
    unsigned int last = bgx_millis(), fps_start = last;
    int frame = 0, fps_frames = 0;
    float auto_t = 0; int auto_step = 0;
    for (;;) {
        unsigned int now = bgx_millis();
        float dt = clampf((now - last) * 0.001f, 0.0005f, 0.1f);
        last = now; fps_frames++;
        if (auto_ch) dt = 0.05f;
        if (now - fps_start >= 1000) { fps_val = fps_frames * 1000.0f / (now - fps_start); fps_frames = 0; fps_start = now; }
        BgxEvent e; int k_esc = 0, k_e = 0, k_f = 0, k_f1 = 0, k_f3 = 0;
        while (bgx_poll(&e)) if (e.type == BGX_PRESS && !e.repeat) {
            switch (e.code) { case BGX_KEY_ESC: k_esc = 1; break; case BGX_KEY_E: k_e = 1; break; case BGX_KEY_F: k_f = 1; break; case BGX_KEY_F1: k_f1 = 1; break; case BGX_KEY_F3: k_f3 = 1; break; }
        }
        BgxMouse m; bgx_mouse(&m);
        int playing = (state == ST_SPACE || state == ST_STATION) && !menu && !help_open;
        if (!playing) { mouse_x = clampi(mouse_x + m.dx, 0, view_w - 1); mouse_y = clampi(mouse_y + m.dy, 0, view_h - 1); }
#ifdef BREACH_HOST
        if (m.pressed) { mouse_x = m.x * view_w / 640; mouse_y = m.y * view_h / 400; }
#endif
        int lclick = (m.pressed & 1) != 0, held = (m.buttons & 1) != 0;
        for (int i = 0; i < SD_COUNT; i++) if (snd_gap[i] > 0) snd_gap[i] -= dt;
        if (k_f3) show_fps = !show_fps;
        if (k_f1) help_open = !help_open;
        int go_ch = 0, quit = 0;
        int fwd = bgx_key_held(BGX_KEY_W) || bgx_key_held(BGX_KEY_UP), back = bgx_key_held(BGX_KEY_S) || bgx_key_held(BGX_KEY_DOWN);
        int left = bgx_key_held(BGX_KEY_A) || bgx_key_held(BGX_KEY_LEFT), right = bgx_key_held(BGX_KEY_D) || bgx_key_held(BGX_KEY_RIGHT);
        int shift = bgx_key_held(BGX_KEY_SHIFT), crouch = bgx_key_held(BGX_KEY_CTRL) || bgx_key_held(0x2e);
        float mdx = (float)m.dx, mdy = (float)m.dy;
        /* test drivers: fly and shoot (chapter I), or collect everything and leave (chapter II) */
        if (auto_ch) {
            auto_t += dt; held = 0; k_e = 0; k_f = 0; fwd = left = right = back = 0; mdx = mdy = 0; shift = 0;
            if (state == ST_SPACE) {
                fwd = 1; shift = auto_t > 3; held = 1;
                V3 to = vnorm(vsub(sp_dock_ready ? DOCK_POINT : v3(0, 0, 0), ship.pos));
                mdx = vdot(to, ship.r) * 40; mdy = -vdot(to, ship.u) * 40;
                if (sp_dock_ready && vlen(vsub(ship.pos, DOCK_POINT)) < 100) { fwd = 0; back = 1; shift = 0; ship.speed = minf_(ship.speed, 20); k_e = 1; }
                if (vlen(vsub(ship.pos, v3(0, 0, 0))) < 300 && !sp_dock_ready) { sp_dock_ready = 1; }
                if (sp_done) { begin_chapter(2); auto_ch = 2; auto_t = 0; auto_step = 0; }
            } else if (state == ST_STATION) {
                static const int order[6] = {0, 1, 2, 3, NITEMS - 1, -1};
                if (auto_t > 0.4f && !st.ended && pc.alive) {
                    auto_t = 0;
                    if (note_open >= 0) { k_e = 1; goto auto_done; }
                    int idx = order[auto_step];
                    float tx = idx >= 0 ? wx(items[idx].cx) : wx(HATCH_CX) + 1.5f, tz = idx >= 0 ? wx(items[idx].cy) : wx(HATCH_CY);
                    pc.x = tx - 1.2f; pc.z = tz; pc.yaw = -PI_F * 0.5f; pc.pitch = 0; pc.hp = 100;
                    k_e = 1;
                    if (idx >= 0 && idx != NITEMS - 1) auto_step++;
                    else if (idx == NITEMS - 1 && st.power) auto_step++;
                    else if (idx == NITEMS - 1 && st.power_timer > 0) k_e = 0;
                }
                auto_done:;
            }
        }
        if (k_esc) { if (help_open) help_open = 0; else if (state == ST_SPACE || state == ST_STATION) menu = !menu; else if (state == ST_TITLE) break; }
        if (state == ST_CARD) { card_t += dt; if (card_t > 3.0f) begin_chapter(chapter_next); }
        subs_update(dt);
        if (playing) {
            if (state == ST_SPACE) {
                space_update(dt, held, fwd, back, bgx_key_held(BGX_KEY_A), bgx_key_held(BGX_KEY_D), shift, k_e, (int)mdx, (int)mdy);
                if (sp_done) { start_chapter(2); }
            } else {
                station_update(dt, fwd, back, left, right, shift, crouch, held, k_f, k_e, mdx, mdy);
                if (st.ended && st.end_t > 7) { state = ST_TITLE; menu = 1; }
            }
        }
        if (state == ST_SPACE) draw_space(screen, 0);
        else if (state == ST_STATION) draw_station_world();
        else { glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glFinish(); }
        if (state == ST_SPACE) { draw_space_hud(screen); draw_subtitles(screen); }
        else if (state == ST_STATION) { draw_station_hud(screen); draw_subtitles(screen); }
        else if (state == ST_CARD) draw_card(screen);
        if (state == ST_TITLE || menu) draw_menu(screen, lclick, &go_ch, &quit);
        if (help_open) draw_help(screen, lclick);
        if (show_fps) { char t[24]; msg(t, sizeof(t), "%d fps", (int)fps_val); text(screen, view_w - tw(t) - 6, view_h - lh(), t, 0xffff80); }
        if (!playing && state != ST_CARD) { bgx_fill(screen, mouse_x - 5, mouse_y, 11, 1, 0xffffff); bgx_fill(screen, mouse_x, mouse_y - 5, 1, 11, 0xffffff); }
        bxgl_swap();
        if (go_ch) start_chapter(go_ch);
        if (quit) break;
        frame++;
        if (max_frames && frame >= max_frames) break;
    }
#ifdef BREACH_HOST
    { char t[200]; msg(t, sizeof(t), "spacegun: state %d t %d hull %d hp %d cells %d power %d ended %d ammo %d\n", state, (int)(state == ST_SPACE ? sp_t : st_t), (int)ship.hull, (int)pc.hp, pc.cells, st.power, st.ended, pc.ammo); write(2, t, slen(t)); }
#else
    bxgl_close();
    barnix->clear();
#endif
    return 0;
}
