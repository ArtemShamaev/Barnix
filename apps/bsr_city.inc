/* BS Racing career: a city of streets and blocks inside a ring highway, traffic, delivery orders, money and the depot shop.
 * Included by bsracing.c after bsr_sim.inc. */

static Car *player;
static void say(const char *t, float s);
#define GRID 19                 /* streets per axis: lines -9..9 (the city is lines -6..6, the rest are suburbs) */
#define BLK 120.0f              /* distance between streets */
#define RWID 14.0f              /* street width */
#define WALK 3.0f               /* sidewalk width */
#define CITY_HALF 1080.0f
#define URB 720.0f                /* the dense city: |x|, |z| below this */
#define HW 780.0f                 /* the inner expressway: a square loop at this distance, HW_HALF wide to each side */
#define HW_HALF 11.0f
#define SUBURB_R 990.0f
static float sp_(int k) { return (k - 9) * BLK; }
static int street_gap(float u) { int k = (int)floorf((u + CITY_HALF) / BLK + 0.5f); return fabsf(u - sp_(k)) < 14.0f; }

typedef struct { float x, z, hx, hz, h; unsigned char model; float yaw, sc; } Bld;
#define MAXBLD 3800
static Bld bld[MAXBLD]; static int nbld;
static int bld_first[GRID][GRID], bld_count[GRID][GRID];      /* per block: first index and count (buildings are stored block by block) */
static unsigned char block_kind[GRID][GRID];                   /* 0 nothing, 1 city, 2 suburb, 3 park, 4 depot */
static Mesh *city_mesh[6];                                     /* small a b c d, garage, commercial */
static V3 depot_pos = {60, 0, 60};
static V3 spur_a[4], spur_b[4];                                 /* the four roads from the grid to the ring */
#define CITY_MODELS 6
static const float model_h[CITY_MODELS] = {0.95f, 1.63f, 1.75f, 1.0f, 0.55f, 1.0f};

/* ---------------------------------------------------------------- building the city */
static void city_build(void)
{
    track_build(3);                         /* the ring highway */
    rng_state = 4242u; nbld = 0;
    for (int i = 0; i < 4; i++) {           /* spurs along +x, -x, +z, -z from the suburbs to the ring */
        V3 a = i == 0 ? v3(960, 0, 0) : i == 1 ? v3(-960, 0, 0) : i == 2 ? v3(0, 0, 960) : v3(0, 0, -960);
        TQ q = track_query(vmul(vnorm(a), 1250.0f), (i == 0 ? 0 : i == 1 ? NPT / 2 : i == 2 ? NPT / 4 : 3 * NPT / 4));
        spur_a[i] = a; spur_b[i] = q.center;
    }
    memset(block_kind, 0, sizeof block_kind);
    for (int bz = 0; bz < GRID - 1; bz++) for (int bx = 0; bx < GRID - 1; bx++) {
        bld_first[bz][bx] = nbld; bld_count[bz][bx] = 0;
        float cx = sp_(bx) + BLK / 2, cz = sp_(bz) + BLK / 2, mc = fmaxf(fabsf(cx), fabsf(cz)), dist = sqrtf(cx * cx + cz * cz);
        float x0 = sp_(bx) + RWID / 2 + WALK, x1 = sp_(bx + 1) - RWID / 2 - WALK, z0 = sp_(bz) + RWID / 2 + WALK, z1 = sp_(bz + 1) - RWID / 2 - WALK;
        if (mc < URB) {
            if (bx == 9 && bz == 9) {
                block_kind[bz][bx] = 4;
                Bld *b = &bld[nbld++]; b->x = (x0 + x1) / 2; b->z = (z0 + z1) / 2 + 20; b->hx = b->hz = 14; b->h = 14; b->model = 4; b->yaw = 0; b->sc = 28; bld_count[bz][bx]++;
                depot_pos = v3((x0 + x1) / 2, 0, (z0 + z1) / 2 - 14);
                continue;
            }
            if (frand() < 0.12f) { block_kind[bz][bx] = 3; continue; }
            block_kind[bz][bx] = 1;
            float lot = (x1 - x0) / 4;
            for (int a = 0; a < 4; a++) for (int c = 0; c < 4; c++) {
                if (a != 0 && a != 3 && c != 0 && c != 3) continue;
                if (nbld >= MAXBLD) break;
                Bld *b = &bld[nbld++]; b->x = x0 + lot * (a + 0.5f); b->z = z0 + lot * (c + 0.5f);
                int turn = (c == 0) ? 0 : (c == 3) ? 2 : (a == 0) ? 3 : 1;
                b->yaw = turn * 1.5707963f; b->model = (unsigned char)(frand() * 4.99f); if (frand() < 0.12f) b->model = 5;
                float foot = lot * 0.82f; b->hx = b->hz = foot / 2; b->sc = foot; b->h = frange(16, 42); bld_count[bz][bx]++;
            }
        } else if (mc > HW + 70 && dist < SUBURB_R) {      /* suburbs: low houses with yards and trees */
            block_kind[bz][bx] = 2;
            float lot = (x1 - x0) / 4;
            for (int a = 0; a < 4; a++) for (int c = 0; c < 4; c++) {
                if (a != 0 && a != 3 && c != 0 && c != 3) continue;
                if (nbld >= MAXBLD - 2) break;
                float hx = x0 + lot * (a + 0.5f), hz = z0 + lot * (c + 0.5f);
                if (frand() < 0.28f) {                         /* an empty lot with a tree */
                    Bld *t = &bld[nbld++]; t->x = hx + frange(-6, 6); t->z = hz + frange(-6, 6); t->hx = t->hz = 0.9f; t->h = 0; t->model = 6; t->yaw = frand() * 6.28f; t->sc = frange(2.2f, 3.2f); bld_count[bz][bx]++;
                    continue;
                }
                Bld *b = &bld[nbld++]; b->x = hx; b->z = hz;
                int turn = (c == 0) ? 0 : (c == 3) ? 2 : (a == 0) ? 3 : 1; b->yaw = turn * 1.5707963f;
                b->model = frand() < 0.5f ? 0 : 3; b->hx = b->hz = 5.8f; b->sc = 11.6f; b->h = frange(6, 10); bld_count[bz][bx]++;
            }
            for (int t = 0; t < 4 && nbld < MAXBLD; t++) { Bld *b = &bld[nbld++]; b->x = (x0 + x1) / 2 + frange(-18, 18); b->z = (z0 + z1) / 2 + frange(-18, 18); b->hx = b->hz = 0.9f; b->h = 0; b->model = 6; b->yaw = frand() * 6.28f; b->sc = frange(2.4f, 3.4f); bld_count[bz][bx]++; }
        }
    }
}

