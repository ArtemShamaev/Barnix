/* Generals for Barnix: the map, the match setup, general powers, superweapons, fog of war and the skirmish AI.
 * Included by generals.c after gen_sim.inc. */

/* ---------------------------------------------------------------- map */
static float tree_x[420], tree_z[420], tree_s[420]; static unsigned char tree_k[420]; static int ntrees;
static int map_seed;
static void gen_terrain(void)
{
    for (int z = 0; z <= GN; z++) for (int x = 0; x <= GN; x++) {
        float fx = x * 0.045f, fz = z * 0.045f;
        float h = vnoise(fx, fz, map_seed) * 5.0f + vnoise(fx * 2.3f, fz * 2.3f, map_seed + 7) * 2.2f + vnoise(fx * 5.1f, fz * 5.1f, map_seed + 13) * 0.6f - 3.4f;
        H[z][x] = h;
    }
    memset(blk, 0, sizeof(blk));
}
static void flatten(float cx, float cz, float r)
{
    float h0 = gheight(cx, cz);
    for (int z = 0; z <= GN; z++) for (int x = 0; x <= GN; x++) {
        float d = dist2d(x * CELL, z * CELL, cx, cz);
        if (d < r) { float t = clampf((d - r * 0.6f) / (r * 0.4f), 0, 1); H[z][x] = h0 * (1 - t) + H[z][x] * t; }
    }
}
static int find_free(float *x, float *z, int sx, int sz)
{
    for (int r = 0; r < 15; r++) for (int k = 0; k < 12; k++) {
        float a = 2 * PI_F * k / 12.0f, px = *x + cosf(a) * r * 3, pz = *z + sinf(a) * r * 3;
        snap_pos(&px, &pz, sx, sz);
        if (footprint_free(px, pz, sx, sz, 1)) { *x = px; *z = pz; return 1; }
    }
    return 0;
}
static int near_important(float x, float z, float r)
{
    for (int p = 0; p < nplayers; p++) if (dist2d(x, z, pl[p].start_x, pl[p].start_z) < r + 40) return 1;
    for (int i = 0; i < MAXE; i++) if ((E[i].type == E_PILE || E[i].type == E_DERRICK) && E[i].alive && dist2d(x, z, E[i].x, E[i].z) < r * 0.6f) return 1;
    if (dist2d(x, z, MAPSZ / 2, MAPSZ / 2) < r + 10) return 1;
    return 0;
}

static void say_start(void) { news_add("Миссия началась. Удачи, генерал!"); }

