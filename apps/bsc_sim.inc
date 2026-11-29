/* BS: Cities for Barnix: the simulation (terrain, roads, lots, buildings, services, economy, disasters). Included by bscities.c.
 * Follows City.gd of the Godot game: coverage maps, power and water by road network, happiness, levels, fires. */

/* ---------------------------------------------------------------- helpers */
static unsigned int rnd(void) { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; }
static float rndf(void) { return (rnd() & 0xffff) / 65536.0f; }
static int rndi(int a, int b) { return a + (int)(rnd() % (unsigned)(b - a + 1)); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static int inb(int x, int z) { return x >= 0 && z >= 0 && x < N && z < N; }
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void msg(char *out, int size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = 0;
    for (; *fmt && n < size - 1; fmt++) {
        if (*fmt != '%') { out[n++] = *fmt; continue; }
        fmt++;
        if (*fmt == 's') { const char *s = va_arg(ap, const char *); while (*s && n < size - 1) out[n++] = *s++; }
        else if (*fmt == 'd' || *fmt == 'm') {   /* %m: money with thin grouping */
            int v = va_arg(ap, int);
            char d[16]; int m = 0, neg = v < 0;
            if (neg) { if (n < size - 1) out[n++] = '-'; v = -v; }
            do { if (*fmt == 'm' && m % 4 == 3) d[m++] = ' '; d[m++] = (char)('0' + v % 10); } while (v /= 10);
            while (m && n < size - 1) out[n++] = d[--m];
        }
    }
    out[n] = 0;
    va_end(ap);
}

/* ---------------------------------------------------------------- notifications */
static char toast_txt[6][120];
static unsigned char toast_kind[6];
static float toast_age[6];
static int toast_n, notify_last[48];
static void toast(const char *t, int kind)
{
    if (toast_n == 6) { for (int i = 1; i < 6; i++) { memcpy(toast_txt[i - 1], toast_txt[i], 120); toast_kind[i - 1] = toast_kind[i]; toast_age[i - 1] = toast_age[i]; } toast_n = 5; }
    int n = 0; while (t[n] && n < 118) { toast_txt[toast_n][n] = t[n]; n++; }
    toast_txt[toast_n][n] = 0; toast_kind[toast_n] = (unsigned char)kind; toast_age[toast_n] = 0; toast_n++;
}
static void notify_once(int key, const char *t, int kind, int gap)
{
    if (notify_last[key] && day + 1 - notify_last[key] < gap) return;
    notify_last[key] = day + 1;
    toast(t, kind);
}
enum { NK_POWER, NK_WATER, NK_FIRE, NK_BURN, NK_EXT, NK_GARB, NK_CRIME, NK_SICK, NK_ABAND, NK_TRAFFIC, NK_LVL3, NK_DEBT, NK_NOOUT, NK_DISASTER };

/* ---------------------------------------------------------------- terrain */
static unsigned int hash2(int x, int y, int s)
{
    unsigned int h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)s * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float vnoise(float x, float y, int s)
{
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = (hash2(xi, yi, s) & 1023) / 1023.0f, b = (hash2(xi + 1, yi, s) & 1023) / 1023.0f;
    float c = (hash2(xi, yi + 1, s) & 1023) / 1023.0f, d = (hash2(xi + 1, yi + 1, s) & 1023) / 1023.0f;
    return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
}
static int hmin(int x, int z) { int a = H[z][x], b = H[z][x + 1], c = H[z + 1][x], d = H[z + 1][x + 1]; int m = a < b ? a : b; if (c < m) m = c; if (d < m) m = d; return m; }
static int hmax(int x, int z) { int a = H[z][x], b = H[z][x + 1], c = H[z + 1][x], d = H[z + 1][x + 1]; int m = a > b ? a : b; if (c > m) m = c; if (d > m) m = d; return m; }
static float gh(float x, float z)
{
    int cx = clampi((int)floorf(x), 0, N - 1), cz = clampi((int)floorf(z), 0, N - 1);
    float fx = clampf(x - cx, 0, 1), fz = clampf(z - cz, 0, 1);
    float a = H[cz][cx], b = H[cz][cx + 1], c = H[cz + 1][cx], d = H[cz + 1][cx + 1];
    return ((a * (1 - fx) + b * fx) * (1 - fz) + (c * (1 - fx) + d * fx) * fz) * HS;
}
static void update_water(int x0, int z0, int x1, int z1)
{
    x0 = clampi(x0, 0, N - 1); z0 = clampi(z0, 0, N - 1); x1 = clampi(x1, 0, N - 1); z1 = clampi(z1, 0, N - 1);
    for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) watr[z][x] = hmax(x, z) <= 0;
    for (int z = clampi(z0 - 6, 0, N - 1); z <= clampi(z1 + 6, 0, N - 1); z++) for (int x = clampi(x0 - 6, 0, N - 1); x <= clampi(x1 + 6, 0, N - 1); x++) {
        int best = 99;
        if (watr[z][x]) { watnear[z][x] = 255; continue; }
        for (int dz = -5; dz <= 5 && best > 1; dz++) for (int dx = -5; dx <= 5; dx++) {
            if (!inb(x + dx, z + dz) || !watr[z + dz][x + dx]) continue;
            int d = abs(dx) + abs(dz);
            if (d < best) best = d;
        }
        watnear[z][x] = best >= 99 ? 0 : (unsigned char)clampi(255 - best * 40, 0, 255);
    }
}
static int near_water_rect(int x0, int z0, int x1, int z1)
{
    for (int z = z0 - 1; z <= z1 + 1; z++) for (int x = x0 - 1; x <= x1 + 1; x++) if (inb(x, z) && watr[z][x]) return 1;
    return 0;
}

/* ---------------------------------------------------------------- roads */
static int is_road(int x, int z) { return inb(x, z) && road[z][x] > 0; }
static int is_local(int x, int z) { return inb(x, z) && (road[z][x] == 1 || road[z][x] == 2); }
static void recompute_roads(void)
{
    static int q[N * N];
    memset(rcomp, 0xff, sizeof(rcomp));
    int comp = 0;
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) {
        if (!road[z][x] || rcomp[z][x] >= 0) continue;
        int h = 0, t = 0;
        q[t++] = z * N + x; rcomp[z][x] = (short)comp;
        while (h < t) {
            int c = q[h++], cx = c % N, cz = c / N;
            for (int d = 0; d < 4; d++) { int nx = cx + DX[d], nz = cz + DZ[d]; if (is_road(nx, nz) && rcomp[nz][nx] < 0) { rcomp[nz][nx] = (short)comp; q[t++] = nz * N + nx; } }
        }
        comp++;
    }
    memset(road_dist, 255, sizeof(road_dist));
    int h = 0, t = 0;
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) if (is_local(x, z)) { road_dist[z][x] = 0; q[t++] = z * N + x; }
    while (h < t) {
        int c = q[h++], cx = c % N, cz = c / N, d0 = road_dist[cz][cx];
        if (d0 >= ZONE_DEPTH) continue;
        for (int d = 0; d < 4; d++) { int nx = cx + DX[d], nz = cz + DZ[d]; if (inb(nx, nz) && road_dist[nz][nx] == 255) { road_dist[nz][nx] = (unsigned char)(d0 + 1); q[t++] = nz * N + nx; } }
    }
    outside_comp = road[outside_z][outside_x] ? rcomp[outside_z][outside_x] : -1;
    roads_dirty = 0; cands_dirty = 1;
}

