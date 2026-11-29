/* Breachline for Barnix: world, rules and bots. Included by breachline.c. */
#include <stdarg.h>

#define CELL 2.0f
#define MAXW 128
#define MAXH 112
#define MAXA 16
#define MAXPROJ 24
#define MAXZONE 10
#define FIELDS 14
#define EYE_STAND 1.62f
#define EYE_CROUCH 1.18f
#define BODY_STAND 1.8f
#define BODY_CROUCH 1.35f
#define RADIUS 0.36f
#define WALL_H 4.2f
#define UNREACH 0xffff

/* ---- small helpers: no libc printf in a Barnix program ---- */
static unsigned int rng_state = 2463534242U;
static unsigned int rnd(void) { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5; return rng_state; }
static float frand(void) { return (rnd() & 0xffffff) / 16777216.0f; }
static float frange(float a, float b) { return a + (b - a) * frand(); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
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

/* ---- sound: short clips synthesized at start, played on a sound card ---- */
#define SND_RATE 22050
static short snd_pcm[SND_COUNT][SND_RATE / 3];
static unsigned int snd_frames[SND_COUNT];
static int snd_ready;
static void snd_make(int id, int wave, unsigned int hz, unsigned int hz_end, unsigned int ms, int volume)
{
    BsndTone t = {wave, hz, hz_end, ms, 2, ms / 2, volume};
    unsigned int cap = SND_RATE / 3;
    snd_frames[id] = bsnd_synth(snd_pcm[id], cap, SND_RATE, &t);
}
static void snd_layer(int id, int wave, unsigned int hz, unsigned int hz_end, unsigned int ms, int volume)
{
    static short tmp[SND_RATE / 3];
    BsndTone t = {wave, hz, hz_end, ms, 1, ms / 2, volume};
    unsigned int n = bsnd_synth(tmp, SND_RATE / 3, SND_RATE, &t);
    if (n > snd_frames[id]) { for (unsigned int i = snd_frames[id]; i < n; i++) snd_pcm[id][i] = 0; snd_frames[id] = n; }
    bsnd_mix(snd_pcm[id], tmp, n);
}
static void snd_init(void)
{
    if (bsnd_device(0, 0) != BARNIX_SOUND_CARD) return;
    snd_make(SND_PISTOL, BSND_NOISE, 900, 300, 90, 200); snd_layer(SND_PISTOL, BSND_SQUARE, 220, 80, 60, 120);
    snd_make(SND_RIFLE, BSND_NOISE, 700, 200, 120, 220); snd_layer(SND_RIFLE, BSND_SAW, 150, 60, 90, 140);
    snd_make(SND_SMG, BSND_NOISE, 1100, 400, 60, 190); snd_layer(SND_SMG, BSND_SQUARE, 260, 120, 40, 110);
    snd_make(SND_HEAVY, BSND_NOISE, 600, 150, 160, 240); snd_layer(SND_HEAVY, BSND_SAW, 110, 40, 150, 170);
    snd_make(SND_SNIPER, BSND_NOISE, 500, 100, 260, 250); snd_layer(SND_SNIPER, BSND_SAW, 90, 30, 240, 190);
    snd_make(SND_SHOTGUN, BSND_NOISE, 400, 80, 200, 256); snd_layer(SND_SHOTGUN, BSND_SAW, 100, 40, 160, 180);
    snd_make(SND_ROCKET, BSND_NOISE, 300, 60, 300, 230); snd_layer(SND_ROCKET, BSND_SAW, 80, 200, 280, 160);
    snd_make(SND_BOOM, BSND_NOISE, 260, 40, 330, 256); snd_layer(SND_BOOM, BSND_SINE, 70, 28, 320, 230);
    snd_make(SND_HIT, BSND_TRIANGLE, 1400, 900, 50, 200);
    snd_make(SND_RELOAD, BSND_SQUARE, 500, 380, 30, 150); snd_layer(SND_RELOAD, BSND_NOISE, 1200, 800, 60, 70);
    snd_make(SND_KNIFE, BSND_NOISE, 2400, 1200, 70, 120);
    snd_make(SND_BEEP, BSND_SQUARE, 1300, 1300, 70, 150);
    snd_make(SND_STEP, BSND_NOISE, 300, 150, 35, 50);
    snd_ready = 1;
}
static float listener_x, listener_z, listener_yaw;
static void sfx(int id, float x, float z)
{
    if (!snd_ready || !snd_frames[id]) return;
    float dx = x - listener_x, dz = z - listener_z, d = sqrtf(dx * dx + dz * dz);
    int vol = (int)(256.0f / (1.0f + d * 0.12f));
    if (vol < 8) return;
    float side = dx * cosf(listener_yaw) - dz * sinf(listener_yaw);
    int pan = d < 0.5f ? 0 : (int)(clampf(side / d, -1, 1) * 200);
    bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, vol, pan);
}

/* ---- the world ---- */
static const BlMap *map;
static int map_index, map_w, map_h;
static float (*hmap)[MAXW];                        /* allocated from the GL heap: the program arena is small */
static char (*kind)[MAXW];
static float (*rbase)[MAXW];                       /* base height of a ramp cell */
#define RISE 1.2f                                    /* a ramp cell climbs 1.2 m: three of them reach a rooftop */
static unsigned short (*field)[MAXH][MAXW];
static float field_x[FIELDS], field_z[FIELDS];
static int spawn_count[2], spawn_cell[2][160][2];