/* the starting positions: a ring (corners for 2-4 players) */
static void new_match(int faction, int opponents, int difficulty, int seed)
{
    memset(E, 0, sizeof(E)); memset(pr, 0, sizeof(pr)); memset(fxs, 0, sizeof(fxs)); memset(zones, 0, sizeof(zones)); memset(strikes, 0, sizeof(strikes));
    memset(fog_seen, 0, sizeof(fog_seen)); memset(fog_vis, 0, sizeof(fog_vis));
    rng_state = (unsigned)seed * 2654435761u + 1; map_seed = seed;
    game_time = 0; game_over = 0; game_won = 0; news_n = 0; alert_t = -100; shake = 0;
    nplayers = clampi(opponents, 1, 3) + 1; local_pl = 0;
    gen_terrain();
    static const float sx[4] = {0.5f, 0.5f, 0.15f, 0.85f}, sz[4] = {0.12f, 0.88f, 0.5f, 0.5f};
    for (int p = 0; p < nplayers; p++) {
        memset(&pl[p], 0, sizeof(Player));
        pl[p].faction = p == 0 ? faction : rndi(0, 2);
        pl[p].team = p; pl[p].ai = p != 0; pl[p].diff = difficulty; pl[p].money = start_money; pl[p].rank = 1; pl[p].points = 1;
        pl[p].color = p == 0 ? 0x4080ff : p == 1 ? 0xf03020 : p == 2 ? 0xf0d820 : 0x40d040;
        pl[p].start_x = sx[p] * MAPSZ; pl[p].start_z = sz[p] * MAPSZ;
        pl[p].base_x = pl[p].start_x; pl[p].base_z = pl[p].start_z;
        flatten(pl[p].start_x, pl[p].start_z, 36);
        float dx = MAPSZ / 2 - pl[p].start_x, dz = MAPSZ / 2 - pl[p].start_z, l = sqrtf(dx * dx + dz * dz);
        pl[p].dir_x = dx / l; pl[p].dir_z = dz / l;
        msg(pl[p].name, sizeof(pl[p].name), p == 0 ? "Вы (%s)" : "ИИ %d", p == 0 ? fdef[pl[p].faction].name : (const char *)0, p);
        if (p) msg(pl[p].name, sizeof(pl[p].name), "ИИ %d (%s)", p, fdef[pl[p].faction].name);
        pl[p].wave_size = difficulty == 0 ? 6 : difficulty == 1 ? 8 : 9;
        static const int hw[3][3] = {{1, 2, 2}, {2, 3, 4}, {4, 6, 8}};
        pl[p].harv_want = hw[pl[p].faction][difficulty];
        pl[p].ai_wave = difficulty == 0 ? 300 : difficulty == 1 ? 180 : 90;
        pl[p].ai_think = rndr(0.5f, 1.5f); pl[p].ai_power = 10; pl[p].ai_capture = 20; pl[p].threat_time = -100;
    }
    /* resources and props first so the bases keep clear */
    ntrees = 0;
    for (int p = 0; p < nplayers; p++) {
        for (int sgn = 0; sgn < 2; sgn++) {
            float sdx = -pl[p].dir_z, sdz = pl[p].dir_x, s = sgn ? -1.0f : 1.0f;
            float x = pl[p].start_x + sdx * 30 * s + pl[p].dir_x * 10, z = pl[p].start_z + sdz * 30 * s + pl[p].dir_z * 10;
            if (sgn) { x = pl[p].start_x - pl[p].dir_x * 26 + sdx * 8; z = pl[p].start_z - pl[p].dir_z * 26 + sdz * 8; }
            if (find_free(&x, &z, 4, 4)) { flatten(x, z, 8); spawn_pile(x, z, sgn ? 20000 : 30000); }
        }
    }
    int nmid = nplayers <= 2 ? 2 : 3;
    for (int i = 0; i < nmid; i++) {
        float a = 2 * PI_F * i / nmid + 0.7f, x = MAPSZ / 2 + cosf(a) * 22, z = MAPSZ / 2 + sinf(a) * 22;
        if (find_free(&x, &z, 4, 4)) { flatten(x, z, 8); spawn_pile(x, z, 40000); }
    }
    for (int i = 0; i < 2 + nplayers; i++) {
        float a = 2 * PI_F * (i + 0.5f) / (2 + nplayers), x = MAPSZ / 2 + cosf(a) * MAPSZ * 0.27f, z = MAPSZ / 2 + sinf(a) * MAPSZ * 0.27f;
        int ok = 1; for (int p = 0; p < nplayers; p++) if (dist2d(x, z, pl[p].start_x, pl[p].start_z) < 55) ok = 0;
        if (ok && find_free(&x, &z, 3, 3)) { flatten(x, z, 7); spawn_derrick(x, z); }
    }
    for (int c = 0; c < 110 && ntrees < 400; c++) {
        float cx = rndr(15, MAPSZ - 15), cz = rndr(15, MAPSZ - 15);
        if (near_important(cx, cz, 30)) continue;
        int rock = rndf() < 0.35f;
        for (int k = rndi(3, 8); k > 0 && ntrees < 400; k--) {
            float x = cx + rndr(-12, 12), z = cz + rndr(-12, 12);
            if (!walkable(cellof(x), cellof(z)) || near_important(x, z, 22)) continue;
            tree_x[ntrees] = x; tree_z[ntrees] = z; tree_s[ntrees] = rock ? rndr(1.5f, 3.0f) : rndr(2.6f, 4.2f); tree_k[ntrees] = rock; ntrees++;
            if (rock) blk[cellof(z)][cellof(x)] = 1;
        }
    }
    for (int p = 0; p < nplayers; p++) {
        int cc = fdef[pl[p].faction].cc;
        float x = pl[p].start_x, z = pl[p].start_z;
        snap_pos(&x, &z, bdef[cc].sx, bdef[cc].sz);
        spawn_building(cc, p, x, z, 1);
        pl[p].base_x = x; pl[p].base_z = z;
        int nd = pl[p].faction == F_GLA ? 2 : 1;
        for (int k = 0; k < nd; k++) {
            int u = spawn_unit(fdef[pl[p].faction].dozer, p, x + k * 3.0f - 1.5f, z + bdef[cc].sz * CELL * 0.5f + 4);
            if (u >= 0) E[u].hd = p == 0 ? 0 : PI_F;
        }
    }
    cam_x = pl[0].base_x; cam_z = pl[0].base_z + 12;
    for (int p = 0; p < nplayers; p++) recalc_power(p);
    say_start();
}