/* ---------------------------------------------------------------- buildings */
static void bld_remove(int i);
static int bld_at(int x, int z) { return inb(x, z) && bid[z][x] >= 0 && bl[bid[z][x]].alive ? bid[z][x] : -1; }
static int bld_alloc(void)
{
    for (int i = 0; i < nbl; i++) if (!bl[i].alive) return i;
    if (nbl < MAXB) return nbl++;
    return -1;
}
static float cov_avg(const Bld *b, int k)
{
    int s = 0;
    for (int z = b->z; z < b->z + b->sz; z++) for (int x = b->x; x < b->x + b->sx; x++) s += cov[k][z][x];
    return s / 255.0f / (b->sx * b->sz);
}
static float field_avg(const Bld *b, unsigned char (*a)[N])
{
    int s = 0;
    for (int z = b->z; z < b->z + b->sz; z++) for (int x = b->x; x < b->x + b->sx; x++) s += a[z][x];
    return s / 255.0f / (b->sx * b->sz);
}
static int calc_cap(const Bld *b)
{
    if (b->svc) return 0;
    return (int)floorf(zdef[b->zone].cap * (float)(b->sx * b->sz) * (1.0f + (b->level - 1) * 0.7f) + 0.5f);
}
static void flatten_rect(int x0, int z0, int x1, int z1)
{
    int s = 0, n = 0;
    for (int z = z0; z <= z1 + 1; z++) for (int x = x0; x <= x1 + 1; x++) { s += H[z][x]; n++; }
    int a = (s + n / 2) / n;
    for (int z = z0; z <= z1 + 1; z++) for (int x = x0; x <= x1 + 1; x++) H[z][x] = (signed char)a;
}
static int bld_new(int zn, int sv, int x0, int z0, int sx, int sz, int dir, int ax, int az)
{
    int i = bld_alloc();
    if (i < 0) return -1;
    Bld *b = &bl[i];
    memset(b, 0, sizeof(*b));
    b->alive = 1; b->zone = (unsigned char)zn; b->svc = (unsigned char)sv; b->x = (short)x0; b->z = (short)z0; b->sx = (unsigned char)sx; b->sz = (unsigned char)sz;
    b->dir = (unsigned char)dir; b->ax = (short)ax; b->az = (short)az; b->level = 1; b->seed = rnd(); b->hasroad = 1; b->happy = 60;
    for (int z = z0; z < z0 + sz; z++) for (int x = x0; x < x0 + sx; x++) { bid[z][x] = (short)i; tree[z][x] = 0; if (sv) zone[z][x] = 0; }
    flatten_rect(x0, z0, x0 + sx - 1, z0 + sz - 1);
    return i;
}
static void bld_remove(int i)
{
    Bld *b = &bl[i];
    if (!b->alive) return;
    for (int z = b->z; z < b->z + b->sz; z++) for (int x = b->x; x < b->x + b->sx; x++) if (bid[z][x] == i) bid[z][x] = -1;
    if (b->svc) cov_dirty = 1;
    b->alive = 0; cands_dirty = 1;
}
static int find_access(Bld *b)
{
    for (int pass = 0; pass < 2; pass++)
        for (int z = b->z - 1; z <= b->z + b->sz; z++) for (int x = b->x - 1; x <= b->x + b->sx; x++) {
            int inx = x >= b->x && x < b->x + b->sx, inz = z >= b->z && z < b->z + b->sz;
            if (inx == inz) continue;   /* only the four sides */
            if (pass == 0 ? is_local(x, z) : is_road(x, z)) { b->ax = (short)x; b->az = (short)z; return 1; }
        }
    return 0;
}
static int count_svc(int s) { int n = 0; for (int i = 0; i < nbl; i++) if (bl[i].alive && bl[i].svc == s) n++; return n; }