static float cell_height_of(char c)
{
    switch (c) {
    case '#': return WALL_H;
    case 'a': case 'b': case 'c': case 'd': return 2.6f;
    case 'e': case 'f': case 'g': case 'h': return 5.2f;
    case 'l': return 1.0f;
    case 'k': return 1.0f;
    case 'K': return 2.0f;
    case 'o': return 1.1f;
    case 'H': return 3.6f;
    case '1': case '2': case '3': case '4': return 1.2f;
    default: return 0;
    }
}
static float height_at(float x, float z)
{
    int cx = (int)floorf(x / CELL), cz = (int)floorf(z / CELL);
    if (cx < 0 || cz < 0 || cx >= map_w || cz >= map_h) return WALL_H;
    char c = kind[cz][cx];
    if (c >= '1' && c <= '4') {   /* a ramp: the height follows the position inside the cell */
        float fx = x / CELL - cx, fz = z / CELL - cz, t = c == '1' ? fx : c == '2' ? 1 - fx : c == '3' ? fz : 1 - fz;
        return rbase[cz][cx] + RISE * t;
    }
    return hmap[cz][cx];
}
static int passable_cell(int cx, int cz) { return cx >= 0 && cz >= 0 && cx < map_w && cz < map_h && hmap[cz][cx] < 0.5f; }

static void flow_build(int f, int gx, int gz)
{
    unsigned short *d = &field[f][0][0];
    static short queue[MAXW * MAXH * 2];
    for (int i = 0; i < MAXW * MAXH; i++) d[i] = UNREACH;
    if (!passable_cell(gx, gz)) {   /* nearest open cell */
        int best = 1 << 20, bx = gx, bz = gz;
        for (int z = 0; z < map_h; z++) for (int x = 0; x < map_w; x++)
            if (passable_cell(x, z)) { int dd = (x - gx) * (x - gx) + (z - gz) * (z - gz); if (dd < best) { best = dd; bx = x; bz = z; } }
        gx = bx; gz = bz;
    }
    int head = 0, tail = 0;
    d[gz * MAXW + gx] = 0;
    queue[tail++] = (short)gx; queue[tail++] = (short)gz;
    static const int dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
    while (head < tail) {
        int x = queue[head++], z = queue[head++];
        int base = d[z * MAXW + x];
        for (int k = 0; k < 4; k++) {
            int nx = x + dx[k], nz = z + dz[k];
            if (!passable_cell(nx, nz) || d[nz * MAXW + nx] != UNREACH) continue;
            d[nz * MAXW + nx] = (unsigned short)(base + 1);
            queue[tail++] = (short)nx; queue[tail++] = (short)nz;
        }
    }
    field_x[f] = (gx + 0.5f) * CELL; field_z[f] = (gz + 0.5f) * CELL;
}

/* Rooftops with stairs: big solid blocks become 3.6 m roofs and get a ramp of three cells. */
static void add_roof_access(void)
{
    static unsigned char seen[MAXH][MAXW];
    static short queue[MAXW * MAXH * 2];
    memset(seen, 0, sizeof(seen));
    for (int z0 = 1; z0 < map_h - 1; z0++) for (int x0 = 1; x0 < map_w - 1; x0++) {
        if (kind[z0][x0] != '#' || seen[z0][x0]) continue;
        int head = 0, tail = 0, minx = x0, maxx = x0, minz = z0, maxz = z0, count = 0, border = 0;
        queue[tail++] = (short)x0; queue[tail++] = (short)z0; seen[z0][x0] = 1;
        while (head < tail) {
            int x = queue[head++], z = queue[head++];
            count++;
            if (x < minx) minx = x;
            if (x > maxx) maxx = x;
            if (z < minz) minz = z;
            if (z > maxz) maxz = z;
            if (x <= 1 || z <= 1 || x >= map_w - 2 || z >= map_h - 2) border = 1;
            static const int dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; k++) {
                int nx = x + dx[k], nz = z + dz[k];
                if (nx < 0 || nz < 0 || nx >= map_w || nz >= map_h || seen[nz][nx] || kind[nz][nx] != '#') continue;
                seen[nz][nx] = 1; queue[tail++] = (short)nx; queue[tail++] = (short)nz;
            }
        }
        int w = maxx - minx + 1, h = maxz - minz + 1;
        if (border || w < 4 || h < 4 || w > 40 || h > 40 || count * 10 < w * h * 6) continue;
        /* find a free lane of three floor cells beside the block */
        int placed = 0;
        for (int side = 0; side < 4 && !placed; side++) {
            for (int along = 0; along < (side < 2 ? h : w) && !placed; along++) {
                int px[3], pz[3], ok = 1;
                for (int s = 0; s < 3 && ok; s++) {
                    int d = 3 - s;   /* the cell next to the block is the highest */
                    if (side == 0) { px[s] = maxx + d; pz[s] = minz + along; }
                    else if (side == 1) { px[s] = minx - d; pz[s] = minz + along; }
                    else if (side == 2) { px[s] = minx + along; pz[s] = maxz + d; }
                    else { px[s] = minx + along; pz[s] = minz - d; }
                    if (px[s] < 1 || pz[s] < 1 || px[s] >= map_w - 1 || pz[s] >= map_h - 1 || kind[pz[s]][px[s]] != '.') ok = 0;
                }
                if (!ok) continue;
                char ch = side == 0 ? '2' : side == 1 ? '1' : side == 2 ? '4' : '3';   /* rising toward the block */
                for (int s = 0; s < 3; s++) kind[pz[s]][px[s]] = ch;
                placed = 1;
            }
        }
        if (placed) for (int z = minz; z <= maxz; z++) for (int x = minx; x <= maxx; x++) if (kind[z][x] == '#') kind[z][x] = 'H';
    }
}
static void compute_ramps(void)
{
    for (int z = 0; z < map_h; z++) for (int x = 0; x < map_w; x++) {
        char c = kind[z][x];
        if (c < '1' || c > '4') continue;
        /* walk down the run to its start, then count up */
        int dx = c == '1' ? -1 : c == '2' ? 1 : 0, dz = c == '3' ? -1 : c == '4' ? 1 : 0, steps = 0, cx = x, cz = z;
        while (cx + dx >= 0 && cz + dz >= 0 && cx + dx < map_w && cz + dz < map_h && kind[cz + dz][cx + dx] == c) { cx += dx; cz += dz; steps++; }
        rbase[z][x] = steps * RISE;
        hmap[z][x] = steps * RISE + RISE;
    }
}
static void map_load(int index)
{
    map_index = index; map = &all_maps[index]; map_w = map->w; map_h = map->h;
    for (int z = 0; z < MAXH; z++) for (int x = 0; x < MAXW; x++) { hmap[z][x] = WALL_H; kind[z][x] = '#'; }
    for (int z = 0; z < map_h; z++) for (int x = 0; x < map_w; x++) kind[z][x] = map->rows[z][x];
    add_roof_access();
    for (int z = 0; z < map_h; z++) for (int x = 0; x < map_w; x++) { hmap[z][x] = cell_height_of(kind[z][x]); rbase[z][x] = 0; }
    compute_ramps();
    for (int t = 0; t < 2; t++) {
        const int *r = t == TEAM_CT ? map->ct : map->t;
        spawn_count[t] = 0;
        for (int z = r[1]; z < r[1] + r[3]; z++) for (int x = r[0]; x < r[0] + r[2]; x++)
            if (passable_cell(x, z) && spawn_count[t] < 160) { spawn_cell[t][spawn_count[t]][0] = x; spawn_cell[t][spawn_count[t]][1] = z; spawn_count[t]++; }
    }
    flow_build(0, map->a[0] + map->a[2] / 2, map->a[1] + map->a[3] / 2);
    flow_build(1, map->b[0] + map->b[2] / 2, map->b[1] + map->b[3] / 2);
    flow_build(2, map->ct[0] + map->ct[2] / 2, map->ct[1] + map->ct[3] / 2);
    flow_build(3, map->t[0] + map->t[2] / 2, map->t[1] + map->t[3] / 2);
    flow_build(4, map_w / 2, map_h / 2);
    for (int f = 5; f < FIELDS; f++) {
        int x, z, tries = 0;
        do { x = 2 + (int)(rnd() % (unsigned)(map_w - 4)); z = 2 + (int)(rnd() % (unsigned)(map_h - 4)); } while (!passable_cell(x, z) && ++tries < 400);
        flow_build(f, x, z);
    }
}

