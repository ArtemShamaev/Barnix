/* Generals for Barnix: the simulation. Included by generals.c. A port of the Godot RTS "Generals":
 * the data (gen_defs.inc) comes straight from its defs.gd, the rules (armor multipliers, production, power,
 * harvesting, veterancy, general powers, superweapons, the skirmish AI) follow game.gd, unit.gd, building.gd,
 * ai.gd and powers.gd. */

#define GN 160                    /* pathfinding cells of 2 m */
#define CELL 2.0f
#define MAPSZ 320.0f
#define MAXE 900
#define MAXP 4
#define MAXPR 220
#define MAXPATH 40
#define PI_F 3.14159265f

static unsigned int rng_state = 12345;
static unsigned int rnd(void) { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; }
static float rndf(void) { return (rnd() & 0xffff) / 65536.0f; }
static float rndr(float a, float b) { return a + (b - a) * rndf(); }
static int rndi(int a, int b) { return a + (int)(rnd() % (unsigned)(b - a + 1)); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static float fmaxf_(float a, float b) { return a > b ? a : b; }
static float fminf_(float a, float b) { return a < b ? a : b; }
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void msg(char *out, int size, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int n = 0;
    for (; *fmt && n < size - 1; fmt++) {
        if (*fmt != '%') { out[n++] = *fmt; continue; }
        fmt++;
        if (*fmt == 'd' || *fmt == 'm') {
            int v = va_arg(ap, int); char t[16]; int k = 0, neg = v < 0; unsigned int u = neg ? -(unsigned)v : (unsigned)v;
            do { t[k++] = '0' + u % 10; u /= 10; } while (u);
            if (neg && n < size - 1) out[n++] = '-';
            while (k && n < size - 1) out[n++] = t[--k];
        } else if (*fmt == 's') { const char *s = va_arg(ap, const char *); while (*s && n < size - 1) out[n++] = *s++; }
        else if (*fmt == '%') out[n++] = '%';
    }
    out[n] = 0; va_end(ap);
}

/* ---------------------------------------------------------------- types */
enum { E_UNIT, E_BLD, E_PILE, E_DERRICK };
enum { O_IDLE, O_MOVE, O_ATTACK, O_AMOVE, O_BUILD, O_REPAIR, O_HARVEST, O_CAPTURE, O_PAD };
typedef struct {
    signed char player;
    unsigned char type, alive, kind, order, vet, air, built, selling, sw_ready, nq, has_rally, harv, visible_seen, moving;
    short def, tgt, pile, task, pad, pathn, pathi;
    float x, y, z, hd, hp, maxhp, rad, sight, tx, tz;
    float cd[2], burst_t, work_t, cargo, prog, sw_charge, qt, rx, rz, income_t, hit_t, think_t, flash;
    short ammo, q[9], burst[2];
    int xp, amount;
    float path[MAXPATH][2];
} Ent;
typedef struct {
    int faction, team, ai, diff, money, power_prod, power_use, xp, rank, points, defeated, radar;
    unsigned int color;
    unsigned char unlocked[PW_COUNT]; float power_cd[PW_COUNT];
    int built, killed, lost, earned;
    float ai_think, ai_wave, ai_power, ai_capture, base_x, base_z, dir_x, dir_z;
    float start_x, start_z, threat_x, threat_z, threat_time;
    int wave_size, harv_want;
    char name[32];
} Player;
typedef struct { int active, type, proj, tgt, att, player, dtype, fire; float x, y, z, tx, ty, tz, speed, dmg, splash, t, life, h0; } Proj;
typedef struct { int active, kind, player; float x, z, r, t; } Zone;
typedef struct { int active; float x, y, z, t, life, size; unsigned int c; int kind; } Fx;
#define MAXFX 260
static Fx fxs[MAXFX];
#define MAXZONE 24
static Zone zones[MAXZONE];
typedef struct { int active, kind, player; float t, x, z, dx, dz; int n, done; } Strike;
#define MAXSTRIKE 16
static Strike strikes[MAXSTRIKE];

static Ent E[MAXE];
static Proj pr[MAXPR];
static Player pl[MAXP];
static int nplayers, local_pl;
static float H[GN + 1][GN + 1];
static unsigned char blk[GN][GN];          /* 0 free, 1 tree/rock, 2 building, 3 supply pile or derrick */
static unsigned char fog_seen[GN][GN], fog_vis[GN][GN];
static float game_time, peace_time = 300;
static int game_over, game_won, reveal_all;
static int start_money = 10000;
static char news[6][96]; static float news_age[6]; static int news_n;
static float alert_t, alert_x, alert_z;
static float shake;

static void news_add(const char *t)
{
    if (news_n == 6) { for (int i = 1; i < 6; i++) { memcpy(news[i - 1], news[i], 96); news_age[i - 1] = news_age[i]; } news_n = 5; }
    int n = 0; while (t[n] && n < 95) { news[news_n][n] = t[n]; n++; } news[news_n][n] = 0; news_age[news_n++] = 0;
}

/* sound hooks, defined in generals.c */
static void sfx(int id, float x, float z);
enum { SD_RIFLE, SD_MG, SD_CANNON, SD_BIGCANNON, SD_ROCKET, SD_BOOM, SD_BIGBOOM, SD_CLICK, SD_READY, SD_ALERT, SD_ERR, SD_COUNT };

/* ---------------------------------------------------------------- terrain */
static float hnoise(int x, int z, int s)
{
    unsigned int h = (unsigned)(x * 374761393 + z * 668265263 + s * 1274126177);
    h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16;
    return (h & 0xffff) / 65535.0f;
}
static float vnoise(float x, float z, int s)
{
    int xi = (int)floorf(x), zi = (int)floorf(z);
    float fx = x - xi, fz = z - zi;
    fx = fx * fx * (3 - 2 * fx); fz = fz * fz * (3 - 2 * fz);
    float a = hnoise(xi, zi, s), b = hnoise(xi + 1, zi, s), c = hnoise(xi, zi + 1, s), d = hnoise(xi + 1, zi + 1, s);
    return a + (b - a) * fx + (c - a) * fz + (a - b - c + d) * fx * fz;
}
static float gheight(float x, float z)
{
    x = clampf(x, 0, MAPSZ - 0.01f) / CELL; z = clampf(z, 0, MAPSZ - 0.01f) / CELL;
    int xi = (int)x, zi = (int)z; float fx = x - xi, fz = z - zi;
    float a = H[zi][xi], b = H[zi][xi + 1], c = H[zi + 1][xi], d = H[zi + 1][xi + 1];
    return a + (b - a) * fx + (c - a) * fz + (a - b - c + d) * fx * fz;
}
static int cellof(float v) { return clampi((int)(v / CELL), 0, GN - 1); }
static int walkable(int cx, int cz) { return cx >= 0 && cz >= 0 && cx < GN && cz < GN && !blk[cz][cx]; }

/* footprint of a building: sx x sz cells centred on (x, z) */
static void footprint(float x, float z, int sx, int sz, int *x0, int *z0)
{
    *x0 = (int)floorf(x / CELL - sx * 0.5f + 0.5f); *z0 = (int)floorf(z / CELL - sz * 0.5f + 0.5f);
}
static void snap_pos(float *x, float *z, int sx, int sz)
{
    int x0, z0; footprint(*x, *z, sx, sz, &x0, &z0);
    *x = (x0 + sx * 0.5f) * CELL; *z = (z0 + sz * 0.5f) * CELL;
}
static int footprint_free(float x, float z, int sx, int sz, int margin)
{
    int x0, z0; footprint(x, z, sx, sz, &x0, &z0);
    for (int j = -margin; j < sz + margin; j++) for (int i = -margin; i < sx + margin; i++) {
        int cx = x0 + i, cz = z0 + j;
        if (cx < 1 || cz < 1 || cx >= GN - 1 || cz >= GN - 1) return 0;
        if (blk[cz][cx]) return 0;
    }
    return 1;
}
static void set_footprint(float x, float z, int sx, int sz, int v)
{
    int x0, z0; footprint(x, z, sx, sz, &x0, &z0);
    for (int j = 0; j < sz; j++) for (int i = 0; i < sx; i++) if (x0 + i >= 0 && z0 + j >= 0 && x0 + i < GN && z0 + j < GN) blk[z0 + j][x0 + i] = (unsigned char)v;
}

/* ---------------------------------------------------------------- entities */
static int ent_alloc(void)
{
    for (int i = 0; i < MAXE; i++) if (!E[i].alive) return i;
    return -1;
}
static int armor_of(const Ent *e)
{
    if (e->type != E_UNIT) return 2;
    if (e->kind == K_INF) return 0;
    if (e->kind == K_HELI || e->kind == K_JET) return 3;
    return 1;
}
static const char *ent_name(const Ent *e)
{
    if (e->type == E_UNIT) return udef[e->def].name;
    if (e->type == E_BLD) return bdef[e->def].name;
    if (e->type == E_PILE) return "Склад припасов";
    return "Нефтяная вышка";
}
static int ent_cost(const Ent *e) { return e->type == E_UNIT ? udef[e->def].cost : e->type == E_BLD ? bdef[e->def].cost : 500; }
static int is_enemy(int a, int b) { return a >= 0 && b >= 0 && a != b && pl[a].team != pl[b].team; }
static int ent_enemy_of(const Ent *e, int p) { return e->alive && e->player >= 0 && is_enemy(p, e->player); }
static void recalc_power(int p);
static void fx_add(int kind, float x, float y, float z, float size, float life, unsigned int c);

static int spawn_unit(int def, int p, float x, float z)
{
    int i = ent_alloc(); if (i < 0) return -1;
    const UnitDef *d = &udef[def];
    Ent *e = &E[i]; memset(e, 0, sizeof(*e));
    e->type = E_UNIT; e->alive = 1; e->player = p; e->def = def; e->kind = d->kind; e->air = d->kind >= K_HELI;
    x = clampf(x, 3, MAPSZ - 3); z = clampf(z, 3, MAPSZ - 3);
    e->x = x; e->z = z; e->y = gheight(x, z) + (d->kind == K_HELI ? 2.0f : d->kind == K_JET ? 12.0f : 0);
    e->hp = e->maxhp = (float)d->hp; e->rad = d->radius; e->sight = d->sight; e->tgt = -1; e->pile = -1; e->task = -1; e->pad = -1;
    e->hd = pl[p].start_z < MAPSZ / 2 ? 0 : PI_F;
    e->ammo = (d->w[0] >= 0 && wdef[d->w[0]].ammo) ? wdef[d->w[0]].ammo : 0;
    pl[p].built++;
    return i;
}
static int spawn_building(int def, int p, float x, float z, int instant)
{
    int i = ent_alloc(); if (i < 0) return -1;
    const BuildingDef *d = &bdef[def];
    Ent *e = &E[i]; memset(e, 0, sizeof(*e));
    e->type = E_BLD; e->alive = 1; e->player = p; e->def = def; e->kind = 9;
    e->x = x; e->z = z; e->y = gheight(x, z);
    e->maxhp = (float)d->hp; e->hp = instant ? e->maxhp : e->maxhp * 0.08f; e->rad = fmaxf_((float)d->sx, (float)d->sz) * CELL * 0.5f;
    e->sight = d->sight; e->tgt = -1; e->task = -1; e->pile = -1;
    e->built = instant; e->prog = instant ? 1.0f : 0;
    set_footprint(x, z, d->sx, d->sz, 2);
    if (instant && d->free_unit >= 0) spawn_unit(d->free_unit, p, x, z + d->sz * CELL * 0.5f + 3);
    recalc_power(p);
    return i;
}
static int spawn_pile(float x, float z, int amount)
{
    int i = ent_alloc(); if (i < 0) return -1;
    Ent *e = &E[i]; memset(e, 0, sizeof(*e));
    e->type = E_PILE; e->alive = 1; e->player = -1; e->x = x; e->z = z; e->y = gheight(x, z); e->rad = 3.5f; e->amount = amount; e->maxhp = 1; e->hp = 1;
    e->tgt = -1; e->pile = -1; e->task = -1;
    set_footprint(x, z, 4, 4, 3);
    return i;
}
static int spawn_derrick(float x, float z)
{
    int i = ent_alloc(); if (i < 0) return -1;
    Ent *e = &E[i]; memset(e, 0, sizeof(*e));
    e->type = E_DERRICK; e->alive = 1; e->player = -1; e->x = x; e->z = z; e->y = gheight(x, z); e->rad = 3.5f; e->maxhp = e->hp = 1000;
    e->tgt = -1; e->pile = -1; e->task = -1;
    set_footprint(x, z, 3, 3, 3);
    return i;
}

static void recalc_power(int p)
{
    int prod = 0, use = 0, cc = 0;
    for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i];
        if (!e->alive || e->type != E_BLD || e->player != p || !e->built) continue;
        int pw = bdef[e->def].power;
        if (pw > 0) prod += pw; else use -= pw;
        if (bdef[e->def].cc) cc = 1;
    }
    int was_low = pl[p].faction != F_GLA && pl[p].power_use > pl[p].power_prod;
    pl[p].power_prod = prod; pl[p].power_use = use; pl[p].radar = cc;
    int low = pl[p].faction != F_GLA && use > prod;
    if (p == local_pl && low && !was_low) { news_add("Внимание: нехватка энергии!"); sfx(SD_ALERT, -1, -1); }
}
static int low_power(int p) { return pl[p].faction != F_GLA && pl[p].power_use > pl[p].power_prod; }

