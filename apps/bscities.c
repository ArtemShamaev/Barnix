/* BS: Cities for Barnix: a city builder on the BDK OpenGL, a port of the Godot game "BS: Cities".
 * 120x120 map with hills, a river and trees. Roads (street, avenue, highway, bridges), seven zone types painted
 * along the roads, buildings that grow on lots of 1x1 to 3x3 tiles and level up to 3, power and water carried by the
 * road network, services with coverage radius (fire, police, health, garbage, education, parks), land value,
 * pollution, noise, traffic, happiness, taxes, loans, laws, milestones that unlock buildings, fires fought by
 * fire trucks, disasters, terraforming, day and night, minimap, saving.
 *
 *   bscities [low|mid|high]     render size
 * LMB builds (drag for roads, zones, terrain), RMB drag or WASD pans, Q/E turns, wheel zooms, R turns a building,
 * [ ] brush size, B bulldozer, P laws, Tab layers, M minimap, H hide the interface, 1/2/3 speed, Space pause,
 * F5 save, F9 load, F1 help, Esc menu. */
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

#include "bsc_defs.inc"
#include "bsc_sim.inc"
#include "bsc_draw.inc"

/* ---------------------------------------------------------------- sound */
#define SND_RATE 22050
enum { SD_CLICK, SD_BUILD, SD_BULL, SD_ERR, SD_CHIME, SD_COUNT };
static short snd_pcm[SD_COUNT][SND_RATE / 4];
static unsigned int snd_frames[SD_COUNT];
static int snd_ready;
static float snd_gap;
static void snd_make(int id, int wave, unsigned int hz, unsigned int hz_end, unsigned int ms, int vol)
{
    BsndTone t = {wave, hz, hz_end, ms, 0, ms / 2, vol};
    snd_frames[id] = bsnd_synth(snd_pcm[id], SND_RATE / 4, SND_RATE, &t);
}
static void snd_init(void)
{
    if (bsnd_device(0, 0) != BARNIX_SOUND_CARD) return;
    snd_make(SD_CLICK, BSND_SQUARE, 900, 700, 25, 70); snd_make(SD_BUILD, BSND_NOISE, 500, 250, 80, 110);
    snd_make(SD_BULL, BSND_NOISE, 700, 150, 120, 130); snd_make(SD_ERR, BSND_SAW, 220, 140, 120, 90); snd_make(SD_CHIME, BSND_SINE, 700, 1400, 200, 120);
    snd_ready = 1;
}
static void sfx(int id, int vol) { if (snd_ready && snd_gap <= 0) { bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, vol, 0); snd_gap = 0.06f; } }

/* ---------------------------------------------------------------- save */
#ifndef BREACH_HOST
static char save_path[96] = "/bscities.sav";
typedef struct {
    unsigned int magic;
    double money, loan_amount;
    int day, milestone, sandbox, nbl, loan_pay, loan_left, outside_x, outside_z, hist_n;
    float taxes[4], tod, cam_x, cam_z;
    unsigned char policy[P_COUNT];
    unsigned int rng;
    int hist_pop[60], hist_money[60];
} SaveHead;
#define SAVE_MAGIC 0x35435342u
static unsigned char *save_buf;
static unsigned int save_pos;
static void wr(const void *p, unsigned int n) { memcpy(save_buf + save_pos, p, n); save_pos += n; }
static int rd(void *p, unsigned int n) { if (barnix->read(save_path, save_pos, (char *)p, (int)n) != (int)n) return 0; save_pos += n; return 1; }
static unsigned int save_size(void) { return sizeof(SaveHead) + sizeof(H) + 3 * sizeof(road) + sizeof(bid) + sizeof(Bld) * MAXB; }
#endif
static void save_game(void)
{
#ifndef BREACH_HOST
    SaveHead h;
    memset(&h, 0, sizeof(h));
    h.magic = SAVE_MAGIC; h.money = money; h.loan_amount = loan_amount; h.day = day; h.milestone = milestone; h.sandbox = sandbox; h.nbl = nbl;
    h.loan_pay = loan_pay; h.loan_left = loan_left; h.outside_x = outside_x; h.outside_z = outside_z; h.hist_n = hist_n;
    for (int i = 0; i < 4; i++) h.taxes[i] = taxes[i];
    h.tod = tod; h.cam_x = cam_x; h.cam_z = cam_z; h.rng = rng_state;
    for (int i = 0; i < P_COUNT; i++) h.policy[i] = policy[i];
    for (int i = 0; i < 60; i++) { h.hist_pop[i] = hist_pop[i]; h.hist_money[i] = hist_money[i]; }
    save_buf = bxgl_alloc(save_size());
    if (!save_buf) { toast("Не хватает памяти для сохранения", 1); return; }
    save_pos = 0;
    wr(&h, sizeof(h)); wr(H, sizeof(H)); wr(road, sizeof(road)); wr(zone, sizeof(zone)); wr(tree, sizeof(tree)); wr(bid, sizeof(bid)); wr(bl, sizeof(Bld) * MAXB);
    barnix->write(save_path, (const char *)save_buf, (int)save_pos);
    toast("Город сохранён", 0);
#else
    toast("Сохранение не работает на хосте", 1);
#endif
}
static int load_game(void)
{
#ifndef BREACH_HOST
    static SaveHead h;
    if (barnix->size(save_path) < (int)save_size()) return 0;
    save_pos = 0;
    if (!rd(&h, sizeof(h)) || h.magic != SAVE_MAGIC) return 0;
    if (!rd(H, sizeof(H)) || !rd(road, sizeof(road)) || !rd(zone, sizeof(zone)) || !rd(tree, sizeof(tree)) || !rd(bid, sizeof(bid)) || !rd(bl, sizeof(Bld) * MAXB)) return 0;
    money = h.money; loan_amount = h.loan_amount; day = h.day; milestone = h.milestone; sandbox = h.sandbox; nbl = h.nbl; loan_pay = h.loan_pay; loan_left = h.loan_left;
    outside_x = h.outside_x; outside_z = h.outside_z; hist_n = h.hist_n;
    for (int i = 0; i < 4; i++) taxes[i] = h.taxes[i];
    tod = h.tod; cam_x = h.cam_x; cam_z = h.cam_z; rng_state = h.rng;
    for (int i = 0; i < P_COUNT; i++) policy[i] = h.policy[i];
    for (int i = 0; i < 60; i++) { hist_pop[i] = h.hist_pop[i]; hist_money[i] = h.hist_money[i]; }
    memset(veh, 0, sizeof(veh)); memset(trucks, 0, sizeof(trucks)); memset(traf, 0, sizeof(traf)); toast_n = 0; tornado.on = 0; meteor.on = 0;
    update_water(0, 0, N - 1, N - 1);
    roads_dirty = 1; cands_dirty = 1; cov_dirty = 1;
    recompute_roads(); compute_coverage(); compute_fields(); compute_utilities(); compute_stats();
    return 1;
#else
    return 0;
#endif
}

