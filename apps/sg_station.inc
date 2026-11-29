/* Silence of Cassiopeia for Barnix: chapter II, the station (station.gd, station_map.gd, player.gd, monster.gd of the original).
 * First person in the dark corridors of "Cassiopeia-7": a flashlight with a battery, a plasma pistol, reborn crew members that
 * back off from light and hunt by sound, six notes, doctor Lanskaya, three power cells, the reactor, the escape to the shuttle.
 * The plan of the station is the original one (a 32 x 24 grid of 4 m cells). Included by spacegun.c. */

#define CELL 4.0f
#define MW 32
#define MH 24
#define HEIGHT 3.6f
#define REACTOR_HEIGHT 8.0f
typedef struct { int x, y, w, h; } Rect;
enum { R_DOCK, R_HUB, R_MED, R_LAB, R_REACTOR, R_QUARTERS, R_STORAGE, R_COUNT };
static const Rect rooms[R_COUNT] = {{1, 9, 4, 5}, {11, 8, 8, 7}, {8, 1, 9, 5}, {21, 1, 8, 5}, {25, 9, 6, 7}, {8, 19, 13, 4}, {1, 17, 5, 5}};
static const char *room_name[R_COUNT] = {"Шлюз", "Центральный отсек", "Медотсек", "Лаборатория", "Реактор", "Каюты", "Склад"};
static const int corridors[8][4] = {{5, 11, 10, 11}, {13, 6, 13, 7}, {17, 3, 20, 3}, {23, 6, 23, 11}, {19, 12, 24, 12}, {15, 15, 15, 18}, {6, 20, 7, 20}, {3, 14, 3, 16}};
static const int door_def[9][3] = {{5, 11, 1}, {13, 6, 0}, {17, 3, 1}, {20, 3, 1}, {23, 6, 0}, {24, 12, 1}, {15, 18, 0}, {7, 20, 1}, {3, 14, 0}};
enum { IT_TERMINAL, IT_CELL, IT_NOTE, IT_BATTERY, IT_AMMO, IT_MEDKIT, IT_REACTOR };
typedef struct { int kind, cx, cy, param, taken; } Item;
static Item items[] = {
    {IT_TERMINAL, 14, 8, 0}, {IT_CELL, 9, 2, 1}, {IT_CELL, 28, 4, 2}, {IT_CELL, 20, 21, 3},
    {IT_NOTE, 2, 9, 1}, {IT_NOTE, 15, 1, 2}, {IT_NOTE, 22, 1, 3}, {IT_NOTE, 9, 22, 4}, {IT_NOTE, 1, 21, 5}, {IT_NOTE, 30, 9, 6},
    {IT_BATTERY, 4, 13, 0}, {IT_BATTERY, 18, 14, 0}, {IT_BATTERY, 21, 5, 0}, {IT_BATTERY, 13, 22, 0}, {IT_BATTERY, 5, 17, 0}, {IT_BATTERY, 23, 9, 0},
    {IT_AMMO, 16, 5, 0}, {IT_AMMO, 21, 12, 0}, {IT_AMMO, 1, 17, 0}, {IT_AMMO, 8, 21, 0}, {IT_AMMO, 28, 1, 0},
    {IT_MEDKIT, 8, 5, 0}, {IT_MEDKIT, 4, 21, 0}, {IT_MEDKIT, 25, 15, 0},
    {IT_REACTOR, 29, 12, 0},
};
#define NITEMS ((int)(sizeof(items) / sizeof(items[0])))
enum { M_BRUTE, M_LEAPER, M_SPITTER };
typedef struct { int kind, cx, cy, trigger; } MonDef;
static const MonDef mon_def[5] = {{M_BRUTE, 22, 12, -1}, {M_LEAPER, 16, 2, R_MED}, {M_SPITTER, 25, 5, R_LAB}, {M_BRUTE, 10, 21, R_QUARTERS}, {M_LEAPER, 2, 19, R_STORAGE}};
static const int surge_cells[4][2] = {{12, 13}, {8, 11}, {15, 17}, {17, 9}};
#define START_CX 2
#define START_CY 11
#define HATCH_CX 1
#define HATCH_CY 11
#define MAXMON 16
typedef struct { int kind, alive, dormant, trigger, def, state, lunging; float x, z, hp, hd, timer, atk_cd, spit_cd, lunge_t, lvx, lvz, phase, flash, hurt, dead_t, anim_t, atk_anim, speed_now; int stunned; } Mon;
static Mon mons[MAXMON]; static int nmons;
static unsigned char mon_killed[5];
static unsigned char grid[MH][MW];
static signed char room_id[MH][MW];
typedef struct { int cx, cy, axis; float open; } Door;
static Door doors[9];
static int bfs_d[MH][MW];                         /* distance to the player, refreshed twice a second */
static struct {
    float x, z, yaw, pitch, hp, battery, stamina, noise, fire_cd, recoil, hurt_t, bob, step_acc, since_hurt, kick;
    int ammo, cells, flash_on, alive, crouch;
} pc;
static struct { int power, met_lan, captain, first_cell, power_t_on, tank, intro, hatch_run; float power_timer, dead_t, lan_x, lan_z, flicker, end_t; int ended; } st;
static unsigned char saved_cells_taken[4], saved_items[NITEMS], saved_power, saved_met;
static float st_t, st_fade;
static char st_objective[120], st_toast[96], st_prompt[80]; static float st_toast_t;
static int note_open = -1;
static int cur_room = -1, last_room = -1;
static const int cell_of_world_x(float x) { return (int)floorf(x / CELL); }
static int is_floor(int cx, int cy) { return cx >= 0 && cy >= 0 && cx < MW && cy < MH && grid[cy][cx]; }
static float wx(int cx) { return cx * CELL + CELL * 0.5f; }
static float room_height(int cx, int cy) { return room_id[cy][cx] == R_REACTOR ? REACTOR_HEIGHT : HEIGHT; }

static void station_map_init(void)
{
    memset(grid, 0, sizeof(grid)); memset(room_id, -1, sizeof(room_id));
    for (int r = 0; r < R_COUNT; r++) for (int y = rooms[r].y; y < rooms[r].y + rooms[r].h; y++) for (int x = rooms[r].x; x < rooms[r].x + rooms[r].w; x++) { grid[y][x] = 1; room_id[y][x] = (signed char)r; }
    for (int i = 0; i < 8; i++) {
        int x0 = corridors[i][0], y0 = corridors[i][1], x1 = corridors[i][2], y1 = corridors[i][3];
        for (int y = y0 < y1 ? y0 : y1; y <= (y0 < y1 ? y1 : y0); y++) for (int x = x0 < x1 ? x0 : x1; x <= (x0 < x1 ? x1 : x0); x++) grid[y][x] = 1;
    }
    for (int i = 0; i < 9; i++) { doors[i].cx = door_def[i][0]; doors[i].cy = door_def[i][1]; doors[i].axis = door_def[i][2]; doors[i].open = 0; }
}
static void toast(const char *t) { msg(st_toast, sizeof(st_toast), "%s", t); st_toast_t = 4; }
static void set_objective(const char *t) { msg(st_objective, sizeof(st_objective), "%s", t); }
static void update_cell_objective(void)
{
    if (st.power) return;
    if (pc.cells >= 3) set_objective("Вставьте энергоячейки в пульт реактора (восточный отсек)");
    else { char t[120]; msg(t, sizeof(t), "Найдите энергоячейки: медотсек, лаборатория, каюты  (%d/3)", pc.cells); set_objective(t); }
}
static int door_blocks(int cx, int cy)
{
    for (int i = 0; i < 9; i++) if (doors[i].cx == cx && doors[i].cy == cy && doors[i].open < 0.75f) return 1;
    return 0;
}
static int solid_at(float x, float z, float r)
{
    static const float ox[4] = {-1, 1, -1, 1}, oz[4] = {-1, -1, 1, 1};
    for (int k = 0; k < 4; k++) {
        int cx = (int)floorf((x + ox[k] * r) / CELL), cy = (int)floorf((z + oz[k] * r) / CELL);
        if (!is_floor(cx, cy) || door_blocks(cx, cy)) return 1;
    }
    return 0;
}
static int los(float x0, float z0, float x1, float z1)
{
    float dx = x1 - x0, dz = z1 - z0, l = sqrtf(dx * dx + dz * dz); int n = (int)(l / 0.8f) + 1;
    for (int i = 1; i < n; i++) { float t = (float)i / n; int cx = (int)floorf((x0 + dx * t) / CELL), cy = (int)floorf((z0 + dz * t) / CELL); if (!is_floor(cx, cy) || door_blocks(cx, cy)) return 0; }
    return 1;
}
static void bfs_update(void)
{
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) bfs_d[y][x] = 9999;
    static short q[MW * MH]; int h = 0, t = 0;
    int px = (int)floorf(pc.x / CELL), py = (int)floorf(pc.z / CELL);
    if (!is_floor(px, py)) return;
    bfs_d[py][px] = 0; q[t++] = (short)(py * MW + px);
    while (h < t) {
        int c = q[h++], x = c % MW, y = c / MW;
        static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) { int nx = x + dx[k], ny = y + dy[k]; if (is_floor(nx, ny) && bfs_d[ny][nx] == 9999) { bfs_d[ny][nx] = bfs_d[y][x] + 1; q[t++] = (short)(ny * MW + nx); } }
    }
}