static int has_building(int p, int def)
{
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p && E[i].def == def && E[i].built) return 1;
    return 0;
}
static int count_buildings(int p, int def, int unfinished)
{
    int c = 0;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p && E[i].def == def && (unfinished || E[i].built)) c++;
    return c;
}
static const char *can_build(int p, int def)
{
    const BuildingDef *d = &bdef[def];
    if (d->req >= 0 && !has_building(p, d->req)) return bdef[d->req].name;
    if (pl[p].money < d->cost) return "Недостаточно средств";
    return 0;
}

/* ---------------------------------------------------------------- A* */
typedef struct { short x, z; } Cell;
static float gscore[GN][GN];
static short came[GN][GN];
static unsigned char closed_[GN][GN], open_[GN][GN];
static int heap_n; static struct { float f; short x, z; } heap[GN * GN / 2];
static void heap_push(float f, int x, int z)
{
    int i = heap_n++; if (heap_n >= (int)(sizeof(heap) / sizeof(heap[0]))) { heap_n--; return; }
    while (i && heap[(i - 1) / 2].f > f) { heap[i] = heap[(i - 1) / 2]; i = (i - 1) / 2; }
    heap[i].f = f; heap[i].x = x; heap[i].z = z;
}
static void heap_pop(float *f, int *x, int *z)
{
    *f = heap[0].f; *x = heap[0].x; *z = heap[0].z;
    heap_n--;
    float lf = heap[heap_n].f; short lx = heap[heap_n].x, lz = heap[heap_n].z;
    int i = 0;
    for (;;) {
        int c = i * 2 + 1; if (c >= heap_n) break;
        if (c + 1 < heap_n && heap[c + 1].f < heap[c].f) c++;
        if (heap[c].f >= lf) break;
        heap[i] = heap[c]; i = c;
    }
    heap[i].f = lf; heap[i].x = lx; heap[i].z = lz;
}
static int nearest_walkable(int *cx, int *cz, int maxr)
{
    if (walkable(*cx, *cz)) return 1;
    for (int r = 1; r <= maxr; r++)
        for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) {
            if (abs(i) != r && abs(j) != r) continue;
            if (walkable(*cx + i, *cz + j)) { *cx += i; *cz += j; return 1; }
        }
    return 0;
}
/* fills e->path with waypoints from (sx, sz) to (tx, tz); 1 when a way exists */
static int find_path(Ent *e, float sx, float sz, float tx, float tz)
{
    int x0 = cellof(sx), z0 = cellof(sz), x1 = cellof(tx), z1 = cellof(tz);
    e->pathn = 0; e->pathi = 0;
    if (!nearest_walkable(&x1, &z1, 8)) return 0;
    if (!walkable(x0, z0) && !nearest_walkable(&x0, &z0, 4)) { e->path[0][0] = tx; e->path[0][1] = tz; e->pathn = 1; return 1; }
    if (x0 == x1 && z0 == z1) { e->path[0][0] = tx; e->path[0][1] = tz; e->pathn = 1; return 1; }
    memset(closed_, 0, sizeof(closed_)); memset(open_, 0, sizeof(open_));
    heap_n = 0; gscore[z0][x0] = 0; open_[z0][x0] = 1; came[z0][x0] = -1;
    heap_push(0, x0, z0);
    int found = 0, iter = 0;
    static const signed char dx8[8] = {1, -1, 0, 0, 1, 1, -1, -1}, dz8[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    while (heap_n && iter++ < 14000) {
        float f; int cx, cz; heap_pop(&f, &cx, &cz);
        if (closed_[cz][cx]) continue;
        closed_[cz][cx] = 1;
        if (cx == x1 && cz == z1) { found = 1; break; }
        for (int d = 0; d < 8; d++) {
            int nx = cx + dx8[d], nz = cz + dz8[d];
            if (!walkable(nx, nz) || closed_[nz][nx]) continue;
            if (d >= 4 && (!walkable(cx + dx8[d], cz) || !walkable(cx, cz + dz8[d]))) continue;
            float g = gscore[cz][cx] + (d < 4 ? 1.0f : 1.414f);
            if (open_[nz][nx] && g >= gscore[nz][nx]) continue;
            open_[nz][nx] = 1; gscore[nz][nx] = g; came[nz][nx] = (short)(cz * GN + cx);
            float hx = (float)(nx - x1), hz = (float)(nz - z1);
            heap_push(g + sqrtf(hx * hx + hz * hz), nx, nz);
        }
    }
    if (!found) return 0;
    static short rev[GN * 2]; int rn = 0;
    int cx = x1, cz = z1;
    while (!(cx == x0 && cz == z0) && rn < GN * 2 - 1) { rev[rn++] = (short)(cz * GN + cx); int c = came[cz][cx]; cx = c % GN; cz = c / GN; }
    /* thin the way out: keep a point where the direction changes, at most MAXPATH */
    int step = 1; while (rn / step > MAXPATH - 2) step++;
    int n = 0;
    for (int i = rn - 1; i >= 0; i -= step) {
        if (n >= MAXPATH - 1) break;
        e->path[n][0] = (rev[i] % GN + 0.5f) * CELL; e->path[n][1] = (rev[i] / GN + 0.5f) * CELL; n++;
    }
    e->path[n][0] = tx; e->path[n][1] = tz; n++;
    e->pathn = (short)n;
    return 1;
}

/* ---------------------------------------------------------------- orders */
static void cmd_move(Ent *e, float x, float z, int amove)
{
    e->order = amove ? O_AMOVE : O_MOVE; e->tgt = -1; e->tx = x; e->tz = z; e->task = -1; e->pile = -1;
    if (e->air) { e->path[0][0] = x; e->path[0][1] = z; e->pathn = 1; e->pathi = 0; }
    else find_path(e, e->x, e->z, x, z);
    if (e->kind == K_JET && e->pad >= 0) e->pad = -1;
}
static void cmd_attack(Ent *e, int t) { e->order = O_ATTACK; e->tgt = (short)t; e->pathn = 0; e->think_t = 0; }
static void cmd_stop(Ent *e) { e->order = O_IDLE; e->tgt = -1; e->pathn = 0; e->task = -1; }
static void cmd_harvest(Ent *e, int pile) { e->order = O_HARVEST; e->pile = (short)pile; e->harv = 0; e->pathn = 0; e->tgt = -1; }
static void cmd_build(Ent *e, int b, int repair) { e->order = repair ? O_REPAIR : O_BUILD; e->task = (short)b; e->pathn = 0; e->tgt = -1; }
static void cmd_capture(Ent *e, int d) { e->order = O_CAPTURE; e->task = (short)d; e->pathn = 0; e->tgt = -1; }

static float dist2d(float ax, float az, float bx, float bz) { float dx = ax - bx, dz = az - bz; return sqrtf(dx * dx + dz * dz); }

static int nearest_pile(float x, float z)
{
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_PILE && E[i].amount > 0) {
        float d = dist2d(x, z, E[i].x, E[i].z); if (d < bd) { bd = d; best = i; }
    }
    return best;
}
static int nearest_dropoff(float x, float z, int p)
{
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p && E[i].built && bdef[E[i].def].dropoff) {
        float d = dist2d(x, z, E[i].x, E[i].z) + (bdef[E[i].def].cc ? 15 : 0); if (d < bd) { bd = d; best = i; }
    }
    return best;
}
static int free_pad(const Ent *b)   /* airfield: four pads */
{
    int used = 0;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_UNIT && E[i].kind == K_JET && E[i].pad >= 0 && &E[E[i].pad] == b) used++;
    return used < 4;
}
static int jets_of(const Ent *b)
{
    int c = 0;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_UNIT && E[i].kind == K_JET && E[i].pad >= 0 && &E[E[i].pad] == b) c++;
    return c;
}