/* ---------------------------------------------------------------- a demo city (title screen, tests) */
static void build_line(int x0, int z0, int x1, int z1, int type)
{
    int dx = x1 > x0 ? 1 : -1, dz = z1 > z0 ? 1 : -1;
    for (int x = x0; x != x1 + dx; x += dx) if (inb(x, z0) && bld_at(x, z0) < 0) { road[z0][x] = (unsigned char)type; tree[z0][x] = 0; }
    for (int z = z0; z != z1 + dz; z += dz) if (inb(x1, z) && bld_at(x1, z) < 0) { road[z][x1] = (unsigned char)type; tree[z][x1] = 0; }
    roads_dirty = 1;
}
static void put_service(int sv, int cx, int cz)
{
    for (int r = 0; r < 40; r++) for (int dz = -r; dz <= r; dz++) for (int dx = -r; dx <= r; dx++) {
        if (abs(dx) != r && abs(dz) != r) continue;
        int ax, az; const char *why;
        if (svc_place_check(sv, cx + dx, cz + dz, 0, &ax, &az, &why)) { int old = milestone; milestone = 6; place_service(sv, cx + dx, cz + dz, 0); milestone = old; return; }
    }
}
static void demo_city(int days)
{
    int z0 = outside_z, c = N / 2;
    sandbox = 1; money = 9999999;
    build_line(14, z0, 40, z0, 1);
    build_line(40, z0, 40, c, 2);
    for (int k = -1; k <= 1; k++) { build_line(34, c + k * 13, 86, c + k * 13, 1); build_line(40 + (k + 1) * 23, c - 14, 40 + (k + 1) * 23, c + 14, 1); }
    recompute_roads();
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) {
        if (road_dist[z][x] < 1 || road_dist[z][x] > ZONE_DEPTH || road[z][x] || watr[z][x]) continue;
        int k = (x / 7 + z / 5 + (int)(hash2(x / 7, z / 5, 3) % 3)) % 7;
        static const unsigned char zs[7] = {Z_RL, Z_RL, Z_RH, Z_CL, Z_CH, Z_IND, Z_RL};
        zone[z][x] = zs[k];
    }
    put_service(S_COAL, c + 30, c - 22); put_service(S_WIND, c - 26, c - 20); put_service(S_WIND, c - 24, c - 20); put_service(S_PUMP, c, c);
    put_service(S_TOWER, c + 4, c + 2); put_service(S_FIRE, c + 3, c + 4); put_service(S_POLICE, c - 8, c + 4); put_service(S_CLINIC, c + 8, c + 4);
    put_service(S_SCHOOL, c - 4, c - 4); put_service(S_LANDFILL, c + 36, c + 26); put_service(S_PARK, c - 12, c + 2); put_service(S_BIGPARK, c + 12, c - 6);
    put_service(S_LIB, c - 10, c - 12); put_service(S_HALL, c, c - 12);
    milestone = 6;
    recompute_roads(); compute_coverage();
    for (int i = 0; i < days; i++) tick_day();
    sandbox = 0; money = START_MONEY; milestone = 0;
    for (int i = 0; i < 7; i++) if (population >= mile[i].pop) milestone = i;
}

/* ---------------------------------------------------------------- interface */
enum { ST_TITLE, ST_PLAY };
static int state = ST_TITLE, menu, win, hide_ui, show_map = 1, show_fps, drag_x = -1, drag_z, level_target, has_save, mouse_x, mouse_y;
static int speed = 1, paused;
static float terra_t, status_t, fps_val;
static char status[120];
static unsigned int mini[N * N];
static float mini_t;
static void text(BgxCanvas *c, int x, int y, const char *s, unsigned int color) { bgx_text_shadow(c, x, y, s, color, ui); }
static int tw(const char *s) { return bgx_text_width(s, ui); }
static int lh(void) { return 18 * ui; }
static int tbh(void) { return 20 * ui; }
static int cat_w(void) { return 82 * ui; }
static int sub_w(void) { return 236 * ui; }
static int map_size(void) { return N * ui; }
static int cur_menu_count(void) { return sel_cat == CAT_LAYERS ? OV_COUNT : cats[sel_cat].n; }
static int sub_open(void) { return sel_cat >= 0 && sel_cat < CAT_COUNT && (sel_cat == CAT_LAYERS || cats[sel_cat].n > 1); }
static int sub_h(void) { return sel_cat < 0 ? 0 : cur_menu_count() * lh() + 6; }
static int win_x(void) { return view_w / 2 - 190 * ui; }
static int win_y(void) { return tbh() + 8; }
static int win_w(void) { return 380 * ui; }
static int win_h(void) { return win == 1 ? 330 * ui : (P_COUNT + 3) * (lh() + 2) + 8; }
static int over_ui(int mx, int my)
{
    if (state != ST_PLAY) return 0;
    if (menu) return 1;
    if (hide_ui) return my < tbh();
    if (my < tbh()) return 1;
    if (my >= view_h - lh() - 2) return 1;
    if (mx < cat_w() && my >= tbh() && my < tbh() + CAT_COUNT * lh() + 6) return 1;
    if (sub_open() && mx >= cat_w() && mx < cat_w() + sub_w() && my >= tbh() && my < tbh() + sub_h()) return 1;
    if (show_map && mx < map_size() + 6 && my >= view_h - lh() - 8 - map_size()) return 1;
    if (win && mx >= win_x() && mx < win_x() + win_w() && my >= win_y() && my < win_y() + win_h()) return 1;
    return 0;
}
static int hit(int x, int y, int w, int h) { return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h; }
static int button(BgxCanvas *c, int x, int y, int w, int h, const char *label, unsigned int col, int active, int lclick)
{
    int over = hit(x, y, w, h);
    bgx_fill(c, x, y, w, h, active ? 0xffffff : 0x101418);
    bgx_fill(c, x + 1, y + 1, w - 2, h - 2, over ? col + 0x303030 : col);
    text(c, x + (w - tw(label)) / 2, y + (h - 16 * ui) / 2, label, 0xffffff);
    return lclick && over;
}
/* draws a string wrapped to max characters per line, returns the line count */
static int wrapped(BgxCanvas *c, int x, int y, const char *s, int maxc, unsigned int col)
{
    char line[160];
    int lines = 0;
    while (*s) {
        int n = 0, cp = 0, lastsp = -1;
        while (s[n] && cp < maxc) {
            if (s[n] == ' ') lastsp = n;
            if (((unsigned char)s[n] & 0xc0) != 0x80) cp++;
            n++;
            while (s[n] && ((unsigned char)s[n] & 0xc0) == 0x80) n++;
        }
        if (s[n] && lastsp > 0) n = lastsp;
        int m = n < 158 ? n : 158;
        for (int i = 0; i < m; i++) line[i] = s[i];
        line[m] = 0;
        text(c, x, y + lines * lh(), line, col);
        lines++;
        s += n; while (*s == ' ') s++;
        if (lines > 6) break;
    }
    return lines;
}
static int ncp(const char *s) { int cp = 0; while (*s) { if (((unsigned char)*s & 0xc0) != 0x80) cp++; s++; } return cp; }