/* ---------------------------------------------------------------- collisions with the city */
static int in_ring_gap(int i)       /* the ring has no walls where a spur joins it */
{
    for (int s = 0; s < 4; s++) { float dx = tp[i].x - spur_b[s].x, dz = tp[i].z - spur_b[s].z; if (dx * dx + dz * dz < 22.0f * 22.0f) return 1; }
    return 0;
}
static float seg_dist(V3 p, V3 a, V3 b)
{
    V3 ab = vsub(b, a), ap = vsub(p, a); float l2 = vdot(ab, ab), t = l2 > 0 ? clampf(vdot(ap, ab) / l2, 0, 1) : 0;
    V3 c = vadd(a, vmul(ab, t)), d = vsub(p, c); d.y = 0; return vlen(d);
}
static float city_collide(Car *c, float dt)
{
    float impact = 0;
    /* buildings in the 3x3 blocks around the car */
    int bx = (int)floorf((c->pos.x + CITY_HALF) / BLK), bz = (int)floorf((c->pos.z + CITY_HALF) / BLK);
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
        int ix = bx + dx, iz = bz + dz; if (ix < 0 || iz < 0 || ix >= GRID - 1 || iz >= GRID - 1) continue;
        for (int k = 0; k < bld_count[iz][ix]; k++) {
            const Bld *b = &bld[bld_first[iz][ix] + k];
            float rx = c->pos.x - b->x, rz = c->pos.z - b->z, r = 1.9f;
            float px = b->hx + r - fabsf(rx), pz = b->hz + r - fabsf(rz);
            if (px <= 0 || pz <= 0) continue;
            V3 n; float depth;
            if (px < pz) { n = v3(rx > 0 ? 1.f : -1.f, 0, 0); depth = px; } else { n = v3(0, 0, rz > 0 ? 1.f : -1.f); depth = pz; }
            c->pos = vadd(c->pos, vmul(n, depth));
            float vn = vdot(c->vel, n);
            if (vn < 0) { impact = fmaxf(impact, -vn); c->vel = vmul(vsub(c->vel, vmul(n, vn * 1.3f)), 0.8f); car_impact(c, vsub(c->pos, vmul(n, 1.2f)), n, -vn, 20000); }
            c->wall_hit = 0.25f;
        }
    }
    /* the ring highway walls, only near the ring and not in the gaps */
    TQ q = track_query(c->pos, c->hint);
    if (fabsf(q.off) < 30.0f) {
        c->hint = q.i; c->progress = q.prog; c->offset = q.off;
        float limit = HALF_W + CURB_W + WALL_GAP - 1.2f;
        if (fabsf(q.off) > limit && !in_ring_gap(q.i) && fabsf(q.off) < limit + 3.5f) {
            float side = signf(q.off); V3 n = vmul(q.right, -side);
            c->pos = vadd(c->pos, vmul(n, fabsf(q.off) - limit));
            float vn = vdot(c->vel, n);
            if (vn < 0) { impact = fmaxf(impact, -vn); c->vel = vmul(vsub(c->vel, vmul(n, vn * 1.35f)), 0.82f); car_impact(c, vadd(vsub(c->pos, n), v3(0, 0.4f, 0)), n, -vn, 9000); }
            else if (car_speed(c) > 5 && damage_on) { if (frand() < 0.45f) spark(vadd(vsub(c->pos, n), v3(0, 0.3f, 0)), vadd(v3(frange(-2, 2), frange(1, 4), frange(-2, 2)), vmul(c->vel, 0.2f))); }
            c->wall_hit = 0.25f;
        }
    }
    /* the inner expressway: walls on both sides except where a street crosses it */
    {
        float x = c->pos.x, z = c->pos.z, m = fmaxf(fabsf(x), fabsf(z)), inner = HW - HW_HALF - 1, outer = HW + HW_HALF + 1;
        if (m > inner - 3 && m < outer + 3) {
            int xside = fabsf(x) >= fabsf(z); float other = xside ? z : x;
            if (!street_gap(other)) {
                int use_inner = fabsf(m - inner) < fabsf(m - outer); float wallm = use_inner ? inner : outer;
                if (!(use_inner && fabsf(other) >= inner) && fabsf(m - wallm) < 1.9f) {
                    float side = m > wallm ? 1.f : -1.f, depth = 1.9f - fabsf(m - wallm);
                    V3 n = xside ? v3(signf(x) * side, 0, 0) : v3(0, 0, signf(z) * side);
                    c->pos = vadd(c->pos, vmul(n, depth));
                    float vn = vdot(c->vel, n);
                    if (vn < 0) { impact = fmaxf(impact, -vn); c->vel = vmul(vsub(c->vel, vmul(n, vn * 1.35f)), 0.82f); car_impact(c, vadd(vsub(c->pos, n), v3(0, 0.4f, 0)), n, -vn, 9000); }
                    else if (car_speed(c) > 5 && damage_on && frand() < 0.45f) spark(vadd(vsub(c->pos, n), v3(0, 0.3f, 0)), vadd(v3(frange(-2, 2), frange(1, 4), frange(-2, 2)), vmul(c->vel, 0.2f)));
                    c->wall_hit = 0.25f;
                }
            }
        }
    }
    /* paved or grass */
    int paved = sqrtf(c->pos.x * c->pos.x + c->pos.z * c->pos.z) < SUBURB_R + 40;
    if (!paved && fabsf(q.off) < HALF_W + 0.9f) paved = 1;
    if (!paved && fabsf(fmaxf(fabsf(c->pos.x), fabsf(c->pos.z)) - HW) < HW_HALF) paved = 1;
    for (int s = 0; s < 4 && !paved; s++) if (seg_dist(c->pos, spur_a[s], spur_b[s]) < RWID / 2 + 1) paved = 1;
    c->on_grass = !paved;
    if (fabsf(c->pos.x) > 1700) { c->pos.x = signf(c->pos.x) * 1700; c->vel.x *= -0.3f; }
    if (fabsf(c->pos.z) > 1700) { c->pos.z = signf(c->pos.z) * 1700; c->vel.z *= -0.3f; }
    c->pos.y = 0; (void)dt;
    return impact;
}