/* production */
static const char *can_queue(Ent *b, int def)
{
    const UnitDef *d = &udef[def];
    if (!b->built) return "Здание строится";
    if (b->nq >= 9) return "Очередь заполнена";
    if (d->req >= 0 && !has_building(b->player, d->req)) return bdef[d->req].name;
    if (pl[b->player].money < d->cost) return "Недостаточно средств";
    if (d->kind == K_JET) {
        int q = 0; for (int i = 0; i < b->nq; i++) if (udef[b->q[i]].kind == K_JET) q++;
        if (jets_of(b) + q >= 4) return "Нет свободных площадок";
    }
    return 0;
}
static int enqueue(Ent *b, int def)
{
    if (can_queue(b, def)) return 0;
    pl[b->player].money -= udef[def].cost;
    if (!b->nq) b->qt = 0;
    b->q[b->nq++] = (short)def;
    return 1;
}
static void dequeue(Ent *b, int i)
{
    if (i < 0 || i >= b->nq) return;
    pl[b->player].money += udef[b->q[i]].cost;
    for (int k = i; k < b->nq - 1; k++) b->q[k] = b->q[k + 1];
    b->nq--; if (i == 0) b->qt = 0;
}
static int count_queued(int p, int def)
{
    int c = 0;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p) for (int k = 0; k < E[i].nq; k++) if (E[i].q[k] == def) c++;
    return c;
}