/* a lot: the front tile f touches the road in direction dir; w across the road, d away from it */
static int lot_ok_tile(int x, int z, int zn) { return inb(x, z) && zone[z][x] == zn && bid[z][x] < 0 && !road[z][x] && !watr[z][x]; }
static int try_lot(int fx, int fz, int dir, int zn)
{
    int Fx = DX[dir], Fz = DZ[dir], bx = -Fx, bz = -Fz, sx_ = -Fz, sz_ = Fx;
    for (int si = 0; si < nlots[zn]; si++) {
        int w = lots[zn][si][0], d = lots[zn][si][1];
        if (si < nlots[zn] - 1 && rnd() % 100 < 35) continue;
        int first = rnd() & 1;
        for (int fi = 0; fi < 2; fi++) {
            int flip = (fi ^ first) ? -1 : 1, ok = 1, x0 = 999, z0 = 999, x1 = -1, z1 = -1;
            for (int j = 0; j < d && ok; j++) for (int i = 0; i < w && ok; i++) {
                int tx = fx + sx_ * i * flip + bx * j, tz = fz + sz_ * i * flip + bz * j;
                if (!lot_ok_tile(tx, tz, zn)) { ok = 0; break; }
                if (j == 0 && !is_local(tx + Fx, tz + Fz)) { ok = 0; break; }
                x0 = tx < x0 ? tx : x0; z0 = tz < z0 ? tz : z0; x1 = tx > x1 ? tx : x1; z1 = tz > z1 ? tz : z1;
            }
            if (ok) { int lo = 999, hi = -999; for (int z = z0; z <= z1 + 1; z++) for (int x = x0; x <= x1 + 1; x++) { if (H[z][x] < lo) lo = H[z][x]; if (H[z][x] > hi) hi = H[z][x]; } if (hi - lo > 3) ok = 0; }
            if (ok) {
                int i = bld_new(zn, 0, x0, z0, x1 - x0 + 1, z1 - z0 + 1, dir, fx + Fx, fz + Fz);
                if (i < 0) return 0;
                Bld *b = &bl[i];
                b->cap = calc_cap(b); b->build_days = (short)rndi(3, 7);
                return 1;
            }
            if (w == 1) break;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- terrain editing, roads, zones and services */
static int unlocked(int need) { return sandbox || mile[milestone].pop >= need; }
static int tool_cost(int tl)
{
    if (tl >= TL_ROAD1 && tl <= TL_ROAD3) return rdef[tl - TL_ROAD1 + 1].cost;
    if (tl >= TL_SVC0 && tl <= TL_SVC_LAST) return sdef[tl - TL_SVC0].cost;
    if (tl >= TL_RAISE && tl <= TL_BULL) return tool_extra_cost[tl - TL_RAISE];
    return 0;
}
static int tool_unlock(int tl)
{
    if (tl >= TL_ROAD1 && tl <= TL_ROAD3) return rdef[tl - TL_ROAD1 + 1].unlock;
    if (tl >= TL_ZONE0 && tl <= TL_ZONE_LAST) return zdef[tl - TL_ZONE0].unlock;
    if (tl >= TL_SVC0 && tl <= TL_SVC_LAST) return sdef[tl - TL_SVC0].unlock;
    return 0;
}
static const char *tool_name(int tl)
{
    if (tl >= TL_ROAD1 && tl <= TL_ROAD3) return rdef[tl - TL_ROAD1 + 1].name;
    if (tl >= TL_ZONE0 && tl <= TL_ZONE_LAST) return zdef[tl - TL_ZONE0].shortn;
    if (tl >= TL_SVC0 && tl <= TL_SVC_LAST) return sdef[tl - TL_SVC0].name;
    if (tl >= TL_RAISE && tl < TL_COUNT) return tool_extra_name[tl - TL_RAISE];
    return "";
}
static const char *tool_desc(int tl)
{
    if (tl >= TL_ROAD1 && tl <= TL_ROAD3) return rdef[tl - TL_ROAD1 + 1].desc;
    if (tl >= TL_ZONE0 && tl <= TL_ZONE_LAST) return zdef[tl - TL_ZONE0].name;
    if (tl >= TL_SVC0 && tl <= TL_SVC_LAST) return sdef[tl - TL_SVC0].desc;
    if (tl >= TL_RAISE && tl < TL_COUNT) return tool_extra_desc[tl - TL_RAISE];
    return "";
}
static unsigned int tool_color(int tl)
{
    if (tl >= TL_ROAD1 && tl <= TL_ROAD3) return tl == TL_ROAD1 ? 0x707070 : tl == TL_ROAD2 ? 0x909090 : 0x505058;
    if (tl >= TL_ZONE0 && tl <= TL_ZONE_LAST) return zdef[tl - TL_ZONE0].color;
    if (tl >= TL_SVC0 && tl <= TL_SVC_LAST) return sdef[tl - TL_SVC0].color;
    if (tl == TL_BULL) return 0xc03030;
    if (tl >= TL_DFIRE) return 0xd06020;
    return 0x906030;
}
static int spend(int cost)
{
    if (cost > 0 && money < cost) { toast("Не хватает денег", 1); return 0; }
    money -= cost;
    return 1;
}
static void clear_tiles_of_zone(int x0, int z0, int x1, int z1) { for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) zone[z][x] = 0; }
static int build_road(int x, int z, int type)
{
    if (!inb(x, z) || bld_at(x, z) >= 0) return 0;
    if (road[z][x] == type) return 0;
    if (hmax(x, z) - hmin(x, z) > 6 && !watr[z][x]) return 0;
    if (!spend(watr[z][x] ? BRIDGE_COST + rdef[type].cost / 2 : rdef[type].cost)) return 0;
    road[z][x] = (unsigned char)type; zone[z][x] = 0; tree[z][x] = 0; roads_dirty = 1;
    return 1;
}
static int bulldoze_cell(int x, int z)
{
    if (!inb(x, z)) return 0;
    int i = bld_at(x, z);
    if (i >= 0) { bld_remove(i); return 1; }
    if (road[z][x]) { if (x == outside_x && z == outside_z) return 0; road[z][x] = 0; roads_dirty = 1; return 1; }
    if (zone[z][x]) { zone[z][x] = 0; cands_dirty = 1; return 1; }
    if (tree[z][x]) { tree[z][x] = 0; return 1; }
    return 0;
}
static int paint_zone(int x, int z, int zn)
{
    if (!inb(x, z) || watr[z][x] || road[z][x] || bld_at(x, z) >= 0) return 0;
    if (road_dist[z][x] < 1 || road_dist[z][x] > ZONE_DEPTH || zone[z][x] == zn) return 0;
    zone[z][x] = (unsigned char)zn; cands_dirty = 1; tree[z][x] = 0;
    return 1;
}
/* the footprint of a service anchored at (x, z) */
static int svc_place_check(int sv, int x, int z, int rot, int *ax, int *az, const char **why)
{
    int w = rot ? sdef[sv].d : sdef[sv].w, d = rot ? sdef[sv].w : sdef[sv].d;
    *why = "";
    if (x < 0 || z < 0 || x + w > N || z + d > N) { *why = "Вне карты"; return 0; }
    int lo = 999, hi = -999;
    for (int zz = z; zz < z + d; zz++) for (int xx = x; xx < x + w; xx++) {
        if (watr[zz][xx]) { *why = "Нельзя строить на воде"; return 0; }
        if (bid[zz][xx] >= 0 && bl[bid[zz][xx]].alive) { *why = "Место занято"; return 0; }
        if (road[zz][xx]) { *why = "Место занято"; return 0; }
    }
    for (int zz = z; zz <= z + d; zz++) for (int xx = x; xx <= x + w; xx++) { if (H[zz][xx] < lo) lo = H[zz][xx]; if (H[zz][xx] > hi) hi = H[zz][xx]; }
    if (hi - lo > 10) { *why = "Слишком крутой склон"; return 0; }
    if (sdef[sv].needwater && !near_water_rect(x, z, x + w - 1, z + d - 1)) { *why = "Нужен берег рядом"; return 0; }
    if (sdef[sv].unique && count_svc(sv)) { *why = "Такое здание можно построить только одно"; return 0; }
    int found = 0;
    for (int pass = 0; pass < 2 && !found; pass++)
        for (int zz = z - 1; zz <= z + d && !found; zz++) for (int xx = x - 1; xx <= x + w && !found; xx++) {
            int inx = xx >= x && xx < x + w, inz = zz >= z && zz < z + d;
            if (inx == inz) continue;
            if (pass == 0 ? is_local(xx, zz) : is_road(xx, zz)) { *ax = xx; *az = zz; found = 1; }
        }
    if (!found) { *why = "Нужна дорога рядом"; return 0; }
    return 1;
}
static int place_service(int sv, int x, int z, int rot)
{
    int ax, az; const char *why;
    if (!svc_place_check(sv, x, z, rot, &ax, &az, &why)) { toast(why, 1); return 0; }
    if (!unlocked(sdef[sv].unlock)) { toast("Откроется позже: растите население", 1); return 0; }
    if (!spend(sdef[sv].cost)) return 0;
    int w = rot ? sdef[sv].d : sdef[sv].w, d = rot ? sdef[sv].w : sdef[sv].d;
    clear_tiles_of_zone(x, z, x + w - 1, z + d - 1);
    int i = bld_new(0, sv, x, z, w, d, rnd() & 3, ax, az);
    if (i < 0) return 0;
    bl[i].build_days = 4; cov_dirty = 1;
    return 1;
}

/* terraform: vertex brush */
static void terraform(float wx, float wz, int mode, int radius, int target)
{
    int cx = (int)floorf(wx + 0.5f), cz = (int)floorf(wz + 0.5f);
    int changed = 0;
    for (int vz = cz - radius; vz <= cz + radius; vz++) for (int vx = cx - radius; vx <= cx + radius; vx++) {
        if (vx < 0 || vz < 0 || vx > N || vz > N) continue;
        float dd = sqrtf((float)((vx - cx) * (vx - cx) + (vz - cz) * (vz - cz)));
        if (dd > radius + 0.3f) continue;
        int old = H[vz][vx], nv = old;
        if (mode == TL_RAISE) nv = old + 1;
        else if (mode == TL_LOWER) nv = old - 1;
        else if (mode == TL_LEVEL) nv = old + (target > old ? 1 : target < old ? -1 : 0);
        else if (mode == TL_SMOOTH) { int s = 0, n = 0; for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) if (vx + dx >= 0 && vz + dz >= 0 && vx + dx <= N && vz + dz <= N) { s += H[vz + dz][vx + dx]; n++; } nv = (s + n / 2) / n; }
        nv = clampi(nv, -16, 70);
        if (nv != old) { if (!spend(1)) return; H[vz][vx] = (signed char)nv; changed++; }
    }
    if (!changed) return;
    update_water(cx - radius - 1, cz - radius - 1, cx + radius + 1, cz + radius + 1);
    for (int z = clampi(cz - radius - 1, 0, N - 1); z <= clampi(cz + radius, 0, N - 1); z++) for (int x = clampi(cx - radius - 1, 0, N - 1); x <= clampi(cx + radius, 0, N - 1); x++) {
        int i = bld_at(x, z);
        if (watr[z][x]) { if (i >= 0) bld_remove(i); zone[z][x] = 0; tree[z][x] = 0; if (road[z][x]) roads_dirty = 1; }
        else if (i >= 0 && hmax(x, z) - hmin(x, z) > 4 && bl[i].sx * bl[i].sz == 1) { bld_remove(i); }
        else if (road[z][x] && hmax(x, z) - hmin(x, z) > 8) { road[z][x] = 0; roads_dirty = 1; }
    }
}

/* ---------------------------------------------------------------- coverage and fields */
static void compute_coverage(void)
{
    memset(cov, 0, sizeof(cov));
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive || !b->svc || b->build_days > 0) continue;
        const SDef *d = &sdef[b->svc];
        if (d->cover < 0) continue;
        float r = (float)d->radius, cx = b->x + b->sx * 0.5f, cz = b->z + b->sz * 0.5f;
        for (int z = clampi((int)(cz - r), 0, N - 1); z <= clampi((int)(cz + r), 0, N - 1); z++)
            for (int x = clampi((int)(cx - r), 0, N - 1); x <= clampi((int)(cx + r), 0, N - 1); x++) {
                float dx = x + 0.5f - cx, dz = z + 0.5f - cz, dd = sqrtf(dx * dx + dz * dz);
                if (dd > r) continue;
                int v = (int)(clampf(1.25f * (1.0f - dd / r), 0, 1) * 255.0f);
                if (v > cov[(int)d->cover][z][x]) cov[(int)d->cover][z][x] = (unsigned char)v;
            }
    }
    cov_dirty = 0;
}
static void compute_fields(void)
{
    static float pf[N][N], nf[N][N];
    memset(pf, 0, sizeof(pf)); memset(nf, 0, sizeof(nf));
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive) continue;
        float src = 0, rad = 0;
        if (!b->svc && b->zone == Z_IND && !b->build_days && !b->abandoned) {
            src = 0.35f + 0.12f * b->level; rad = 4.0f + b->sx * b->sz * 0.5f;
            if (policy[P_FILTERS]) src *= 0.6f;
        } else if (b->svc && sdef[b->svc].pollution > 0) { src = sdef[b->svc].pollution; rad = b->svc == S_LANDFILL ? 3.5f : (float)sdef[b->svc].prad; }
        if (b->svc == S_LANDFILL) { src = 0.35f; rad = 3.5f; }
        if (src <= 0) continue;
        float cx = b->x + b->sx * 0.5f, cz = b->z + b->sz * 0.5f;
        for (int z = clampi((int)(cz - rad), 0, N - 1); z <= clampi((int)(cz + rad), 0, N - 1); z++)
            for (int x = clampi((int)(cx - rad), 0, N - 1); x <= clampi((int)(cx + rad), 0, N - 1); x++) {
                float dx = x + 0.5f - cx, dz = z + 0.5f - cz, dd = sqrtf(dx * dx + dz * dz);
                if (dd <= rad) { pf[z][x] += src * (1.0f - dd / rad); if (pf[z][x] > 1) pf[z][x] = 1; }
            }
    }
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) {
        float s = 0;
        if (road[z][x]) s = clampf(traf[z][x] / 255.0f * 4.0f, 0, 1) * 0.7f + (road[z][x] == 2 ? 0.12f : road[z][x] == 3 ? 0.45f : 0.0f);
        else if (bid[z][x] >= 0 && bl[bid[z][x]].alive && !bl[bid[z][x]].svc && (bl[bid[z][x]].zone == Z_CL || bl[bid[z][x]].zone == Z_CH)) s = 0.15f * bl[bid[z][x]].level;
        if (s <= 0.02f) continue;
        for (int dz = -2; dz <= 2; dz++) for (int dx = -2; dx <= 2; dx++) {
            int px = x + dx, pz = z + dz;
            if (!inb(px, pz)) continue;
            nf[pz][px] += s * (1.0f - (abs(dx) + abs(dz)) / 5.0f) * 0.5f;
            if (nf[pz][px] > 1) nf[pz][px] = 1;
        }
    }
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) {
        float pol = pf[z][x], noi = nf[z][x];
        if (tree[z][x]) pol *= 0.7f;
        if (policy[P_GREENING]) pol *= 0.8f;
        if (policy[P_RECYCLE]) pol *= 0.9f;
        if (policy[P_TRUCK]) noi *= 0.7f;
        float lv = 28.0f + (policy[P_GREENING] ? 6.0f : 0) + cov[CV_PARK][z][x] / 255.0f * 30.0f
                 + (cov[CV_FIRE][z][x] + cov[CV_POLICE][z][x] + cov[CV_HEALTH][z][x]) / 255.0f * 8.0f + cov[CV_EDU][z][x] / 255.0f * 12.0f
                 + watnear[z][x] / 255.0f * 14.0f + tree[z][x] * 3.0f - pol * 50.0f - noi * 18.0f;
        pollu[z][x] = (unsigned char)(pol * 255); noise_[z][x] = (unsigned char)(noi * 255); lval[z][x] = (unsigned char)(clampf(lv, 0, 100) * 2.55f);
    }
}