/* ---- actors ---- */
typedef struct {
    float x, y, z, vx, vy, vz, yaw, pitch;
    int alive, team, is_bot, hp, armor, helmet, kit, has_bomb, grounded, crouch;
    int primary, secondary, grenade_sel, cur;
    int nades[W_COUNT], mag[W_COUNT], res[W_COUNT];
    int money, kills, deaths, step, spawn_wait;
    float fire_t, reload_t, switch_t, walk, flash_t, hurt_t, fire_anim, respawn_t, plant_t, defuse_t;
    /* bot brain */
    float think_t, see_t, react_t, strafe_t, strafe_dir, skill, aim_err, burst_t, stuck_t, goal_t, last_x, last_z;
    int target, goal, role, goal_site, idle;
    int name_index;
    int ladder;
} Actor;
static Actor actors[MAXA];
static int actor_count, player_team;
#define P (&actors[0])

enum { PH_BUY, PH_LIVE, PH_END, PH_OVER };
typedef struct { float x, y, z, vx, vy, vz, fuse; int type, owner, active; } Proj;
typedef struct { float x, z, r, life; int type, active; } Zone;   /* 0 smoke, 1 fire */
typedef struct { float x0, y0, z0, x1, y1, z1, life; } Tracer;
typedef struct { char text[56]; float life; int team_a, team_b; } Feed;