/* ---------------------------------------------------------------- combat */
static void add_xp(int p, int v)
{
    pl[p].xp += v;
    static const int rank_xp[5] = {0, 800, 2500, 5000, 9000};
    int r = 1; for (int i = 0; i < 5; i++) if (pl[p].xp >= rank_xp[i]) r = i + 1;
    if (r > pl[p].rank) {
        pl[p].points += r - pl[p].rank; pl[p].rank = r;
        if (p == local_pl) { char t[96]; msg(t, sizeof(t), "Повышение звания! Генерал %d ранга. Доступны очки генерала.", r); news_add(t); sfx(SD_READY, -1, -1); }
    }
}
static void kill_ent(int i, int att, int att_player);
static void damage(int ti, float dmg, int dtype, int att, int attp)
{
    Ent *t = &E[ti];
    if (!t->alive || (t->type == E_PILE)) return;
    if (t->type == E_DERRICK && t->player < 0) return;
    float m = dmg_mult[dtype][armor_of(t)] * dmg;
    if (t->type == E_UNIT && t->vet) m *= 1.0f - 0.12f * t->vet;
    if (att >= 0 && E[att].alive && E[att].type == E_UNIT && E[att].vet) m *= 1.0f + 0.15f * E[att].vet;
    t->hp -= m; t->hit_t = 0.25f;
    if (t->player >= 0 && attp >= 0 && t->player == local_pl && attp != local_pl && game_time - alert_t > 15) {
        alert_t = game_time; alert_x = t->x; alert_z = t->z;
        news_add(t->type == E_BLD ? "Наша база атакована!" : "Наши войска атакованы!"); sfx(SD_ALERT, -1, -1);
    }
    if (t->player >= 0 && pl[t->player].ai && attp >= 0 && dist2d(t->x, t->z, pl[t->player].base_x, pl[t->player].base_z) < 75) {
        pl[t->player].threat_x = E[att >= 0 ? att : ti].x; pl[t->player].threat_z = E[att >= 0 ? att : ti].z; pl[t->player].threat_time = game_time;
    }
    if (t->hp <= 0) kill_ent(ti, att, attp);
}
static void explode(float x, float z, float r, float dmg, int dtype, int att, int attp, int air, int friendly)
{
    for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i];
        if (!e->alive || e->type == E_PILE) continue;
        if (e->type == E_DERRICK && e->player < 0) continue;
        if (e->air && !air) continue;
        if (!friendly && attp >= 0 && e->player >= 0 && !is_enemy(attp, e->player)) continue;
        float d = fmaxf_(0, dist2d(x, z, e->x, e->z) - e->rad * 0.5f);
        if (d > r) continue;
        damage(i, dmg * (1.0f - 0.6f * clampf(d / r, 0, 1)), dtype, att, attp);
    }
}
static void kill_ent(int i, int att, int attp)
{
    Ent *e = &E[i];
    if (!e->alive) return;
    if (e->type == E_DERRICK) { e->player = -1; e->hp = e->maxhp; fx_add(0, e->x, e->y + 2, e->z, 2, 0.8f, 0xff9030); return; }
    int killer = att >= 0 && E[att].alive ? E[att].player : attp;
    if (killer >= 0 && e->player >= 0 && is_enemy(killer, e->player)) {
        add_xp(killer, ent_cost(e) / 2); pl[killer].killed++;
        if (att >= 0 && E[att].alive && E[att].type == E_UNIT) {
            Ent *a = &E[att]; a->xp += ent_cost(e);
            int need = a->vet == 0 ? 600 : a->vet == 1 ? 1500 : 3500;
            if (a->vet < 3 && a->xp >= need) { a->vet++; a->maxhp *= 1.1f; a->hp = a->maxhp; }
        }
    }
    if (e->player >= 0) pl[e->player].lost++;
    e->alive = 0;
    if (e->type == E_BLD) {
        const BuildingDef *d = &bdef[e->def];
        set_footprint(e->x, e->z, d->sx, d->sz, 0);
        float s = fmaxf_((float)d->sx, (float)d->sz);
        fx_add(0, e->x, e->y + 2, e->z, s * 0.9f, 1.2f, 0xff9030);
        for (int k = 0; k < 4; k++) fx_add(0, e->x + rndr(-s, s), e->y + 1, e->z + rndr(-s, s), s * 0.5f, 0.8f + k * 0.2f, 0xff7020);
        fx_add(1, e->x, e->y + 1, e->z, s * 0.5f, 6.0f, 0x202020);   /* rubble */
        if (d->boom > 0) explode(e->x, e->z, 25, 400, DT_ARTILLERY, -1, e->player, 0, 1);
        recalc_power(e->player);
        sfx(SD_BIGBOOM, e->x, e->z); shake = fmaxf_(shake, 0.6f);
    } else {
        fx_add(0, e->x, e->y + 1, e->z, e->kind == K_INF ? 0.8f : 1.6f, 0.7f, e->kind == K_INF ? 0xc02020 : 0xff9030);
        if (e->kind != K_INF) fx_add(1, e->x, e->y + 0.5f, e->z, 1.2f, 8, 0x181818);
        sfx(e->kind == K_INF ? SD_RIFLE : SD_BOOM, e->x, e->z);
    }
}