/* ---------------------------------------------------------------- utilities */
static void consumption(const Bld *b, float *pw, float *wt)
{
    *pw = *wt = 0;
    if (b->svc || b->build_days > 0 || b->abandoned || b->collapsed) return;
    const ZoneDef *z = &zdef[b->zone];
    float f = b->sx * b->sz * (1.0f + (b->level - 1) * 0.5f) * 0.6f;
    if (policy[P_GREEN_EN]) f *= 0.8f;
    *pw = z->power * f; *wt = z->water * f;
}
static void compute_utilities(void)
{
    static float psup[N * N], wsup[N * N];
    memset(psup, 0, sizeof(psup)); memset(wsup, 0, sizeof(wsup));
    power_supply = water_supply = power_demand = water_demand = 0;
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive || !b->svc || b->build_days > 0) continue;
        b->hasroad = (unsigned char)(is_road(b->ax, b->az) || find_access(b));
        if (!b->hasroad) continue;
        int c = rcomp[b->az][b->ax];
        if (c < 0) continue;
        if (sdef[b->svc].power) { psup[c] += sdef[b->svc].power; power_supply += sdef[b->svc].power; }
        if (sdef[b->svc].water) { wsup[c] += sdef[b->svc].water; water_supply += sdef[b->svc].water; }
    }
    memset(pwr, 0, sizeof(pwr)); memset(wtr, 0, sizeof(wtr));
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive || b->svc) continue;
        if (!is_road(b->ax, b->az) && !find_access(b)) b->hasroad = 0; else b->hasroad = 1;
        float np, nw;
        consumption(b, &np, &nw);
        power_demand += np; water_demand += nw;
        int c = b->hasroad ? rcomp[b->az][b->ax] : -1;
        float pav = c >= 0 ? psup[c] : 0, wav = c >= 0 ? wsup[c] : 0;
        b->powered = b->hasroad && pav >= np && pav > 0;
        b->watered = b->hasroad && wav >= nw && wav > 0;
        if (b->powered) psup[c] -= np;
        if (b->watered) wsup[c] -= nw;
        for (int z = b->z; z < b->z + b->sz; z++) for (int x = b->x; x < b->x + b->sx; x++) { pwr[z][x] = b->powered ? 1 : 2; wtr[z][x] = b->watered ? 1 : 2; }
    }
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) if (road[z][x]) {
        int c = rcomp[z][x];
        if (c >= 0 && sdef[0].power == 0) { }
    }
    for (int i = 0; i < nbl; i++) if (bl[i].alive && bl[i].svc) for (int z = bl[i].z; z < bl[i].z + bl[i].sz; z++) for (int x = bl[i].x; x < bl[i].x + bl[i].sx; x++) { pwr[z][x] = 1; wtr[z][x] = 1; }
}