typedef struct { float x, y, z, vx, vy, vz, life, size; unsigned int color; int kind; } Particle;   /* kind: 0 spark, 1 dust, 2 shell */
#define MAXPART 160
static Particle parts[MAXPART];
static void part_add(int kind, float x, float y, float z, float vx, float vy, float vz, float life, float size, unsigned int color)
{
    static int next;
    Particle *p = &parts[next++ % MAXPART];
    p->kind = kind; p->x = x; p->y = y; p->z = z; p->vx = vx; p->vy = vy; p->vz = vz; p->life = life; p->size = size; p->color = color;
}
static void parts_update(float dt)
{
    for (int i = 0; i < MAXPART; i++) {
        Particle *p = &parts[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        if (p->kind == 1) { p->vy += 0.6f * dt; p->size += dt * 0.9f; p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt; continue; }
        p->vy -= 9.8f * dt;
        p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt;
        float g = height_at(p->x, p->z);
        if (p->y < g + 0.02f) { p->y = g + 0.02f; p->vy = -p->vy * 0.35f; p->vx *= 0.6f; p->vz *= 0.6f; if (p->kind == 0) p->life = 0; }
    }
}
static Proj projs[MAXPROJ];
static Zone zones[MAXZONE];
static Tracer tracers[32];
static Feed feed[5];
static int mode, difficulty, phase, round_no, score[2], win_score, kill_limit, round_winner, over_winner, loss_streak[2];
static float phase_t, round_t, flash_screen, hit_marker, damage_flash, shake;
static int bomb_planted, bomb_site, bomb_dropped, bomb_carrier;
static float bomb_x, bomb_z, bomb_t;
static float hunt_t;
static char banner[72];
static float banner_t;

static void say(const char *text, float life)
{
    int n = 0;
    while (text[n] && n < 70) { banner[n] = text[n]; n++; }
    banner[n] = 0; banner_t = life;
}
static void feed_add(const char *text, int ta, int tb)
{
    for (int i = 4; i > 0; i--) feed[i] = feed[i - 1];
    int n = 0;
    while (text[n] && n < 54) { feed[0].text[n] = text[n]; n++; }
    feed[0].text[n] = 0; feed[0].life = 6; feed[0].team_a = ta; feed[0].team_b = tb;
}
static const char *actor_name(const Actor *a)
{
    return a == P ? "You" : bot_names[a->name_index % (int)(sizeof(bot_names) / sizeof(bot_names[0]))];
}
static float eye_height(const Actor *a) { return a->crouch ? EYE_CROUCH : EYE_STAND; }
static float body_height(const Actor *a) { return a->crouch ? BODY_CROUCH : BODY_STAND; }

/* ---- collision ---- */
static float ground_under(float x, float z, float r)
{
    float h = height_at(x - r, z - r), t;
    if ((t = height_at(x + r, z - r)) > h) h = t;
    if ((t = height_at(x - r, z + r)) > h) h = t;
    if ((t = height_at(x + r, z + r)) > h) h = t;
    return h;
}
static void actor_move(Actor *a, float dx, float dz)
{
    float step_up = a->y + 0.45f;
    if (ground_under(a->x + dx, a->z, RADIUS) <= step_up) a->x += dx;
    if (ground_under(a->x, a->z + dz, RADIUS) <= step_up) a->z += dz;
}
static void actor_physics(Actor *a, float dt)
{
    float ground = ground_under(a->x, a->z, RADIUS * 0.8f);
    a->vy -= 28.0f * dt;
    a->y += a->vy * dt;
    if (a->y <= ground) { a->y = ground; if (a->vy < 0) a->vy = 0; a->grounded = 1; }
    else a->grounded = a->y - ground < 0.02f;
}

/* ---- rays ---- */
static int smoke_blocks(float x, float y, float z)
{
    if (y > 3.5f) return 0;
    for (int i = 0; i < MAXZONE; i++)
        if (zones[i].active && zones[i].type == 0) {
            float dx = x - zones[i].x, dz = z - zones[i].z;
            if (dx * dx + dz * dz < zones[i].r * zones[i].r) return 1;
        }
    return 0;
}
/* Distance along the unit direction to the first wall, floor or smoke. */
static float ray_world(float ox, float oy, float oz, float dx, float dy, float dz, float maxd, int smoke)
{
    for (float t = 0.2f; t < maxd; t += 0.25f) {
        float x = ox + dx * t, y = oy + dy * t, z = oz + dz * t;
        if (y < 0) return t;
        if (y < height_at(x, z)) return t;
        if (smoke && smoke_blocks(x, y, z)) return t;
    }
    return maxd;
}
static int line_of_sight(const Actor *a, const Actor *b)
{
    float ox = a->x, oy = a->y + eye_height(a), oz = a->z;
    float tx = b->x, ty = b->y + body_height(b) * 0.7f, tz = b->z;
    float dx = tx - ox, dy = ty - oy, dz = tz - oz, d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (d < 0.01f) return 1;
    dx /= d; dy /= d; dz /= d;
    return ray_world(ox, oy, oz, dx, dy, dz, d, 1) >= d - 0.3f;
}

/* ---- damage ---- */
static void give_money(Actor *a, int amount) { a->money = clampi(a->money + amount, 0, 16000); }
static void drop_bomb(Actor *a)
{
    if (!a->has_bomb) return;
    a->has_bomb = 0; bomb_dropped = 1; bomb_x = a->x; bomb_z = a->z; bomb_carrier = -1;
}
static void win_round(int team, const char *text);
static void arms_equip(Actor *a);
static void give_weapon(Actor *a, int w, int full);

static void kill_actor(Actor *victim, Actor *killer, int weapon, int head)
{
    victim->alive = 0; victim->deaths++; victim->respawn_t = mode == MODE_ARMS ? 2.0f : 3.0f;
    drop_bomb(victim);
    char text[64];
    if (killer && killer != victim) {
        killer->kills++;
        if (mode != MODE_ARMS) give_money(killer, weapons[weapon].reward ? weapons[weapon].reward : 300);
        if (mode == MODE_ARMS && killer->ladder < LADDER_STEPS) {
            if (killer->ladder == LADDER_STEPS - 1 || weapon == W_KNIFE) {
                if (weapon == W_KNIFE && killer->ladder == LADDER_STEPS - 1) { phase = PH_OVER; over_winner = killer->team; phase_t = 0; }
            }
            if (phase != PH_OVER) { killer->ladder++; arms_equip(killer); }
        }
        msg(text, sizeof(text), head ? "%s [%s] x %s" : "%s [%s] > %s", actor_name(killer), weapons[weapon].name, actor_name(victim));
        feed_add(text, killer->team, victim->team);
        if (mode == MODE_TDM) {
            score[killer->team]++;
            if (score[killer->team] >= kill_limit) { phase = PH_OVER; over_winner = killer->team; }
        }
    } else {
        msg(text, sizeof(text), "%s died", actor_name(victim));
        feed_add(text, victim->team, victim->team);
    }
    if (victim == P) sfx(SND_HIT, victim->x, victim->z);
}

static void take_damage(Actor *victim, Actor *attacker, float dmg, int weapon, int head, float pen)
{
    if (!victim->alive || phase == PH_OVER) return;
    if (attacker && attacker != victim && attacker->team == victim->team && mode != MODE_ARMS && mode != MODE_TDM) dmg *= 0.3f;
    float hp_part = dmg;
    if (victim->armor > 0 && (!head || victim->helmet)) {
        hp_part = dmg * pen;
        int absorbed = (int)(dmg * (1.0f - pen) * 0.5f);
        victim->armor = victim->armor > absorbed ? victim->armor - absorbed : 0;
    }
    victim->hp -= (int)(hp_part + 0.5f);
    victim->hurt_t = 0.25f;
    if (victim == P) { damage_flash = 0.5f; shake = 0.15f; sfx(SND_HIT, victim->x, victim->z); }
    if (attacker == P && victim != P) { hit_marker = 0.2f; if (victim->hp <= 0) hit_marker = 0.4f; }
    if (victim->hp <= 0) { victim->hp = 0; kill_actor(victim, attacker, weapon, head); }
}

/* ---- weapons ---- */
static void give_weapon(Actor *a, int w, int full)
{
    const Weapon *k = &weapons[w];
    if (k->slot == SLOT_PRIMARY) a->primary = w;
    else if (k->slot == SLOT_SECONDARY) a->secondary = w;
    else if (k->slot == SLOT_GRENADE) { a->nades[w] += 1; return; }
    if (full || a->mag[w] == 0) { a->mag[w] = k->mag; a->res[w] = k->reserve; }
}
static void select_weapon(Actor *a, int w)
{
    if (a->cur == w) return;
    a->cur = w; a->switch_t = 0.45f; a->reload_t = 0;
}
static void arms_equip(Actor *a)
{
    int w = ladder[clampi(a->ladder, 0, LADDER_STEPS - 1)];
    a->primary = -1; a->secondary = -1;
    if (weapons[w].slot == SLOT_PRIMARY) a->primary = w; else if (weapons[w].slot == SLOT_SECONDARY) a->secondary = w;
    if (w != W_KNIFE) { a->mag[w] = weapons[w].mag; a->res[w] = weapons[w].reserve; }
    a->cur = w; a->switch_t = 0.45f;
}
static void default_loadout(Actor *a)
{
    for (int i = 0; i < W_COUNT; i++) { a->nades[i] = 0; a->mag[i] = 0; a->res[i] = 0; }
    a->primary = -1; a->secondary = W_P9; a->kit = 0; a->armor = 0; a->helmet = 0;
    give_weapon(a, W_P9, 1);
    a->cur = W_P9; a->grenade_sel = W_HE;
}
static int owned(const Actor *a, int w)
{
    const Weapon *k = &weapons[w];
    if (k->slot == SLOT_MELEE) return 1;
    if (k->slot == SLOT_PRIMARY) return a->primary == w;
    if (k->slot == SLOT_SECONDARY) return a->secondary == w;
    return a->nades[w] > 0;
}
static int best_weapon(const Actor *a) { return a->primary >= 0 ? a->primary : a->secondary >= 0 ? a->secondary : W_KNIFE; }

/* Returns 0 when bought, or a reason code (1 team, 2 money, 3 limit, 4 phase). */
static int buy_item(Actor *a, int item)
{
    if (mode == MODE_ARMS) return 4;
    if ((mode == MODE_BOMB || mode == MODE_ELIM) && phase != PH_BUY) return 4;
    if (item < 0) {
        int price = item == -1 ? 650 : item == -2 ? 1000 : 400;
        if (item == -3 && (a->team != TEAM_CT || a->kit)) return 1;
        if (item == -1 && a->armor >= 100) return 3;
        if (item == -2 && a->armor >= 100 && a->helmet) return 3;
        if (a->money < price) return 2;
        a->money -= price;
        if (item == -3) a->kit = 1; else { a->armor = 100; if (item == -2) a->helmet = 1; }
        return 0;
    }
    const Weapon *k = &weapons[item];
    if (k->team >= 0 && k->team != a->team) return 1;
    if (a->money < k->price) return 2;
    if (k->slot == SLOT_GRENADE) {
        int total = a->nades[W_HE] + a->nades[W_SMOKE] + a->nades[W_FLASH] + a->nades[W_MOLLY];
        if (a->nades[item] >= (item == W_FLASH ? 2 : 1) || total >= 3) return 3;
    } else if (owned(a, item)) return 3;
    a->money -= k->price;
    give_weapon(a, item, 1);
    if (k->slot != SLOT_GRENADE) { a->cur = item; a->switch_t = 0.45f; }
    return 0;
}

static void tracer_add(float x0, float y0, float z0, float x1, float y1, float z1)
{
    static int next;
    Tracer *t = &tracers[next++ & 31];
    t->x0 = x0; t->y0 = y0; t->z0 = z0; t->x1 = x1; t->y1 = y1; t->z1 = z1; t->life = 0.07f;
}
static void explode(float x, float y, float z, float radius, float dmg, int owner, int weapon);

static void fire_ray(Actor *a, int w, float yaw, float pitch)
{
    const Weapon *k = &weapons[w];
    float ox = a->x, oy = a->y + eye_height(a), oz = a->z;
    float cp = cosf(pitch), dx = -sinf(yaw) * cp, dy = sinf(pitch), dz = -cosf(yaw) * cp;
    float wall = ray_world(ox, oy, oz, dx, dy, dz, 120.0f, 0);
    float best = wall;
    Actor *hit = 0;
    int head = 0;
    for (int i = 0; i < actor_count; i++) {
        Actor *b = &actors[i];
        if (b == a || !b->alive) continue;
        float hl2 = dx * dx + dz * dz;
        if (hl2 < 1e-6f) continue;
        float t = ((b->x - ox) * dx + (b->z - oz) * dz) / hl2;
        if (t < 0 || t > best) continue;
        float px = ox + dx * t - b->x, pz = oz + dz * t - b->z, py = oy + dy * t - b->y;
        float bh = body_height(b);
        if (px * px + pz * pz > 0.16f || py < 0 || py > bh) continue;
        best = t; hit = b; head = py > bh - 0.38f;
    }
    float mx = ox + dx * 0.6f - cosf(yaw) * 0.1f, my = oy - 0.15f, mz = oz + dz * 0.6f + sinf(yaw) * 0.1f;
    tracer_add(mx, my, mz, ox + dx * best, oy + dy * best, oz + dz * best);
    if (!hit && best < 119.0f) {   /* sparks and a puff of dust where the bullet hits */
        float hx = ox + dx * best, hy = oy + dy * best, hz = oz + dz * best;
        for (int s = 0; s < 4; s++) part_add(0, hx, hy, hz, (frand() - 0.5f) * 4 - dx * 2, frand() * 3 + 1, (frand() - 0.5f) * 4 - dz * 2, 0.35f, 0.04f, 0xffc860);
        part_add(1, hx - dx * 0.1f, hy, hz - dz * 0.1f, (frand() - 0.5f) * 0.4f, 0.5f, (frand() - 0.5f) * 0.4f, 0.7f, 0.12f, 0xb8b0a0);
    }
    if (hit) {
        float dmg = (float)k->dmg * powf(k->range, best / 50.0f);
        if (head) dmg *= k->slot == SLOT_PRIMARY && k->kind != GUN_SHOTGUN ? 3.6f : 2.5f;
        take_damage(hit, a, dmg, w, head, k->armor_pen);
    }
}

static void fire_weapon(Actor *a)
{
    int w = a->cur;
    const Weapon *k = &weapons[w];
    if (k->slot == SLOT_GRENADE) return;
    float speed = sqrtf(a->vx * a->vx + a->vz * a->vz);
    if (k->slot == SLOT_MELEE) {
        a->fire_t = k->rate; a->fire_anim = 1;
        sfx(SND_KNIFE, a->x, a->z);
        float dx = -sinf(a->yaw), dz = -cosf(a->yaw);
        for (int i = 0; i < actor_count; i++) {
            Actor *b = &actors[i];
            if (b == a || !b->alive) continue;
            float rx = b->x - a->x, rz = b->z - a->z, d = sqrtf(rx * rx + rz * rz);
            if (d < 2.0f && (rx * dx + rz * dz) > d * 0.5f) { take_damage(b, a, (float)k->dmg * 1.6f, w, 0, 1.0f); break; }
        }
        return;
    }
    if (a->mag[w] <= 0) {
        if (a->res[w] > 0 && a->reload_t <= 0) { a->reload_t = k->reload; sfx(SND_RELOAD, a->x, a->z); }
        a->fire_t = 0.2f;
        return;
    }
    a->mag[w]--;
    a->fire_t = k->rate; a->fire_anim = 1;
    if (k->kind != GUN_ROCKET && k->slot != SLOT_GRENADE)   /* eject a brass casing to the right */
        part_add(2, a->x + cosf(a->yaw) * 0.25f - sinf(a->yaw) * 0.3f, a->y + eye_height(a) - 0.25f, a->z - sinf(a->yaw) * 0.25f - cosf(a->yaw) * 0.3f,
                 cosf(a->yaw) * (1.5f + frand()) + 0.0f, 2.0f + frand(), -sinf(a->yaw) * (1.5f + frand()), 1.4f, 0.03f, 0xd8a838);
    sfx(k->sound, a->x, a->z);
    float spread = k->spread + (speed > 0.5f ? k->move_spread * (speed / 6.0f) : 0) + (a->grounded ? 0 : 0.06f);
    if (a->crouch) spread *= 0.7f;
    if (k->scope == 2 && a == P && (P == a ? 0 : 0)) spread = 0;
    if (a->is_bot) spread += a->aim_err;
    if (k->kind == GUN_ROCKET) {
        for (int i = 0; i < MAXPROJ; i++) if (!projs[i].active) {
            Proj *p = &projs[i];
            float cp = cosf(a->pitch);
            p->active = 1; p->type = W_ROCKET; p->owner = (int)(a - actors); p->fuse = 6;
            p->x = a->x - sinf(a->yaw) * 0.7f; p->y = a->y + eye_height(a) - 0.12f; p->z = a->z - cosf(a->yaw) * 0.7f;
            p->vx = -sinf(a->yaw) * cp * 38; p->vy = sinf(a->pitch) * 38; p->vz = -cosf(a->yaw) * cp * 38;
            break;
        }
    } else {
        for (int n = 0; n < k->pellets; n++)
            fire_ray(a, w, a->yaw + (frand() - 0.5f) * 2 * spread, a->pitch + (frand() - 0.5f) * 2 * spread);
    }
    if (a == P) { P->pitch += k->recoil * 0.9f; P->yaw += (frand() - 0.5f) * k->recoil * 0.6f; }
    if (a->mag[w] == 0 && a->res[w] > 0) { a->reload_t = k->reload; sfx(SND_RELOAD, a->x, a->z); }
}

static void start_reload(Actor *a)
{
    const Weapon *k = &weapons[a->cur];
    if (k->mag <= 0 || a->reload_t > 0 || a->mag[a->cur] >= k->mag || a->res[a->cur] <= 0) return;
    a->reload_t = k->reload;
    sfx(SND_RELOAD, a->x, a->z);
}
static void update_reload(Actor *a, float dt)
{
    if (a->reload_t <= 0) return;
    a->reload_t -= dt;
    if (a->reload_t <= 0) {
        a->reload_t = 0;
        const Weapon *k = &weapons[a->cur];
        int need = k->mag - a->mag[a->cur], take = need < a->res[a->cur] ? need : a->res[a->cur];
        a->mag[a->cur] += take; a->res[a->cur] -= take;
    }
}

/* ---- grenades and rockets ---- */
static void zone_add(int type, float x, float z, float r, float life)
{
    for (int i = 0; i < MAXZONE; i++) if (!zones[i].active) { zones[i] = (Zone){x, z, r, life, type, 1}; return; }
}
static void throw_grenade(Actor *a, int w)
{
    for (int i = 0; i < MAXPROJ; i++) if (!projs[i].active) {
        Proj *p = &projs[i];
        float cp = cosf(a->pitch);
        p->active = 1; p->type = w; p->owner = (int)(a - actors); p->fuse = 1.6f;
        p->x = a->x - sinf(a->yaw) * 0.5f; p->y = a->y + eye_height(a) - 0.1f; p->z = a->z - cosf(a->yaw) * 0.5f;
        p->vx = -sinf(a->yaw) * cp * 15 + a->vx * 0.5f; p->vy = sinf(a->pitch) * 15 + 2.5f; p->vz = -cosf(a->yaw) * cp * 15 + a->vz * 0.5f;
        a->nades[w]--;
        a->fire_t = 0.8f;
        if (a->nades[w] <= 0) {
            int next = -1;
            for (int g = W_HE; g <= W_MOLLY; g++) if (a->nades[g] > 0) next = g;
            if (next >= 0) a->grenade_sel = next; else if (a->cur == w) { a->cur = best_weapon(a); a->switch_t = 0.45f; }
        }
        return;
    }
}
static void explode(float x, float y, float z, float radius, float dmg, int owner, int weapon)
{
    sfx(SND_BOOM, x, z);
    shake = 0.25f;
    for (int i = 0; i < actor_count; i++) {
        Actor *b = &actors[i];
        if (!b->alive) continue;
        float dx = b->x - x, dy = b->y + 0.9f - y, dz = b->z - z, d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > radius) continue;
        float ox = x, oy = y + 0.3f, oz = z;
        if (d > 0.5f && ray_world(ox, oy, oz, dx / d, dy / d, dz / d, d, 0) < d - 0.6f) continue;
        take_damage(b, owner >= 0 ? &actors[owner] : 0, dmg * (1.0f - d / radius), weapon, 0, 0.5f);
    }
}
static void projectile_blast(Proj *p)
{
    int w = p->type;
    p->active = 0;
    if (w == W_HE) explode(p->x, p->y, p->z, 8.0f, 150, p->owner, W_HE);
    else if (w == W_ROCKET) explode(p->x, p->y, p->z, 6.5f, 190, p->owner, W_ROCKET);
    else if (w == W_SMOKE) { zone_add(0, p->x, p->z, 3.4f, 14); sfx(SND_BEEP, p->x, p->z); }
    else if (w == W_MOLLY) { zone_add(1, p->x, p->z, 3.0f, 7); sfx(SND_BOOM, p->x, p->z); }
    else if (w == W_FLASH) {
        sfx(SND_BEEP, p->x, p->z);
        for (int i = 0; i < actor_count; i++) {
            Actor *b = &actors[i];
            if (!b->alive) continue;
            float dx = p->x - b->x, dz = p->z - b->z, d = sqrtf(dx * dx + dz * dz);
            if (d > 28) continue;
            float ox = b->x, oy = b->y + eye_height(b), oz = b->z, dy = p->y - oy, dd = sqrtf(d * d + dy * dy);
            if (ray_world(ox, oy, oz, (p->x - ox) / dd, dy / dd, (p->z - oz) / dd, dd, 0) < dd - 0.5f) continue;
            float face = (-sinf(b->yaw) * dx + -cosf(b->yaw) * dz) / (d + 0.01f);
            float t = (face > 0.2f ? 3.2f : 1.0f) * (1.0f - d / 30.0f);
            if (t > b->flash_t) b->flash_t = t;
            if (b == P) flash_screen = t;
        }
    }
}
static void update_projectiles(float dt)
{
    for (int i = 0; i < MAXPROJ; i++) {
        Proj *p = &projs[i];
        if (!p->active) continue;
        p->fuse -= dt;
        if (p->type == W_ROCKET) {
            float nx = p->x + p->vx * dt, ny = p->y + p->vy * dt, nz = p->z + p->vz * dt;
            int boom = ny < 0 || ny < height_at(nx, nz);
            for (int k = 0; k < actor_count && !boom; k++) {
                Actor *b = &actors[k];
                if (!b->alive || k == p->owner) continue;
                float dx = b->x - nx, dz = b->z - nz;
                if (dx * dx + dz * dz < 0.3f && ny > b->y && ny < b->y + body_height(b)) boom = 1;
            }
            p->x = nx; p->y = ny; p->z = nz;
            if (boom || p->fuse <= 0) projectile_blast(p);
            continue;
        }
        p->vy -= 20.0f * dt;
        float nx = p->x + p->vx * dt, ny = p->y + p->vy * dt, nz = p->z + p->vz * dt;
        if (ny < height_at(nx, nz) + 0.1f) {
            if (height_at(nx, p->z) > p->y + 0.1f) { p->vx = -p->vx * 0.5f; nx = p->x; }
            else if (height_at(p->x, nz) > p->y + 0.1f) { p->vz = -p->vz * 0.5f; nz = p->z; }
            else { float g = height_at(nx, nz); ny = g + 0.1f; p->vy = -p->vy * 0.4f; p->vx *= 0.7f; p->vz *= 0.7f; if (p->vy < 1) p->vy = 0; }
        }
        p->x = nx; p->y = ny; p->z = nz;
        if (p->fuse <= 0) projectile_blast(p);
    }
    for (int i = 0; i < MAXZONE; i++) {
        Zone *z = &zones[i];
        if (!z->active) continue;
        z->life -= dt;
        if (z->life <= 0) { z->active = 0; continue; }
        if (z->type != 1) continue;
        for (int k = 0; k < actor_count; k++) {
            Actor *b = &actors[k];
            float dx = b->x - z->x, dz = b->z - z->z;
            if (b->alive && dx * dx + dz * dz < z->r * z->r && b->y < 1.0f) take_damage(b, b, 14.0f * dt, W_MOLLY, 0, 1.0f);
        }
    }
    for (int i = 0; i < 32; i++) if (tracers[i].life > 0) tracers[i].life -= dt;
}