static int proj_spawn(int type, const WeaponDef *w, float x, float y, float z, float tx, float ty, float tz, int tgt, int att, int attp, float dmgmul)
{
    for (int i = 0; i < MAXPR; i++) if (!pr[i].active) {
        Proj *p = &pr[i]; memset(p, 0, sizeof(*p));
        p->active = 1; p->type = type; p->proj = w->proj; p->x = x; p->y = y; p->z = z; p->tx = tx; p->ty = ty; p->tz = tz;
        p->tgt = tgt; p->att = att; p->player = attp; p->dtype = w->type; p->dmg = w->dmg * dmgmul; p->splash = w->splash; p->fire = w->fire;
        p->speed = w->speed > 0 ? w->speed : 90; p->h0 = y;
        float d = dist2d(x, z, tx, tz) + fabsf(ty - y); p->life = d / p->speed + 0.05f;
        if (w->proj == PJ_ARC || w->proj == PJ_ARC_MISSILE || w->proj == PJ_CRUISE) { p->life = fmaxf_(1.0f, d / p->speed); p->speed = 0; }
        return i;
    }
    return -1;
}
static void fire_at(int ai, int wi, int ti)
{
    Ent *a = &E[ai], *t = &E[ti];
    const UnitDef *ud = a->type == E_UNIT ? &udef[a->def] : 0;
    int wid = a->type == E_UNIT ? ud->w[wi] : bdef[a->def].weapon;
    if (wid < 0) return;
    const WeaponDef *w = &wdef[wid];
    float sy = a->y + (a->type == E_BLD ? 3.0f : a->air ? 0.5f : 1.2f);
    float ty = t->y + (t->air ? 0.5f : 1.0f);
    if (w->proj == PJ_SUICIDE) {
        explode(a->x, a->z, w->splash, w->dmg, DT_ARTILLERY, ai, a->player, 0, 0);
        fx_add(0, a->x, a->y + 1, a->z, 4, 0.8f, 0xff9030);
        a->alive = 0; pl[a->player].lost++; sfx(SD_BIGBOOM, a->x, a->z); return;
    }
    float mul = a->type == E_UNIT ? 1.0f : 1.0f;
    static const unsigned char snd_map[9] = {SD_RIFLE, SD_RIFLE, SD_ROCKET, SD_MG, SD_MG, SD_CANNON, SD_BIGCANNON, SD_BIGCANNON, SD_CANNON};
    sfx(w->snd >= 0 && w->snd < 9 && w->snd ? snd_map[w->snd] : SD_RIFLE, a->x, a->z);
    fx_add(2, a->x + sinf(a->hd) * a->rad, sy, a->z + cosf(a->hd) * a->rad, w->type == DT_CANNON || w->type == DT_ARTILLERY ? 1.2f : 0.5f, 0.1f, 0xffe080);
    if (w->proj == PJ_TRACER) {
        /* hit-scan with a visible tracer */
        if (rndf() < 0.92f) damage(ti, w->dmg * mul, w->type, ai, a->player);
        proj_spawn(1, w, a->x, sy, a->z, t->x, ty, t->z, -1, ai, a->player, 0);
        return;
    }
    proj_spawn(0, w, a->x, sy, a->z, t->x, ty, t->z, ti, ai, a->player, mul);
}
static void proj_update(float dt)
{
    for (int i = 0; i < MAXPR; i++) {
        Proj *p = &pr[i]; if (!p->active) continue;
        p->t += dt;
        if (p->type == 1) { if (p->t > 0.07f) p->active = 0; continue; }   /* tracer: only drawn */
        if (p->tgt >= 0 && E[p->tgt].alive && (p->proj == PJ_MISSILE || p->proj == PJ_SHELL)) { p->tx = E[p->tgt].x; p->tz = E[p->tgt].z; p->ty = E[p->tgt].y + 1; }
        int arc = p->proj == PJ_ARC || p->proj == PJ_ARC_MISSILE || p->proj == PJ_CRUISE;
        float nx, ny, nz; int hit = 0;
        if (arc) {
            float u = clampf(p->t / p->life, 0, 1);
            float sx = p->x, sz = p->z;   /* the start stays in x/z; the arc is computed from the launch point kept in h0 */
            (void)sx; (void)sz;
            nx = p->x + (p->tx - p->x) * clampf(dt / fmaxf_(p->life - p->t + dt, 0.01f), 0, 1);
            nz = p->z + (p->tz - p->z) * clampf(dt / fmaxf_(p->life - p->t + dt, 0.01f), 0, 1);
            float d0 = 1.0f - u; ny = p->h0 * d0 + p->ty * u + sinf(u * PI_F) * (p->proj == PJ_CRUISE ? 38.0f : 14.0f);
            if (u >= 1) hit = 1;
        } else {
            float dx = p->tx - p->x, dy = p->ty - p->y, dz = p->tz - p->z, d = sqrtf(dx * dx + dy * dy + dz * dz), s = p->speed * dt;
            if (d <= s + 0.8f) { nx = p->tx; ny = p->ty; nz = p->tz; hit = 1; }
            else { nx = p->x + dx / d * s; ny = p->y + dy / d * s; nz = p->z + dz / d * s; }
            if (p->t > p->life + 1.5f) hit = 1;
        }
        p->x = nx; p->y = ny; p->z = nz;
        if (p->proj != PJ_SHELL && rndf() < 0.5f) fx_add(3, nx, ny, nz, 0.4f, 0.4f, 0xb0b0b0);
        if (hit) {
            p->active = 0;
            if (p->splash > 0) {
                explode(p->tx, p->tz, p->splash, p->dmg, p->dtype, p->att, p->player, 1, 0);
                fx_add(0, p->tx, p->ty, p->tz, p->splash * 0.5f, 0.7f, p->fire ? 0xff6010 : 0xffa030);
                if (p->fire) for (int z = 0; z < MAXZONE; z++) if (!zones[z].active) { zones[z] = (Zone){1, 0, p->player, p->tx, p->tz, p->splash, 5}; break; }
                sfx(p->splash > 6 ? SD_BIGBOOM : SD_BOOM, p->tx, p->tz);
            } else if (p->tgt >= 0 && E[p->tgt].alive) {
                if (!(E[p->tgt].air && !(p->proj == PJ_MISSILE))) damage(p->tgt, p->dmg, p->dtype, p->att, p->player);
                fx_add(0, p->tx, p->ty, p->tz, 0.7f, 0.3f, 0xffc060);
            }
        }
    }
}

static void fx_add(int kind, float x, float y, float z, float size, float life, unsigned int c)
{
    for (int i = 0; i < MAXFX; i++) if (!fxs[i].active) { fxs[i] = (Fx){1, x, y, z, 0, life, size, c, kind}; return; }
}

/* weapon the unit/building can use on the target, or -1 */
static int pick_weapon(const Ent *a, const Ent *t, float *range)
{
    int n = a->type == E_UNIT ? 2 : 1;
    int best = -1; float br = 0;
    for (int k = 0; k < n; k++) {
        int wid = a->type == E_UNIT ? udef[a->def].w[k] : bdef[a->def].weapon;
        if (wid < 0) continue;
        const WeaponDef *w = &wdef[wid];
        if (t->air ? !w->air : !w->ground) continue;
        if (w->power && low_power(a->player)) continue;
        if (a->type == E_UNIT && w->ammo && a->ammo <= 0) continue;
        if (a->cd[k] > 0 && best >= 0) continue;
        if (best < 0 || w->range > br) { best = k; br = w->range; }
    }
    if (best >= 0) *range = br;
    return best;
}
static float weapon_range(const Ent *a, int k)
{
    int wid = a->type == E_UNIT ? udef[a->def].w[k] : bdef[a->def].weapon;
    return wid < 0 ? 0 : wdef[wid].range;
}
static int visible_to(int p, const Ent *t)
{
    if (t->player == p || reveal_all) return 1;
    if (p != local_pl) return 1;   /* the AI sees everything: it plays on the same terms as the original */
    if (t->type == E_BLD) return fog_seen[cellof(t->z)][cellof(t->x)];
    return fog_vis[cellof(t->z)][cellof(t->x)];
}
static int find_target(const Ent *a, float range)
{
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < MAXE; i++) {
        const Ent *t = &E[i];
        if (!ent_enemy_of(t, a->player)) continue;
        if (t->type == E_DERRICK && t->player < 0) continue;
        float d = dist2d(a->x, a->z, t->x, t->z) - t->rad;
        if (d > range) continue;
        float tmp;
        if (pick_weapon(a, t, &tmp) < 0 && !(a->type == E_UNIT && udef[a->def].w[0] < 0)) continue;
        if (!visible_to(a->player, t)) continue;
        float score = d + (t->type == E_BLD && !bdef[t->def].defense ? 20 : 0) + (t->type == E_UNIT && udef[t->def].w[0] < 0 ? 12 : 0);
        if (score < bd) { bd = score; best = i; }
    }
    return best;
}