static void minimap_update(void)
{
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) {
        unsigned int c;
        float r, g, b;
        int i = bld_at(x, z);
        if (watr[z][x]) c = road[z][x] ? 0x808890 : 0x3f78b8;
        else if (road[z][x]) c = road[z][x] == 3 ? 0xe0e0a0 : 0xc8c8c8;
        else if (i >= 0) c = bl[i].svc ? sdef[bl[i].svc].color : (zdef[bl[i].zone].color & 0xfcfcfc);
        else if (zone[z][x]) c = (zdef[zone[z][x]].color >> 1 & 0x7f7f7f) + 0x303030;
        else { ground_color(x, z, &r, &g, &b); c = ((unsigned)(r * 255) << 16) | ((unsigned)(g * 255) << 8) | (unsigned)(b * 255); if (tree[z][x]) c = 0x2a6a30; }
        mini[z * N + x] = 0xff000000u | c;
    }
}
static const char *month_name[12] = {"янв", "фев", "мар", "апр", "май", "июн", "июл", "авг", "сен", "окт", "ноя", "дек"};

static void draw_budget(BgxCanvas *c, int lclick)
{
    int x = win_x(), y = win_y(), w = win_w(), h = win_h(), l = lh();
    char t[140];
    bgx_fill(c, x - 2, y - 2, w + 4, h + 4, 0xffffff); bgx_fill(c, x, y, w, h, 0x182030);
    text(c, x + 8, y + 4, "Бюджет города (в месяц)", 0xffe080);
    if (button(c, x + w - 24 * ui, y + 2, 20 * ui, l - 2, "x", 0x803030, 0, lclick)) win = 0;
    const char *names[4] = {"Жилые зоны", "Торговля", "Промышленность", "Офисы"};
    int ry = y + 4 + l + 4;
    for (int i = 0; i < 4; i++) {
        msg(t, sizeof(t), "%s: $%m", names[i], (int)inc_parts[i]);
        text(c, x + 8, ry, t, 0x90ff90);
        msg(t, sizeof(t), "налог %d%%", (int)taxes[i]);
        text(c, x + w - 170 * ui, ry, t, 0xffffff);
        if (button(c, x + w - 56 * ui, ry, 24 * ui, l - 2, "-", 0x803030, 0, lclick) && taxes[i] > 0) taxes[i] -= 1;
        if (button(c, x + w - 28 * ui, ry, 24 * ui, l - 2, "+", 0x308030, 0, lclick) && taxes[i] < 25) taxes[i] += 1;
        ry += l + 2;
    }
    msg(t, sizeof(t), "Дороги $%m  Службы $%m  Законы $%m", (int)exp_roads, (int)exp_svc, (int)exp_pol); text(c, x + 8, ry, t, 0xff9090); ry += l;
    msg(t, sizeof(t), "Кредит $%m  Всего расходов $%m", (int)exp_loans, (int)exp_month); text(c, x + 8, ry, t, 0xff9090); ry += l;
    msg(t, sizeof(t), "Итого в месяц: %s$%m", inc_month >= exp_month ? "+" : "", (int)(inc_month - exp_month));
    text(c, x + 8, ry, t, inc_month >= exp_month ? 0x70ff70 : 0xff6060); ry += l + 4;
    if (loan_left > 0) { msg(t, sizeof(t), "Кредит: осталось %d мес., платёж $%m", loan_left, loan_pay); text(c, x + 8, ry, t, 0xffffff); }
    else {
        text(c, x + 8, ry, "Кредит:", 0xffffff);
        static const int amts[3] = {10000, 30000, 100000};
        for (int i = 0; i < 3; i++) { msg(t, sizeof(t), "%m", amts[i]); if (button(c, x + 8 + 80 * ui + i * 90 * ui, ry - 2, 84 * ui, l, t, 0x305080, 0, lclick)) take_loan(amts[i]); }
    }
    ry += l + 6;
    int gh_ = h - (ry - y) - 10, gw = w - 16;      /* history charts */
    if (gh_ > 20) {
        bgx_fill(c, x + 8, ry, gw, gh_, 0x0c1018);
        int mp = 1, mm = 1;
        for (int i = 0; i < hist_n; i++) { if (hist_pop[i] > mp) mp = hist_pop[i]; if (hist_money[i] > mm) mm = hist_money[i]; if (-hist_money[i] > mm) mm = -hist_money[i]; }
        int bw = gw / 60 > 0 ? gw / 60 : 1;
        for (int i = 0; i < hist_n; i++) {
            int ph = hist_pop[i] * (gh_ - 2) / mp, mh = hist_money[i] * (gh_ / 2 - 1) / mm;
            bgx_fill(c, x + 8 + i * bw, ry + gh_ - 1 - ph, bw - 1 > 0 ? bw - 1 : 1, ph, 0x4a90e0);
            if (mh >= 0) bgx_fill(c, x + 8 + i * bw, ry + gh_ / 2 - mh, 1, mh, 0x50d060); else bgx_fill(c, x + 8 + i * bw, ry + gh_ / 2, 1, -mh, 0xe05050);
        }
        text(c, x + 12, ry + 2, "население / казна по месяцам", 0x909090);
    }
}
static void draw_policies(BgxCanvas *c, int lclick)
{
    int x = win_x(), y = win_y(), w = win_w(), h = win_h(), l = lh();
    bgx_fill(c, x - 2, y - 2, w + 4, h + 4, 0xffffff); bgx_fill(c, x, y, w, h, 0x182030);
    text(c, x + 8, y + 4, "Законы города", 0xffe080);
    if (button(c, x + w - 24 * ui, y + 2, 20 * ui, l - 2, "x", 0x803030, 0, lclick)) win = 0;
    int ry = y + l + 8;
    for (int i = 0; i < P_COUNT; i++) {
        if (button(c, x + 8, ry, w - 16, l, pdef[i].name, policy[i] ? 0x2a7a3a : 0x2a3444, policy[i], lclick)) { policy[i] ^= 1; cov_dirty = 1; sfx(SD_CLICK, 120); }
        if (hit(x + 8, ry, w - 16, l)) { bgx_fill(c, x + 4, y + h - 2 * l - 8, w - 8, 2 * l + 4, 0x101820); wrapped(c, x + 8, y + h - 2 * l - 6, pdef[i].desc, (w - 16) / (8 * ui), 0xc0d8ff); }
        ry += l + 2;
    }
}
static void draw_ui(BgxCanvas *c, int lclick)
{
    char t[160];
    int l = lh(), bar = tbh();
    bgx_fill(c, 0, 0, view_w, bar, 0x1c2128);       /* the top bar */
    int year = day / 360 + 1, mon = day / DAYS_PER_MONTH % 12;
    msg(t, sizeof(t), "$%m", (int)money);
    text(c, 6, 2 * ui, t, money >= 0 ? 0x80ff80 : 0xff6060);
    int x = 6 + tw(t) + 6 * ui;
    msg(t, sizeof(t), "(%s%m)", inc_month >= exp_month ? "+" : "", (int)(inc_month - exp_month));
    text(c, x, 2 * ui, t, inc_month >= exp_month ? 0x60c060 : 0xd06060); x += tw(t) + 12 * ui;
    msg(t, sizeof(t), "Нас. %m", population); text(c, x, 2 * ui, t, 0xffffff); x += tw(t) + 10 * ui;
    msg(t, sizeof(t), "Раб. %m", jobs); text(c, x, 2 * ui, t, 0xc0c0ff); x += tw(t) + 10 * ui;
    msg(t, sizeof(t), "Сч. %d%%", (int)avg_happy); text(c, x, 2 * ui, t, avg_happy > 60 ? 0xa0ff80 : avg_happy > 40 ? 0xffe070 : 0xff8060); x += tw(t) + 10 * ui;
    msg(t, sizeof(t), "ЭЛ %d/%d", (int)power_supply, (int)power_demand); text(c, x, 2 * ui, t, power_supply >= power_demand ? 0xffe060 : 0xff5050); x += tw(t) + 8 * ui;
    msg(t, sizeof(t), "ВОДА %d/%d", (int)water_supply, (int)water_demand); text(c, x, 2 * ui, t, water_supply >= water_demand ? 0x70c0ff : 0xff5050); x += tw(t) + 8 * ui;
    msg(t, sizeof(t), "%s %d г.%d", month_name[mon], day % DAYS_PER_MONTH + 1, year);
    int rx = view_w - 3 * 22 * ui - 8;
    int pw = 26 * ui, px = rx - pw - 6 * ui;               /* the pause button */
    if (x + tw(t) + pw + 30 * ui < rx) text(c, px - tw(t) - 10 * ui, 2 * ui, t, 0xffffff);
    if (button(c, px, 2, pw, bar - 4, paused ? ">" : "II", paused ? 0x2a6a3a : 0x3a4250, paused, lclick)) paused = !paused;
    static const unsigned int dc[3] = {0x50d050, 0x4a80ff, 0xf0c030};
    static const char *dn[3] = {"Ж", "Т", "П"};
    for (int i = 0; i < 3; i++) {
        int bx = rx + i * 22 * ui, bh = (int)(demand[i] / 100.0f * (bar - 4));
        bgx_fill(c, bx, 2, 18 * ui, bar - 4, 0x303840);
        bgx_fill(c, bx, bar - 2 - bh, 18 * ui, bh, dc[i]);
        text(c, bx + 5 * ui, 2 * ui, dn[i], 0xffffff);
    }
    if (hide_ui) return;
    bgx_fill(c, 0, bar, cat_w(), CAT_COUNT * l + 6, 0x141820);   /* categories */
    for (int i = 0; i < CAT_COUNT; i++) {
        int act = sel_cat == i || (i == CAT_LAYERS && overlay) || (i == CAT_BUDGET && win == 1) || (i == CAT_POLICY && win == 2);
        if (button(c, 2, bar + 3 + i * l, cat_w() - 4, l - 2, cat_names[i], act ? 0x3a5a8a : 0x2a3040, act, lclick)) {
            sfx(SD_CLICK, 120);
            if (i == CAT_BULL) { sel_tool = TL_BULL; sel_cat = CAT_BULL; win = 0; }
            else if (i == CAT_BUDGET) { win = win == 1 ? 0 : 1; sel_cat = -1; }
            else if (i == CAT_POLICY) { win = win == 2 ? 0 : 2; sel_cat = -1; }
            else { sel_cat = sel_cat == i ? -1 : i; win = 0; if (sel_cat >= 0 && cats[i].n == 1) sel_tool = cats[i].tools[0]; }
        }
    }
    if (sub_open()) {                                             /* the tools of a category */
        int sx = cat_w(), n = cur_menu_count();
        bgx_fill(c, sx, bar, sub_w(), sub_h(), 0x141820);
        for (int i = 0; i < n; i++) {
            int ry = bar + 3 + i * l;
            if (sel_cat == CAT_LAYERS) {
                if (button(c, sx + 2, ry, sub_w() - 4, l - 2, ov_names[i], overlay == i ? 0x3a5a8a : 0x2a3040, overlay == i, lclick)) { overlay = i; sfx(SD_CLICK, 100); }
                continue;
            }
            int tl = cats[sel_cat].tools[i], lock = !unlocked(tool_unlock(tl)), cost = tool_cost(tl);
            if (button(c, sx + 2, ry, sub_w() - 4, l - 2, "", lock ? 0x262626 : sel_tool == tl ? 0x3a5a8a : 0x2a3040, sel_tool == tl, lclick) && !lock) { sel_tool = tl; sel_rot = 0; sfx(SD_CLICK, 100); }
            bgx_fill(c, sx + 5, ry + 3 * ui, 6 * ui, l - 8 * ui, tool_color(tl));
            text(c, sx + 5 + 10 * ui, ry + (l - 2 - 16 * ui) / 2, tool_name(tl), lock ? 0x707070 : 0xffffff);
            if (lock) { msg(t, sizeof(t), "от %m", tool_unlock(tl)); text(c, sx + sub_w() - 6 - tw(t), ry + (l - 2 - 16 * ui) / 2, t, 0xc08040); }
            else if (cost) { msg(t, sizeof(t), "$%m", cost); text(c, sx + sub_w() - 6 - tw(t), ry + (l - 2 - 16 * ui) / 2, t, 0xffe890); }
        }
    }
    if (win == 1) draw_budget(c, lclick); else if (win == 2) draw_policies(c, lclick);
    if (show_map) {                                               /* minimap */
        int ms = map_size(), mx0 = 4, my0 = view_h - l - 6 - ms;
        bgx_fill(c, mx0 - 2, my0 - 2, ms + 4, ms + 4, 0xffffff);
        bgx_image(c, mx0, my0, mini, N, N, ui);
        int cx = mx0 + (int)(cam_x * ui), cz = my0 + (int)(cam_z * ui);
        bgx_frame(c, cx - 8 * ui, cz - 6 * ui, 16 * ui, 12 * ui, 1, 0xffffff);
        if (lclick && hit(mx0, my0, ms, ms)) { cam_x = clampf((float)(mouse_x - mx0) / ui, 0, N); cam_z = clampf((float)(mouse_y - my0) / ui, 0, N); }
    }
    int ty = bar + 4, vis = 0;                                    /* messages */
    int maxc = (view_w - cat_w() - sub_w() - 40 * ui) / (8 * ui);
    if (maxc < 24) maxc = 24;
    for (int i = toast_n - 1; i >= 0 && vis < 4; i--) {
        if (toast_age[i] > 12) continue;
        unsigned int col = toast_kind[i] == 1 ? 0xff9a8a : toast_kind[i] == 2 ? 0xffe070 : 0xa8ffb0;
        int nl = (ncp(toast_txt[i]) + maxc - 1) / maxc;
        if (nl < 1) nl = 1;
        if (nl > 3) nl = 3;
        int tx = view_w - maxc * 8 * ui - 12;
        bgx_fill(c, tx - 4, ty - 2, maxc * 8 * ui + 8, nl * l + 2, 0x0c1016);
        nl = wrapped(c, tx, ty, toast_txt[i], maxc, col);
        ty += nl * l + 4; vis++;
    }
    bgx_fill(c, 0, view_h - l - 2, view_w, l + 2, 0x1c2128);      /* the bottom strip */
    if (sel_tool) {
        int cost = tool_cost(sel_tool);
        if (cost) msg(t, sizeof(t), "%s - $%m. %s", tool_name(sel_tool), cost, tool_desc(sel_tool)); else msg(t, sizeof(t), "%s. %s", tool_name(sel_tool), tool_desc(sel_tool));
        if (status_t > 0) text(c, 6, view_h - l, status, 0xffe070); else text(c, 6, view_h - l, t, 0xd0d8e8);
    }
    if (hov_x >= 0 && !over_ui(mouse_x, mouse_y) && !menu) {
        int i = bld_at(hov_x, hov_z), n = 0;
        t[0] = 0;
        if (i >= 0) {
            const Bld *b = &bl[i];
            if (b->svc) msg(t, sizeof(t), "%s%s", sdef[b->svc].name, b->build_days ? " (стройка)" : "");
            else if (b->collapsed) msg(t, sizeof(t), "Руины");
            else if (b->abandoned) msg(t, sizeof(t), "%s: заброшено", zdef[b->zone].shortn);
            else {
                msg(t, sizeof(t), "%s ур.%d  жит./раб. %d/%d  счастье %d%%", zdef[b->zone].shortn, b->level, b->occ, b->cap, (int)b->happy);
                n = slen(t);
                if (b->prob & PR_POWER) { msg(t + n, (int)sizeof(t) - n, "  нет эл."); n = slen(t); }
                if (b->prob & PR_WATER) { msg(t + n, (int)sizeof(t) - n, "  нет воды"); n = slen(t); }
                if (b->prob & PR_ROAD) { msg(t + n, (int)sizeof(t) - n, "  нет дороги"); n = slen(t); }
                if (b->prob & PR_GARB) msg(t + n, (int)sizeof(t) - n, "  мусор");
            }
        } else if (road[hov_z][hov_x]) msg(t, sizeof(t), "%s%s", rdef[road[hov_z][hov_x]].name, watr[hov_z][hov_x] ? " (мост)" : "");
        else if (watr[hov_z][hov_x]) msg(t, sizeof(t), "Вода");
        else msg(t, sizeof(t), "Земля: цена %d  загрязнение %d%%  выс. %d", lval[hov_z][hov_x] * 100 / 255, pollu[hov_z][hov_x] * 100 / 255, (int)(gh(hov_x + 0.5f, hov_z + 0.5f) * 4));
        if (t[0]) { int w = tw(t); bgx_fill(c, view_w - w - 12, view_h - l * 2 - 6, w + 8, l, 0x0c1016); text(c, view_w - w - 8, view_h - l * 2 - 6, t, 0xffffff); }
    }
    if (paused) {
        const char *p1 = "ПАУЗА - время стоит, строить можно", *p2 = "Пробел или кнопка II в углу - продолжить";
        int w = tw(p1) > tw(p2) ? tw(p1) : tw(p2);
        bgx_fill(c, view_w / 2 - w / 2 - 8, bar + 4 + l * 4, w + 16, l * 2 + 8, 0x0c1016);
        text(c, view_w / 2 - tw(p1) / 2, bar + 8 + l * 4, p1, 0xffe070);
        text(c, view_w / 2 - tw(p2) / 2, bar + 8 + l * 5, p2, 0xc0c0c0);
    }
    if (show_fps) { msg(t, sizeof(t), "%d fps", (int)fps_val); text(c, view_w - tw(t) - 6, bar + 2, t, 0xffff80); }
}
static const char *help_lines[] = {
    "Управление", "",
    "ЛКМ - строить (дороги, зоны, ландшафт можно тянуть)", "ПКМ - перетаскивание карты, колесо - приближение",
    "WASD / стрелки - камера, Q E - поворот, R - повернуть здание", "[ ] - размер кисти, B - бульдозер, Tab - слои, M - миникарта",
    "P - законы, H - скрыть интерфейс, F3 - частота кадров", "1 / 2 / 3 - скорость, Пробел - пауза, F5 / F9 - сохранить / загрузить",
    "", "Стройте дороги от шоссе у края карты: оно связывает город с миром.", "Электричество и вода идут по дорогам от станций.",
    "Зоны красьте не дальше 3 клеток от улицы или проспекта.", "Больше жителей - открываются новые постройки.",
    "", "Esc - меню",
};
static void draw_menu(BgxCanvas *c, int lclick, int in_game)
{
    int bw = 200 * ui, bh = 24 * ui, x = view_w / 2 - bw / 2, y = view_h / 2 - 60 * ui;
    if (menu == 2) {
        int cnt = (int)(sizeof(help_lines) / sizeof(help_lines[0])), w = 560 * ui, h = (cnt + 2) * lh() + 8, hx, hy = 20 * ui;
        if (w > view_w) w = view_w;
        hx = view_w / 2 - w / 2;
        bgx_fill(c, hx - 2, hy - 2, w + 4, h + 4, 0xffffff); bgx_fill(c, hx, hy, w, h, 0x182030);
        for (int i = 0; i < cnt; i++) text(c, hx + 8, hy + 4 + i * lh(), help_lines[i], i == 0 ? 0xffe080 : 0xe0e8f8);
        if (button(c, view_w / 2 - 60 * ui, hy + h - lh() - 2, 120 * ui, lh() - 2, "Назад", 0x305080, 0, lclick)) menu = in_game ? 1 : 0;
        return;
    }
    if (in_game) { bgx_blend(c, 0, 0, view_w, view_h, 0x000000, 110); text(c, view_w / 2 - tw("Пауза") / 2, y - 30 * ui, "Пауза", 0xffe080); }
    else {
        int w3 = bgx_text_width("BS: Cities", 3 * ui);
        bgx_text_shadow(c, view_w / 2 - w3 / 2, y - 90 * ui, "BS: Cities", 0xffffff, 3 * ui);
        text(c, view_w / 2 - tw("градостроительный симулятор") / 2, y - 30 * ui, "градостроительный симулятор", 0xc0d0ff);
    }
    int n = 0;
    if (in_game) {
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Продолжить", 0x2a6a3a, 0, lclick)) { menu = 0; paused = 0; }
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Сохранить (F5)", 0x2a3a6a, 0, lclick)) { save_game(); menu = 0; paused = 0; }
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Загрузить (F9)", 0x2a3a6a, 0, lclick)) { if (load_game()) toast("Город загружен", 0); else toast("Нет сохранения", 1); menu = 0; paused = 0; }
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Управление", 0x2a3a6a, 0, lclick)) menu = 2;
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "В главное меню", 0x6a3a2a, 0, lclick)) { save_game(); state = ST_TITLE; menu = 0; paused = 0; gen_map(); demo_city(120); }
    } else {
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Новый город", 0x2a6a3a, 0, lclick)) { gen_map(); sandbox = 0; state = ST_PLAY; paused = 1; menu = 0; sel_cat = CAT_ROAD; sel_tool = TL_ROAD1; toast("Постройте дорогу от шоссе и разметьте зоны", 2); minimap_update(); }
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Песочница", 0x2a5a6a, 0, lclick)) { gen_map(); sandbox = 1; money = 9999999; state = ST_PLAY; paused = 1; menu = 0; sel_cat = CAT_ROAD; sel_tool = TL_ROAD1; minimap_update(); }
        if (has_save && button(c, x, y + n++ * (bh + 6), bw, bh, "Продолжить", 0x2a3a6a, 0, lclick)) { if (load_game()) { state = ST_PLAY; paused = 1; menu = 0; minimap_update(); } }
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Управление", 0x2a3a6a, 0, lclick)) menu = 2;
        if (button(c, x, y + n++ * (bh + 6), bw, bh, "Выход", 0x6a3a2a, 0, lclick)) menu = -1;
    }
}