/* ---------------------------------------------------------------- fog of war */
static void fog_update(void)
{
    memset(fog_vis, 0, sizeof(fog_vis));
    for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i]; if (!e->alive) continue;
        if (e->player != local_pl && !(e->type == E_DERRICK && 0)) continue;
        if (e->type == E_BLD && !e->built && 0) continue;
        int r = (int)(e->sight / CELL), cx = cellof(e->x), cz = cellof(e->z);
        for (int j = -r; j <= r; j++) for (int k = -r; k <= r; k++) {
            int x = cx + k, z = cz + j; if (x < 0 || z < 0 || x >= GN || z >= GN) continue;
            if (k * k + j * j <= r * r) { fog_vis[z][x] = 1; fog_seen[z][x] = 1; }
        }
    }
}

/* ---------------------------------------------------------------- general powers */
static int power_unlock(int p, int pw)
{
    if (pl[p].unlocked[pw] || pl[p].points <= 0) return 0;
    if (pw == PW_ARTILLERY && pl[p].rank < 3) return 0;
    pl[p].points--; pl[p].unlocked[pw] = 1; pl[p].power_cd[pw] = 0; return 1;
}
static int strike_add(int kind, int p, float x, float z, int n)
{
    for (int i = 0; i < MAXSTRIKE; i++) if (!strikes[i].active) {
        float a = rndf() * 2 * PI_F;
        strikes[i] = (Strike){1, kind, p, 0, x, z, cosf(a), sinf(a), n, 0}; return 1;
    }
    return 0;
}
static int power_execute(int p, int pw, float x, float z)
{
    if (!pl[p].unlocked[pw] || pl[p].power_cd[pw] > 0) return 0;
    pl[p].power_cd[pw] = pdef[pw].cd;
    switch (pw) {
    case PW_PARADROP: strike_add(0, p, x, z, 5); break;
    case PW_AMBUSH: strike_add(1, p, x, z, 6); break;
    case PW_A10: strike_add(2, p, x, z, 12); break;
    case PW_ANTHRAX: strike_add(3, p, x, z, 6); break;
    case PW_ARTILLERY: strike_add(4, p, x, z, 18); break;
    case PW_CASHHACK: {
        int best = -1, bm = 0;
        for (int q = 0; q < nplayers; q++) if (is_enemy(p, q) && pl[q].money > bm) { bm = pl[q].money; best = q; }
        if (best >= 0) { int v = bm < 1000 ? bm : 1000; pl[best].money -= v; pl[p].money += v; if (p == local_pl) { char t[64]; msg(t, sizeof(t), "Взлом счетов: +$%d", v); news_add(t); } }
        break;
    }
    case PW_REPAIR:
        for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].player == p && E[i].type != E_PILE && E[i].kind != K_INF && dist2d(E[i].x, E[i].z, x, z) < 25) {
            E[i].hp = fminf_(E[i].maxhp, E[i].hp + E[i].maxhp * 0.5f); fx_add(4, E[i].x, E[i].y + 3, E[i].z, 0, 1, 0x40ff80);
        }
        break;
    }
    if (p != local_pl) { char t[96]; msg(t, sizeof(t), "Противник применил способность: %s", pdef[pw].name); news_add(t); }
    return 1;
}
static void strikes_update(float dt)
{
    for (int i = 0; i < MAXSTRIKE; i++) {
        Strike *s = &strikes[i]; if (!s->active) continue;
        s->t += dt;
        float interval = s->kind == 0 ? 0.12f : s->kind == 1 ? 0.2f : s->kind == 2 ? 0.28f : s->kind == 3 ? 0.4f : 0.5f;
        float start = s->kind == 0 ? 2.0f : s->kind == 1 ? 0.6f : s->kind == 2 || s->kind == 3 ? 2.5f : 1.5f;
        while (s->done < s->n && s->t >= start + s->done * interval) {
            float ox = s->x + rndr(-6, 6), oz = s->z + rndr(-6, 6);
            if (s->kind == 0) { int u = spawn_unit(U_USA_RANGER, s->player, ox, oz); if (u >= 0) E[u].y += 0; }
            else if (s->kind == 1) { spawn_unit(U_GLA_REBEL, s->player, ox, oz); }
            else if (s->kind == 2) { float px = s->x + s->dx * (s->done - s->n / 2) * 3.0f, pz = s->z + s->dz * (s->done - s->n / 2) * 3.0f; explode(px, pz, 8, 120, DT_MISSILE, -1, s->player, 0, 0); fx_add(0, px, gheight(px, pz) + 1, pz, 4, 0.7f, 0xff9030); sfx(SD_BOOM, px, pz); }
            else if (s->kind == 3) { float px = s->x + rndr(-8, 8), pz = s->z + rndr(-8, 8); fx_add(0, px, gheight(px, pz) + 1, pz, 3, 0.6f, 0x80c030); sfx(SD_BOOM, px, pz);
                if (s->done == 0) for (int z = 0; z < MAXZONE; z++) if (!zones[z].active) { zones[z] = (Zone){1, 1, s->player, s->x, s->z, 14, 22}; break; } }
            else { explode(ox, oz, 6, 60, DT_ARTILLERY, -1, s->player, 0, 0); fx_add(0, ox, gheight(ox, oz) + 1, oz, 3, 0.6f, 0xffa030); sfx(SD_BOOM, ox, oz); shake = fmaxf_(shake, 0.2f); }
            s->done++;
        }
        if (s->done >= s->n) s->active = 0;
    }
    for (int i = 0; i < MAXZONE; i++) {
        Zone *z = &zones[i]; if (!z->active) continue;
        float before = z->t; z->t -= dt;
        if ((int)(before * 2) != (int)(z->t * 2)) explode(z->x, z->z, z->r, z->kind == 1 ? 14 : 6, z->kind == 1 ? DT_POISON : DT_FLAME, -1, z->player, 0, 0);
        if (rndf() < 0.5f) fx_add(z->kind == 1 ? 5 : 3, z->x + rndr(-z->r, z->r) * 0.6f, gheight(z->x, z->z) + 0.5f, z->z + rndr(-z->r, z->r) * 0.6f, z->kind == 1 ? 3.0f : 1.4f, 1.0f, z->kind == 1 ? 0x80d030 : 0xff6010);
        if (z->t <= 0) z->active = 0;
    }
}
/* superweapons: a delayed strike scheduled in the strike list (kinds 5..7) */
static int superweapon_fire(int bi, float x, float z)
{
    Ent *b = &E[bi];
    int sw = bdef[b->def].superweapon;
    if (!b->sw_ready || sw < 0) return 0;
    b->sw_ready = 0; b->sw_charge = 0;
    strike_add(5 + sw, b->player, x, z, sw == SW_SCUDSTORM ? 9 : 1);
    char t[96]; msg(t, sizeof(t), "Запуск: %s", sdef[sw].name); news_add(t); sfx(SD_ALERT, -1, -1);
    return 1;
}
static void superstrikes_update(float dt)
{
    for (int i = 0; i < MAXSTRIKE; i++) {
        Strike *s = &strikes[i]; if (!s->active || s->kind < 5) continue;
        s->t += dt;
        if (s->kind == 5) {            /* ion beam: 3 s of charging, then 4 s of beam */
            if (s->t > 3.0f) { explode(s->x, s->z, 20, 900 * dt, DT_SUPER, -1, s->player, 1, 0); fx_add(0, s->x + rndr(-12, 12), gheight(s->x, s->z) + 2, s->z + rndr(-12, 12), 4, 0.5f, 0x80c0ff); shake = fmaxf_(shake, 0.4f); }
            if (s->t > 7.0f) s->active = 0;
        } else if (s->kind == 6) {     /* nuke */
            if (!s->done && s->t > 6.0f) { explode(s->x, s->z, 42, 3000, DT_SUPER, -1, s->player, 1, 1); fx_add(0, s->x, gheight(s->x, s->z) + 3, s->z, 30, 2.5f, 0xffd060); sfx(SD_BIGBOOM, s->x, s->z); shake = 2; s->done = 1; s->active = 0; }
        } else if (s->kind == 7) {     /* scud storm: nine warheads over six seconds */
            int due = (int)((s->t - 3.0f) / 0.7f) + 1;
            while (s->t > 3.0f && s->done < s->n && s->done < due) {
                float px = s->x + rndr(-14, 14), pz = s->z + rndr(-14, 14);
                explode(px, pz, 10, 320, DT_ARTILLERY, -1, s->player, 0, 0); fx_add(0, px, gheight(px, pz) + 2, pz, 6, 0.9f, 0xffa030); sfx(SD_BIGBOOM, px, pz); shake = fmaxf_(shake, 0.3f);
                s->done++;
            }
            if (s->done >= s->n) s->active = 0;
        }
    }
}