/* ---------------------------------------------------------------- units */
static void unit_steer(Ent *e, float tx, float tz, float dt, float speedmul)
{
    const UnitDef *d = &udef[e->def];
    float spd = d->speed * speedmul;
    float dx = tx - e->x, dz = tz - e->z, dist = sqrtf(dx * dx + dz * dz);
    if (dist < 0.05f) return;
    float want = atan2f(dx, dz), diff = want - e->hd;
    while (diff > PI_F) diff -= 2 * PI_F;
    while (diff < -PI_F) diff += 2 * PI_F;
    float turn = (e->kind == K_INF ? 12.0f : e->kind == K_JET ? 1.6f : 4.0f) * dt;
    e->hd += clampf(diff, -turn, turn);
    float fwdm = e->kind == K_VEH && fabsf(diff) > 1.0f ? 0.2f : 1.0f;
    if (e->kind == K_JET) fwdm = 1.0f;
    float step = fminf_(spd * fwdm * dt, dist);
    float nx = e->x + sinf(e->hd) * step, nz = e->z + cosf(e->hd) * step;
    if (!e->air) {
        int cx = cellof(nx), cz = cellof(nz);
        if (!walkable(cx, cz)) {                       /* slide along the obstacle */
            if (walkable(cellof(nx), cellof(e->z))) nz = e->z;
            else if (walkable(cellof(e->x), cellof(nz))) nx = e->x;
            else { nx = e->x; nz = e->z; }
        }
    }
    e->x = clampf(nx, 2, MAPSZ - 2); e->z = clampf(nz, 2, MAPSZ - 2);
}
/* follows e->path; 1 when it arrived */
static int follow_path(Ent *e, float dt, float stop)
{
    if (e->pathi >= e->pathn) return 1;
    float tx = e->path[e->pathi][0], tz = e->path[e->pathi][1];
    float d = dist2d(e->x, e->z, tx, tz);
    int last = e->pathi == e->pathn - 1;
    if (d < (last ? fmaxf_(0.6f, stop) : 1.8f)) { e->pathi++; return e->pathi >= e->pathn; }
    unit_steer(e, tx, tz, dt, 1);
    return 0;
}
static void move_to(Ent *e, float x, float z, float dt, float stop)
{
    if (e->air) {
        if (dist2d(e->x, e->z, x, z) > stop) unit_steer(e, x, z, dt, 1);
        return;
    }
    if (e->pathn == 0 || dist2d(e->path[e->pathn - 1][0], e->path[e->pathn - 1][1], x, z) > 6) find_path(e, e->x, e->z, x, z);
    follow_path(e, dt, stop);
}
static void unit_weapons(Ent *e, float dt, int *engaged)
{
    const UnitDef *d = &udef[e->def];
    for (int k = 0; k < 2; k++) if (e->cd[k] > 0) e->cd[k] -= dt;
    if (e->burst[0] > 0 || e->burst[1] > 0) {
        e->burst_t -= dt;
        if (e->burst_t <= 0 && e->tgt >= 0 && E[e->tgt].alive) {
            for (int k = 0; k < 2; k++) if (e->burst[k] > 0) { fire_at((int)(e - E), k, e->tgt); e->burst[k]--; e->burst_t = wdef[d->w[k]].burst_cd; break; }
        }
    }
    if (d->w[0] < 0) return;
    if (e->tgt >= 0 && (!E[e->tgt].alive || !ent_enemy_of(&E[e->tgt], e->player))) e->tgt = -1;
    e->think_t -= dt;
    if (e->tgt < 0 && e->think_t <= 0 && (e->order == O_IDLE || e->order == O_AMOVE || e->order == O_ATTACK)) {
        float sr = 0; for (int k = 0; k < 2; k++) if (d->w[k] >= 0 && wdef[d->w[k]].range > sr) sr = wdef[d->w[k]].range;
        e->tgt = (short)find_target(e, e->order == O_IDLE ? sr : sr + 8);
        e->think_t = 0.25f + rndf() * 0.15f;
    }
    if (e->tgt < 0) return;
    Ent *t = &E[e->tgt];
    float range; int k = pick_weapon(e, t, &range);
    if (k < 0) { if (e->order == O_ATTACK) e->order = O_IDLE; e->tgt = -1; return; }
    float dist = dist2d(e->x, e->z, t->x, t->z) - t->rad;
    const WeaponDef *w = &wdef[d->w[k]];
    *engaged = 1;
    if (dist > range) return;
    if (w->min > 0 && dist < w->min) return;
    float want = atan2f(t->x - e->x, t->z - e->z), diff = want - e->hd;
    while (diff > PI_F) diff -= 2 * PI_F;
    while (diff < -PI_F) diff += 2 * PI_F;
    if (e->kind == K_INF || e->kind == K_VEH) e->hd += clampf(diff, -8 * dt, 8 * dt);
    if (e->cd[k] > 0 || e->burst[k] > 0) return;
    if (e->kind == K_JET && fabsf(diff) > 0.5f) return;
    e->cd[k] = w->cd * (e->vet >= 2 ? 0.85f : 1.0f);
    fire_at((int)(e - E), k, e->tgt);
    if (w->burst > 1) { e->burst[k] = (short)(w->burst - 1); e->burst_t = w->burst_cd; }
    if (w->ammo) e->ammo--;
    if (e->tgt >= 0 && w->proj == PJ_SUICIDE) e->alive = 0;
}