/* ---------------------------------------------------------------- vehicles */
typedef struct { float t; short fx, fz, tx, tz; unsigned char type, c, alive; } Veh;     /* type 0 car, 1 truck, 2 pedestrian */
typedef struct { float t, work; short fx, fz, tx, tz, target, pn, pi, station; unsigned char alive; unsigned short path[400]; } Truck;
#define MAXV 70
static Veh veh[MAXV];
static Truck trucks[6];
static int road_path(int sx, int sz, int tx, int tz, unsigned short *out, int cap)
{
    static short par[N * N];
    static int q[N * N];
    memset(par, 0xff, sizeof(par));
    int h = 0, t = 0;
    q[t++] = sz * N + sx; par[sz * N + sx] = (short)(sz * N + sx);
    while (h < t) {
        int c = q[h++], cx = c % N, cz = c / N;
        if (cx == tx && cz == tz) break;
        for (int d = 0; d < 4; d++) { int nx = cx + DX[d], nz = cz + DZ[d]; if (is_road(nx, nz) && par[nz * N + nx] < 0) { par[nz * N + nx] = (short)c; q[t++] = nz * N + nx; } }
    }
    if (par[tz * N + tx] < 0) return 0;
    int n = 0, c = tz * N + tx;
    static unsigned short tmp[N * N];
    while (c != sz * N + sx && n < N * N - 1) { tmp[n++] = (unsigned short)c; c = par[c]; }
    tmp[n++] = (unsigned short)c;
    if (n > cap) return 0;
    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    return n;
}
static void extinguish(Bld *b)
{
    if (!b->alive || !b->fire) return;
    b->fire = 0; b->fdisp = 0; b->prob &= (unsigned short)~PR_FIRE;
    b->happy = b->happy > 25 ? b->happy - 15 : 10;
    notify_once(NK_EXT, "Пожарные потушили пожар.", 0, 20);
}
static void dispatch_fire(int bi)
{
    Bld *b = &bl[bi];
    if (cov_avg(b, CV_FIRE) <= 0.02f || !b->hasroad) return;
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < nbl; i++) {
        Bld *s = &bl[i];
        if (!s->alive || s->svc != S_FIRE || s->build_days > 0 || !is_road(s->ax, s->az) || rcomp[s->az][s->ax] != rcomp[b->az][b->ax]) continue;
        int busy = 0;
        for (int t = 0; t < 6; t++) if (trucks[t].alive && trucks[t].station == i) busy++;
        if (busy >= 2) continue;
        float dd = (float)(abs(s->x - b->x) + abs(s->z - b->z));
        if (dd < bd) { bd = dd; best = i; }
    }
    if (best < 0) return;
    for (int t = 0; t < 6; t++) if (!trucks[t].alive) {
        Truck *k = &trucks[t];
        int n = road_path(bl[best].ax, bl[best].az, b->ax, b->az, k->path, 400);
        if (!n) return;
        k->alive = 1; k->pn = (short)n; k->pi = 0; k->t = 0; k->work = 0; k->target = (short)bi; k->station = (short)best;
        k->fx = k->tx = (short)(k->path[0] % N); k->fz = k->tz = (short)(k->path[0] / N);
        b->fdisp = 1;
        return;
    }
}
static void ignite(int bi)
{
    Bld *b = &bl[bi];
    if (b->fire || b->svc || b->build_days > 0 || b->collapsed) return;
    b->fire = 14; b->fdisp = 0; b->prob |= PR_FIRE;
    notify_once(NK_FIRE, "Пожар! Горит здание.", 1, 5);
    dispatch_fire(bi);
}
static void collapse_building(int bi)
{
    Bld *b = &bl[bi];
    if (!b->alive || b->collapsed) return;
    if (b->svc) { toast("Разрушено служебное здание!", 1); bld_remove(bi); return; }
    b->collapsed = 1; b->abandoned = 1; b->fire = 0; b->occ = 0; b->abd = 0; b->build_days = 0;
}
static void trucks_update(float dt)
{
    for (int t = 0; t < 6; t++) {
        Truck *k = &trucks[t];
        if (!k->alive) continue;
        Bld *b = &bl[k->target];
        if (!b->alive || !b->fire) { k->alive = 0; continue; }
        if (k->pi >= k->pn - 1) {                       /* at the fire: spray, then put it out */
            k->work += dt;
            if (k->work > 1.6f) { extinguish(b); k->alive = 0; }
            continue;
        }
        k->t += dt * 3.2f;
        while (k->t >= 1 && k->pi < k->pn - 1) { k->t -= 1; k->pi++; }
        int a = k->path[k->pi], c = k->path[k->pi + 1 < k->pn ? k->pi + 1 : k->pi];
        k->fx = (short)(a % N); k->fz = (short)(a / N); k->tx = (short)(c % N); k->tz = (short)(c / N);
    }
}
static int veh_next(Veh *c)
{
    int opts[4], n = 0;
    for (int i = 0; i < 4; i++) { int nx = c->tx + DX[i], nz = c->tz + DZ[i]; if (is_road(nx, nz) && !(nx == c->fx && nz == c->fz) && (road[nz][nx] != 3 || c->type != 2)) opts[n++] = i; }
    if (!n) for (int i = 0; i < 4; i++) { int nx = c->tx + DX[i], nz = c->tz + DZ[i]; if (is_road(nx, nz)) opts[n++] = i; }
    if (!n) return 0;
    int i = opts[rnd() % (unsigned)n];
    c->fx = (short)c->tx; c->fz = (short)c->tz; c->tx = (short)(c->tx + DX[i]); c->tz = (short)(c->tz + DZ[i]); c->t = 0;
    return 1;
}
static void vehicles_update(float dt)
{
    int want = clampi(population / 30 + 2, 0, MAXV - 20), peds = clampi(population / 60, 0, 16), nind = 0;
    for (int i = 0; i < nbl; i++) if (bl[i].alive && !bl[i].svc && bl[i].zone == Z_IND && !bl[i].abandoned) nind++;
    int trk = clampi(nind / 2, 0, 8);
    int cars = 0, tr = 0, pd = 0;
    for (int i = 0; i < MAXV; i++) if (veh[i].alive) { if (veh[i].type == 0) cars++; else if (veh[i].type == 1) tr++; else pd++; }
    for (int i = 0; i < MAXV; i++) {
        Veh *v = &veh[i];
        if (!v->alive) {
            int type = cars < want ? 0 : tr < trk ? 1 : pd < peds ? 2 : -1;
            if (type < 0 || !population) continue;
            int x = rnd() % N, z = rnd() % N, tries = 0;
            while (!(is_local(x, z) && rcomp[z][x] == outside_comp) && tries++ < 300) { x = rnd() % N; z = rnd() % N; }
            if (!is_local(x, z)) continue;
            v->alive = 1; v->type = (unsigned char)type; v->fx = v->tx = (short)x; v->fz = v->tz = (short)z; v->t = 1; v->c = (unsigned char)(rnd() % 6);
            if (!veh_next(v)) v->alive = 0;
            if (type == 0) cars++; else if (type == 1) tr++; else pd++;
            continue;
        }
        if (!is_road(v->fx, v->fz) || !is_road(v->tx, v->tz)) { v->alive = 0; continue; }
        int rt = road[v->tz][v->tx];
        float sp = v->type == 2 ? 0.8f : (rt == 3 ? 4.5f : rt == 2 ? 3.0f : 2.0f) * (v->type == 1 ? 0.8f : 1.0f);
        float cg = traf[v->tz][v->tx] / 255.0f * 4.0f / (rdef[rt].cap / 16.0f);
        if (cg > 0.6f && v->type != 2) sp *= 1.0f - clampf(cg - 0.6f, 0, 0.7f);
        v->t += dt * sp;
        if (v->type != 2 && traf[v->tz][v->tx] < 250) traf[v->tz][v->tx] += 1;
        while (v->t >= 1) { v->t -= 1; if (!veh_next(v)) { v->alive = 0; break; } }
    }
    trucks_update(dt);
}