/* ---------------------------------------------------------------- AI */
static const int ai_order[3][18] = {
    {B_USA_REACTOR, B_USA_BARRACKS, B_USA_SUPPLY, B_USA_REACTOR, B_USA_FACTORY, B_USA_REACTOR, B_USA_PATRIOT, B_USA_AIRFIELD, B_USA_REACTOR, B_USA_PATRIOT, B_USA_SUPPLY, B_USA_REACTOR, B_USA_FACTORY, B_USA_PATRIOT, B_USA_REACTOR, B_USA_PARTICLE, B_USA_PATRIOT, B_USA_REACTOR},
    {B_CHINA_REACTOR, B_CHINA_BARRACKS, B_CHINA_SUPPLY, B_CHINA_FACTORY, B_CHINA_REACTOR, B_CHINA_GATTLING_CANNON, B_CHINA_AIRFIELD, B_CHINA_REACTOR, B_CHINA_GATTLING_CANNON, B_CHINA_SUPPLY, B_CHINA_FACTORY, B_CHINA_REACTOR, B_CHINA_GATTLING_CANNON, B_CHINA_NUKE, B_CHINA_REACTOR, B_CHINA_GATTLING_CANNON, -1, -1},
    {B_GLA_BARRACKS, B_GLA_SUPPLY, B_GLA_ARMS, B_GLA_STINGER, B_GLA_MARKET, B_GLA_STINGER, B_GLA_SUPPLY, B_GLA_BARRACKS, B_GLA_STINGER, B_GLA_ARMS, B_GLA_SCUD_STORM, B_GLA_STINGER, B_GLA_MARKET, -1, -1, -1, -1, -1},
};
typedef struct { int b, u, w; } AiW;
static const AiW ai_weights[] = {
    {B_USA_BARRACKS, U_USA_RANGER, 3}, {B_USA_BARRACKS, U_USA_MISSILE, 2},
    {B_USA_FACTORY, U_USA_CRUSADER, 5}, {B_USA_FACTORY, U_USA_HUMVEE, 2}, {B_USA_FACTORY, U_USA_TOMAHAWK, 1},
    {B_USA_AIRFIELD, U_USA_COMANCHE, 2}, {B_USA_AIRFIELD, U_USA_RAPTOR, 2},
    {B_CHINA_BARRACKS, U_CHINA_REDGUARD, 3}, {B_CHINA_BARRACKS, U_CHINA_HUNTER, 2},
    {B_CHINA_FACTORY, U_CHINA_BATTLEMASTER, 5}, {B_CHINA_FACTORY, U_CHINA_GATTLING, 2}, {B_CHINA_FACTORY, U_CHINA_INFERNO, 1}, {B_CHINA_FACTORY, U_CHINA_OVERLORD, 2},
    {B_CHINA_AIRFIELD, U_CHINA_MIG, 1},
    {B_GLA_BARRACKS, U_GLA_REBEL, 3}, {B_GLA_BARRACKS, U_GLA_RPG, 3}, {B_GLA_BARRACKS, U_GLA_TERRORIST, 1},
    {B_GLA_ARMS, U_GLA_SCORPION, 3}, {B_GLA_ARMS, U_GLA_TECHNICAL, 2}, {B_GLA_ARMS, U_GLA_QUAD, 2}, {B_GLA_ARMS, U_GLA_MARAUDER, 3}, {B_GLA_ARMS, U_GLA_BUGGY, 1}, {B_GLA_ARMS, U_GLA_SCUD, 1},
};
static int next_building(int p)
{
    int counts[B_COUNT]; memset(counts, 0, sizeof(counts));
    for (int i = 0; i < 18; i++) {
        int bid = ai_order[pl[p].faction][i]; if (bid < 0) break;
        counts[bid]++;
        const BuildingDef *bd = &bdef[bid];
        if (bd->superweapon >= 0 && pl[p].diff == 0) continue;
        if (pl[p].diff == 0 && counts[bid] > 1 && bd->nprod) continue;
        if (count_buildings(p, bid, 1) < counts[bid]) {
            if (bd->power < 0 && pl[p].faction != F_GLA && pl[p].power_prod - pl[p].power_use + bd->power < 0) {
                int reactor = pl[p].faction == F_USA ? B_USA_REACTOR : B_CHINA_REACTOR;
                if (count_buildings(p, reactor, 1) - count_buildings(p, reactor, 0) == 0) return reactor;
            }
            return bid;
        }
    }
    return -1;
}
static int ai_find_spot(int p, int bid, float nx, float nz, float *ox, float *oz)
{
    int sx = bdef[bid].sx, sz = bdef[bid].sz;
    for (int r = 0; r < 26; r++) {
        int steps = r * 6 > 1 ? r * 6 : 1; float off = rndf() * 6.28f;
        for (int k = 0; k < steps; k++) {
            float a = off + 6.2832f * k / steps, x = nx + cosf(a) * r * 3, z = nz + sinf(a) * r * 3;
            snap_pos(&x, &z, sx, sz);
            if (!footprint_free(x, z, sx, sz, 2)) continue;
            int bad = 0;
            for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_PILE && dist2d(E[i].x, E[i].z, x, z) < 9 + sx) bad = 1;
            if (bad) continue;
            *ox = x; *oz = z; return 1;
        }
    }
    return 0;
}
static int placement_ok(int bid, float x, float z)
{
    int sx = bdef[bid].sx, sz = bdef[bid].sz;
    if (!footprint_free(x, z, sx, sz, 0)) return 0;
    for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i]; if (!e->alive || e->type != E_UNIT || e->air || udef[e->def].dozer) continue;
        if (fabsf(e->x - x) < sx * CELL * 0.5f && fabsf(e->z - z) < sz * CELL * 0.5f) return 0;
    }
    return 1;
}
static int place_building(int p, int bid, float x, float z, int builder)
{
    if (can_build(p, bid)) return -1;
    snap_pos(&x, &z, bdef[bid].sx, bdef[bid].sz);
    if (!placement_ok(bid, x, z)) return -1;
    pl[p].money -= bdef[bid].cost;
    int b = spawn_building(bid, p, x, z, 0);
    if (b < 0) return -1;
    for (int i = 0; i < MAXE; i++) {                 /* units under the footprint step out */
        Ent *u = &E[i]; if (!u->alive || u->type != E_UNIT || u->air) continue;
        if (fabsf(u->x - x) < bdef[bid].sx * CELL * 0.5f + 0.5f && fabsf(u->z - z) < bdef[bid].sz * CELL * 0.5f + 0.5f) {
            int cx = cellof(u->x), cz = cellof(u->z);
            if (nearest_walkable(&cx, &cz, 10)) { u->x = (cx + 0.5f) * CELL; u->z = (cz + 0.5f) * CELL; }
        }
    }
    if (builder >= 0) cmd_build(&E[builder], b, 0);
    return b;
}
static int enemy_near(int p, float x, float z, float r)
{
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < MAXE; i++) if (ent_enemy_of(&E[i], p) && !(E[i].type == E_DERRICK && E[i].player < 0)) {
        float d = dist2d(x, z, E[i].x, E[i].z); if (d < r && d < bd) { bd = d; best = i; }
    }
    return best;
}
static int is_combat(const Ent *e) { return e->type == E_UNIT && udef[e->def].w[0] >= 0 && !udef[e->def].harvester && !udef[e->def].dozer && e->kind != K_JET; }
static void ai_think(int p)
{
    Player *pp = &pl[p];
    /* economy: harvesters */
    int harv = 0;
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_UNIT && E[i].player == p && udef[E[i].def].harvester) {
        harv++;
        if (E[i].order == O_IDLE) cmd_harvest(&E[i], -1);
    }
    int want = nearest_pile(pp->base_x, pp->base_z) < 0 ? 0 : pp->harv_want;
    if (harv < want) {
        int hid = pp->faction == F_USA ? U_USA_CHINOOK : pp->faction == F_CHINA ? U_CHINA_TRUCK : U_GLA_WORKER;
        if (count_queued(p, hid) == 0)
            for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p && E[i].built) {
                int ok = 0; for (int k = 0; k < bdef[E[i].def].nprod; k++) if (bdef[E[i].def].prod[k] == hid) ok = 1;
                if (ok && !can_queue(&E[i], hid)) { enqueue(&E[i], hid); break; }
            }
    }
    /* construction */
    int dz[8], ndz = 0;
    for (int i = 0; i < MAXE && ndz < 8; i++) if (E[i].alive && E[i].type == E_UNIT && E[i].player == p && udef[E[i].def].dozer) dz[ndz++] = i;
    int need = pp->faction == F_GLA ? 2 : 1;
    if (ndz < need) {
        int dd = fdef[pp->faction].dozer;
        if (count_queued(p, dd) == 0) for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p && E[i].built) {
            int ok = 0; for (int k = 0; k < bdef[E[i].def].nprod; k++) if (bdef[E[i].def].prod[k] == dd) ok = 1;
            if (ok && !can_queue(&E[i], dd)) { enqueue(&E[i], dd); break; }
        }
    }
    int idle[8], nidle = 0;
    for (int k = 0; k < ndz; k++) {
        Ent *d = &E[dz[k]];
        if (d->order == O_BUILD || d->order == O_REPAIR) continue;
        idle[nidle++] = dz[k];
    }
    for (int i = 0; i < MAXE && nidle; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p) {
        if (!E[i].built) {
            int has = 0; for (int k = 0; k < ndz; k++) if ((E[dz[k]].order == O_BUILD) && E[dz[k]].task == i) has = 1;
            if (!has) { cmd_build(&E[idle[--nidle]], i, 0); }
        } else if (E[i].hp < E[i].maxhp * 0.5f && nidle && game_time - pp->threat_time > 10) cmd_build(&E[idle[--nidle]], i, 1);
    }
    if (nidle) {
        int cc = -1; for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p && bdef[E[i].def].cc) cc = i;
        int nb = cc < 0 ? fdef[pp->faction].cc : next_building(p);
        if (nb >= 0 && !can_build(p, nb)) {
            const BuildingDef *bd = &bdef[nb];
            float nx = pp->base_x, nz = pp->base_z;
            if (bd->dropoff && !bd->cc) {
                int bp = -1; float bdist = 1e9f;
                for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_PILE && E[i].amount > 0) {
                    float d = dist2d(E[i].x, E[i].z, pp->base_x, pp->base_z); if (d > 80) continue;
                    int covered = 0;
                    for (int k = 0; k < MAXE; k++) if (E[k].alive && E[k].type == E_BLD && E[k].player == p && bdef[E[k].def].dropoff && !bdef[E[k].def].cc && dist2d(E[k].x, E[k].z, E[i].x, E[i].z) < 22) covered = 1;
                    if (!covered && d < bdist) { bdist = d; bp = i; }
                }
                if (bp >= 0) { float dx = pp->base_x - E[bp].x, dz2 = pp->base_z - E[bp].z, l = sqrtf(dx * dx + dz2 * dz2) + 0.01f; nx = E[bp].x + dx / l * 10; nz = E[bp].z + dz2 / l * 10; }
            } else if (bd->defense) { nx = pp->base_x + pp->dir_x * 26 - pp->dir_z * rndr(-20, 20); nz = pp->base_z + pp->dir_z * 26 + pp->dir_x * rndr(-20, 20); }
            else if (bd->superweapon >= 0) { nx = pp->base_x - pp->dir_x * 18; nz = pp->base_z - pp->dir_z * 18; }
            float sx, sz;
            if (ai_find_spot(p, nb, nx, nz, &sx, &sz)) place_building(p, nb, sx, sz, idle[0]);
        }
    }
    /* production */
    int reserve = next_building(p) >= 0 ? (game_time < 300 ? 800 : 400) : 0;
    for (int i = 0; i < MAXE; i++) {
        Ent *b = &E[i]; if (!b->alive || b->type != E_BLD || b->player != p || !b->built) continue;
        if (b->nq >= (pp->diff == 0 ? 1 : 2) || pp->money - reserve < 300) continue;
        int total = 0, opt[8], ow[8], no = 0;
        for (unsigned k = 0; k < sizeof(ai_weights) / sizeof(ai_weights[0]); k++) if (ai_weights[k].b == b->def && !can_queue(b, ai_weights[k].u) && no < 8) { opt[no] = ai_weights[k].u; ow[no] = ai_weights[k].w; total += ow[no]; no++; }
        if (!no) continue;
        int roll = (int)(rnd() % (unsigned)total);
        for (int k = 0; k < no; k++) { roll -= ow[k]; if (roll < 0) { enqueue(b, opt[k]); break; } }
    }
    /* military */
    int army[160], na = 0;
    for (int i = 0; i < MAXE && na < 160; i++) if (E[i].alive && E[i].player == p && is_combat(&E[i])) army[na++] = i;
    if (game_time - pp->threat_time < 8)
        for (int k = 0; k < na; k++) if (E[army[k]].order != O_ATTACK && dist2d(E[army[k]].x, E[army[k]].z, pp->base_x, pp->base_z) < 120) cmd_move(&E[army[k]], pp->threat_x, pp->threat_z, 1);
    int peace = game_time < peace_time;
    if (!peace && game_time > pp->ai_wave && na >= pp->wave_size) {
        int best = -1; float bd = 1e9f;
        for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && is_enemy(p, E[i].player)) {
            float d = dist2d(E[i].x, E[i].z, pp->base_x, pp->base_z) + (bdef[E[i].def].cc ? 0 : 20); if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0) for (int k = 0; k < na; k++) cmd_move(&E[army[k]], E[best].x - pl[p].dir_x * 6, E[best].z - pl[p].dir_z * 6, 1);
        pp->ai_wave = game_time + (pp->diff == 0 ? 120 : pp->diff == 1 ? 80 : 45); pp->wave_size += 1;
    }
    /* jets: strike the nearest enemy */
    for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].player == p && E[i].type == E_UNIT && E[i].kind == K_JET && E[i].ammo > 0 && E[i].order != O_ATTACK && !peace) {
        int t = enemy_near(p, pp->base_x, pp->base_z, 400); if (t >= 0) cmd_attack(&E[i], t);
    }
    /* capture derricks */
    pp->ai_capture -= 1;
    if (pp->ai_capture <= 0) {
        pp->ai_capture = 25;
        for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_DERRICK && E[i].player != p) {
            int cap = -1; float bd = 1e9f;
            for (int k = 0; k < MAXE; k++) if (E[k].alive && E[k].type == E_UNIT && E[k].player == p && udef[E[k].def].capture && E[k].order == O_IDLE) {
                float d = dist2d(E[k].x, E[k].z, E[i].x, E[i].z); if (d < bd && d < 140) { bd = d; cap = k; }
            }
            if (cap >= 0) { cmd_capture(&E[cap], i); break; }
        }
    }
    /* powers and superweapons */
    pp->ai_power -= 1;
    if (pp->ai_power <= 0) {
        pp->ai_power = 8;
        for (int w = 0; w < 3; w++) { int pw = fdef[pp->faction].powers[w]; if (!pp->unlocked[pw] && pp->points > 0 && power_unlock(p, pw)) break; }
        for (int w = 0; w < 3; w++) {
            int pw = fdef[pp->faction].powers[w];
            if (!pp->unlocked[pw] || pp->power_cd[pw] > 0 || peace) continue;
            if (pw == PW_CASHHACK) power_execute(p, pw, 0, 0);
            else if (pw == PW_REPAIR) { if (game_time - pp->threat_time < 30) power_execute(p, pw, pp->threat_x, pp->threat_z); }
            else { int t = enemy_near(p, pp->base_x, pp->base_z, 400); if (t >= 0) power_execute(p, pw, E[t].x, E[t].z); }
        }
        for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].type == E_BLD && E[i].player == p && E[i].sw_ready && !peace) {
            int t = -1; float bd = 0;
            for (int k = 0; k < MAXE; k++) if (E[k].alive && E[k].type == E_BLD && is_enemy(p, E[k].player) && bdef[E[k].def].cc) { t = k; break; }
            (void)bd;
            if (t >= 0) superweapon_fire(i, E[t].x, E[t].z);
        }
    }
}