static void unit_update(int i, float dt)
{
    Ent *e = &E[i];
    const UnitDef *d = &udef[e->def];
    if (e->hit_t > 0) e->hit_t -= dt;
    if (e->vet >= 3) e->hp = fminf_(e->maxhp, e->hp + e->maxhp * 0.01f * dt);
    int engaged = 0;
    int armed = d->w[0] >= 0;
    float prev_x = e->x, prev_z = e->z;
    switch (e->order) {
    case O_IDLE:
        if (armed) unit_weapons(e, dt, &engaged);
        if (e->tgt >= 0 && !engaged) e->tgt = -1;
        /* a jet without a mission goes home */
        if (e->kind == K_JET && e->pad < 0) {
            int best = -1; float bd = 1e9f;
            for (int b = 0; b < MAXE; b++) if (E[b].alive && E[b].type == E_BLD && E[b].player == e->player && E[b].built && bdef[E[b].def].airfield && free_pad(&E[b])) {
                float dd = dist2d(e->x, e->z, E[b].x, E[b].z); if (dd < bd) { bd = dd; best = b; }
            }
            if (best >= 0) { e->pad = (short)best; e->order = O_PAD; }
        }
        break;
    case O_MOVE:
        if (armed && e->kind != K_JET) unit_weapons(e, dt, &engaged);
        move_to(e, e->tx, e->tz, dt, 0.8f);
        if (dist2d(e->x, e->z, e->tx, e->tz) < 1.5f || (e->pathi >= e->pathn && e->pathn > 0)) e->order = O_IDLE;
        break;
    case O_AMOVE:
        if (armed) unit_weapons(e, dt, &engaged);
        if (engaged && e->tgt >= 0) {
            float range = 0; pick_weapon(e, &E[e->tgt], &range);
            if (dist2d(e->x, e->z, E[e->tgt].x, E[e->tgt].z) - E[e->tgt].rad > range * 0.9f) move_to(e, E[e->tgt].x, E[e->tgt].z, dt, range * 0.8f);
        } else move_to(e, e->tx, e->tz, dt, 0.8f);
        if (!engaged && (dist2d(e->x, e->z, e->tx, e->tz) < 2.0f || (e->pathi >= e->pathn && e->pathn > 0))) e->order = O_IDLE;
        break;
    case O_ATTACK:
        if (e->tgt < 0 || !E[e->tgt].alive) { e->order = O_IDLE; e->tgt = -1; break; }
        {
            Ent *t = &E[e->tgt];
            float range = 0; int k = pick_weapon(e, t, &range);
            if (k < 0) { if (e->kind == K_JET) { e->order = O_IDLE; break; } range = weapon_range(e, 0); }
            unit_weapons(e, dt, &engaged);
            float dist = dist2d(e->x, e->z, t->x, t->z) - t->rad;
            if (e->kind == K_JET) { if (dist > range * 0.6f || e->ammo <= 0) unit_steer(e, t->x, t->z, dt, 1); else unit_steer(e, t->x + sinf(e->hd) * 60, t->z + cosf(e->hd) * 60, dt, 1); if (e->ammo <= 0) { e->order = O_IDLE; e->tgt = -1; } }
            else if (dist > range * 0.85f) move_to(e, t->x, t->z, dt, range * 0.7f);
            else e->pathn = 0;
        }
        break;
    case O_HARVEST: case O_PAD: case O_BUILD: case O_REPAIR: case O_CAPTURE: break;
    }
    /* harvesting */
    if (e->order == O_HARVEST && d->harvester > 0) {
        if (e->harv == 0) {                                /* find a pile */
            if (e->pile < 0 || !E[e->pile].alive || E[e->pile].amount <= 0) e->pile = (short)nearest_pile(e->x, e->z);
            if (e->pile < 0) { e->order = O_IDLE; }
            else {
                Ent *p = &E[e->pile];
                if (dist2d(e->x, e->z, p->x, p->z) > 5.5f) { if (e->air) unit_steer(e, p->x, p->z, dt, 1); else { move_to(e, p->x, p->z, dt, 4.5f); } }
                else { e->harv = 1; e->work_t = 0; e->pathn = 0; }
            }
        } else if (e->harv == 1) {                         /* load */
            Ent *p = e->pile >= 0 ? &E[e->pile] : 0;
            if (!p || !p->alive || p->amount <= 0) { if (e->cargo > 0) e->harv = 2; else e->harv = 0; }
            else {
                e->work_t += dt;
                float rate = d->harvester / 4.0f * dt;
                float take = fminf_(rate, fminf_((float)p->amount, d->harvester - e->cargo));
                e->cargo += take; p->amount -= (int)(take + 0.5f); if (take > 0 && p->amount < 0) p->amount = 0;
                if (e->cargo >= d->harvester - 0.5f) e->harv = 2;
            }
        } else if (e->harv == 2) {                         /* carry it home */
            int b = nearest_dropoff(e->x, e->z, e->player);
            if (b < 0) e->order = O_IDLE;
            else if (dist2d(e->x, e->z, E[b].x, E[b].z) > E[b].rad + 3.5f) { if (e->air) unit_steer(e, E[b].x, E[b].z, dt, 1); else move_to(e, E[b].x, E[b].z, dt, E[b].rad + 2.5f); }
            else {
                int v = (int)e->cargo; pl[e->player].money += v; pl[e->player].earned += v;
                if (e->player == local_pl) fx_add(4, e->x, e->y + 3, e->z, (float)v, 1.2f, 0x60ff60);
                e->cargo = 0; e->harv = 0; e->pathn = 0;
            }
        }
    }
    /* building and repairing */
    if ((e->order == O_BUILD || e->order == O_REPAIR) && d->dozer) {
        if (e->task < 0 || !E[e->task].alive || E[e->task].type != E_BLD) e->order = O_IDLE;
        else {
            Ent *b = &E[e->task];
            if ((e->order == O_BUILD && b->built) || (e->order == O_REPAIR && b->hp >= b->maxhp)) e->order = O_IDLE;
            else if (dist2d(e->x, e->z, b->x, b->z) > b->rad + 3.0f) move_to(e, b->x, b->z, dt, b->rad + 2.0f);
            else {
                e->pathn = 0;
                e->hd = atan2f(b->x - e->x, b->z - e->z);
                if (e->order == O_BUILD) {
                    b->prog += dt / bdef[b->def].time;
                    b->hp = fminf_(b->maxhp, b->maxhp * (0.08f + 0.92f * b->prog));
                    if (b->prog >= 1) {
                        b->built = 1; b->prog = 1; b->hp = b->maxhp; recalc_power(b->player);
                        if (b->player == local_pl) { char t[96]; msg(t, sizeof(t), "Строительство завершено: %s", bdef[b->def].name); news_add(t); sfx(SD_READY, -1, -1); }
                        if (bdef[b->def].free_unit >= 0) { int u = spawn_unit(bdef[b->def].free_unit, b->player, b->x, b->z + b->rad + 3); if (u >= 0 && udef[bdef[b->def].free_unit].harvester) cmd_harvest(&E[u], -1); }
                        e->order = O_IDLE;
                    }
                } else {
                    float heal = b->maxhp * dt / 40.0f;
                    b->hp = fminf_(b->maxhp, b->hp + heal);
                }
            }
        }
    }
    /* capture of a derrick */
    if (e->order == O_CAPTURE) {
        if (e->task < 0 || !E[e->task].alive || E[e->task].type != E_DERRICK || E[e->task].player == e->player) e->order = O_IDLE;
        else {
            Ent *dk = &E[e->task];
            if (dist2d(e->x, e->z, dk->x, dk->z) > dk->rad + 2) move_to(e, dk->x, dk->z, dt, dk->rad + 1.2f);
            else {
                int first = dk->player < 0; dk->player = e->player; dk->hp = dk->maxhp;
                if (first) pl[e->player].money += 1000;
                if (e->player == local_pl) { news_add("Нефтяная вышка захвачена! +$1000"); sfx(SD_READY, -1, -1); }
                e->order = O_IDLE;
            }
        }
    }
    /* jet landing on a pad */
    if (e->order == O_PAD && e->kind == K_JET) {
        if (e->pad < 0 || !E[e->pad].alive) { e->pad = -1; e->order = O_IDLE; }
        else {
            Ent *b = &E[e->pad];
            if (dist2d(e->x, e->z, b->x, b->z) > 3) unit_steer(e, b->x, b->z, dt, 1);
            else {
                e->y += (b->y + 2.5f - e->y) * clampf(dt * 3, 0, 1);
                if (e->hp < e->maxhp) e->hp = fminf_(e->maxhp, e->hp + e->maxhp * 0.05f * dt);
                e->work_t += dt;
                if (e->work_t > 1.2f && e->ammo < wdef[d->w[0]].ammo) { e->ammo++; e->work_t = 0; }
            }
        }
    }
    /* heights and tilt */
    if (e->kind == K_JET) { float tgt_y = (e->order == O_PAD && e->pad >= 0 && dist2d(e->x, e->z, E[e->pad].x, E[e->pad].z) < 4) ? E[e->pad].y + 2.5f : gheight(e->x, e->z) + 14; e->y += (tgt_y - e->y) * clampf(dt * 1.5f, 0, 1); }
    else if (e->kind == K_HELI) e->y += (gheight(e->x, e->z) + 8 - e->y) * clampf(dt * 2, 0, 1);
    else e->y = gheight(e->x, e->z);
    /* jets with no ammo return; idle jets circle */
    if (e->kind == K_JET && e->order != O_PAD && e->pad >= 0 && e->ammo <= 0) e->order = O_PAD;
    if (e->kind == K_JET && e->order == O_IDLE && e->pad < 0) unit_steer(e, e->x + sinf(e->hd) * 20, e->z + cosf(e->hd) * 20, dt, 1);
    /* crushing */
    if (d->crusher && (fabsf(e->x - prev_x) + fabsf(e->z - prev_z)) > 0.01f)
        for (int k = 0; k < MAXE; k++) {
            Ent *t = &E[k];
            if (!t->alive || t->type != E_UNIT || t->kind != K_INF || !is_enemy(e->player, t->player)) continue;
            if (dist2d(e->x, e->z, t->x, t->z) < e->rad + 0.2f) { damage(k, 12, DT_CRUSH, i, e->player); }
        }
    e->moving = (fabsf(e->x - prev_x) + fabsf(e->z - prev_z)) > 0.002f;
    e->flash = engaged;
}
/* push apart units that overlap (ground units only) */
static void separate(float dt)
{
    for (int i = 0; i < MAXE; i++) {
        Ent *a = &E[i]; if (!a->alive || a->type != E_UNIT || a->air) continue;
        for (int j = i + 1; j < MAXE; j++) {
            Ent *b = &E[j]; if (!b->alive || b->type != E_UNIT || b->air) continue;
            float dx = b->x - a->x, dz = b->z - a->z;
            if (dx > 6 || dx < -6 || dz > 6 || dz < -6) continue;
            float d = sqrtf(dx * dx + dz * dz), r = (a->rad + b->rad) * 0.9f;
            if (d >= r || d < 0.001f) continue;
            float push = (r - d) * 0.5f * clampf(dt * 8, 0, 1), nx = dx / d, nz = dz / d;
            int moved_a = a->order != O_IDLE, moved_b = b->order != O_IDLE;
            float wa = moved_a && !moved_b ? 0.2f : 1, wb = moved_b && !moved_a ? 0.2f : 1;
            if (walkable(cellof(a->x - nx * push * wa), cellof(a->z - nz * push * wa))) { a->x -= nx * push * wa; a->z -= nz * push * wa; }
            if (walkable(cellof(b->x + nx * push * wb), cellof(b->z + nz * push * wb))) { b->x += nx * push * wb; b->z += nz * push * wb; }
        }
    }
}