/* ---------------------------------------------------------------- the daily update */
static int target_level_raw(const Bld *b, float lv)
{
    float edu = cov_avg(b, CV_EDU) + (policy[P_EDU] ? 0.15f : 0), health = cov_avg(b, CV_HEALTH);
    switch (b->zone) {
    case Z_RL: case Z_RH:
        if (lv >= 62 && edu >= 0.45f && health >= 0.15f) return 3;
        if (lv >= 42 && edu >= 0.2f) return 2;
        break;
    case Z_CL: case Z_CH:
        if (lv >= 58 && population > 800) return 3;
        if (lv >= 38) return 2;
        break;
    case Z_IND: case Z_AGR:
        if (edu >= 0.45f) return 3;
        if (edu >= 0.2f) return 2;
        break;
    case Z_OFF:
        if (lv >= 60 && edu >= 0.55f) return 3;
        if (lv >= 42 && edu >= 0.3f) return 2;
        break;
    }
    return 1;
}
static int target_level(const Bld *b, float lv)
{
    int t = target_level_raw(b, lv);
    if (policy[P_HIGHRISE] && (b->zone == Z_RH || b->zone == Z_CH || b->zone == Z_OFF) && t > 2) t = 2;
    return t;
}
static float congestion(int x, int z) { return road[z][x] ? traf[z][x] / 255.0f * 4.0f / (rdef[road[z][x]].cap / 16.0f) : 0; }
static void update_buildings(void)
{
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive) continue;
        if (b->svc) { if (b->build_days > 0 && --b->build_days == 0) cov_dirty = 1; continue; }
        if (b->build_days > 0) { b->build_days--; continue; }
        if (b->fire > 0) {
            b->fire--;
            if (!b->fdisp) dispatch_fire(i);
            if (rnd() % 100 < 3) {   /* spread */
                static const int sx_[4] = {0, 1, 0, -1}, sz_[4] = {-1, 0, 1, 0};
                int d = rnd() & 3, o = bld_at(b->x + sx_[d] * (b->sx / 2 + 1) + b->sx / 2, b->z + sz_[d] * (b->sz / 2 + 1) + b->sz / 2);
                if (o >= 0 && o != i && rnd() % 100 < 50) ignite(o);
            }
            if (b->fire == 0) { notify_once(NK_BURN, "Здание сгорело дотла.", 1, 8); bld_remove(i); }
            continue;
        }
        if (!b->abandoned) {
            float fc = cov_avg(b, CV_FIRE);
            float p = 0.00004f + 0.00035f * (1 - fc) * (1 - fc) * (0.6f + 0.4f * b->level);
            if (b->zone == Z_IND) p *= 1.6f;
            if ((rnd() & 0xffff) < (unsigned)(p * 65536.0f)) { ignite(i); continue; }
        }
        float lv = field_avg(b, lval) * 100.0f, pol = field_avg(b, pollu), noi = field_avg(b, noise_);
        b->prob = 0;
        if (b->collapsed) { b->abd++; if (b->abd > (cov_avg(b, CV_FIRE) > 0.05f ? 12 : 40)) bld_remove(i); continue; }
        if (b->abandoned) { b->abd++; b->prob |= PR_ABAND; if (b->abd > 45) bld_remove(i); continue; }
        if (!b->hasroad) b->prob |= PR_ROAD;
        if (!b->powered) { b->nopw++; b->prob |= PR_POWER; } else b->nopw = 0;
        if (!b->watered) { b->nowt++; b->prob |= PR_WATER; } else b->nowt = 0;
        int ai = b->hasroad ? 1 : 0;
        char k = zdef[b->zone].kind;
        float gc = ai ? cov[CV_GARBAGE][b->az][b->ax] / 255.0f : 0;
        float gen = 0.25f * b->level * (population > 250 ? 1.0f : 0.2f) * (policy[P_RECYCLE] ? 0.5f : 1.0f);
        if (gc > 0.15f) b->garbage = b->garbage > 3 ? b->garbage - 3 : 0; else b->garbage += gen;
        if (b->garbage > 30) b->prob |= PR_GARB;
        float h = 52.0f;
        h += 12.0f * cov_avg(b, CV_FIRE) + 12.0f * cov_avg(b, CV_POLICE) + 12.0f * cov_avg(b, CV_HEALTH);
        if (k == 'r') { h += 8.0f * cov_avg(b, CV_EDU) + 10.0f * cov_avg(b, CV_PARK); h -= 45.0f * pol + 18.0f * noi; h -= (taxes[0] - 9) * 2.5f; }
        else if (k == 'c') { h -= 20.0f * pol; h -= (taxes[1] - 9) * 2.5f; if (demand[1] < 5 && b->occ < b->cap * 0.5f) h -= 10; }
        else { h -= 5.0f * pol; h -= ((b->zone == Z_OFF ? taxes[3] : taxes[2]) - 9) * 2.5f; }
        h += (lv - 40.0f) * 0.2f;
        if (k == 'r' && policy[P_SMOKE]) h += 5;
        if (policy[P_HIGHRISE]) h += 3;
        if (!b->powered) h -= 30;
        if (!b->watered) h -= 30;
        if (!b->hasroad) h -= 40;
        if (b->garbage > 30) h -= 15;
        float cg = b->hasroad ? congestion(b->ax, b->az) : 0;
        if (cg > 1.0f) { b->prob |= PR_TRAFFIC; h -= 6.0f * ((cg < 2 ? cg : 2) - 0.4f); notify_once(NK_TRAFFIC, "Пробки! Стройте проспекты и шоссе.", 1, 45); }
        if (k == 'r' && pol > 0.35f && cov_avg(b, CV_HEALTH) < 0.2f) { b->prob |= PR_SICK; h -= 10; }
        if (k == 'r' && cov_avg(b, CV_POLICE) < 0.05f && population > 600 && !policy[P_WATCH] && b->seed % 4 == 0) { b->prob |= PR_CRIME; h -= 8; }
        b->happy = lerpf(b->happy, clampf(h, 0, 100), 0.25f);
        if (b->happy < 18) b->unhappy++; else if (b->unhappy > 0) b->unhappy--;
        if (b->nopw > 70 || b->nowt > 70 || b->unhappy > 45 || (!b->hasroad && rnd() % 100 < 5)) {
            b->abandoned = 1; b->occ = 0; b->abd = 0; b->prob = PR_ABAND;
            notify_once(NK_ABAND, "Жители покидают дома: проверьте услуги и сети.", 1, 20);
            continue;
        }
        if (k == 'r') {
            int utils = b->powered && b->watered;
            if (demand[0] > 8 && b->occ < b->cap && (utils || rnd() % 100 < 30)) { int add = (int)ceilf(b->cap * (utils ? 0.12f : 0.06f)); b->occ += add < 1 ? 1 : add; if (b->occ > b->cap) b->occ = b->cap; }
            else if ((demand[0] < 3 || b->happy < 30) && b->occ > 0 && rnd() % 100 < 15) b->occ--;
        }
        if ((day + i) % 7 == 0) {
            int tl = target_level(b, lv);
            if (tl > b->level && b->happy > 45 && b->powered && b->watered && rnd() % 100 < 40) {
                b->level++; b->cap = calc_cap(b); b->build_days = 3;
                if (b->level == 3) notify_once(NK_LVL3, "Здания достигают максимального уровня!", 0, 60);
            }
        }
        if ((b->prob & PR_POWER) && b->nopw > 5) notify_once(NK_POWER, "Горожане без электричества! Постройте станцию и соедините дорогой.", 1, 25);
        if ((b->prob & PR_WATER) && b->nowt > 5) notify_once(NK_WATER, "В домах нет воды! Нужна насосная станция или башня.", 1, 25);
        if (b->prob & PR_GARB) notify_once(NK_GARB, "Мусор копится на улицах. Постройте полигон отходов.", 1, 40);
        if (b->prob & PR_SICK) notify_once(NK_SICK, "Жители болеют из-за загрязнения. Нужна поликлиника.", 1, 40);
        if (b->prob & PR_CRIME) notify_once(NK_CRIME, "Растёт преступность. Нужен полицейский участок.", 1, 40);
    }
}
static void compute_stats(void)
{
    population = 0; jobs = 0;
    float hsum = 0, esum = 0; int hcnt = 0, ccap = 0;
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive || b->svc || (b->build_days > 0 && b->level == 1) || b->abandoned) continue;
        if (zdef[b->zone].kind == 'r') {
            population += b->occ;
            int w = b->occ > 0 ? b->occ : 1;
            hsum += b->happy * w; hcnt += w; esum += cov_avg(b, CV_EDU) * w;
        } else { jobs += b->cap; if (zdef[b->zone].kind == 'c') ccap += b->cap; }
    }
    working_pop = (int)(population * 0.58f);
    employed = working_pop < jobs ? working_pop : jobs;
    unemployment = (float)(working_pop - employed) / (working_pop > 1 ? working_pop : 1);
    avg_happy = hcnt ? hsum / hcnt : 60.0f;
    edu_level = hcnt ? esum / hcnt : 0;
    float share = clampf((float)(working_pop + 20) / (jobs > 1 ? jobs : 1), 0, 1);
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive || b->svc || zdef[b->zone].kind == 'r' || b->abandoned) continue;
        b->occ = (b->build_days == 0 || b->level > 1) ? (int)floorf(b->cap * share + 0.5f) : 0;
    }
    float wp = working_pop > 25 ? (float)working_pop : 25.0f;
    float tr = 35.0f + (jobs - working_pop) / wp * 55.0f - unemployment * 70.0f + (avg_happy - 50.0f) * 0.6f - (taxes[0] - 9) * 4.0f;
    if (population < 60 && tr < 70) tr = 70;
    float need_c = population * 0.22f + 10;
    float tc = (need_c - ccap) / (need_c > 20 ? need_c : 20.0f) * 110.0f + 5.0f - (taxes[1] - 9) * 4.0f;
    float ti = (working_pop - jobs) / wp * 100.0f + 25.0f - (taxes[2] - 9) * 4.0f;
    if (population < 60 && ti < 50) ti = 50;
    float t[3] = {tr, tc, ti};
    for (int i = 0; i < 3; i++) demand[i] = lerpf(demand[i], clampf(t[i], 0, 100), 0.2f);
}
static void grow(void)
{
    if (outside_comp < 0) { notify_once(NK_NOOUT, "Город отрезан от внешнего мира! Восстановите дорогу к шоссе.", 1, 30); return; }
    static short cand[3][N * N];
    static int ncand[3];
    static int built = -9999;
    if (cands_dirty || day - built >= 15) {
        built = day; cands_dirty = 0;
        ncand[0] = ncand[1] = ncand[2] = 0;
        for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) {
            int zn = zone[z][x];
            if (!zn || bid[z][x] >= 0 || road_dist[z][x] != 1) continue;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX[d], nz = z + DZ[d];
                if (is_local(nx, nz) && rcomp[nz][nx] == outside_comp) {
                    int kd = zdef[zn].kind == 'r' ? 0 : zdef[zn].kind == 'c' ? 1 : 2;
                    cand[kd][ncand[kd]++] = (short)((z * N + x) * 4 + d);
                    break;
                }
            }
        }
    }
    for (int kd = 0; kd < 3; kd++) {
        if (!ncand[kd]) continue;
        float dem = demand[kd];
        float rate = dem / 14.0f; int attempts = (int)rate;
        if ((rnd() & 0xffff) / 65536.0f < rate - attempts) attempts++;
        for (int a = 0; a < attempts; a++) {
            int c = cand[kd][rnd() % (unsigned)ncand[kd]], d = c & 3, cell = c >> 2, x = cell % N, z = cell / N;
            if (bid[z][x] >= 0 || !zone[z][x]) continue;
            if (zone[z][x] == Z_OFF && (rnd() & 0xffff) / 65536.0f > clampf(0.25f + edu_level * 1.3f, 0.25f, 1.0f)) continue;
            if (zone[z][x] == Z_IND && (rnd() & 0xffff) / 65536.0f > clampf(1.35f - edu_level, 0.45f, 1.0f)) continue;
            try_lot(x, z, d, zone[z][x]);
        }
    }
}