/* ---------------------------------------------------------------- the match tick */
static void check_end(void)
{
    for (int p = 0; p < nplayers; p++) {
        if (pl[p].defeated) continue;
        int left = 0;
        for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].player == p && E[i].type == E_BLD) left++;
        int units = 0; for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].player == p && E[i].type == E_UNIT) units++;
        if (left == 0 && (units == 0 || game_time > 20)) {
            pl[p].defeated = 1;
            for (int i = 0; i < MAXE; i++) if (E[i].alive && E[i].player == p && E[i].type == E_UNIT) E[i].alive = 0;
            char t[96]; msg(t, sizeof(t), "%s уничтожен", pl[p].name); news_add(t);
        }
    }
    if (pl[local_pl].defeated) { game_over = 1; game_won = 0; return; }
    int alive_enemy = 0; for (int p = 0; p < nplayers; p++) if (p != local_pl && !pl[p].defeated && is_enemy(local_pl, p)) alive_enemy++;
    if (!alive_enemy) { game_over = 1; game_won = 1; }
}
static void game_tick(float dt)
{
    game_time += dt;
    for (int p = 0; p < nplayers; p++) for (int w = 0; w < PW_COUNT; w++) if (pl[p].power_cd[w] > 0) pl[p].power_cd[w] -= dt;
    for (int i = 0; i < MAXE; i++) {
        Ent *e = &E[i]; if (!e->alive) continue;
        if (e->type == E_UNIT) unit_update(i, dt);
        else if (e->type == E_BLD) building_update(i, dt);
        else if (e->type == E_DERRICK && e->player >= 0) { e->income_t += dt; if (e->income_t >= 5) { e->income_t = 0; pl[e->player].money += 40; pl[e->player].earned += 40; } }
        else if (e->type == E_PILE && e->amount <= 0) { e->alive = 0; set_footprint(e->x, e->z, 4, 4, 0); }
    }
    separate(dt);
    proj_update(dt);
    strikes_update(dt); superstrikes_update(dt);
    for (int p = 0; p < nplayers; p++) {
        if (pl[p].defeated || !pl[p].ai) continue;
        pl[p].ai_think -= dt;
        if (pl[p].ai_think <= 0) { pl[p].ai_think = pl[p].diff == 0 ? 3.0f : pl[p].diff == 1 ? 1.6f : 0.8f; ai_think(p); }
    }
    for (int i = 0; i < MAXFX; i++) if (fxs[i].active) { fxs[i].t += dt; if (fxs[i].t >= fxs[i].life) fxs[i].active = 0; }
    if (shake > 0) shake -= dt * 2;
    for (int i = 0; i < news_n; i++) news_age[i] += dt;
    static float slow_t, fog_t;
    slow_t += dt; fog_t += dt;
    if (slow_t >= 1) { slow_t = 0; for (int p = 0; p < nplayers; p++) recalc_power(p); check_end(); }
    if (fog_t >= 0.2f) { fog_t = 0; fog_update(); }
}