/* ---------------------------------------------------------------- buildings */
static void building_produce(Ent *b, int def)
{
    const UnitDef *d = &udef[def];
    float ax = b->x, az = b->z + b->rad + 2.5f;
    if (d->kind == K_JET) { ax = b->x; az = b->z; }
    int u = spawn_unit(def, b->player, ax + rndr(-1.5f, 1.5f), az);
    if (u < 0) return;
    Ent *e = &E[u];
    if (d->kind == K_JET) { e->y = b->y + 2.5f; e->pad = (short)(b - E); e->order = O_PAD; e->ammo = (short)wdef[d->w[0]].ammo; }
    else if (b->has_rally) cmd_move(e, b->rx, b->rz, 0);
    if (d->harvester > 0 && !b->has_rally) cmd_harvest(e, -1);
    if (b->player == local_pl) { char t[96]; msg(t, sizeof(t), "Готово: %s", d->name); news_add(t); sfx(SD_READY, -1, -1); }
}
static void building_update(int i, float dt)
{
    Ent *b = &E[i];
    const BuildingDef *d = &bdef[b->def];
    if (b->hit_t > 0) b->hit_t -= dt;
    if (!b->built) return;
    if (b->selling) {
        b->hp -= b->maxhp * dt * 0.5f;
        if (b->hp <= 0) { pl[b->player].money += d->cost / 2; b->alive = 0; set_footprint(b->x, b->z, d->sx, d->sz, 0); recalc_power(b->player); }
        return;
    }
    if (b->nq) {
        float rate = low_power(b->player) ? 0.5f : 1.0f;
        if (pl[b->player].ai) rate *= pl[b->player].diff == 0 ? 0.7f : pl[b->player].diff == 1 ? 1.0f : 1.35f;
        b->qt += dt * rate;
        if (b->qt >= udef[b->q[0]].time) { int def = b->q[0]; for (int k = 0; k < b->nq - 1; k++) b->q[k] = b->q[k + 1]; b->nq--; b->qt = 0; building_produce(b, def); }
    }
    if (d->weapon >= 0 && !(wdef[d->weapon].power && low_power(b->player))) {
        b->cd[0] -= dt;
        b->think_t -= dt;
        if (b->tgt >= 0 && (!E[b->tgt].alive || !ent_enemy_of(&E[b->tgt], b->player))) b->tgt = -1;
        if (b->tgt < 0 && b->think_t <= 0) { b->tgt = (short)find_target(b, wdef[d->weapon].range); b->think_t = 0.3f; }
        if (b->tgt >= 0) {
            float range; Ent *t = &E[b->tgt];
            if (pick_weapon(b, t, &range) < 0) b->tgt = -1;
            else if (dist2d(b->x, b->z, t->x, t->z) - t->rad <= range) {
                b->hd = atan2f(t->x - b->x, t->z - b->z);
                if (b->cd[0] <= 0) { b->cd[0] = wdef[d->weapon].cd; fire_at(i, 0, b->tgt); if (wdef[d->weapon].burst > 1) { b->burst[0] = (short)(wdef[d->weapon].burst - 1); b->burst_t = wdef[d->weapon].burst_cd; } }
            }
        }
        if (b->burst[0] > 0 && b->tgt >= 0) { b->burst_t -= dt; if (b->burst_t <= 0) { fire_at(i, 0, b->tgt); b->burst[0]--; b->burst_t = wdef[d->weapon].burst_cd; } }
    }
    if (d->income) { b->income_t += dt; if (b->income_t >= 3) { b->income_t = 0; pl[b->player].money += d->income; pl[b->player].earned += d->income; } }
    if (d->superweapon >= 0 && !b->sw_ready) {
        if (!low_power(b->player)) b->sw_charge += dt;
        if (b->sw_charge >= sdef[d->superweapon].charge) {
            b->sw_ready = 1;
            if (b->player == local_pl) { char t[96]; msg(t, sizeof(t), "Супероружие готово: %s", sdef[d->superweapon].name); news_add(t); sfx(SD_READY, -1, -1); }
            else if (is_enemy(local_pl, b->player)) { char t[96]; msg(t, sizeof(t), "Противник завершил: %s", sdef[d->superweapon].name); news_add(t); sfx(SD_ALERT, -1, -1); }
        }
    }
}