/* ---------------------------------------------------------------- tools */
static int use_tool(int tl, int x, int z, int click)
{
    int done = 0;
    if (tl >= TL_ROAD1 && tl <= TL_ROAD3) {
        int type = tl - TL_ROAD1 + 1;
        if (!unlocked(rdef[type].unlock)) { toast("Откроется позже: растите население", 1); return 0; }
        done = build_road(x, z, type);
    } else if (tl >= TL_ZONE0 && tl <= TL_ZONE_LAST) {
        int zn = tl - TL_ZONE0;
        if (!unlocked(zdef[zn].unlock)) { toast("Откроется позже: растите население", 1); return 0; }
        for (int dz = -(brush - 1); dz <= brush - 1; dz++) for (int dx = -(brush - 1); dx <= brush - 1; dx++) done |= paint_zone(x + dx, z + dz, zn);
    } else if (tl >= TL_SVC0 && tl <= TL_SVC_LAST) {
        if (click) done = place_service(tl - TL_SVC0, x, z, sel_rot);
    } else if (tl == TL_BULL) {
        for (int dz = -(brush - 1); dz <= brush - 1; dz++) for (int dx = -(brush - 1); dx <= brush - 1; dx++) done |= bulldoze_cell(x + dx, z + dz);
        if (done) sfx(SD_BULL, 140);
        return done;
    } else if (tl == TL_TREE) {
        for (int dz = -(brush - 1); dz <= brush - 1; dz++) for (int dx = -(brush - 1); dx <= brush - 1; dx++) {
            int xx = x + dx, zz = z + dz;
            if (inb(xx, zz) && !watr[zz][xx] && !road[zz][xx] && bid[zz][xx] < 0 && !tree[zz][xx] && spend(15)) { tree[zz][xx] = 1; done = 1; }
        }
    } else if (click && tl == TL_DFIRE) { int i = bld_at(x, z); if (i >= 0) ignite(i); }
    else if (click && tl == TL_DMETEOR && !meteor.on) { meteor.on = 1; meteor.x = hov_wx; meteor.z = hov_wz; meteor.t = 0; meteor.y = 60; }
    else if (click && tl == TL_DQUAKE) quake();
    else if (click && tl == TL_DTORNADO && !tornado.on) start_tornado();
    if (done) sfx(SD_BUILD, 90);
    return done;
}
static void apply_line(int tl, int x0, int z0, int x1, int z1, int click)
{
    int dx = abs(x1 - x0), dz = abs(z1 - z0), sx = x0 < x1 ? 1 : -1, sz = z0 < z1 ? 1 : -1, err = dx - dz;
    for (int guard = 0; guard < 400; guard++) {
        use_tool(tl, x0, z0, click);
        if (x0 == x1 && z0 == z1) break;
        int e2 = 2 * err;
        if (e2 > -dz) { err -= dz; x0 += sx; }
        if (e2 < dx) { err += dx; z0 += sz; }
    }
}