static void mon_spawn(int def_i, int kind, int cx, int cy, int dormant, int trigger)
{
    if (nmons >= MAXMON) { int any = 0; for (int i = 0; i < nmons; i++) if (!mons[i].alive && mons[i].dead_t > 6) any = 1; if (!any) return; }
    int slot = -1;
    for (int i = 0; i < nmons; i++) if (!mons[i].alive && mons[i].dead_t > 6) { slot = i; break; }
    if (slot < 0) slot = nmons++;
    Mon *m = &mons[slot]; memset(m, 0, sizeof(*m)); m->dead_t = -1;
    m->kind = kind; m->alive = 1; m->dormant = dormant; m->trigger = trigger; m->def = def_i;
    m->x = wx(cx); m->z = wx(cy); m->hp = kind == M_LEAPER ? 60 : kind == M_SPITTER ? 80 : 100; m->phase = rndr(0, 6.28f); m->timer = rndr(1, 4); m->hd = rndr(0, 6.28f);
}
static void station_reset_player(void)
{
    pc.x = wx(START_CX); pc.z = wx(START_CY); pc.yaw = -PI_F * 0.5f; pc.pitch = 0;
    pc.hp = 100; pc.battery = 100; pc.stamina = 1; pc.noise = 0; pc.fire_cd = 0; pc.recoil = 0; pc.hurt_t = 99; pc.since_hurt = 99; pc.alive = 1; pc.flash_on = 1; pc.crouch = 0; pc.kick = 0;
    st.dead_t = 0;
}
static void station_init(int fresh)
{
    station_map_init();
    if (fresh) { memset(saved_cells_taken, 0, sizeof(saved_cells_taken)); memset(saved_items, 0, sizeof(saved_items)); memset(mon_killed, 0, sizeof(mon_killed)); saved_power = 0; saved_met = 0; pc.ammo = diff_ammo(); pc.cells = 0; }
    for (int i = 0; i < NITEMS; i++) items[i].taken = saved_items[i];
    memset(&st, 0, sizeof(st)); st.power = saved_power; st.met_lan = saved_met;
    nmons = 0;
    for (int i = 0; i < 5; i++) if (!mon_killed[i]) mon_spawn(i, mon_def[i].kind, mon_def[i].cx, mon_def[i].cy, mon_def[i].trigger >= 0, mon_def[i].trigger);
    station_reset_player();
    if (pc.ammo < 6) pc.ammo = 6;
    st.lan_x = wx(27) + 0.6f; st.lan_z = wx(4) + 0.6f;
    if (st.power) { st.lan_x = wx(3) + 0.4f; st.lan_z = wx(12) + 0.5f; }
    st_t = 0; st_fade = 1; st_toast[0] = 0; st_prompt[0] = 0; note_open = -1; cur_room = last_room = -1;
    subs_clear();
    if (!st.power) { set_objective("Найдите главный терминал в центральном отсеке"); update_cell_objective(); if (pc.cells == 0 && !items[0].taken) set_objective("Найдите главный терминал в центральном отсеке"); }
    else set_objective("Вернитесь к \"Мотыльку\" - люк в западном шлюзе");
    bfs_update();
}

/* ---------------------------------------------------------------- game rules */
static void player_damage(float amount)
{
    if (!pc.alive) return;
    pc.hp = maxf_(pc.hp - amount, 0); pc.hurt_t = 0; pc.since_hurt = 0; pc.kick = 1; sfx(SD_HURT, 110);
    if (pc.hp <= 0) { pc.alive = 0; st.dead_t = 0; subs_clear(); }
}
static void power_on(void)
{
    st.power = 1; saved_power = 1; sfx(SD_REACTOR, 120);
    say(L_STATION, 0.0f); say(L_RUN, 2.5f); say(L_RYAB_RUN, 1.0f); say(L_LAN_RADIO, 1.0f);
    set_objective("Вернитесь к \"Мотыльку\" - люк в западном шлюзе");
    st.lan_x = wx(3) + 0.4f; st.lan_z = wx(12) + 0.5f;
    for (int i = 0; i < 4; i++) mon_spawn(-1, M_BRUTE, surge_cells[i][0], surge_cells[i][1], 0, -1);
    for (int i = 0; i < nmons; i++) if (mons[i].alive) { mons[i].dormant = 0; mons[i].state = 2; }
}
static void item_use(int i)
{
    Item *it = &items[i];
    switch (it->kind) {
    case IT_TERMINAL:
        note_open = 0; if (!st.power) update_cell_objective(); say(L_S2_BIO, 0.6f); say(L_S2_CLAMPS, 1.0f); say(L_S2_CER1, 0.8f);
        break;
    case IT_CELL:
        it->taken = 1; saved_items[i] = 1; pc.cells++; sfx(SD_PICKUP, 100);
        { char t[40]; msg(t, sizeof(t), "Энергоячейка  %d/3", pc.cells); toast(t); }
        update_cell_objective();
        if (pc.cells == 3) say(L_CELLS, 0.5f);
        break;
    case IT_NOTE:
        note_open = it->param; sfx(SD_CLICK, 80);
        if (it->param == 6 && !st.captain) { st.captain = 1; say(L_CAPTAIN, 2); }
        break;
    case IT_BATTERY: it->taken = 1; saved_items[i] = 1; pc.battery = minf_(100, pc.battery + 40); sfx(SD_PICKUP, 100); toast("Батарея фонаря +40%"); break;
    case IT_AMMO: it->taken = 1; saved_items[i] = 1; pc.ammo += difficulty == 0 ? 10 : 8; sfx(SD_PICKUP, 100); toast("Заряды плазмы"); break;
    case IT_MEDKIT: it->taken = 1; saved_items[i] = 1; pc.hp = minf_(100, pc.hp + 40); sfx(SD_PICKUP, 100); toast("Аптечка +40"); break;
    case IT_REACTOR:
        if (st.power) { toast("Реактор уже запущен"); break; }
        if (pc.cells < 3) { char t[48]; msg(t, sizeof(t), "Нужно 3 энергоячейки  (%d/3)", pc.cells); toast(t); if (!st.tank) { st.tank = 1; say_now(L_REACTOR_DEAD); } break; }
        pc.cells = 0; st.power_timer = 4.5f; sfx(SD_REACTOR, 120); say_now(L_REACTOR); toast("Запуск реактора...");
        break;
    }
}
static void station_hatch(void)
{
    if (!st.power) { say_now(L_HATCH_LOCKED); toast("Люк не открывается"); return; }
    st.ended = 1; st.end_t = 0; sfx(SD_DOOR, 120);
}

