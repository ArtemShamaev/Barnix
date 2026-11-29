/* BS Racing: track geometry, car physics and the part-by-part damage model. Included by bsracing.c. */

/* ---------------------------------------------------------------- vectors */
typedef struct { float x, y, z; } V3;
static V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 vmul(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float vlen(V3 a) { return sqrtf(vdot(a, a)); }
static V3 vnorm(V3 a) { float l = vlen(a); return l > 1e-6f ? vmul(a, 1.0f / l) : a; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float signf(float v) { return v > 0 ? 1.f : v < 0 ? -1.f : 0.f; }
static float move_toward(float from, float to, float d) { return fabsf(to - from) <= d ? to : from + (to > from ? d : -d); }
static unsigned int rng_state = 12345;
static float frand(void) { rng_state = rng_state * 1664525u + 1013904223u; return (float)(rng_state >> 8) / 16777216.0f; }
static float frange(float a, float b) { return a + (b - a) * frand(); }

/* ---------------------------------------------------------------- the track */
#define NPT 240
#define HALF_W 7.5f
#define CURB_W 1.4f
#define WALL_GAP 2.6f
static V3 tp[NPT], tt[NPT], tr[NPT];   /* centre line, tangent, right vector */
static float td[NPT], tcurv[NPT], track_total;
static int track_id;
static const char *const track_name[3] = {"Sunset Circuit", "Harbor Loop", "Mountain Pass"};
static const char *const track_hint[3] = {"Fast sweepers and a hairpin, 1.9 km", "Tight and technical, 2.5 km", "Long sweepers, 2.6 km"};
/* circuits are closed Catmull-Rom splines through hand-placed points; point 0 is the start line, on a straight heading +x */
typedef struct { const float (*pts)[2]; int n; } Layout;
static const float lay0[][2] = {{-260,0},{-120,0},{60,0},{220,0},{330,30},{400,110},{390,200},{320,250},{230,230},{180,170},{120,130},{40,150},{-30,210},{-120,250},{-220,230},{-290,170},{-355,100},{-375,40},{-345,0}};
static const float lay1[][2] = {{-160,0},{0,0},{160,0},{230,20},{260,80},{230,140},{160,160},{110,200},{130,260},{200,290},{280,300},{340,350},{320,420},{240,450},{100,440},{20,400},{-40,340},{-120,330},{-190,360},{-250,330},{-260,260},{-200,210},{-120,200},{-60,160},{-70,100},{-130,60},{-200,75},{-265,45},{-300,0}};
static const float lay2[][2] = {{-300,0},{-100,0},{100,0},{300,0},{450,-40},{560,-120},{600,-230},{540,-320},{430,-340},{340,-290},{300,-210},{220,-170},{120,-200},{60,-270},{-40,-310},{-150,-290},{-230,-230},{-330,-200},{-430,-130},{-465,-55},{-430,0}};
static const Layout layouts[3] = {{lay0, sizeof lay0 / sizeof lay0[0]}, {lay1, sizeof lay1 / sizeof lay1[0]}, {lay2, sizeof lay2 / sizeof lay2[0]}};
#define SPL 24
static void spline_point(const Layout *L, int i, float t, float *out)
{
    const float *p0 = L->pts[(i + L->n - 1) % L->n], *p1 = L->pts[i % L->n], *p2 = L->pts[(i + 1) % L->n], *p3 = L->pts[(i + 2) % L->n];
    for (int k = 0; k < 2; k++) out[k] = 0.5f * ((2 * p1[k]) + (-p0[k] + p2[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t * t + (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t * t * t);
}
static float track_radius(int id, float t)
{
    if (id == 3) return 1150.0f + 40.0f * sinf(2 * t + 0.4f) + 25.0f * sinf(3 * t);
    if (id == 0) return 190.0f + 34.0f * sinf(2 * t + 0.4f) + 20.0f * sinf(3 * t);
    if (id == 1) return 150.0f + 34.0f * sinf(3 * t) + 14.0f * cosf(5 * t + 1.0f);
    return 215.0f + 40.0f * sinf(2 * t) + 24.0f * sinf(4 * t + 0.7f);
}
static int tidx(int i) { i %= NPT; return i < 0 ? i + NPT : i; }
static void track_build(int id)
{
    track_id = id;
    if (id < 3) {
        static float dense[64 * SPL][2]; const Layout *L = &layouts[id]; int nd = L->n * SPL;
        for (int i = 0; i < L->n; i++) for (int j = 0; j < SPL; j++) spline_point(L, i, (float)j / SPL, dense[i * SPL + j]);
        static float cum[64 * SPL + 1]; cum[0] = 0;
        for (int i = 0; i < nd; i++) { const float *a2 = dense[i], *b2 = dense[(i + 1) % nd]; cum[i + 1] = cum[i] + sqrtf((b2[0] - a2[0]) * (b2[0] - a2[0]) + (b2[1] - a2[1]) * (b2[1] - a2[1])); }
        int seg = 0;
        for (int i = 0; i < NPT; i++) {            /* equal spacing along the curve */
            float want = cum[nd] * (float)i / NPT;
            while (seg < nd - 1 && cum[seg + 1] < want) seg++;
            float u = (want - cum[seg]) / fmaxf(cum[seg + 1] - cum[seg], 1e-4f);
            const float *a2 = dense[seg], *b2 = dense[(seg + 1) % nd];
            tp[i] = v3(a2[0] + (b2[0] - a2[0]) * u, 0, a2[1] + (b2[1] - a2[1]) * u);
        }
    } else
    for (int i = 0; i < NPT; i++) {
        float t = 6.2831853f * (float)i / NPT, r = track_radius(id, t);
        tp[i] = v3(cosf(t) * r * 1.1f, 0, sinf(t) * r);
    }
    track_total = 0;
    for (int i = 0; i < NPT; i++) { td[i] = track_total; track_total += vlen(vsub(tp[tidx(i + 1)], tp[i])); }
    for (int i = 0; i < NPT; i++) {
        V3 t = vnorm(vsub(tp[tidx(i + 1)], tp[tidx(i - 1)]));
        tt[i] = t; tr[i] = v3(-t.z, 0, t.x);
    }
    for (int i = 0; i < NPT; i++) {
        V3 t0 = tt[i], t1 = tt[tidx(i + 1)];
        float ang = atan2f(t0.x * t1.z - t0.z * t1.x, vdot(t0, t1));
        float seg = vlen(vsub(tp[tidx(i + 1)], tp[i]));
        tcurv[i] = fabsf(ang) / (seg > 0.1f ? seg : 0.1f);
    }
}
typedef struct { int i; float off, prog; V3 tan, right, center; } TQ;
static TQ track_query(V3 pos, int hint)
{
    float best = 1e20f; int bi = hint; float bt = 0;
    for (int k = -10; k <= 10; k++) {
        int i = tidx(hint + k); V3 a = tp[i], b = tp[tidx(i + 1)], ab = vsub(b, a);
        float l2 = vdot(ab, ab); if (l2 < 1e-4f) l2 = 1e-4f;
        float t = clampf(vdot(vsub(pos, a), ab) / l2, 0, 1);
        V3 c = vadd(a, vmul(ab, t)), d = vsub(pos, c);
        float dd = vdot(d, d);
        if (dd < best) { best = dd; bi = i; bt = t; }
    }
    TQ q; V3 a = tp[bi], b = tp[tidx(bi + 1)];
    q.i = bi; q.center = vadd(a, vmul(vsub(b, a), bt));
    q.tan = vnorm(vadd(vmul(tt[bi], 1 - bt), vmul(tt[tidx(bi + 1)], bt)));
    q.right = v3(-q.tan.z, 0, q.tan.x);
    q.off = vdot(vsub(pos, q.center), q.right);
    q.prog = td[bi] + vlen(vsub(b, a)) * bt;
    return q;
}
static V3 track_ahead(int i, float meters)
{
    float acc = 0; int k = i;
    while (acc < meters) { acc += vlen(vsub(tp[tidx(k + 1)], tp[tidx(k)])); k++; }
    return tp[tidx(k)];
}
static float track_curv_ahead(int i, float meters)
{
    float acc = 0, worst = 0; int k = i;
    while (acc < meters) { if (tcurv[tidx(k)] > worst) worst = tcurv[tidx(k)]; acc += vlen(vsub(tp[tidx(k + 1)], tp[tidx(k)])); k++; }
    return worst;
}
static void grid_slot(int slot, V3 *pos, float *yaw)
{
    int row = slot / 2; float side = slot % 2 == 0 ? -1.f : 1.f;
    float back = 9.0f + row * 9.0f + (slot % 2 ? 4.0f : 0.0f);
    *pos = vadd(vsub(tp[0], vmul(tt[0], back)), vmul(tr[0], side * 3.2f));
    *yaw = atan2f(-tt[0].x, -tt[0].z);
}

/* ---------------------------------------------------------------- the cars */
#define NCAR_TYPES 5
static const char *const car_name[NCAR_TYPES] = {"BS GT-R", "BS Vortex", "BS Sprint", "Rally Truck R", "Rally Truck Y"};
static const float C_TOP[NCAR_TYPES] = {60, 66, 56, 50, 52}, C_ACCEL[NCAR_TYPES] = {17, 15.5f, 18.5f, 14, 15};
static const float C_GRIP[NCAR_TYPES] = {7.5f, 6.2f, 8.8f, 6.8f, 7.0f}, C_STEER[NCAR_TYPES] = {1.9f, 1.7f, 2.15f, 1.8f, 1.8f};
static const float C_BRAKE[NCAR_TYPES] = {34, 30, 32, 28, 28}, C_MASS[NCAR_TYPES] = {1100, 1000, 1250, 1700, 1650};
static const float C_SCALE[NCAR_TYPES] = {1.43f, 1.43f, 1.52f, 1.5f, 1.5f};
#define MAX_DENT 0.42f
#define NVMAX 6000

typedef struct Car {
    int type, ai, active;
    char name[16];
    V3 pos, vel; float yaw, steer, throttle, braking; int handbrake;
    float rpm; int gear;
    int hint; float offset, progress; int lap; float lap_max; int finished; float finish_time, lap_start, best_lap, last_lap;
    float skill, lane, slip, wall_hit, hit_cd, wheel_spin; int on_grass, race_pos, grid_slot;
    float hp_front, hp_rear, hp_left, hp_right, engine_hp, radiator_hp, gearbox_hp, tire_hp[4], susp_hp[4];
    int wheel_on[4], spoiler_on, engine_dead; float temp, fire_time, smoke_acc, dent_budget, steer_bias, last_impact;
    float up_power, up_grip, armor;
    MeshVert *bv; unsigned char *dark; unsigned int nbv;     /* private copy of the body: dents */
} Car;

typedef struct { int has; float m[12]; } PartInfo;
static PartInfo car_part[NCAR_TYPES][6];     /* body, wheels FL FR RL RR, spoiler: node transforms */
static Mesh *car_mesh[NCAR_TYPES][6];
static int damage_on = 1;

typedef struct { V3 pos, vel; float life; int kind; float spin[3], rot[3]; int type, part; float size; } Debris;   /* kind 0 wheel/spoiler, 1 chip */
#define NDEBRIS 24
static Debris debris[NDEBRIS];
typedef struct { V3 p, v; float life, max, size, a; int kind; float c[3]; } Puff;    /* 0 smoke 1 fire 2 spark */
#define NPUFF 160
static Puff puffs[NPUFF]; static int puff_next;
typedef struct { V3 p; float yaw, len, a, life; } Skid;
#define NSKID 120
static Skid skids[NSKID]; static int skid_next;
static float shake;

static void puff_add(int kind, V3 p, V3 v, float size, float life, float a, float r, float g, float b)
{
    Puff *q = &puffs[puff_next]; puff_next = (puff_next + 1) % NPUFF;
    q->p = p; q->v = v; q->size = size; q->life = q->max = life; q->a = a; q->kind = kind; q->c[0] = r; q->c[1] = g; q->c[2] = b;
}
static void spark(V3 p, V3 v) { puff_add(2, p, v, 0.14f, 0.45f, 1, 1.0f, 0.85f, 0.4f); }
static void smoke(V3 p, V3 v, float size, float life, float a, float g) { puff_add(0, p, v, size, life, a, g, g, g); }
static void fire(V3 p, V3 v, float size) { puff_add(1, p, v, size, 0.5f, 0.85f, 1.0f, 0.6f, 0.12f); }
static void skid_add(V3 p, float yaw, float len, float a)
{
    Skid *s = &skids[skid_next]; skid_next = (skid_next + 1) % NSKID;
    s->p = p; s->p.y = 0.035f; s->yaw = yaw; s->len = len; s->a = a; s->life = 14;
}
static void debris_throw(int type, int part, V3 pos, float yaw, V3 vel, V3 spin, int kind, float size)
{
    for (int i = 0; i < NDEBRIS; i++) if (debris[i].life <= 0) {
        Debris *d = &debris[i]; d->pos = pos; d->vel = vel; d->life = kind ? 5.0f : 14.0f; d->kind = kind; d->type = type; d->part = part; d->size = size;
        d->spin[0] = spin.x; d->spin[1] = spin.y; d->spin[2] = spin.z; d->rot[0] = 0; d->rot[1] = yaw; d->rot[2] = 0;
        return;
    }
}

static V3 car_fwd(const Car *c) { return v3(-sinf(c->yaw), 0, -cosf(c->yaw)); }
static V3 car_right(const Car *c) { return v3(cosf(c->yaw), 0, -sinf(c->yaw)); }
static float car_speed(const Car *c) { return vlen(c->vel); }

static void car_prepare_body(Car *c)
{
    Mesh *m = car_mesh[c->type][0];
    c->bv = 0; c->dark = 0; c->nbv = 0;
    if (!m || m->nv > NVMAX) return;
    c->bv = pool_alloc(m->nv * sizeof(MeshVert)); c->dark = pool_alloc(m->nv);
    if (!c->bv || !c->dark) { c->bv = 0; return; }
    memcpy(c->bv, m->v, m->nv * sizeof(MeshVert)); memset(c->dark, 255, m->nv); c->nbv = m->nv;
}
static void car_repair(Car *c)
{
    c->hp_front = c->hp_rear = c->hp_left = c->hp_right = c->engine_hp = c->radiator_hp = c->gearbox_hp = 100;
    for (int i = 0; i < 4; i++) { c->tire_hp[i] = c->susp_hp[i] = 100; c->wheel_on[i] = 1; }
    c->spoiler_on = car_part[c->type][5].has; c->temp = 0.3f; c->fire_time = 0; c->engine_dead = 0; c->steer_bias = 0;
    Mesh *m = car_mesh[c->type][0];
    if (c->bv && m) { memcpy(c->bv, m->v, m->nv * sizeof(MeshVert)); memset(c->dark, 255, m->nv); }
}
static void car_init(Car *c, int type, int ai, const char *name)
{
    memset(c, 0, sizeof(*c));
    c->type = type; c->ai = ai; c->active = 1; c->up_power = c->up_grip = 1; c->best_lap = 1e9f; c->skill = 1; c->rpm = 1000; c->gear = 1;
    int n = 0; while (name[n] && n < 15) { c->name[n] = name[n]; n++; } c->name[n] = 0;
    car_prepare_body(c);
    car_repair(c);
}
static void car_place(Car *c, V3 p, float yaw)
{
    c->pos = p; c->yaw = yaw; c->vel = v3(0, 0, 0);
    TQ q = track_query(p, 0); c->hint = q.i; c->progress = q.prog;
}
static float car_health(const Car *c)
{
    return clampf((c->hp_front + c->hp_rear + c->hp_left + c->hp_right) * 0.125f + c->engine_hp * 0.3f + (c->tire_hp[0] + c->tire_hp[1] + c->tire_hp[2] + c->tire_hp[3]) * 0.05f, 0, 100);
}
static int wheels_lost(const Car *c) { int n = 0; for (int i = 0; i < 4; i++) if (!c->wheel_on[i]) n++; return n; }
static float power_factor(const Car *c)
{
    if (c->engine_dead) return 0;
    float f = 0.35f + 0.65f * (c->engine_hp / 100);
    f *= 0.8f + 0.2f * (c->gearbox_hp / 100);
    if (c->temp > 1.0f) f *= clampf(1.0f - (c->temp - 1.0f) * 1.8f, 0.3f, 1.0f);
    return f * c->up_power;
}
static float grip_factor(const Car *c)
{
    float g = 0;
    for (int i = 0; i < 4; i++) g += c->wheel_on[i] ? 0.45f + 0.55f * (c->tire_hp[i] / 100) : 0.28f;
    return g * 0.25f * c->up_grip;
}
/* the world matrix (3x4) of a car part: car pose * the model's turn * scale * the node's own transform [* wheel spin] */
static void mat_mul34(const float *a, const float *b, float *o)
{
    float t[12];
    for (int r = 0; r < 3; r++) for (int cc = 0; cc < 4; cc++) t[r * 4 + cc] = a[r * 4] * b[cc] + a[r * 4 + 1] * b[4 + cc] + a[r * 4 + 2] * b[8 + cc] + (cc == 3 ? a[r * 4 + 3] : 0);
    memcpy(o, t, sizeof t);
}
static void car_part_matrix(const Car *c, int part, float *out)
{
    float yaw[12] = {0}, S[12] = {0}, base[12], m1[12], m2[12];
    float cy = cosf(c->yaw), sy = sinf(c->yaw);
    yaw[0] = cy; yaw[2] = sy; yaw[3] = c->pos.x; yaw[5] = 1; yaw[7] = c->pos.y; yaw[8] = -sy; yaw[10] = cy; yaw[11] = c->pos.z;
    float sc = C_SCALE[c->type]; S[0] = -sc; S[5] = sc; S[10] = -sc;          /* the model is turned half a circle: front is +Z in the file */
    float drop = 0; for (int i = 0; i < 4; i++) if (!c->wheel_on[i]) drop += 0.05f;
    S[7] = -drop;
    mat_mul34(yaw, S, base);
    const PartInfo *pi = &car_part[c->type][part];
    memcpy(m1, pi->m, sizeof m1);
    if (part >= 1 && part <= 4) {
        int i = part - 1; float sp = c->wheel_spin, ca = cosf(sp), sa = sinf(sp), steer = i < 2 ? -c->steer * 0.5f : 0;
        float rx[12] = {1, 0, 0, 0, 0, ca, -sa, 0, 0, sa, ca, 0};
        float cs = cosf(steer), ss = sinf(steer), ry[12] = {cs, 0, ss, 0, 0, 1, 0, 0, -ss, 0, cs, 0};
        float camber = 0, sag = 0;
        if (c->susp_hp[i] < 60) { camber = (1 - c->susp_hp[i] / 60) * (i % 2 == 0 ? 0.35f : -0.35f); sag = (1 - c->susp_hp[i] / 60) * 0.06f; }
        float cc2 = cosf(camber), sc2 = sinf(camber), rz[12] = {cc2, -sc2, 0, 0, sc2, cc2, 0, 0, 0, 0, 1, 0};
        float t1[12], t2[12];
        mat_mul34(ry, rx, t1); mat_mul34(rz, t1, t2);
        float local[12]; memcpy(local, m1, sizeof local); local[7] -= sag;
        float rot[12]; mat_mul34(local, t2, rot); rot[3] = local[3]; rot[7] = local[7]; rot[11] = local[11];
        memcpy(m1, rot, sizeof m1);
    }
    mat_mul34(base, m1, m2);
    memcpy(out, m2, sizeof m2);
}

/* ---------------------------------------------------------------- damage */
static float body_color[3] = {0.8f, 0.2f, 0.2f};
static void car_dent(Car *c, V3 point, V3 normal, float dmg, float speed_in)
{
    if (!c->bv || c->dent_budget > 6) return;
    c->dent_budget += 1;
    float M[12]; car_part_matrix(c, 0, M);
    /* to model space: invert the (rotation*scale, translation) matrix */
    float a = M[0], b = M[1], cc = M[2], d = M[4], e = M[5], f = M[6], g = M[8], h = M[9], k = M[10];
    float det = a * (e * k - f * h) - b * (d * k - f * g) + cc * (d * h - e * g); if (fabsf(det) < 1e-9f) return;
    float iv[9] = {(e * k - f * h) / det, (cc * h - b * k) / det, (b * f - cc * e) / det, (f * g - d * k) / det, (a * k - cc * g) / det, (cc * d - a * f) / det, (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det};
    V3 rel = v3(point.x - M[3], point.y - M[7], point.z - M[11]);
    V3 center = v3(iv[0] * rel.x + iv[1] * rel.y + iv[2] * rel.z, iv[3] * rel.x + iv[4] * rel.y + iv[5] * rel.z, iv[6] * rel.x + iv[7] * rel.y + iv[8] * rel.z);
    V3 in = vnorm(v3(iv[0] * -normal.x + iv[1] * -normal.y + iv[2] * -normal.z, iv[3] * -normal.x + iv[4] * -normal.y + iv[5] * -normal.z, iv[6] * -normal.x + iv[7] * -normal.y + iv[8] * -normal.z));
    float sc = C_SCALE[c->type];
    float radius = clampf(0.25f + dmg * 0.012f, 0.3f, 0.95f) / sc * 1.4f, depth = clampf(dmg * 0.006f + speed_in * 0.004f, 0.02f, 0.2f) / sc * 1.4f;
    const Mesh *m = car_mesh[c->type][0];
    for (unsigned i = 0; i < c->nbv; i++) {
        MeshVert *v = &c->bv[i]; V3 p = v3(v->p[0], v->p[1], v->p[2]);
        float dist = vlen(vsub(p, center)); if (dist >= radius) continue;
        float w = 1 - dist / radius; w *= w;
        V3 crumple = v3(sinf(i * 12.9898f), cosf(i * 78.233f), sinf(i * 37.719f));
        V3 np = vadd(p, vmul(vadd(in, vmul(crumple, 0.35f)), depth * w));
        const MeshVert *o = &m->v[i]; V3 op = v3(o->p[0], o->p[1], o->p[2]); V3 dv = vsub(np, op);
        float dl = vlen(dv), lim = MAX_DENT / sc * 1.4f; if (dl > lim) np = vadd(op, vmul(dv, lim / dl));
        v->p[0] = np.x; v->p[1] = np.y; v->p[2] = np.z;
        V3 n = vnorm(vadd(v3(v->n[0], v->n[1], v->n[2]), vmul(vsub(np, op), 4.0f)));
        v->n[0] = n.x; v->n[1] = n.y; v->n[2] = n.z;
        float dk = c->dark[i] * (1.0f - 0.45f * w); c->dark[i] = (unsigned char)clampf(dk, 40, 255);
    }
}
static int nearest_wheel(const Car *c, V3 world_pt)
{
    int best = -1; float bd = 2.4f;
    for (int i = 0; i < 4; i++) {
        if (!c->wheel_on[i]) continue;
        float M[12]; car_part_matrix(c, i + 1, M);
        float d = vlen(vsub(v3(M[3], M[7], M[11]), world_pt));
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}
static void car_lose_wheel(Car *c, int i, V3 push)
{
    c->wheel_on[i] = 0;
    float M[12]; car_part_matrix(c, i + 1, M);
    debris_throw(c->type, i + 1, v3(M[3], M[7], M[11]), c->yaw, vadd(vadd(vmul(c->vel, 0.8f), push), v3(0, 4, 0)), v3(frange(-8, 8), frange(-3, 3), frange(-12, 12)), 0, 1);
}
static void car_update_bias(Car *c)
{
    float l = (100 - c->susp_hp[0]) + (100 - c->susp_hp[2]) * 0.4f, r = (100 - c->susp_hp[1]) + (100 - c->susp_hp[3]) * 0.4f;
    c->steer_bias = clampf((r - l) / 100 * 0.22f, -0.4f, 0.4f);
    if (!c->wheel_on[0]) c->steer_bias -= 0.2f;
    if (!c->wheel_on[1]) c->steer_bias += 0.2f;
}
/* A hit. normal points from the obstacle to the car; speed_in is the closing speed along it. */
static void car_impact(Car *c, V3 point, V3 normal, float speed_in, float other_mass)
{
    if (!damage_on || speed_in < 3.2f || c->hit_cd > 0) return;
    c->hit_cd = 0.12f;
    float mm = C_MASS[c->type], share = clampf(other_mass / (other_mass + mm) * 1.6f, 0.4f, 1.0f);
    float energy = 0.5f * mm * speed_in * speed_in * share / 1000.0f;
    float dmg = clampf((energy - 3.0f) * 1.4f, 0, 70) * (1.0f - c->armor);
    c->last_impact = speed_in;
    if (dmg <= 0) return;
    V3 fwd = car_fwd(c), rgt = car_right(c), toward = vmul(normal, -1.0f);
    float lz = vdot(toward, fwd), lx = vdot(toward, rgt);       /* towards the obstacle: lz > 0 is the front */
    int zf = lz > 0.4f && fabsf(lz) >= fabsf(lx), zr = lz < -0.4f && fabsf(lz) >= fabsf(lx), zright = lx > 0.4f && fabsf(lx) > fabsf(lz), zleft = lx < -0.4f && fabsf(lx) > fabsf(lz);
    if (zf) { c->hp_front = fmaxf(c->hp_front - dmg, 0); c->engine_hp = fmaxf(c->engine_hp - dmg * 0.55f, 0); c->radiator_hp = fmaxf(c->radiator_hp - dmg * 0.9f, 0); }
    else if (zr) {
        c->hp_rear = fmaxf(c->hp_rear - dmg, 0); c->gearbox_hp = fmaxf(c->gearbox_hp - dmg * 0.6f, 0);
        if (c->spoiler_on && c->hp_rear < 55) {
            c->spoiler_on = 0; float M[12]; car_part_matrix(c, 5, M);
            debris_throw(c->type, 5, v3(M[3], M[7], M[11]), c->yaw, vadd(vmul(c->vel, 0.7f), v3(0, 5, 0)), v3(frange(-6, 6), frange(-6, 6), frange(-6, 6)), 0, 1);
        }
    }
    if (zleft) c->hp_left = fmaxf(c->hp_left - dmg, 0);
    if (zright) c->hp_right = fmaxf(c->hp_right - dmg, 0);
    int wi = nearest_wheel(c, point);
    if (wi >= 0) {
        c->susp_hp[wi] = fmaxf(c->susp_hp[wi] - dmg * 1.1f, 0); c->tire_hp[wi] = fmaxf(c->tire_hp[wi] - dmg * 0.7f, 0);
        if (c->susp_hp[wi] <= 0) car_lose_wheel(c, wi, vmul(normal, speed_in * 0.4f));
    }
    car_update_bias(c);
    car_dent(c, point, normal, dmg, speed_in);
    int n = (int)clampf(dmg * 0.25f, 2, 9);
    for (int i = 0; i < n; i++) spark(point, vadd(v3(frange(-4, 4), frange(1, 5), frange(-4, 4)), vmul(normal, 3)));
    if (dmg > 12) { int ch = (int)(dmg * 0.12f); for (int i = 0; i < ch; i++) debris_throw(c->type, 0, point, 0, vadd(vadd(vmul(normal, 5), vmul(c->vel, 0.4f)), v3(frange(-3, 3), frange(1, 5), frange(-3, 3))), v3(frange(-9, 9), frange(-9, 9), frange(-9, 9)), 1, 0.5f + frand()); }
}
static void car_damage_effects(Car *c, float dt)
{
    if (!damage_on) return;
    V3 fwd = car_fwd(c), rgt = car_right(c);
    V3 hood = vadd(vadd(c->pos, vmul(fwd, 1.3f)), v3(0, 0.9f, 0));
    float heat = c->throttle * (0.12f + (100 - c->radiator_hp) * 0.012f) * dt, cool = (0.08f + car_speed(c) * 0.004f) * (0.3f + 0.7f * c->radiator_hp / 100) * dt;
    c->temp = clampf(c->temp + heat - cool, 0.2f, 1.4f);
    if (c->temp > 1.25f && !c->engine_dead) c->engine_hp = fmaxf(c->engine_hp - 6 * dt, 0);
    if (c->engine_hp <= 0 && !c->engine_dead) c->engine_dead = 1;
    c->smoke_acc += dt;
    int dark = c->engine_hp < 55 || c->hp_front < 25, steam = c->temp > 1.0f || c->radiator_hp < 40;
    if ((dark || steam) && c->smoke_acc > (c->engine_hp < 30 ? 0.07f : 0.14f)) {
        c->smoke_acc = 0;
        smoke(vadd(hood, v3(frange(-0.2f, 0.2f), 0.1f, 0)), vadd(vmul(c->vel, 0.5f), v3(0, 1.4f, 0)), 0.7f, 1.6f, dark ? 0.65f : 0.5f, dark ? 0.12f : 0.85f);
    }
    if ((c->engine_hp < 22 && !c->engine_dead) || c->fire_time > 0) {
        c->fire_time += dt;
        if (((int)(c->fire_time * 25)) % 2 == 0) fire(vadd(hood, v3(frange(-0.3f, 0.3f), 0.15f, frange(-0.2f, 0.2f))), vadd(vmul(c->vel, 0.4f), v3(0, 1.6f, 0)), 0.9f);
        if (c->fire_time > 14 && !c->engine_dead) { c->engine_dead = 1; c->engine_hp = 0; }
    }
    for (int i = 0; i < 4; i++) if (!c->wheel_on[i] && car_speed(c) > 6 && frand() < 0.5f) {
        V3 wp = vadd(vadd(c->pos, vmul(rgt, i % 2 == 0 ? -0.8f : 0.8f)), vmul(fwd, i < 2 ? 1.2f : -1.2f));
        spark(v3(wp.x, 0.1f, wp.z), vadd(vmul(c->vel, -0.15f), v3(frange(-2, 2), frange(1, 3), frange(-2, 2))));
    }
}

/* ---------------------------------------------------------------- driving */
static void car_step(Car *c, float dt, float steer_target)
{
    V3 fwd = car_fwd(c), rgt = car_right(c);
    float vf = vdot(c->vel, fwd), vl = vdot(c->vel, rgt);
    float top = C_TOP[c->type] * (c->ai ? 0.97f : 1.0f) * (0.55f + 0.45f * power_factor(c)) * (0.9f + 0.1f * c->gearbox_hp / 100);
    float grip = C_GRIP[c->type] * grip_factor(c);
    float speed_factor = clampf(1.0f - fabsf(vf) / (top * 1.6f), 0.38f, 1.0f);
    float steer_in = clampf(steer_target + c->steer_bias, -1, 1);
    c->steer = move_toward(c->steer, steer_in, dt * 5.5f);
    float authority = (!c->wheel_on[0] || !c->wheel_on[1]) ? 0.55f : 1.0f;
    float yaw_rate = c->steer * C_STEER[c->type] * speed_factor * authority * clampf(fabsf(vf) / 6.0f, 0, 1);
    if (vf < -0.5f) yaw_rate = -yaw_rate;
    c->yaw -= yaw_rate * dt;
    if (c->handbrake) { grip *= 0.22f; c->yaw -= c->steer * 0.9f * dt * clampf(fabsf(vf) / 20.0f, 0, 1); }
    if (!c->wheel_on[2] || !c->wheel_on[3]) grip *= 0.7f;
    float accel = 0;
    if (c->throttle > 0 && !c->engine_dead) accel += c->throttle * C_ACCEL[c->type] * power_factor(c) * clampf(1.0f - vf / top, 0, 1);
    if (c->braking > 0) {
        if (vf > 0.8f) accel -= c->braking * C_BRAKE[c->type] * (0.5f + 0.5f * grip_factor(c));
        else accel -= c->braking * C_ACCEL[c->type] * 0.5f * clampf(1.0f + vf / 14.0f, 0, 1);
    }
    if (c->handbrake && vf > 0) accel -= 8;
    float panel_drag = 1.0f + (200.0f - c->hp_front - c->hp_rear) * 0.004f;
    accel -= vf * 0.045f + signf(vf) * vf * vf * 0.0021f * panel_drag;
    float rolling = c->on_grass ? 7.0f : 0.6f; rolling += wheels_lost(c) * 2.2f;
    accel -= signf(vf) * rolling;
    vf += accel * dt;
    if (c->on_grass) vf -= vf * 0.55f * dt;
    vl *= expf(-grip * dt);
    c->slip = fabsf(vl);
    fwd = car_fwd(c); rgt = car_right(c);
    c->vel = vadd(vmul(fwd, vf), vmul(rgt, vl));
    c->pos = vadd(c->pos, vmul(c->vel, dt));
    int g = (int)(fabsf(vf) / (top / 6.0f)) + 1; if (g > 6) g = 6;
    if (vf < -1.0f) g = -1;
    c->gear = g;
    float ratio = 0; if (g > 0) { float lo = (g - 1) * top / 6.0f; ratio = clampf((fabsf(vf) - lo) / (top / 6.0f), 0, 1); }
    float target_rpm = c->engine_dead ? 0 : 1300.0f + ratio * 6200.0f + c->throttle * 500.0f;
    c->rpm = lerpf(c->rpm, target_rpm, clampf(dt * 9, 0, 1));
    c->wheel_spin += vf / 0.43f * dt;
    c->hit_cd = fmaxf(c->hit_cd - dt, 0); c->wall_hit = fmaxf(c->wall_hit - dt, 0); c->dent_budget = fmaxf(c->dent_budget - dt * 14, 0);
    car_damage_effects(c, dt);
    if (car_speed(c) > 8 && c->slip > 3.2f && !c->on_grass) {
        if (frand() < 0.5f) smoke(vadd(vsub(c->pos, vmul(fwd, 1.2f)), vmul(rgt, frange(-0.9f, 0.9f))), v3(frange(-0.5f, 0.5f), 0.5f, frange(-0.5f, 0.5f)), 0.5f, 0.9f, 0.28f, 0.85f);
        for (int s = -1; s <= 1; s += 2) skid_add(vadd(vsub(c->pos, vmul(fwd, 1.25f)), vmul(rgt, 0.85f * s)), c->yaw, fmaxf(car_speed(c) * 0.016f, 0.5f), clampf(c->slip * 0.12f, 0.2f, 0.6f));
    }
    if (c->slip > 4 && damage_on) for (int i = 0; i < 4; i++) c->tire_hp[i] = fmaxf(c->tire_hp[i] - c->slip * 0.08f * dt, 0);
}
static float car_collide_track(Car *c, float dt)
{
    TQ q = track_query(c->pos, c->hint);
    c->hint = q.i; c->progress = q.prog; c->offset = q.off;
    float impact = 0, edge = HALF_W + CURB_W, limit = edge + WALL_GAP - 1.2f;
    c->on_grass = fabsf(q.off) > HALF_W + 0.9f;
    if (fabsf(q.off) > limit) {
        float side = signf(q.off); V3 n = vmul(q.right, -side);
        c->pos = vadd(c->pos, vmul(n, fabsf(q.off) - limit));
        float vn = vdot(c->vel, n);
        if (vn < 0) {
            impact = -vn; c->vel = vmul(vsub(c->vel, vmul(n, vn * 1.35f)), 0.82f);
            car_impact(c, vadd(vsub(c->pos, n), v3(0, 0.4f, 0)), n, impact, 9000);
        } else if (car_speed(c) > 5) {
            if (damage_on && frand() < 0.45f) spark(vadd(vsub(c->pos, n), v3(0, 0.3f, 0)), vadd(v3(frange(-2, 2), frange(1, 4), frange(-2, 2)), vmul(c->vel, 0.2f)));
            if (damage_on) { float sc = 4.0f * dt; if (side > 0) c->hp_right = fmaxf(c->hp_right - sc, 0); else c->hp_left = fmaxf(c->hp_left - sc, 0); }
        }
        c->wall_hit = 0.25f;
    }
    c->pos.y = 0;
    return impact;
}
static float car_bump(Car *a, Car *b)
{
    V3 d = vsub(b->pos, a->pos); d.y = 0; float dist = vlen(d), min_d = 1.9f * 1.9f;
    if (dist >= min_d || dist < 0.001f) return 0;
    V3 n = vmul(d, 1.0f / dist); float push = (min_d - dist) * 0.5f;
    a->pos = vsub(a->pos, vmul(n, push)); b->pos = vadd(b->pos, vmul(n, push));
    float rel = vdot(vsub(b->vel, a->vel), n);
    if (rel < 0) {
        float m1 = C_MASS[a->type], m2 = C_MASS[b->type], j = -rel * 0.6f;
        a->vel = vsub(a->vel, vmul(n, j * (m2 / (m1 + m2)) * 2)); b->vel = vadd(b->vel, vmul(n, j * (m1 / (m1 + m2)) * 2));
        V3 contact = vadd(vadd(a->pos, vmul(n, min_d * 0.5f)), v3(0, 0.4f, 0));
        car_impact(a, contact, vmul(n, -1.0f), -rel, m2); car_impact(b, contact, n, -rel, m1);
        return -rel;
    }
    return 0;
}
static void car_drive_ai(Car *c, float dt, int grid_open)
{
    float sp = car_speed(c), look = clampf(9.0f + sp * 0.45f, 12, 40);
    V3 target = track_ahead(c->hint, look);
    TQ tq = track_query(target, tidx(c->hint + (int)(look / 5.0f)));
    target = vadd(target, vmul(tr[tq.i], c->lane));
    V3 local = vsub(target, c->pos);
    float lx = vdot(local, car_right(c)), lz = vdot(local, car_fwd(c));
    float steer_target = clampf(atan2f(lx, fmaxf(lz, 1.0f)) * 1.8f - c->steer_bias * 0.8f, -1, 1);
    float curve = track_curv_ahead(c->hint, 20.0f + sp * 1.3f);
    float top = C_TOP[c->type] * (0.55f + 0.45f * power_factor(c));
    float corner = sqrtf(clampf(28.0f * c->skill * grip_factor(c), 8, 40) / fmaxf(curve, 0.0005f));
    float want = clampf(corner, 14, top * 0.97f * c->skill);
    if (!grid_open) { c->throttle = 0; c->braking = 0; }
    else { float err = want - vdot(c->vel, car_fwd(c)); c->throttle = clampf(err / 4.0f, 0, 1); c->braking = clampf(-err / 6.0f, 0, 1); }
    c->handbrake = 0;
    car_step(c, dt, steer_target);
    if (!grid_open) c->vel = v3(0, 0, 0);
}