/* ---------------------------------------------------------------- traffic */
#define NTRAF 22
typedef struct { Car car; int dir, line; float speed; } Traf;
static Traf traf[NTRAF]; static int ntraf;
static const V3 dir_vec[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
static float dir_yaw(int d) { V3 v = dir_vec[d]; return atan2f(-v.x, -v.z); }
/* dir: 0 +x, 1 -x, 2 +z, 3 -z; line: index of the street it drives on; u: position along the travel axis. Drives on the right. */
static void traf_set(Traf *t, int dir, int line, float u)
{
    float yaw = dir_yaw(dir); V3 r = v3(cosf(yaw), 0, -sinf(yaw));
    V3 centre = dir < 2 ? v3(u, 0, sp_(line)) : v3(sp_(line), 0, u);
    t->dir = dir; t->line = line; t->car.pos = vadd(centre, vmul(r, 3.4f)); t->car.yaw = yaw;
}
static void traffic_init(void)
{
    ntraf = NTRAF;
    for (int i = 0; i < ntraf; i++) {
        Traf *t = &traf[i]; car_init(&t->car, (int)(frand() * 4.99f) % NCAR_TYPES, 1, "traffic");
        t->speed = frange(9, 15); int dir = (int)(frand() * 3.99f) % 4, line = 3 + (int)(frand() * (GRID - 6)) % (GRID - 6);
        traf_set(t, dir, line, frange(-700, 700));
    }
}
static void traffic_step(float dt)
{
    for (int i = 0; i < ntraf; i++) {
        Traf *t = &traf[i]; Car *c = &t->car; V3 d = dir_vec[t->dir];
        float u0 = t->dir < 2 ? c->pos.x : c->pos.z, sp = t->speed;
        V3 pv = vsub(player->pos, c->pos); float ahead = vdot(pv, d), side = fabsf(vdot(pv, v3(-d.z, 0, d.x)));
        if (ahead > 0 && ahead < 16 && side < 3.0f) sp = fmaxf(0, t->speed * (ahead - 5) / 11);        /* brake for the player */
        c->vel = vmul(d, sp); c->pos = vadd(c->pos, vmul(c->vel, dt)); c->wheel_spin += sp / 0.43f * dt;
        float u1 = t->dir < 2 ? c->pos.x : c->pos.z;
        int j0 = (int)floorf((u0 + CITY_HALF) / BLK), j1 = (int)floorf((u1 + CITY_HALF) / BLK);
        if (j0 != j1) {
            int k = j0 > j1 ? j0 : j1;                       /* the street crossed */
            int positive = t->dir == 0 || t->dir == 2;
            if (k <= 0 || k >= GRID - 1) { if ((k <= 0 && !positive) || (k >= GRID - 1 && positive)) { t->dir ^= 1; traf_set(t, t->dir, t->line, u1); } }
            else if (frand() < 0.3f) {
                int sign = frand() < 0.5f ? 1 : 0;           /* the new direction along the other axis */
                if (t->line <= 1) sign = 1; if (t->line >= GRID - 2) sign = 0;
                int nd = t->dir < 2 ? (sign ? 2 : 3) : (sign ? 0 : 1);
                int oldline = t->line; traf_set(t, nd, k, sp_(oldline));
            }
        }
        c->yaw = dir_yaw(t->dir);
        if (c->pos.x * c->pos.x + c->pos.z * c->pos.z > 985.0f * 985.0f && vdot(c->pos, d) > 0) { t->dir ^= 1; traf_set(t, t->dir, t->line, t->dir < 2 ? c->pos.x : c->pos.z); }   /* the suburbs end: turn round */
    }
}
static void traffic_hit_player(void)
{
    for (int i = 0; i < ntraf; i++) {
        Car *c = &traf[i].car;
        float dx = c->pos.x - player->pos.x, dz = c->pos.z - player->pos.z;
        if (dx * dx + dz * dz > 16.0f) continue;
        float save = c->hit_cd; c->hit_cd = 9; car_bump(player, c); c->hit_cd = save;     /* the traffic car itself takes no damage */
        /* the bump pushed the traffic car off its lane: put it back */
        Traf *t = &traf[i]; float u = t->dir < 2 ? c->pos.x : c->pos.z; traf_set(t, t->dir, t->line, u);
    }
}

/* ---------------------------------------------------------------- orders and money */
typedef struct { int kind; V3 pickup, drop; float reward, limit, expire; int active; } Order;
#define NOFFER 3
static Order offers[NOFFER]; static Order job; static int job_stage;     /* job_stage 0 none, 1 to the pickup, 2 to the drop */
static float job_time, next_offer, session_earned; static int jobs_done, jobs_failed;
static const char *const kind_name[4] = {"Pizza", "Parcel", "Medicine", "Furniture"};
static const float kind_mult[4] = {1.0f, 1.1f, 1.5f, 1.3f};
static V3 random_street_point_raw(void);
static int valid_point(V3 p)
{
    float m = fmaxf(fabsf(p.x), fabsf(p.z)), d = sqrtf(p.x * p.x + p.z * p.z);
    return d < SUBURB_R - 60 && fabsf(m - HW) > 24;
}
static V3 random_street_point(void)
{
    for (int tries = 0; tries < 40; tries++) { V3 p = random_street_point_raw(); if (valid_point(p)) return p; }
    return v3(60, 0, 0);
}
static V3 random_street_point_raw(void)
{
    int k = 1 + (int)(frand() * (GRID - 2)) % (GRID - 2), j = (int)(frand() * (GRID - 1)) % (GRID - 1);
    float along = sp_(j) + BLK / 2 + frange(-30, 30);
    return frand() < 0.5f ? v3(sp_(k), 0, along) : v3(along, 0, sp_(k));
}
static void make_offer(Order *o)
{
    o->kind = (int)(frand() * 3.99f) % 4;
    for (int tries = 0; tries < 20; tries++) {
        o->pickup = random_street_point(); o->drop = random_street_point();
        float d = vlen(vsub(o->drop, o->pickup)), dp = vlen(vsub(o->pickup, player->pos));
        if (d > 350 && d < 1500 && dp < 1100) break;
    }
    float route = vlen(vsub(o->pickup, player->pos)) + vlen(vsub(o->drop, o->pickup));
    o->limit = route * 1.5f / 14.0f + 25; if (o->kind == 2) o->limit *= 0.75f;
    o->reward = (30 + vlen(vsub(o->drop, o->pickup)) * 0.12f + vlen(vsub(o->pickup, player->pos)) * 0.04f) * kind_mult[o->kind];
    o->expire = 70; o->active = 1;
}
static float cargo_factor(void)
{
    float q = car_health(player) / 100.0f;
    return (job.kind == 0 || job.kind == 2) ? 0.25f + 0.75f * q * q : 0.6f + 0.4f * q;
}
static void orders_reset(void) { memset(offers, 0, sizeof offers); job_stage = 0; job_time = 0; next_offer = 3; session_earned = 0; jobs_done = jobs_failed = 0; }
static void orders_step(float dt, int *money)
{
    for (int i = 0; i < NOFFER; i++) if (offers[i].active) { offers[i].expire -= dt; if (offers[i].expire <= 0) offers[i].active = 0; }
    next_offer -= dt;
    if (next_offer <= 0) {
        for (int i = 0; i < NOFFER; i++) if (!offers[i].active) { make_offer(&offers[i]); say("New order offered", 2.5f); break; }
        next_offer = frange(12, 26);
    }
    if (job_stage) {
        job_time -= dt;
        V3 t = job_stage == 1 ? job.pickup : job.drop; float dx = t.x - player->pos.x, dz = t.z - player->pos.z;
        if (dx * dx + dz * dz < 10.0f * 10.0f && car_speed(player) < 12.0f) {
            if (job_stage == 1) { job_stage = 2; say("Picked up - deliver it!", 3); }
            else {
                float bonus = 1.0f + 0.5f * clampf(job_time / job.limit, 0, 1);
                int pay = (int)(job.reward * bonus * cargo_factor());
                *money += pay; session_earned += pay; jobs_done++; char b[64]; msg(b, sizeof b, "Delivered! +$%d", pay); say(b, 4); job_stage = 0;
            }
        } else if (job_time <= 0) { int fine = *money >= 25 ? 25 : *money; *money -= fine; jobs_failed++; say("Too late - order failed", 4); job_stage = 0; }
    }
}
static void accept_offer(int i)
{
    if (job_stage || i < 0 || i >= NOFFER || !offers[i].active) return;
    job = offers[i]; offers[i].active = 0; job_stage = 1; job_time = job.limit; say("Order accepted: go to the pickup", 3);
}

/* ---------------------------------------------------------------- depot shop */
typedef struct { int money, owned, ccar, up_engine, up_tire, up_armor; } Career;
static Career career = {300, 1, 0, 0, 0, 0};
static const int car_price[NCAR_TYPES] = {0, 1200, 2200, 3000, 3500};
static int upgrade_cost(int lvl) { return 350 * (lvl + 1) * (lvl + 1) + 150; }
static int repair_cost(void) { return (int)((100.0f - car_health(player)) * 4.0f); }
static void apply_upgrades(Car *c) { c->up_power = 1.0f + 0.08f * career.up_engine; c->up_grip = 1.0f + 0.06f * career.up_tire; c->armor = 0.15f * career.up_armor; }