/* ---------------------------------------------------------------- economy */
static void compute_budget(float *inc, float *exp_)
{
    float in[4] = {0, 0, 0, 0}, ex = 0, tour = 0, bonus = 0;
    for (int i = 0; i < nbl; i++) {
        Bld *b = &bl[i];
        if (!b->alive) continue;
        if (b->svc) {
            if (b->build_days == 0 && b->hasroad) tour += sdef[b->svc].tourism * clampf(population / 3000.0f, 0.3f, 1.5f);
            if (b->svc == S_HALL) bonus += 0.05f;
            continue;
        }
        if (b->abandoned || b->fire) continue;
        float lf = 0.8f + 0.25f * b->level;
        char k = zdef[b->zone].kind;
        if (k == 'r') in[0] += b->occ * taxes[0] * 0.75f * lf;
        else if (k == 'c') in[1] += b->occ * taxes[1] * 0.85f * lf * ((b->prob & PR_TRAFFIC) ? 0.88f : 1.0f) * (policy[P_SMOKE] ? 0.95f : 1.0f);
        else if (b->zone == Z_OFF) in[2 + 1] += b->occ * taxes[3] * 1.0f * lf;
        else in[2] += b->occ * taxes[2] * 0.75f * lf * (policy[P_TRUCK] ? 0.9f : 1.0f) * (policy[P_FILTERS] ? 0.92f : 1.0f);
    }
    float tot = 0;
    for (int i = 0; i < 4; i++) { in[i] *= (1.0f + bonus) * INCOME_MULT; inc_parts[i] = in[i]; tot += in[i]; }
    inc_parts[0] = in[0];
    tot += tour * INCOME_MULT;
    float rc = 0;
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) if (road[z][x]) rc += rdef[road[z][x]].upkeep;
    rc *= UPKEEP_MULT; exp_roads = rc; ex += rc;
    float sv = 0;
    for (int i = 0; i < nbl; i++) if (bl[i].alive && bl[i].svc) sv += sdef[bl[i].svc].upkeep;
    sv *= UPKEEP_MULT; exp_svc = sv; ex += sv;
    float pc = 0;
    for (int p = 0; p < P_COUNT; p++) if (policy[p]) pc += pdef[p].cost * population / 50.0f;
    pc *= UPKEEP_MULT; exp_pol = pc; ex += pc;
    exp_loans = loan_left > 0 ? (float)loan_pay : 0; ex += exp_loans;
    *inc = tot; *exp_ = ex;
}
static void end_month(void)
{
    last_inc = inc_month; last_exp = exp_month;
    if (hist_n == 60) { for (int i = 1; i < 60; i++) { hist_pop[i - 1] = hist_pop[i]; hist_money[i - 1] = hist_money[i]; } hist_n = 59; }
    hist_pop[hist_n] = population; hist_money[hist_n] = (int)money; hist_n++;
    if (loan_left > 0 && --loan_left == 0) { toast("Кредит полностью погашен.", 0); loan_amount = 0; }
    if (money < 0) notify_once(NK_DEBT, "Казна города пуста! Поднимите налоги или сократите расходы.", 1, 30);
}
static int take_loan(int amount)
{
    if (loan_left > 0) { toast("Сначала погасите текущий кредит", 1); return 0; }
    money += amount; loan_amount = amount; loan_left = 24; loan_pay = (int)(amount * 1.1f / 24);
    return 1;
}
static void check_milestones(void)
{
    while (milestone + 1 < 7 && population >= mile[milestone + 1].pop) {
        char t[110];
        milestone++; money += mile[milestone].reward;
        msg(t, sizeof(t), "Наш город теперь - \"%s\"! Награда $%m. Открыты новые постройки.", mile[milestone].name, mile[milestone].reward);
        toast(t, 2);
        cov_dirty = 1;
    }
}
static int minimap_dirty;
static void tick_day(void)
{
    day++;
    if (sandbox && money < 9999999) money = 9999999;
    if (roads_dirty) recompute_roads();
    if (cov_dirty) compute_coverage();
    if (day % 3 == 0) compute_fields();
    compute_utilities();
    update_buildings();
    compute_stats();
    grow();
    compute_budget(&inc_month, &exp_month);
    money += (inc_month - exp_month) / DAYS_PER_MONTH;
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) if (traf[z][x]) traf[z][x] = (unsigned char)(traf[z][x] * 92 / 100);
    if (day % DAYS_PER_MONTH == 0) end_month();
    check_milestones();
    minimap_dirty = 1;
}