/* ---- rounds ---- */
static void place_actor(Actor *a, int index_in_team)
{
    int t = a->team;
    int n = spawn_count[t] ? (index_in_team * 7 + (int)(rnd() % 5)) % spawn_count[t] : 0;
    a->x = (spawn_cell[t][n][0] + 0.5f) * CELL; a->z = (spawn_cell[t][n][1] + 0.5f) * CELL;
    a->y = 0; a->vx = a->vy = a->vz = 0;
    float fx = field_x[t == TEAM_CT ? 3 : 2] - a->x, fz = field_z[t == TEAM_CT ? 3 : 2] - a->z;
    a->yaw = atan2f(-fx, -fz); a->pitch = 0;
}
static void actor_reset_ai(Actor *a)
{
    a->target = -1; a->think_t = frand() * 0.3f; a->see_t = 0; a->react_t = 0; a->goal = -1; a->burst_t = 0; a->stuck_t = 0; a->idle = 0;
    a->aim_err = 0.02f;
}
static void spawn_actor(Actor *a, int index_in_team, int fresh)
{
    a->alive = 1; a->hp = 100; a->crouch = 0; a->fire_t = 0; a->reload_t = 0; a->flash_t = 0; a->plant_t = 0; a->defuse_t = 0; a->has_bomb = 0;
    if (fresh) { default_loadout(a); }
    else if (a->primary < 0 && a->secondary < 0) { give_weapon(a, W_P9, 1); a->secondary = W_P9; }
    for (int i = 0; i < W_COUNT; i++)
        if (weapons[i].mag && (owned(a, i)) && a->mag[i] + a->res[i] < weapons[i].mag + weapons[i].reserve / 2 && i != W_KNIFE) { a->mag[i] = weapons[i].mag; a->res[i] = weapons[i].reserve; }
    if (!owned(a, a->cur) || weapons[a->cur].slot == SLOT_GRENADE) a->cur = best_weapon(a);
    place_actor(a, index_in_team);
    actor_reset_ai(a);
}