/* ---------------------------------------------------------------- the screen */
static int open_screen(int target_w)
{
    int w = target_w, h = target_w * 10 / 16;
    uint32_t bytes = 0;
#ifdef BREACH_HOST
    unsigned char *memory = plat_gl_memory(&bytes);
#else
    int dw = 640, dh = 400;
    if (!bgx_display(&dw, &dh)) { w = dw < target_w ? dw : target_w; h = (int)((long long)w * dh / dw) & ~1; }
    bytes = 48U << 20;
    unsigned char *memory = barnix->memory(&bytes);
#endif
    uint32_t buffers = (uint32_t)w * h * 8;
    if (!memory || bytes < buffers + (12U << 20)) return -1;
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
        else return fail("bscities [low|mid|high]");
    }
    if (open_screen(target_w)) return fail("bscities: this display has no graphics mode or not enough memory");
    BgxCanvas *screen = bxgl_canvas();
    view_w = bxgl_width(); view_h = bxgl_height();
    ui = view_h >= 700 ? 2 : 1;
    rng_state = bgx_millis() | 1;
    snd_init();
#ifndef BREACH_HOST
    has_save = barnix->size(save_path) > (int)sizeof(SaveHead);
#endif
    glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glViewport(0, 0, view_w, view_h);
    gen_map();
    demo_city(auto_play ? 420 : 150);
    if (auto_play) { state = ST_PLAY; speed = 1; sel_cat = CAT_ZONE; sel_tool = TL_ZONE0 + Z_RL; cam_x = (float)N / 2; cam_z = (float)N / 2; cam_dist = 40; }
    mouse_x = view_w / 2; mouse_y = view_h / 2;
    minimap_update();
    unsigned int last = bgx_millis(), fps_start = last;
    int frame = 0, fps_frames = 0, drag = 0;
    for (;;) {
        unsigned int now = bgx_millis();
        float dt = clampf((now - last) * 0.001f, 0.0005f, 0.2f);
        last = now;
        fps_frames++;
        if (now - fps_start >= 1000) { fps_val = fps_frames * 1000.0f / (now - fps_start); fps_frames = 0; fps_start = now; }
        BgxEvent e;
        int k_esc = 0, k_space = 0, k_f5 = 0, k_f9 = 0, k_tab = 0, k_b = 0, k_m = 0, k_h = 0, k_p = 0, k_r = 0, k_f1 = 0, k_f3 = 0, k_lb = 0, k_rb = 0, k_speed = 0;
        while (bgx_poll(&e)) if (e.type == BGX_PRESS && !e.repeat) {
            switch (e.code) {
            case BGX_KEY_ESC: k_esc = 1; break; case BGX_KEY_SPACE: k_space = 1; break; case 0x3f: k_f5 = 1; break; case 0x43: k_f9 = 1; break;
            case BGX_KEY_TAB: k_tab = 1; break; case 0x30: k_b = 1; break; case 0x32: k_m = 1; break; case 0x23: k_h = 1; break; case 0x19: k_p = 1; break;
            case BGX_KEY_R: k_r = 1; break; case BGX_KEY_F1: k_f1 = 1; break; case BGX_KEY_F3: k_f3 = 1; break; case 0x1a: k_lb = 1; break; case 0x1b: k_rb = 1; break;
            case BGX_KEY_1: k_speed = 1; break; case BGX_KEY_1 + 1: k_speed = 2; break; case BGX_KEY_1 + 2: k_speed = 3; break;
            }
        }
        BgxMouse m;
        bgx_mouse(&m);
        mouse_x = clampi(mouse_x + m.dx, 0, view_w - 1); mouse_y = clampi(mouse_y + m.dy, 0, view_h - 1);
#ifdef BREACH_HOST
        if (m.pressed) { mouse_x = m.x * view_w / 640; mouse_y = m.y * view_h / 400; }
#endif
        int lclick = (m.pressed & 1) != 0, held = (m.buttons & 1) != 0;
        if (snd_gap > 0) snd_gap -= dt;
        if (status_t > 0) status_t -= dt;
        for (int i = 0; i < toast_n; i++) toast_age[i] += dt;
        if (k_f3) show_fps = !show_fps;
        if (menu == -1) break;
        if (state == ST_TITLE) {
            cam_yaw += dt * 0.08f; cam_dist = 46; cam_x = N / 2; cam_z = N / 2;
            if (!menu && k_esc) menu = -1;
            tod += dt / 90.0f; if (tod >= 1) tod -= 1;
            day_t += dt; if (day_t > 1.5f) { day_t = 0; tick_day(); }
            vehicles_update(dt);
        } else {
            if (k_f1) menu = menu == 2 ? 0 : 2;
            if (k_esc) { if (menu) menu = menu == 2 ? 1 : 0; else if (win) win = 0; else if (sub_open()) sel_cat = -1; else menu = 1; }
            if (k_space) paused = !paused;
            if (k_speed) { speed = k_speed; paused = 0; }
            if (k_f5) save_game();
            if (k_f9) { if (load_game()) toast("Город загружен", 0); else toast("Нет сохранения", 1); }
            if (k_tab) overlay = (overlay + 1) % OV_COUNT;
            if (k_b) { sel_tool = TL_BULL; sel_cat = CAT_BULL; }
            if (k_m) show_map = !show_map;
            if (k_h) hide_ui = !hide_ui;
            if (k_p) win = win == 2 ? 0 : 2;
            if (k_r) sel_rot ^= 1;
            if (k_lb && brush > 1) brush--;
            if (k_rb && brush < 4) brush++;
        }
        if (state == ST_PLAY && !menu) {                    /* camera and the simulation */
            if (m.wheel) cam_dist = clampf(cam_dist - (m.wheel > 0 ? 4.0f : -4.0f), 8, 90);
            float mv = dt * cam_dist * 0.9f, cy = cosf(cam_yaw), sy = sinf(cam_yaw);
            float f = (bgx_key_held(0x11) || bgx_key_held(BGX_KEY_UP) ? 1.0f : 0) - (bgx_key_held(0x1f) || bgx_key_held(BGX_KEY_DOWN) ? 1.0f : 0);
            float s = (bgx_key_held(0x20) || bgx_key_held(BGX_KEY_RIGHT) ? 1.0f : 0) - (bgx_key_held(0x1e) || bgx_key_held(BGX_KEY_LEFT) ? 1.0f : 0);
            cam_x += -sy * f * mv + cy * s * mv; cam_z += -cy * f * mv - sy * s * mv;
            if (m.buttons & 2) { float k = cam_dist * 0.0022f; cam_x += -sy * m.dy * k - cy * m.dx * k; cam_z += -cy * m.dy * k + sy * m.dx * k; }
            if (bgx_key_held(BGX_KEY_Q)) cam_yaw += dt * 1.5f;
            if (bgx_key_held(BGX_KEY_E)) cam_yaw -= dt * 1.5f;
            if (bgx_key_held(0x0d)) cam_dist = clampf(cam_dist - dt * 30, 8, 90);
            if (bgx_key_held(0x0c)) cam_dist = clampf(cam_dist + dt * 30, 8, 90);
            cam_x = clampf(cam_x, 0, N); cam_z = clampf(cam_z, 0, N);
            if (!paused) {
                static const float rate[4] = {0, 1.6f, 4.0f, 10.0f};
                day_t += dt * rate[speed];
                int guard = 0;
                while (day_t >= 1 && guard++ < 4) { day_t -= 1; tick_day(); }
                if (day_t > 1) day_t = 1;
                tod += dt * rate[speed] / 48.0f; if (tod >= 1) tod -= 1;
                vehicles_update(dt * (speed > 1 ? 2 : 1));
                disasters_update(dt);
            }
            if (auto_play) {
                cam_yaw += dt * 0.15f; speed = 3;
                if (frame == 20) { start_tornado(); }
                if (frame == 60) { quake(); }
                if (frame == 100) { meteor.on = 1; meteor.x = N / 2 + 6; meteor.z = N / 2 + 2; meteor.t = 0; meteor.y = 60; }
                if (frame == 140) { for (int i = 0; i < nbl; i++) if (bl[i].alive && !bl[i].svc) { ignite(i); break; } }
                if (frame == 180) { sel_tool = TL_RAISE; terraform(N / 2 + 10, N / 2 - 10, TL_RAISE, 3, 0); terraform(N / 2 + 10, N / 2 - 10, TL_LOWER, 3, 0); sandbox = 1; money = 9999999; take_loan(10000); }
                if (frame == 200) { policy[P_GREENING] = 1; policy[P_HIGHRISE] = 1; }
            }
        }
        mini_t += dt;
        if (minimap_dirty && mini_t > 0.6f) { minimap_update(); minimap_dirty = 0; mini_t = 0; }
        float lit = clampf(0.5f - cosf(tod * 2 * PI_F) * 0.7f, 0.16f, 1.0f);
        set_camera();
        hov_x = hov_z = -1;
        int blocked = over_ui(mouse_x, mouse_y);
        if (state == ST_PLAY && !blocked) {
            float wx, wz;
            if (pick_ground(mouse_x, mouse_y, &wx, &wz)) { hov_wx = wx; hov_wz = wz; hov_x = (int)floorf(wx); hov_z = (int)floorf(wz); }
        }
        if (state == ST_PLAY && !menu && hov_x >= 0 && sel_tool) {   /* building with the mouse */
            int tl = sel_tool;
            if (tl >= TL_RAISE && tl <= TL_SMOOTH) {
                if (lclick) { level_target = (int)floorf(gh(hov_wx, hov_wz) / HS + 0.5f); terra_t = 0; }
                terra_t -= dt;
                if (held && terra_t <= 0) { terra_t = 0.07f; terraform(hov_wx, hov_wz, tl, brush, level_target); minimap_dirty = 1; }
            } else if (lclick) { drag = 1; drag_x = hov_x; drag_z = hov_z; use_tool(tl, hov_x, hov_z, 1); minimap_dirty = 1; }
            else if (held && drag && (tl <= TL_ZONE_LAST || tl == TL_BULL || tl == TL_TREE)) {
                if (hov_x != drag_x || hov_z != drag_z) { apply_line(tl, drag_x, drag_z, hov_x, hov_z, 0); drag_x = hov_x; drag_z = hov_z; minimap_dirty = 1; }
            }
        }
        if (!held) drag = 0;
        glClearColor(0.55f * lit, 0.75f * lit, 0.95f * lit, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        draw_scene(clock_t_);
        clock_t_ += dt;
        if (state == ST_PLAY && !menu) draw_cursor();
        glFinish();
        if (state == ST_PLAY) { draw_ui(screen, lclick && !menu); if (menu) draw_menu(screen, lclick, 1); }
        else draw_menu(screen, lclick, 0);
        bgx_fill(screen, mouse_x - 5, mouse_y, 11, 1, 0xffffff); bgx_fill(screen, mouse_x, mouse_y - 5, 1, 11, 0xffffff);
        bxgl_swap();
        frame++;
        if (max_frames && frame >= max_frames) break;
    }
    if (state == ST_PLAY && !auto_play) save_game();
#ifdef BREACH_HOST
    { char t[128]; msg(t, sizeof(t), "bscities: day %d pop %d jobs %d money %d buildings %d\n", day, population, jobs, (int)money, nbl); write(2, t, strlen(t)); }
#else
    bxgl_close();
    barnix->clear();
#endif
    return 0;
}