/* ---------------------------------------------------------------- disasters */
typedef struct { int on; float x, z, dx, dz, t; } Tornado;
static Tornado tornado;
typedef struct { int on; float x, z, y, t; } Meteor;
static Meteor meteor;
static void crater(float cx, float cz, float r)
{
    for (int z = clampi((int)(cz - r), 0, N - 1); z <= clampi((int)(cz + r), 0, N - 1); z++) for (int x = clampi((int)(cx - r), 0, N - 1); x <= clampi((int)(cx + r), 0, N - 1); x++) {
        float dx = x + 0.5f - cx, dz = z + 0.5f - cz;
        if (dx * dx + dz * dz > r * r) continue;
        int i = bld_at(x, z);
        if (i >= 0) bld_remove(i);
        if (road[z][x] && !(x == outside_x && z == outside_z)) { road[z][x] = 0; roads_dirty = 1; }
        tree[z][x] = 0; zone[z][x] = 0;
    }
    for (int vz = clampi((int)(cz - r) - 1, 0, N); vz <= clampi((int)(cz + r) + 1, 0, N); vz++) for (int vx = clampi((int)(cx - r) - 1, 0, N); vx <= clampi((int)(cx + r) + 1, 0, N); vx++) {
        float dx = vx - cx, dz = vz - cz, dd = sqrtf(dx * dx + dz * dz);
        if (dd < r) { float k = 1 - (dd / r) * (dd / r); H[vz][vx] = (signed char)clampi(H[vz][vx] - (int)(4 * k + 0.5f), -16, 70); }
    }
    update_water((int)(cx - r) - 2, (int)(cz - r) - 2, (int)(cx + r) + 2, (int)(cz + r) + 2);
    cands_dirty = 1; cov_dirty = 1;
    shake = 1.2f;
    toast("Метеорит упал на город!", 1);
}
static void quake(void)
{
    int hit = 0;
    for (int i = 0; i < nbl; i++) if (bl[i].alive && rnd() % 100 < 12) { collapse_building(i); hit++; }
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) if (road[z][x] && !(x == outside_x && z == outside_z) && rnd() % 100 < 2) { road[z][x] = 0; roads_dirty = 1; }
    shake = 2.0f;
    notify_once(NK_DISASTER, "Землетрясение! Здания разрушены.", 1, 1);
    (void)hit;
}
static void start_tornado(void)
{
    float a = rndf() * 2 * PI_F;
    tornado.on = 1; tornado.x = N / 2 + cosf(a) * N * 0.55f; tornado.z = N / 2 + sinf(a) * N * 0.55f;
    float tx = N / 2 + (rndf() - 0.5f) * 40 - tornado.x, tz = N / 2 + (rndf() - 0.5f) * 40 - tornado.z, l = sqrtf(tx * tx + tz * tz) + 0.01f;
    tornado.dx = tx / l * 3.0f; tornado.dz = tz / l * 3.0f; tornado.t = 0;
    notify_once(NK_DISASTER, "Торнадо идёт на город!", 1, 1);
}
static void disasters_update(float dt)
{
    if (tornado.on) {
        tornado.x += tornado.dx * dt; tornado.z += tornado.dz * dt; tornado.t += dt;
        if (tornado.x < -10 || tornado.z < -10 || tornado.x > N + 10 || tornado.z > N + 10 || tornado.t > 45) tornado.on = 0;
        for (int z = clampi((int)tornado.z - 2, 0, N - 1); z <= clampi((int)tornado.z + 2, 0, N - 1); z++) for (int x = clampi((int)tornado.x - 2, 0, N - 1); x <= clampi((int)tornado.x + 2, 0, N - 1); x++) {
            float dx = x + 0.5f - tornado.x, dz = z + 0.5f - tornado.z;
            if (dx * dx + dz * dz > 5.0f) continue;
            int i = bld_at(x, z);
            if (i >= 0 && !bl[i].collapsed) collapse_building(i);
            tree[z][x] = 0;
        }
    }
    if (meteor.on) {
        meteor.t += dt; meteor.y = 60 * (1 - meteor.t / 1.5f);
        if (meteor.t >= 1.5f) { meteor.on = 0; crater(meteor.x, meteor.z, 3.5f); for (int k = 0; k < 4; k++) { int i = bld_at((int)meteor.x + rndi(-5, 5), (int)meteor.z + rndi(-5, 5)); if (i >= 0) ignite(i); } }
    }
    if (shake > 0) shake -= dt;
}

/* ---------------------------------------------------------------- new game */
static void gen_map(void)
{
    int s = (int)rnd();
    memset(road, 0, sizeof(road)); memset(zone, 0, sizeof(zone)); memset(tree, 0, sizeof(tree)); memset(bl, 0, sizeof(bl)); memset(bid, 0xff, sizeof(bid));
    memset(traf, 0, sizeof(traf)); memset(veh, 0, sizeof(veh)); memset(trucks, 0, sizeof(trucks)); memset(policy, 0, sizeof(policy)); memset(notify_last, 0, sizeof(notify_last));
    nbl = 0; toast_n = 0; tornado.on = 0; meteor.on = 0; shake = 0;
    float ph = rndf() * 6.28f, ph2 = rndf() * 6.28f;
    for (int vz = 0; vz <= N; vz++) for (int vx = 0; vx <= N; vx++) {
        float n = vnoise(vx / 30.0f, vz / 30.0f, s) * 0.65f + vnoise(vx / 13.0f, vz / 13.0f, s + 1) * 0.28f + vnoise(vx / 6.0f, vz / 6.0f, s + 2) * 0.07f;
        float h = (n - 0.35f) * 70.0f;
        float d = sqrtf((float)((vx - N / 2) * (vx - N / 2) + (vz - N / 2) * (vz - N / 2)));
        float flat = clampf((d - 20.0f) / 32.0f, 0, 1);
        h = lerpf(7.0f, h, flat * flat);
        float rz = N * 0.5f + sinf(vx * 0.05f + ph) * 16.0f + sinf(vx * 0.12f + ph2) * 5.0f;
        float dr = fabsf(vz - rz), t = clampf((dr - 2.2f) / 6.0f, 0, 1);
        h = lerpf(-8.0f, h, t * t);
        H[vz][vx] = (signed char)clampi((int)floorf(h + 0.5f), -16, 70);
    }
    /* the highway from the edge of the map: the only road in the beginning */
    int z0 = N / 2 + 20;
    for (int off = 0; off < 40; off++) {
        int zz = z0 + (off & 1 ? off / 2 : -off / 2);
        if (zz < 4 || zz > N - 5) continue;
        int ok = 1; for (int x = 0; x <= 40; x++) if (H[zz][x] <= 2 || H[zz + 1][x] <= 2 || H[zz][x] > 25) ok = 0;
        if (ok) { z0 = zz; break; }
    }
    for (int x = 0; x <= 20; x++) for (int dz = -2; dz <= 3; dz++) { int zz = z0 + dz; if (zz < 0 || zz > N) continue; float w = (dz == 0 || dz == 1) ? 1.0f : 0.5f; int tgt = 8; H[zz][x] = (signed char)(int)lerpf((float)H[zz][x], (float)tgt, w); }
    update_water(0, 0, N - 1, N - 1);
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++)
        if (!watr[z][x] && hmax(x, z) - hmin(x, z) < 4 && hmax(x, z) < 40 && rnd() % 100 < 14) tree[z][x] = 1;
    outside_x = 0; outside_z = z0;
    for (int x = 0; x <= 14; x++) { road[z0][x] = 3; tree[z0][x] = 0; }
    money = START_MONEY; day = 0; milestone = 0; population = jobs = 0; hist_n = 0; loan_left = 0; loan_amount = 0;
    taxes[0] = taxes[1] = taxes[2] = taxes[3] = 9;
    demand[0] = demand[1] = demand[2] = 50;
    tod = 0.3f; cam_x = 20; cam_z = (float)z0; cam_dist = 30;
    roads_dirty = 1; cands_dirty = 1; cov_dirty = 1;
    recompute_roads(); compute_coverage(); compute_fields();
    memset(pwr, 0, sizeof(pwr)); compute_utilities(); compute_stats(); compute_budget(&inc_month, &exp_month);
}