static int team_alive(int team)
{
    int n = 0;
    for (int i = 0; i < actor_count; i++) if (actors[i].team == team && actors[i].alive) n++;
    return n;
}

static void bot_buy(Actor *a)
{
    int m = a->money;
    if (m >= 5300 && a->team == TEAM_T) buy_item(a, W_KR47);
    if (a->primary < 0) {
        int fav = bot_favs[a->name_index % (int)(sizeof(bot_favs) / sizeof(bot_favs[0]))];
        const Weapon *f = &weapons[fav];
        if (m >= f->price + 800 && (f->team < 0 || f->team == a->team) && fav != W_ROCKET) buy_item(a, fav);
        else if (m >= 3100 + 650) buy_item(a, a->team == TEAM_T ? W_KR47 : W_M5);
        else if (m >= 2350 + 650) buy_item(a, W_WASP);
        else if (m >= 1250 + 650) buy_item(a, W_MPX);
        else if (m >= 1100 + 300) buy_item(a, W_SG12);
    }
    if (a->armor < 100 && a->money >= 1000 && a->primary >= 0) buy_item(a, -2);
    else if (a->armor < 100 && a->money >= 650 + (a->primary >= 0 ? 0 : 300)) buy_item(a, -1);
    if (a->secondary == W_P9 && a->money >= 700 && a->primary < 0 && frand() < 0.5f) buy_item(a, W_HC50);
    if (a->team == TEAM_CT && a->money >= 400 && frand() < 0.6f) buy_item(a, -3);
    if (a->money >= 300 + 300 && frand() < 0.7f) buy_item(a, frand() < 0.5f ? W_HE : W_FLASH);
    if (a->money >= 300 && frand() < 0.4f) buy_item(a, W_SMOKE);
    a->cur = best_weapon(a);
}