/* ---------------------------------------------------------------- the player */
static int station_pick_item(void)
{
    float lx = -sinf(pc.yaw) * cosf(pc.pitch), lz = -cosf(pc.yaw) * cosf(pc.pitch);   /* look direction in the plane */
    int best = -1; float bs = 0.9f;
    for (int i = 0; i < NITEMS; i++) {
        Item *it = &items[i]; if (it->taken) continue;
        float dx = wx(it->cx) - pc.x, dz = wx(it->cy) - pc.z, d = sqrtf(dx * dx + dz * dz);
        if (d > 2.7f || d < 0.01f) continue;
        float dotp = (dx * lx + dz * lz) / (d * sqrtf(lx * lx + lz * lz) + 1e-5f);
        if (dotp > bs - (d < 1.2f ? 0.5f : 0)) { bs = dotp; best = i; }
    }
    return best;
}
static int near_lanskaya(void) { return sqrtf((st.lan_x - pc.x) * (st.lan_x - pc.x) + (st.lan_z - pc.z) * (st.lan_z - pc.z)) < 2.4f; }
static int near_ryabov(void) { float dx = wx(2) - 0.6f - pc.x, dz = wx(10) - 0.4f - pc.z; return sqrtf(dx * dx + dz * dz) < 2.4f; }
static int near_hatch(void) { float dx = wx(HATCH_CX) - pc.x, dz = wx(HATCH_CY) - pc.z; return sqrtf(dx * dx + dz * dz) < 3.2f && pc.x < 7; }

static void mon_hurt(Mon *m, float dmg)
{
    m->hp -= dmg; m->flash = 0.15f; m->dormant = 0; if (m->state < 2) m->state = 2; m->timer = 0; sfx(SD_SQUELCH, 80);
    if (m->hp <= 0) {
        m->alive = 0; m->dead_t = 0; sfx(SD_SQUELCH, 110);
        if (m->def >= 0) mon_killed[m->def] = 1;
    }
}
static void fire_plasma(void)
{
    pc.fire_cd = 0.38f; pc.ammo--; pc.recoil = 1; pc.noise = maxf_(pc.noise, 20); sfx(SD_PLASMA, 100);
    float cp = cosf(pc.pitch), dx = -sinf(pc.yaw) * cp, dz = -cosf(pc.yaw) * cp;
    int best = -1; float bt = 40;
    for (int i = 0; i < nmons; i++) if (mons[i].alive) {
        float mx = mons[i].x - pc.x, mz = mons[i].z - pc.z, t = mx * dx + mz * dz;
        if (t < 0.3f || t > bt) continue;
        float px = pc.x + dx * t - mons[i].x, pz = pc.z + dz * t - mons[i].z;
        float radius = mons[i].kind == M_LEAPER ? 0.55f : 0.7f;
        float yline = 1.6f + sinf(pc.pitch) * t;
        float height = mons[i].kind == M_LEAPER ? 1.1f : 2.2f;
        if (sqrtf(px * px + pz * pz) < radius && yline > -0.1f && yline < height + 0.2f && los(pc.x, pc.z, mons[i].x, mons[i].z)) { bt = t; best = i; }
    }
    if (best >= 0) mon_hurt(&mons[best], 36);
}
static void player_update(float dt, int fwd, int back, int left, int right, int sprint, int crouch, int fire, int toggle_flash, int use_e, float mdx, float mdy)
{
    pc.yaw -= mdx * 0.0022f; pc.pitch = clampf(pc.pitch - mdy * 0.0022f, -1.35f, 1.35f);
    pc.crouch = crouch;
    if (toggle_flash && pc.battery > 0.5f) { pc.flash_on = !pc.flash_on; sfx(SD_CLICK, 70); }
    float mvx = 0, mvz = 0;
    float fx = -sinf(pc.yaw), fz = -cosf(pc.yaw), rx = cosf(pc.yaw), rz = -sinf(pc.yaw);
    mvx = fx * (fwd - back) + rx * (right - left); mvz = fz * (fwd - back) + rz * (right - left);
    float ml = sqrtf(mvx * mvx + mvz * mvz), speed = pc.crouch ? 1.6f : 3.3f;
    int sprinting = sprint && !pc.crouch && ml > 0 && pc.stamina > 0.05f;
    if (sprinting) { speed = 5.9f; pc.stamina = maxf_(pc.stamina - dt * 0.22f, 0); } else pc.stamina = minf_(pc.stamina + dt * (ml > 0 ? 0.12f : 0.3f), 1);
    if (ml > 0) { mvx = mvx / ml * speed; mvz = mvz / ml * speed; }
    float nx = pc.x + mvx * dt, nz = pc.z + mvz * dt;
    if (!solid_at(nx, pc.z, 0.35f)) pc.x = nx;
    if (!solid_at(pc.x, nz, 0.35f)) pc.z = nz;
    float target_noise = ml == 0 ? 0 : sprinting ? 30 : pc.crouch ? 4 : 12;
    pc.noise = movef(pc.noise, target_noise, dt * 60);
    if (ml > 0) { pc.bob += dt * speed * 2.2f; pc.step_acc += dt * speed; if (pc.step_acc > (sprinting ? 2.0f : 1.75f)) { pc.step_acc = 0; sfx(SD_STEP, sprinting ? 60 : 35); } }
    /* the flashlight battery, regenerates nothing */
    if (pc.flash_on) {
        pc.battery = maxf_(pc.battery - dt * 1.1f * diff_battery(), 0);
        if (pc.battery <= 0) pc.flash_on = 0;
    }
    pc.fire_cd -= dt; pc.recoil = maxf_(pc.recoil - dt * 6, 0); pc.kick = maxf_(pc.kick - dt * 3, 0); pc.hurt_t += dt; pc.since_hurt += dt;
    if (fire && pc.fire_cd <= 0 && pc.ammo > 0) fire_plasma();
    else if (fire && pc.fire_cd <= 0 && pc.ammo <= 0) { pc.fire_cd = 0.4f; sfx(SD_CLICK, 70); toast("Нет зарядов"); }
    if (pc.since_hurt > 6 && pc.hp < 100) pc.hp = minf_(100, pc.hp + diff_regen() * dt);
    /* what the player is looking at */
    st_prompt[0] = 0;
    int it = station_pick_item();
    if (it >= 0) {
        static const char *verb[7] = {"[E]  Терминал", "[E]  Взять энергоячейку", "[E]  Прочитать", "[E]  Взять батарею", "[E]  Взять заряды", "[E]  Взять аптечку", "[E]  Пульт реактора"};
        msg(st_prompt, sizeof(st_prompt), "%s", verb[items[it].kind]);
        if (use_e) item_use(it);
    } else if (near_ryabov() && !st.ended) {
        msg(st_prompt, sizeof(st_prompt), "[E]  Поговорить с Рябовым");
        if (use_e) say_now(st.power ? L_RYAB_WAIT : L_RYAB_AGAIN);
    } else if (near_lanskaya() && !st.ended) {
        msg(st_prompt, sizeof(st_prompt), "[E]  Поговорить с Ланской");
        if (use_e) {
            if (!st.met_lan) { st.met_lan = 1; saved_met = 1; subs_clear(); say(L_LAN1, 0); say(L_PIL_WHO, 0.3f); say(L_LAN2, 0.3f); say(L_LAN3, 0.4f); say(L_LAN4, 0.4f); }
            else say_now(L_LAN_AGAIN);
        }
    } else if (near_hatch() && !st.ended) {
        msg(st_prompt, sizeof(st_prompt), "[E]  Люк к \"Мотыльку\"");
        if (use_e) station_hatch();
    }
}