static void start_round(void)
{
    round_no++;
    phase = PH_BUY;
    int idx[2] = {0, 0};
    memset(zones, 0, sizeof(zones)); memset(projs, 0, sizeof(projs));
    bomb_planted = 0; bomb_dropped = 0; bomb_carrier = -1; bomb_t = 0;
    for (int i = 0; i < actor_count; i++) {
        Actor *a = &actors[i];
        int fresh = !a->alive || round_no == 1;
        spawn_actor(a, idx[a->team]++, fresh);
        if (a->is_bot) bot_buy(a);
    }
    if (mode == MODE_BOMB) {
        int pick = -1, count = 0;
        for (int i = 0; i < actor_count; i++) if (actors[i].team == TEAM_T) { count++; if (rnd() % (unsigned)count == 0) pick = i; }
        if (pick >= 0) { actors[pick].has_bomb = 1; bomb_carrier = pick; }
    }
    for (int i = 0; i < actor_count; i++) { actors[i].goal_site = rnd() & 1; actors[i].role = (int)(rnd() % 3); }
    phase = PH_BUY; phase_t = mode == MODE_BOMB || mode == MODE_ELIM ? 8.0f : 0;
    round_t = mode == MODE_BOMB ? 110.0f : 90.0f;
    char text[48];
    msg(text, sizeof(text), "Round %d", round_no);
    say(text, 2.5f);
}
static void begin_live(void) { phase = PH_LIVE; }