/* ---------------------------------------------------------------- monsters */
static int in_beam(const Mon *m)
{
    if (!pc.flash_on || pc.battery <= 0) return 0;
    float dx = m->x - pc.x, dz = m->z - pc.z, d = sqrtf(dx * dx + dz * dz);
    if (d > 17 || d < 0.1f) return 0;
    float cp = cosf(pc.pitch), lx = -sinf(pc.yaw) * cp, lz = -cosf(pc.yaw) * cp, ll = sqrtf(lx * lx + lz * lz) + 1e-5f;
    return (dx * lx + dz * lz) / (d * ll) > 0.9f && los(pc.x, pc.z, m->x, m->z);
}
static void mon_update(Mon *m, float dt)
{
    if (!m->alive) { if (m->dead_t >= 0) m->dead_t += dt; return; }
    m->anim_t += dt; m->atk_anim = maxf_(m->atk_anim - dt, 0);
    m->phase += dt * 3; m->flash = maxf_(m->flash - dt, 0);
    float dx = pc.x - m->x, dz = pc.z - m->z, dist = sqrtf(dx * dx + dz * dz);
    int pcx = cur_room;
    if (m->dormant) {
        if (m->trigger >= 0 && pcx == m->trigger) { m->dormant = 0; sfx(SD_SCREECH, 70); }
        else return;
    }
    int sees = pc.alive && los(m->x, m->z, pc.x, pc.z) && dist < (pc.flash_on ? 22.0f : 11.0f);
    int hears = pc.alive && dist < pc.noise * 1.0f + 2;
    if (m->state < 2 && (sees || hears)) { m->state = 2; if (m->state == 2) sfx(SD_SCREECH, 60); }
    if (m->state == 2 && !sees && !hears && dist > 30) m->state = 0;
    float speed = 0, mvx = 0, mvz = 0;
    if (m->state == 0 || m->state == 1) {                      /* wander */
        speed = 1.3f; m->timer -= dt;
        if (m->timer <= 0) { m->hd = rndr(0, 6.28f); m->timer = rndr(2, 5); }
        mvx = sinf(m->hd); mvz = cosf(m->hd);
    } else {                                                   /* hunt along the distance field */
        int cx = (int)floorf(m->x / CELL), cy = (int)floorf(m->z / CELL);
        int best = bfs_d[cy][cx]; float tx = pc.x, tz = pc.z;
        if (!(sees && dist < 6)) {
            static const int ddx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, ddy[8] = {0, 0, 1, -1, 1, -1, 1, -1};
            for (int k = 0; k < 8; k++) {
                int nx = cx + ddx[k], ny = cy + ddy[k];
                if (!is_floor(nx, ny) || (k >= 4 && (!is_floor(cx + ddx[k], cy) || !is_floor(cx, cy + ddy[k])))) continue;
                if (bfs_d[ny][nx] < best) { best = bfs_d[ny][nx]; tx = wx(nx); tz = wx(ny); }
            }
        }
        float ex = tx - m->x, ez = tz - m->z, el = sqrtf(ex * ex + ez * ez) + 1e-5f;
        mvx = ex / el; mvz = ez / el;
        speed = 4.5f * diff_monster_speed();
        if (m->kind == M_LEAPER) speed *= 1.25f;
        if (in_beam(m)) { speed *= 0.35f; if (dist < 5) { mvx = -mvx * 0.5f; mvz = -mvz * 0.5f; } }
        if (m->kind == M_SPITTER && dist < 12 && sees) { speed *= 0.2f; }
        m->hd = atan2f(dx, dz);
        if (m->kind == M_LEAPER && !m->lunging && dist > 3 && dist < 8 && sees && m->atk_cd <= 0) { m->lunging = 1; m->atk_anim = 0.8f; m->lunge_t = 0.45f; m->lvx = dx / dist * 9; m->lvz = dz / dist * 9; m->atk_cd = 2.2f; sfx(SD_SCREECH, 70); }
        if (m->lunging) { m->lunge_t -= dt; mvx = m->lvx; mvz = m->lvz; speed = 1; if (m->lunge_t <= 0) m->lunging = 0; if (dist < 1.1f && pc.alive) { player_damage(12 * diff_monster_damage()); m->lunging = 0; } }
        m->atk_cd -= dt; m->spit_cd -= dt;
        if (m->kind != M_LEAPER && dist < 1.4f && m->atk_cd <= 0 && pc.alive) { m->atk_cd = 1.1f; m->atk_anim = 0.9f; player_damage(20 * diff_monster_damage()); sfx(SD_SQUELCH, 90); }
        if (m->kind == M_SPITTER && sees && dist < 14 && dist > 2 && m->spit_cd <= 0) { m->spit_cd = rndr(1.8f, 2.8f); player_damage(11 * diff_monster_damage()); sfx(SD_SQUELCH, 100); m->flash = 0.1f; }
    }
    m->speed_now += (speed - m->speed_now) * clampf(dt * 6, 0, 1); m->stunned = m->state == 2 && in_beam(m);
    float stepx = mvx * speed * dt, stepz = mvz * speed * dt;
    if (!solid_at(m->x + stepx, m->z, 0.45f)) m->x += stepx; else if (m->state < 2) m->hd += 1.5f;
    if (!solid_at(m->x, m->z + stepz, 0.45f)) m->z += stepz; else if (m->state < 2) m->hd += 1.5f;
    for (int i = 0; i < nmons; i++) if (&mons[i] != m && mons[i].alive) {            /* do not stack */
        float ox = m->x - mons[i].x, oz = m->z - mons[i].z, od = sqrtf(ox * ox + oz * oz);
        if (od < 0.9f && od > 0.01f) { float push = (0.9f - od) * 0.5f; if (!solid_at(m->x + ox / od * push, m->z, 0.45f)) m->x += ox / od * push; if (!solid_at(m->x, m->z + oz / od * push, 0.45f)) m->z += oz / od * push; }
    }
}

static void station_update(float dt, int fwd, int back, int left, int right, int sprint, int crouch, int fire, int toggle_flash, int use_e, float mdx, float mdy)
{
    st_t += dt; st.flicker += dt;
    loop_tick(0, "ambient_station", 45);
    if (st_fade > 0) st_fade -= dt * 0.7f;
    if (st_toast_t > 0) st_toast_t -= dt;
    if (note_open >= 0) { if (use_e || fire) { note_open = -1; } return; }
    cur_room = room_id[clampi((int)floorf(pc.z / CELL), 0, MH - 1)][clampi((int)floorf(pc.x / CELL), 0, MW - 1)];
    if (cur_room != last_room) {
        last_room = cur_room;
        if (cur_room == R_HUB && !(st.intro & 2)) { st.intro |= 2; say(L_S2_HUB, 0); }
        if (cur_room == R_LAB && !st.met_lan) { st.met_lan = 0; }
        if (cur_room == R_REACTOR && !(st.intro & 4)) { st.intro |= 4; }
    }
    if (!(st.intro & 1) && st_t > 1.0f) { st.intro |= 1; say(L_S2_RYAB1, 0); say(L_S2_PIL1, 0.6f); say(L_S2_PIL2, 1.0f); }
    if (st.ended) { st.end_t += dt; return; }
    if (!pc.alive) {
        st.dead_t += dt;
        if (st.dead_t > 3.5f) { station_init(0); }
        return;
    }
    for (int i = 0; i < 9; i++) {                         /* doors slide open for anyone nearby */
        Door *d = &doors[i]; float cx = wx(d->cx), cz = wx(d->cy), near = 0;
        if (sqrtf((pc.x - cx) * (pc.x - cx) + (pc.z - cz) * (pc.z - cz)) < 3.0f) near = 1;
        for (int k = 0; k < nmons && !near; k++) if (mons[k].alive && !mons[k].dormant && sqrtf((mons[k].x - cx) * (mons[k].x - cx) + (mons[k].z - cz) * (mons[k].z - cz)) < 2.5f) near = 1;
        float prev = d->open; d->open = movef(d->open, near ? 1.0f : 0.0f, dt * 2.5f);
        if (prev < 0.1f && d->open >= 0.1f) sfx(SD_DOOR, 50);
    }
    static float bfs_t;
    bfs_t -= dt; if (bfs_t <= 0) { bfs_t = 0.4f; bfs_update(); }
    player_update(dt, fwd, back, left, right, sprint, crouch, fire, toggle_flash, use_e, mdx, mdy);
    for (int i = 0; i < nmons; i++) mon_update(&mons[i], dt);
    if (st.power_timer > 0) { st.power_timer -= dt; if (st.power_timer <= 0) power_on(); }
}