static void win_round(int team, const char *text)
{
    if (phase != PH_LIVE) return;
    phase = PH_END; phase_t = 4.0f; round_winner = team;
    score[team]++;
    for (int t = 0; t < 2; t++) {
        int bonus;
        if (t == team) { bonus = 3250; loss_streak[t] = 0; }
        else { bonus = 1400 + 500 * loss_streak[t]; if (bonus > 3400) bonus = 3400; loss_streak[t]++; }
        for (int i = 0; i < actor_count; i++) if (actors[i].team == t) give_money(&actors[i], bonus);
    }
    say(text, 3.5f);
    if (score[team] >= win_score) { over_winner = team; }
}

static void new_match(int new_map, int new_mode, int team, int diff)
{
    map_load(new_map);
    int bigmap = map->w * map->h > 6000;
    mode = new_mode; player_team = team; difficulty = diff;
    memset(actors, 0, sizeof(actors)); memset(feed, 0, sizeof(feed));
    score[0] = score[1] = 0; round_no = 0; loss_streak[0] = loss_streak[1] = 0; over_winner = -1;
    win_score = 5; kill_limit = 40;
    actor_count = mode == MODE_BOMB || mode == MODE_ELIM ? (bigmap ? 14 : 10) : (bigmap ? 12 : 8);
    int per = actor_count / 2, nb = 0;
    for (int i = 0; i < actor_count; i++) {
        Actor *a = &actors[i];
        a->is_bot = i != 0;
        a->team = i == 0 ? team : (i <= per - 1 ? team : 1 - team);
        a->money = mode == MODE_TDM ? 3000 : 800;
        a->name_index = i == 0 ? 0 : (nb++ * 5 + new_map * 3 + 1);
        a->skill = (diff == 0 ? 0.35f : diff == 1 ? 0.6f : 0.85f) + frange(-0.1f, 0.1f);
        a->ladder = 0;
        a->alive = 0;
        a->cur = W_P9;
    }
    P->is_bot = 0;
    if (mode == MODE_ARMS) { for (int i = 0; i < actor_count; i++) { default_loadout(&actors[i]); arms_equip(&actors[i]); } }
    int idx[2] = {0, 0};
    if (mode == MODE_TDM || mode == MODE_ARMS) {
        for (int i = 0; i < actor_count; i++) { Actor *a = &actors[i]; spawn_actor(a, idx[a->team]++, mode == MODE_TDM); if (mode == MODE_ARMS) arms_equip(a); else if (a->is_bot) bot_buy(a); }
        phase = PH_LIVE; round_t = 0; say(mode == MODE_TDM ? "First to 40 kills" : "Arms Race: kill to upgrade", 3.0f);
    } else start_round();
}