/* ---------------------------------------------------------------- lighting and drawing */
static int lit_tex_on;
typedef struct { float x, y, z, r, cr, cg, cb; } PLight;
static PLight plights[40]; static int nplights;
static float ambient_level(void) { return st.power ? 0.24f : 0.05f; }
static void build_lights(void)
{
    nplights = 0;
    for (int i = 0; i < NITEMS; i++) {
        Item *it = &items[i]; if (it->taken || nplights >= 38) continue;
        PLight *l = &plights[nplights++]; l->x = wx(it->cx); l->z = wx(it->cy); l->y = 1.2f;
        switch (it->kind) {
        case IT_TERMINAL: l->r = 7; l->cr = 0.2f; l->cg = 0.7f; l->cb = 0.9f; break;
        case IT_CELL: l->r = 5; l->cr = 0.2f; l->cg = 1.0f; l->cb = 0.3f; break;
        case IT_REACTOR: l->r = st.power ? 16 : 6; l->cr = st.power ? 0.4f : 0.15f; l->cg = st.power ? 0.7f : 0.2f; l->cb = st.power ? 1.0f : 0.4f; l->y = 2.0f; break;
        case IT_NOTE: l->r = 2.5f; l->cr = 0.5f; l->cg = 0.5f; l->cb = 0.4f; break;
        case IT_BATTERY: l->r = 3; l->cr = 0.8f; l->cg = 0.7f; l->cb = 0.2f; break;
        case IT_AMMO: l->r = 3; l->cr = 0.9f; l->cg = 0.4f; l->cb = 0.1f; break;
        default: l->r = 3; l->cr = 0.8f; l->cg = 0.8f; l->cb = 0.8f; break;
        }
    }
    for (int i = 0; i < nmons && nplights < 38; i++) if (mons[i].alive && !mons[i].dormant) { PLight *l = &plights[nplights++]; l->x = mons[i].x; l->z = mons[i].z; l->y = 1.6f; l->r = 3.2f; l->cr = 0.8f; l->cg = 0.15f; l->cb = 0.1f; }
    if (st.power) for (int r = 0; r < R_COUNT && nplights < 38; r++) {                 /* ceiling lamps after the power returns */
        PLight *l = &plights[nplights++]; l->x = (rooms[r].x + rooms[r].w * 0.5f) * CELL; l->z = (rooms[r].y + rooms[r].h * 0.5f) * CELL; l->y = r == R_REACTOR ? 6.5f : 3.2f;
        l->r = r == R_REACTOR ? 22 : 13; float fl = 0.6f + 0.4f * ((int)(st.flicker * 9 + r * 3) % 11 != 0); l->cr = 0.9f * fl; l->cg = 0.85f * fl; l->cb = 0.7f * fl;
    }
    if (st.power_timer > 0 || (st.power && st_t < 1e9f)) {}
}
static float flash_cos0, flash_cos1;
static void light_at(float x, float y, float z, float nx, float ny, float nz, float *rgb)
{
    float a = ambient_level();
    rgb[0] = a * 1.0f; rgb[1] = a * 1.05f; rgb[2] = a * 1.2f;
    if (pc.flash_on && pc.battery > 0) {
        float ex = pc.x, ey = 1.6f - (pc.crouch ? 0.6f : 0), ez = pc.z;
        float dx = x - ex, dy = y - ey, dz = z - ez, d = sqrtf(dx * dx + dy * dy + dz * dz) + 1e-4f;
        float cp = cosf(pc.pitch), lx = -sinf(pc.yaw) * cp, ly = sinf(pc.pitch), lz = -cosf(pc.yaw) * cp;
        float c = (dx * lx + dy * ly + dz * lz) / d;
        if (c > flash_cos0 && d < 27) {
            float t = clampf((c - flash_cos0) / (flash_cos1 - flash_cos0), 0, 1); t = t * t * (3 - 2 * t);
            float fall = 1 - d / 27; fall = fall * (0.4f + 0.6f * fall);
            float ndl = maxf_(0, -(dx * nx + dy * ny + dz * nz) / d);
            float flick = pc.battery < 15 ? 0.6f + 0.4f * ((int)(st_t * 14) % 3 != 0) : 1;
            float I = t * fall * (0.35f + 0.65f * ndl) * 3.2f * flick;
            rgb[0] += I; rgb[1] += I * 0.95f; rgb[2] += I * 0.86f;
        }
    }
    for (int i = 0; i < nplights; i++) {
        PLight *l = &plights[i];
        float dx = x - l->x, dy = y - l->y, dz = z - l->z, d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > l->r * l->r) continue;
        float d = sqrtf(d2) + 1e-4f, f = 1 - d / l->r; f *= f;
        float ndl = maxf_(0, -(dx * nx + dy * ny + dz * nz) / d) * 0.7f + 0.3f;
        float I = f * ndl * 0.9f; rgb[0] += I * l->cr; rgb[1] += I * l->cg; rgb[2] += I * l->cb;
    }
}
static void put_vertex(float x, float y, float z, float nx, float ny, float nz, float br, float bg, float bb, float u, float v)
{
    float c[3]; light_at(x, y, z, nx, ny, nz, c);
    glColor3f(clampf(br * c[0], 0, 1), clampf(bg * c[1], 0, 1), clampf(bb * c[2], 0, 1));
    glTexCoord2f(u, v);
    glVertex3f(x, y, z);
}
/* a rectangle (origin o, edge vectors a and b), nu x nv tiles, each corner lit separately */
static void lit_rect(float ox, float oy, float oz, float ax, float ay, float az, float bx, float by, float bz, int nu, int nv, float nx, float ny, float nz, float br, float bg, float bb)
{
    float lu = sqrtf(ax * ax + ay * ay + az * az) * 0.5f, lv = sqrtf(bx * bx + by * by + bz * bz) * 0.5f;      /* the texture repeats every 2 m */
    for (int j = 0; j < nv; j++) for (int i = 0; i < nu; i++) {
        float u0 = (float)i / nu, u1 = (float)(i + 1) / nu, v0 = (float)j / nv, v1 = (float)(j + 1) / nv;
        float shade = ((i + j) & 1) && !lit_tex_on ? 0.93f : 1.0f;
        put_vertex(ox + ax * u0 + bx * v0, oy + ay * u0 + by * v0, oz + az * u0 + bz * v0, nx, ny, nz, br * shade, bg * shade, bb * shade, u0 * lu, v0 * lv);
        put_vertex(ox + ax * u1 + bx * v0, oy + ay * u1 + by * v0, oz + az * u1 + bz * v0, nx, ny, nz, br * shade, bg * shade, bb * shade, u1 * lu, v0 * lv);
        put_vertex(ox + ax * u1 + bx * v1, oy + ay * u1 + by * v1, oz + az * u1 + bz * v1, nx, ny, nz, br * shade, bg * shade, bb * shade, u1 * lu, v1 * lv);
        put_vertex(ox + ax * u0 + bx * v1, oy + ay * u0 + by * v1, oz + az * u0 + bz * v1, nx, ny, nz, br * shade, bg * shade, bb * shade, u0 * lu, v1 * lv);
    }
}
/* a solid box lit by one value per face (props, items, monsters) */
static void lit_box(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b, float glow)
{
    float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, cz = (z0 + z1) * 0.5f, c[3];
    struct { float nx, ny, nz, k; } f[5] = {{0, 1, 0, 1.0f}, {0, 0, 1, 0.82f}, {0, 0, -1, 0.82f}, {1, 0, 0, 0.66f}, {-1, 0, 0, 0.66f}};
    for (int k = 0; k < 5; k++) {
        float px = cx + f[k].nx * (x1 - x0) * 0.5f, py = cy + f[k].ny * (y1 - y0) * 0.5f, pz = cz + f[k].nz * (z1 - z0) * 0.5f;
        light_at(px, py, pz, f[k].nx, f[k].ny, f[k].nz, c);
        float kk = f[k].k;
        glColor3f(clampf(r * (c[0] + glow) * kk, 0, 1), clampf(g * (c[1] + glow) * kk, 0, 1), clampf(b * (c[2] + glow) * kk, 0, 1));
        if (k == 0) sg_quad(x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0);
        else if (k == 1) sg_quad(x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1);
        else if (k == 2) sg_quad(x1, y0, z0, x0, y0, z0, x0, y1, z0, x1, y1, z0);
        else if (k == 3) sg_quad(x1, y0, z1, x1, y0, z0, x1, y1, z0, x1, y1, z1);
        else sg_quad(x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0);
    }
}
static void room_colors(int rid, float *r, float *g, float *b)
{
    static const float col[R_COUNT + 1][3] = {{0.55f, 0.58f, 0.62f}, {0.5f, 0.55f, 0.6f}, {0.6f, 0.68f, 0.64f}, {0.52f, 0.6f, 0.7f}, {0.55f, 0.5f, 0.45f}, {0.6f, 0.52f, 0.46f}, {0.5f, 0.5f, 0.46f}, {0.45f, 0.47f, 0.5f}};
    const float *c = col[rid < 0 ? R_COUNT : rid]; *r = c[0]; *g = c[1]; *b = c[2];
}
/* pass 0 floors, 1 walls, 2 ceilings: each pass binds its own texture */
static void draw_cell(int cx, int cy, int pass)
{
    float x0 = cx * CELL, z0 = cy * CELL, h = room_height(cx, cy), r, g, b;
    room_colors(room_id[cy][cx], &r, &g, &b);
    float k = lit_tex_on ? 1.5f : 1.0f;
    r *= k; g *= k; b *= k;
    if (pass == 0) lit_rect(x0, 0, z0, CELL, 0, 0, 0, 0, CELL, 4, 4, 0, 1, 0, r * 0.8f, g * 0.8f, b * 0.8f);
    else if (pass == 2) lit_rect(x0, h, z0, 0, 0, CELL, CELL, 0, 0, 2, 2, 0, -1, 0, r * 0.6f, g * 0.6f, b * 0.6f);
    else {
        int rows = h > 5 ? 6 : 3;
        if (!is_floor(cx, cy - 1)) lit_rect(x0, 0, z0, CELL, 0, 0, 0, h, 0, 4, rows, 0, 0, 1, r, g, b);
        if (!is_floor(cx, cy + 1)) lit_rect(x0 + CELL, 0, z0 + CELL, -CELL, 0, 0, 0, h, 0, 4, rows, 0, 0, -1, r, g, b);
        if (!is_floor(cx - 1, cy)) lit_rect(x0, 0, z0 + CELL, 0, 0, -CELL, 0, h, 0, 4, rows, 1, 0, 0, r * 0.9f, g * 0.9f, b * 0.9f);
        if (!is_floor(cx + 1, cy)) lit_rect(x0 + CELL, 0, z0, 0, 0, CELL, 0, h, 0, 4, rows, -1, 0, 0, r * 0.9f, g * 0.9f, b * 0.9f);
    }
}
static void draw_props(int cx, int cy)
{
    int rid = room_id[cy][cx]; float x = wx(cx), z = wx(cy);
    if (rid < 0) return;
    int hh = cx * 7 + cy * 13;
    switch (rid) {
    case R_STORAGE: if (hh % 3 == 0) lit_box(x - 1.4f, 0, z - 1.4f, x + 0.2f, 1.2f, z + 0.2f, 0.55f, 0.45f, 0.3f, 0); if (hh % 4 == 1) lit_box(x - 0.2f, 0, z - 1.6f, x + 1.6f, 0.8f, z - 0.4f, 0.4f, 0.45f, 0.5f, 0); break;
    case R_QUARTERS: if (cy == 19 || cy == 22) lit_box(x - 1.6f, 0, z - 0.8f, x + 0.4f, 0.55f, z + 0.8f, 0.45f, 0.5f, 0.6f, 0); break;
    case R_MED: if ((cx + cy) % 3 == 0) { lit_box(x - 1.5f, 0, z - 0.7f, x + 0.5f, 0.7f, z + 0.7f, 0.85f, 0.88f, 0.9f, 0); } break;
    case R_LAB: if ((cx + cy) % 2 == 0 && cy != 3) lit_box(x - 1.3f, 0, z - 0.6f, x + 1.3f, 0.95f, z + 0.6f, 0.5f, 0.6f, 0.65f, 0); break;
    case R_REACTOR:
        if (cx == 28 && cy == 12) { }
        else if ((cx == 27 || cx == 28) && (cy == 11 || cy == 12)) lit_box(x - 1.2f, 0, z - 1.2f, x + 1.2f, 6.0f, z + 1.2f, 0.25f, 0.45f, 0.7f, st.power ? 0.9f : 0.06f);
        break;
    case R_HUB: if ((cx == 14 || cx == 15) && cy == 11) lit_box(x - 1.0f, 0, z - 1.0f, x + 1.0f, 1.0f, z + 1.0f, 0.4f, 0.42f, 0.48f, 0); break;
    case R_DOCK: if (cx == 2 && cy == 9) lit_box(x - 1.0f, 0, z - 1.0f, x + 0.6f, 1.0f, z + 1.0f, 0.5f, 0.45f, 0.35f, 0); break;
    }
}
static void draw_items(void)
{
    for (int i = 0; i < NITEMS; i++) {
        Item *it = &items[i]; if (it->taken) continue;
        float x = wx(it->cx), z = wx(it->cy), bob = sinf(st_t * 2 + i) * 0.06f;
        switch (it->kind) {
        case IT_TERMINAL: lit_box(x - 0.6f, 0, z - 0.4f, x + 0.6f, 1.05f, z + 0.4f, 0.3f, 0.33f, 0.38f, 0); lit_box(x - 0.5f, 1.05f, z - 0.05f, x + 0.5f, 1.55f, z + 0.1f, 0.2f, 0.9f, 1.0f, 0.9f); break;
        case IT_CELL: lit_box(x - 0.12f, 0.7f + bob, z - 0.12f, x + 0.12f, 1.1f + bob, z + 0.12f, 0.2f, 1.0f, 0.4f, 1.2f); lit_box(x - 0.3f, 0, z - 0.3f, x + 0.3f, 0.7f, z + 0.3f, 0.3f, 0.32f, 0.36f, 0); break;
        case IT_NOTE: lit_box(x - 0.25f, 0.8f, z - 0.2f, x + 0.25f, 0.84f, z + 0.2f, 0.9f, 0.9f, 0.75f, 0.5f); lit_box(x - 0.5f, 0, z - 0.4f, x + 0.5f, 0.8f, z + 0.4f, 0.4f, 0.38f, 0.34f, 0); break;
        case IT_BATTERY: lit_box(x - 0.1f, 0.5f + bob, z - 0.1f, x + 0.1f, 0.8f + bob, z + 0.1f, 1.0f, 0.9f, 0.2f, 1.0f); break;
        case IT_AMMO: lit_box(x - 0.15f, 0.5f + bob, z - 0.1f, x + 0.15f, 0.7f + bob, z + 0.1f, 1.0f, 0.5f, 0.15f, 1.0f); break;
        case IT_MEDKIT: lit_box(x - 0.25f, 0.5f + bob, z - 0.18f, x + 0.25f, 0.8f + bob, z + 0.18f, 0.95f, 0.95f, 0.95f, 0.7f); lit_box(x - 0.05f, 0.6f + bob, z - 0.19f, x + 0.05f, 0.7f + bob, z + 0.19f, 0.9f, 0.1f, 0.1f, 1.0f); break;
        case IT_REACTOR: lit_box(x - 0.8f, 0, z - 0.5f, x + 0.8f, 1.2f, z + 0.5f, 0.3f, 0.32f, 0.38f, 0); lit_box(x - 0.6f, 1.2f, z - 0.1f, x + 0.6f, 1.7f, z + 0.1f, st.power ? 0.3f : 0.9f, st.power ? 0.9f : 0.3f, 0.3f, 0.35f); break;
        }
    }
}
static void draw_door(const Door *d)
{
    float cx = wx(d->cx), cz = wx(d->cy), lift = d->open * (HEIGHT - 0.2f);
    glBegin(GL_QUADS);
    if (d->axis) lit_box(cx - 0.15f, lift, cz - CELL * 0.5f, cx + 0.15f, lift + HEIGHT, cz + CELL * 0.5f, 0.42f, 0.44f, 0.5f, 0);
    else lit_box(cx - CELL * 0.5f, lift, cz - 0.15f, cx + CELL * 0.5f, lift + HEIGHT, cz + 0.15f, 0.42f, 0.44f, 0.5f, 0);
    glEnd();
}
static Mesh *mesh_monster, *mesh_doctor, *mesh_engineer; static unsigned int tx_floor, tx_wall, tx_ceil, tx_wall2, tx_grate;
static float model_flip = 0;                 /* the characters of the pack face +Z; set to PI when a model looks the wrong way */
static void station_mesh_light(float x, float y, float z, float nx, float ny, float nz, float *rgb)
{
    light_at(x, y, z, nx, ny, nz, rgb);
    rgb[0] += 0.05f; rgb[1] += 0.04f; rgb[2] += 0.05f;                    /* a faint glow so a shape is readable in the dark */
}
static void draw_character(Mesh *mesh, float x, float z, float yaw, float height, const char *clip, float t, int clamp_clip)
{
    if (!mesh) return;
    float s = height / (mesh->bbox[4] - mesh->bbox[1] + 1e-4f), m34[12];
    mat_yaw(m34, x, 0, z, yaw + model_flip, s);
    int c = mesh_clip(mesh, clip); if (c < 0) c = mesh_clip(mesh, "idle");
    if (clamp_clip && c >= 0) { float len = (mesh->clips[c].nframes - 1) / mesh->clips[c].fps; if (t > len - 0.01f) t = len - 0.01f; }
    mesh_light_fn = station_mesh_light; mesh_draw(mesh, m34, c, t); mesh_light_fn = 0;
}
static void draw_monster(const Mon *m)
{
    if (!m->alive && m->dead_t < 0) return;
    float s = m->kind == M_LEAPER ? 0.58f : m->kind == M_SPITTER ? 1.12f : 1.0f;
    if (mesh_monster) {
        const char *clip = "idle"; float t = m->anim_t; int clampc = 0;
        if (!m->alive) { clip = "death"; t = m->dead_t; clampc = 1; }
        else if (m->atk_anim > 0) { clip = "attack"; t = 0.9f - m->atk_anim; clampc = 1; }
        else if (m->stunned) clip = "stunned";
        else if (m->flash > 0) { clip = "hit"; t = 0.15f - m->flash; clampc = 1; }
        else if (m->speed_now > 2.6f) clip = "run";
        else if (m->speed_now > 0.4f) clip = "walk";
        draw_character(mesh_monster, m->x, m->z, m->hd, 2.0f * s, clip, t, clampc);
        glBegin(GL_QUADS);                                             /* glowing eyes, visible in the dark */
        if (m->alive) {
            float ey = 1.78f * s, fx = sinf(m->hd), fz = cosf(m->hd), rx = cosf(m->hd), rz = -sinf(m->hd);
            glColor3f(1.0f, 0.15f, 0.05f);
            for (int k = -1; k <= 1; k += 2) { float cx = m->x + fx * 0.2f * s + rx * 0.08f * s * k, cz = m->z + fz * 0.2f * s + rz * 0.08f * s * k; sg_quad(cx - 0.04f, ey, cz - 0.04f, cx + 0.04f, ey, cz + 0.04f, cx + 0.04f, ey + 0.05f, cz + 0.04f, cx - 0.04f, ey + 0.05f, cz - 0.04f); }
        }
        glEnd();
        return;
    }
    float sway = sinf(m->phase) * 0.06f;
    float lean = (m->state == 2 ? 0.25f : 0.0f);
    glPushMatrix(); glTranslatef(m->x, 0, m->z); glRotatef(m->hd * 57.2958f, 0, 1, 0); glScalef(s, s, s);
    glBegin(GL_QUADS);
    float k = m->flash > 0 ? 1.0f : 0.0f, skin = 0.55f;
    lit_box(-0.18f, 0.0f, -0.12f, -0.02f, 0.9f, 0.12f, skin * 0.8f, skin * 0.6f, skin * 0.55f, k);             /* legs */
    lit_box(0.02f, 0.0f, -0.12f, 0.18f, 0.9f, 0.12f, skin * 0.8f, skin * 0.6f, skin * 0.55f, k);
    lit_box(-0.3f, 0.9f, -0.18f + lean * 0.3f, 0.3f, 1.55f, 0.18f + lean * 0.3f, skin, skin * 0.7f, skin * 0.62f, k);   /* torso */
    lit_box(-0.55f, 0.55f + sway, -0.1f + lean, -0.3f, 1.55f, 0.1f + lean, skin * 0.9f, skin * 0.65f, skin * 0.6f, k);   /* long arms */
    lit_box(0.3f, 0.55f - sway, -0.1f + lean, 0.55f, 1.55f, 0.1f + lean, skin * 0.9f, skin * 0.65f, skin * 0.6f, k);
    lit_box(-0.17f, 1.55f, -0.15f + lean, 0.17f, 1.95f, 0.15f + lean, skin, skin * 0.75f, skin * 0.7f, k);      /* head */
    glEnd();
    glBegin(GL_QUADS);                                                                                         /* glowing eyes, visible in the dark */
    glColor3f(1.0f, 0.15f, 0.05f); sg_quad(-0.12f, 1.78f, 0.16f + lean, -0.04f, 1.78f, 0.16f + lean, -0.04f, 1.84f, 0.16f + lean, -0.12f, 1.84f, 0.16f + lean);
    sg_quad(0.04f, 1.78f, 0.16f + lean, 0.12f, 1.78f, 0.16f + lean, 0.12f, 1.84f, 0.16f + lean, 0.04f, 1.84f, 0.16f + lean);
    glEnd(); glPopMatrix();
}
static void draw_lanskaya(void)
{
    int talking = speaking_line == L_LAN1 || speaking_line == L_LAN2 || speaking_line == L_LAN3 || speaking_line == L_LAN4 || speaking_line == L_LAN_AGAIN || speaking_line == L_LAN_RADIO;
    float yaw = atan2f(pc.x - st.lan_x, pc.z - st.lan_z);
    if (mesh_doctor) { draw_character(mesh_doctor, st.lan_x, st.lan_z, near_lanskaya() ? yaw : (st.power ? 0.7f : 0.5f) * PI_F, 1.72f, talking ? "talk" : "idle", st_t, 0); }
    else {
        glPushMatrix(); glTranslatef(st.lan_x, 0, st.lan_z); glRotatef(((st.power ? 0.7f : 0.5f) * PI_F) * 57.2958f, 0, 1, 0);
        glBegin(GL_QUADS);
        lit_box(-0.18f, 0, -0.12f, -0.02f, 0.85f, 0.12f, 0.2f, 0.3f, 0.35f, 0); lit_box(0.02f, 0, -0.12f, 0.18f, 0.85f, 0.12f, 0.2f, 0.3f, 0.35f, 0);
        lit_box(-0.28f, 0.85f, -0.16f, 0.28f, 1.45f, 0.16f, 0.3f, 0.7f, 0.65f, 0.05f);
        lit_box(-0.15f, 1.45f, -0.13f, 0.15f, 1.78f, 0.13f, 0.85f, 0.7f, 0.6f, 0.05f);
        glEnd(); glPopMatrix();
    }
    if (!st.power) {                                    /* her barricade of lamps */
        glBegin(GL_QUADS);
        for (int i = 0; i < 5; i++) { float a = 6.2832f * i / 5.0f, lx = st.lan_x + cosf(a) * 1.4f, lz = st.lan_z + sinf(a) * 1.4f; sg_boxc(0xffcc80, 1.2f, lx - 0.08f, 0, lz - 0.08f, lx + 0.08f, 0.3f, lz + 0.08f); }
        glEnd();
    }
}
static void draw_ryabov(void)
{
    float x = wx(2) - 0.6f, z = wx(10) - 0.4f; int talking = speaking_line == L_RYAB_AGAIN || speaking_line == L_RYAB_WAIT || speaking_line == L_S2_RYAB1;
    if (mesh_engineer) draw_character(mesh_engineer, x, z, near_ryabov() ? atan2f(pc.x - x, pc.z - z) : PI_F * 0.85f, 1.8f, talking ? "talk" : "idle", st_t, 0);
}
static void draw_station_world(void)
{
    flash_cos0 = cosf(28 * PI_F / 180); flash_cos1 = cosf(9 * PI_F / 180);
    build_lights();
    float eye_y = pc.crouch ? 1.0f : 1.62f, bobv = sinf(pc.bob) * 0.035f * (pc.noise > 1 ? 1 : 0), shake = pc.kick * 0.05f;
    glClearColor(0.0f, 0.0f, 0.0f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(75, (double)view_w / view_h, 0.08, 120);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    float cp = cosf(pc.pitch), sp = sinf(pc.pitch), ex = pc.x, ez = pc.z, ey = eye_y + bobv + shake;
    gluLookAt(ex, ey, ez, ex - sinf(pc.yaw) * cp, ey + sp, ez - cosf(pc.yaw) * cp, 0, 1, 0);
    int pcx = (int)floorf(pc.x / CELL), pcy = (int)floorf(pc.z / CELL);
    float lx = -sinf(pc.yaw), lz = -cosf(pc.yaw);
    for (int pass = 0; pass < 3; pass++) {
        unsigned int tex = pass == 0 ? tx_floor : pass == 1 ? tx_wall : tx_ceil;
        lit_tex_on = tex != 0;
        if (tex) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tex); } else glDisable(GL_TEXTURE_2D);
        glBegin(GL_QUADS);
        for (int cy = pcy - 8; cy <= pcy + 8; cy++) for (int cx = pcx - 8; cx <= pcx + 8; cx++) {
            if (!is_floor(cx, cy)) continue;
            float dx = wx(cx) - pc.x, dz = wx(cy) - pc.z, d = sqrtf(dx * dx + dz * dz);
            if (d > 34) continue;
            if (d > 5.5f && (dx * lx + dz * lz) < -0.35f * d) continue;
            draw_cell(cx, cy, pass);
        }
        glEnd();
    }
    glDisable(GL_TEXTURE_2D); lit_tex_on = 0;
    glBegin(GL_QUADS);
    for (int cy = pcy - 7; cy <= pcy + 7; cy++) for (int cx = pcx - 7; cx <= pcx + 7; cx++) if (is_floor(cx, cy)) draw_props(cx, cy);
    draw_items();
    glEnd();
    for (int i = 0; i < 9; i++) draw_door(&doors[i]);
    for (int i = 0; i < nmons; i++) if (mons[i].alive && !mons[i].dormant) { float dx = mons[i].x - pc.x, dz = mons[i].z - pc.z; if (dx * dx + dz * dz < 900) draw_monster(&mons[i]); }
    draw_lanskaya(); draw_ryabov();
    /* the pistol in the lower right corner, drawn in the camera frame */
    glClear(GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    float rec = pc.recoil * 0.06f;
    glBegin(GL_QUADS);
    sg_box(0.12f, -0.2f + rec * 0.4f, -0.5f + rec, 0.2f, -0.1f + rec * 0.4f, -0.2f + rec, 0.25f, 0.27f, 0.3f);
    sg_box(0.1f, -0.3f + rec * 0.4f, -0.28f + rec, 0.22f, -0.12f + rec * 0.4f, -0.2f + rec, 0.2f, 0.22f, 0.25f);
    sg_box(0.14f, -0.17f + rec * 0.4f, -0.62f + rec, 0.18f, -0.13f + rec * 0.4f, -0.5f + rec, 0.3f, 0.9f, 1.0f);
    glEnd();
    glFinish();
}
static void draw_station_hud(BgxCanvas *c)
{
    char t[120]; int l = lh();
    /* health, battery, ammo */
    int bw = 150 * ui, bx = 12, by = 10 + 2 * lh();
    bgx_fill(c, bx, by, bw, 10 * ui, 0x202020); bgx_fill(c, bx + 1, by + 1, (int)((bw - 2) * pc.hp / 100.0f), 10 * ui - 2, pc.hp > 50 ? 0x40d070 : pc.hp > 25 ? 0xe0c030 : 0xe03030);
    text(c, bx + bw + 6, by - 3, "ЗДОРОВЬЕ", 0xc0c0c0);
    bgx_fill(c, bx, by + 14 * ui, bw, 10 * ui, 0x202020); bgx_fill(c, bx + 1, by + 14 * ui + 1, (int)((bw - 2) * pc.battery / 100.0f), 10 * ui - 2, pc.battery > 20 ? 0xe0e0a0 : 0xe08030);
    msg(t, sizeof(t), "ФОНАРЬ %d%%%s", (int)pc.battery, pc.flash_on ? "" : "  (выкл, F)"); text(c, bx + bw + 6, by + 14 * ui - 3, t, 0xc0c0c0);
    msg(t, sizeof(t), "Плазма: %d    Ячейки: %d/3", pc.ammo, pc.cells); text(c, bx, by + 28 * ui, t, 0xa0e0ff);
    if (st_objective[0]) { text(c, 12, 10, st_objective, 0xffd070); }
    if (cur_room >= 0) text(c, view_w - tw(room_name[cur_room]) - 12, 10, room_name[cur_room], 0x909aa8);
    if (st_toast_t > 0) text(c, view_w / 2 - tw(st_toast) / 2, view_h / 2 + 80 * ui, st_toast, 0xffffff);
    if (st_prompt[0]) text(c, view_w / 2 - tw(st_prompt) / 2, view_h / 2 + 40 * ui, st_prompt, 0xffffff);
    bgx_fill(c, view_w / 2 - 1, view_h / 2 - 5, 2, 10, 0xc0f0ff); bgx_fill(c, view_w / 2 - 5, view_h / 2 - 1, 10, 2, 0xc0f0ff);
    if (pc.hurt_t < 1) bgx_blend(c, 0, 0, view_w, view_h, 0xc01010, (int)((1 - pc.hurt_t) * 110));
    if (pc.hp < 30 && pc.alive) bgx_blend(c, 0, 0, view_w, view_h, 0x500000, (int)(60 + 40 * sinf(st_t * 6)));
    if (st.power_timer > 0) { bgx_blend(c, 0, 0, view_w, view_h, 0x2060ff, (int)(30 + 30 * sinf(st_t * 14))); }
    if (note_open >= 0) {
        int w = clampi(view_w - 60, 300, 640 * ui), x = view_w / 2 - w / 2, y = view_h / 2 - 150 * ui;
        bgx_fill(c, x - 10, y - 10, w + 20, 300 * ui, 0x0a0f14); bgx_fill(c, x - 10, y - 10, w + 20, 2, 0x406070);
        text(c, x, y, note_title[note_open], 0x90e0ff);
        wrapped(c, x, y + 2 * l, note_text[note_open], w / (8 * ui), 0xe0e8e0, 14);
        text(c, x, y + 280 * ui - l, "[E] закрыть", 0x808890);
    }
    if (!pc.alive) { bgx_blend(c, 0, 0, view_w, view_h, 0x300000, 170); const char *d = "ВЫ ПОГИБЛИ"; text(c, view_w / 2 - tw(d) / 2, view_h / 2 - 8 * ui, d, 0xff5040); }
    if (st_fade > 0) bgx_blend(c, 0, 0, view_w, view_h, 0x000000, (int)(clampf(st_fade, 0, 1) * 255));
    if (st.ended) {
        int a = (int)(clampf(st.end_t / 2.0f, 0, 1) * 255);
        bgx_blend(c, 0, 0, view_w, view_h, 0x000000, a);
        if (st.end_t > 2) {
            const char *l1 = "ГЛАВА II ПРОЙДЕНА", *l2 = "Захваты отпустили катер. Впереди - Немезида.", *l3 = "Главы III-VI в этой версии не перенесены.";
            text(c, view_w / 2 - tw(l1) / 2, view_h / 2 - 30 * ui, l1, 0xffd070); text(c, view_w / 2 - tw(l2) / 2, view_h / 2, l2, 0xd0d0d0); text(c, view_w / 2 - tw(l3) / 2, view_h / 2 + l, l3, 0x808890);
        }
    }
}
