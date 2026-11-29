/* Silence of Cassiopeia for Barnix: chapter I, the approach (space.gd, ship.gd, parasite.gd, space_world.gd of the original).
 * A third-person flight through an asteroid field and debris towards the station "Cassiopeia-7": newtonian arcade flight,
 * lasers, glowing parasites that wake up and dive at the ship, radio chatter, docking. Included by spacegun.c. */

static Mesh *mesh_ship; static unsigned int tx_hull, tx_rock, tx_plate;
#define S_START v3(0, 30, 2350)
#define DOCK_POINT v3(0, 0, 80)
#define MAXROCK 340
#define MAXPAR 40
#define MAXBOLT 64
#define MAXSPARK 220
typedef struct { V3 p, axis; float r, ang, spin, lump; unsigned int col; int kind; } Rock;      /* kind 0 asteroid, 1 debris, 2 corpse */
typedef struct { V3 p, vel; float hp, phase, speed; int alive, awake, screeched; unsigned int col; float wake; } Para;
typedef struct { V3 p, v; float life; int active; } Bolt;
typedef struct { V3 p, v; float t, life, size; unsigned int col; int active; } Spark;
static Rock rocks[MAXROCK]; static int nrocks;
static Para par[MAXPAR]; static int npar;
static Bolt bolts[MAXBOLT];
static Spark sparks[MAXSPARK];
static struct {
    V3 pos, f, r, u, vel;
    float speed, hull, stick_x, stick_y, ang_p, ang_y, ang_r, fire_cd, shake, since_hurt, thr_vis;
    int boosting, dead, autopilot, controls;
    int gun_side;
} ship;
static V3 cam_pos, cam_f, cam_u, cam_r;                  /* the chase camera */
static V3 cf_s, cu_s;                                      /* smoothed basis the camera follows */
static float sp_t, sp_damage, sp_glitch, sp_dead_t, sp_ring, sp_hint_t, sp_dock_t;
static int sp_flags, sp_docking, sp_dock_ready, sp_done, sp_dock_phase;
static char sp_hint[160], sp_prompt[80], sp_objective[100];
#define SF_R1 1
#define SF_TUT 2
#define SF_STATIC 4
#define SF_CONTACT 8
#define SF_HULL 16
#define SF_REQUEST 32
static int once(int flag) { if (sp_flags & flag) return 0; sp_flags |= flag; return 1; }
static float sp_dock_lights_at = -1;
static V3 dock_start; static V3 dock_f;

static void spark_add(V3 p, V3 v, float life, float size, unsigned int col)
{
    for (int i = 0; i < MAXSPARK; i++) if (!sparks[i].active) { sparks[i] = (Spark){p, v, 0, life, size, col, 1}; return; }
}
static void burst(V3 p, int n, float spd, float size, unsigned int col)
{
    for (int i = 0; i < n; i++) spark_add(p, v3(rndr(-spd, spd), rndr(-spd, spd), rndr(-spd, spd)), rndr(0.4f, 1.1f), size, col);
}
static void rot_pair(V3 *a, V3 *b, float ang)        /* rotates the pair (a, b) in its own plane */
{
    float c = cosf(ang), s = sinf(ang);
    V3 na = vadd(vmul(*a, c), vmul(*b, s)), nb = vsub(vmul(*b, c), vmul(*a, s));
    *a = na; *b = nb;
}
static void ortho(V3 *f, V3 *r, V3 *u)
{
    *f = vnorm(*f); *r = vnorm(vcross(*f, *u)); *u = vcross(*r, *f);
}
static void ship_damage(float amount)
{
    if (ship.dead) return;
    ship.hull = maxf_(ship.hull - amount, 0); ship.since_hurt = 0; ship.shake = minf_(ship.shake + amount * 0.06f, 1.5f);
    sp_damage = 1; sfx(SD_HURT, 100);
    if (ship.hull <= 0) {
        ship.dead = 1; ship.controls = 0; sp_dead_t = 0; sfx(SD_BOOM, 127);
        burst(ship.pos, 60, 30, 1.6f, 0xffa040); burst(ship.pos, 30, 12, 2.4f, 0xffe090);
        subs_clear();
    }
}

/* ---------------------------------------------------------------- the world */
static V3 ring_pos(int seg, float rr) { float a = 2 * PI_F * seg / 24.0f + sp_ring; return v3(cosf(a) * rr, sinf(a) * rr, 0); }
static void space_init(void)
{
    rng_state = 77; nrocks = 0; npar = 0;
    memset(bolts, 0, sizeof(bolts)); memset(sparks, 0, sizeof(sparks)); memset(par, 0, sizeof(par));
    static const unsigned int rcols[4] = {0x7a736a, 0x655f58, 0x8a7f72, 0x58534e};
    for (int i = 0; i < 240; i++) {
        Rock *r = &rocks[nrocks++];
        r->p = v3(rndr(-450, 450), rndr(-280, 280), 1250 + rndr(-780, 780));
        r->r = rndr(6, 34); r->col = rcols[rnd() & 3]; r->kind = 0; r->lump = rndr(0.6f, 1.0f);
    }
    for (int i = 0; i < 40; i++) {
        Rock *r = &rocks[nrocks++];
        r->p = v3(rndr(-600, 600), rndr(-320, 320), 430 + rndr(-120, 120));
        r->r = rndr(8, 30); r->col = rcols[rnd() & 3]; r->kind = 0; r->lump = rndr(0.6f, 1.0f);
    }
    for (int i = 0; i < 45; i++) {
        Rock *r = &rocks[nrocks++];
        r->p = v3(rndr(-260, 260), rndr(-160, 160), 330 + rndr(-200, 200));
        r->r = rndr(1.2f, 4.5f); r->col = 0x6a7078; r->kind = 1; r->lump = rndr(0.4f, 1.0f);
    }
    for (int i = 0; i < 7; i++) {
        Rock *r = &rocks[nrocks++];
        r->p = v3(rndr(-60, 60), rndr(-40, 40), rndr(120, 520)); r->r = 1.1f; r->col = 0xe8e8f0; r->kind = 2; r->lump = 1;
    }
    for (int i = 0; i < nrocks; i++) {
        rocks[i].axis = vnorm(v3(rndr(-1, 1), rndr(-1, 1), rndr(-1, 1))); rocks[i].ang = rndr(0, 6.28f);
        rocks[i].spin = rndr(-0.25f, 0.25f) * (rocks[i].kind ? 3.0f : 1.0f);
    }
    static const unsigned int pcols[3] = {0x40ffb0, 0x8090ff, 0xffa040};
    int n1 = (int)(18 * diff_parasite_count()), n2 = (int)(10 * diff_parasite_count());
    for (int i = 0; i < n1 + n2 && npar < MAXPAR; i++) {
        Para *p = &par[npar++];
        if (i < n1) { p->p = v3(rndr(-260, 260), rndr(-160, 160), rndr(600, 1900)); p->wake = 300; }
        else { p->p = v3(rndr(-200, 200), rndr(-150, 150), rndr(150, 450)); p->wake = 220; }
        p->alive = 1; p->hp = 3; p->phase = rndr(0, 6.28f); p->col = pcols[rnd() % 3];
    }
    ship.pos = S_START; ship.f = vnorm(vsub(v3(0, 0, 0), ship.pos)); ship.u = v3(0, 1, 0); ortho(&ship.f, &ship.r, &ship.u);
    ship.speed = 25; ship.hull = 100; ship.vel = vmul(ship.f, 25); ship.dead = 0; ship.autopilot = 0; ship.controls = 1; ship.boosting = 0;
    ship.stick_x = ship.stick_y = ship.ang_p = ship.ang_y = ship.ang_r = 0; ship.shake = 0; ship.since_hurt = 99; ship.thr_vis = 0.3f;
    cf_s = ship.f; cu_s = ship.u;
    sp_t = 0; sp_damage = 0; sp_glitch = 0; sp_dead_t = -1; sp_flags = 0; sp_docking = 0; sp_dock_ready = 0; sp_done = 0; sp_ring = 0; sp_hint[0] = 0; sp_prompt[0] = 0;
    sp_dock_lights_at = -1; sp_dock_phase = 0; sp_hint_t = 0;
    loops_stop();
    msg(sp_objective, sizeof(sp_objective), "Долетите до станции \"Кассиопея-7\"");
    subs_clear();
}

/* ---------------------------------------------------------------- update */
static int rock_hit_sphere(V3 p, float r, V3 *normal)
{
    for (int i = 0; i < nrocks; i++) {
        if (rocks[i].kind == 2) continue;
        V3 d = vsub(p, rocks[i].p);
        if (absf_(d.z) > 120 || absf_(d.x) > 120 || absf_(d.y) > 120) continue;
        float rr = rocks[i].r * 0.85f + r, l = vlen(d);
        if (l < rr) { *normal = l > 1e-4f ? vmul(d, 1 / l) : v3(0, 1, 0); return i; }
    }
    return -1;
}
static void space_update(float dt, int k_fire, int k_fwd, int k_back, int k_roll_l, int k_roll_r, int k_boost, int k_e, int mdx, int mdy)
{
    sp_t += dt; sp_ring += dt * 0.03f;
    loop_tick(0, "ambient_space", 60); if (!ship.dead) loop_tick(1, "engine", (int)(30 + 60 * clampf(absf_(ship.speed) / 120.0f, 0, 1)));
    for (int i = 0; i < MAXSPARK; i++) if (sparks[i].active) { Spark *s = &sparks[i]; s->t += dt; s->p = vadd(s->p, vmul(s->v, dt)); if (s->t > s->life) s->active = 0; }
    ship.shake = maxf_(ship.shake - dt * 2, 0);
    sp_damage = maxf_(sp_damage - dt * 1.5f, 0); sp_glitch = maxf_(sp_glitch - dt * 0.3f, 0);
    if (sp_hint_t > 0) sp_hint_t -= dt;
    for (int i = 0; i < nrocks; i++) rocks[i].ang += rocks[i].spin * dt;
    if (ship.dead) {
        sp_dead_t += dt;
        if (sp_dead_t > 3.5f) space_init();
        return;
    }
    /* flight */
    if (ship.controls && !ship.autopilot) {
        ship.stick_x += mdx * 0.0035f; ship.stick_y += mdy * 0.0035f;
        float l = sqrtf(ship.stick_x * ship.stick_x + ship.stick_y * ship.stick_y);
        if (l > 1) { ship.stick_x /= l; ship.stick_y /= l; }
        float dec = expf(-1.2f * dt); ship.stick_x *= dec; ship.stick_y *= dec;
        float sx = l > 0.04f ? ship.stick_x : 0, sy = l > 0.04f ? ship.stick_y : 0;
        float tp = -sy * 1.5f, ty = sx * 1.5f, tr = (k_roll_l - k_roll_r) * 1.6f, k = 1 - expf(-8 * dt);
        ship.ang_p += (tp - ship.ang_p) * k; ship.ang_y += (ty - ship.ang_y) * k; ship.ang_r += (tr - ship.ang_r) * k;
        ship.boosting = k_boost;
        float top = ship.boosting ? 190.0f : 95.0f;
        if (k_fwd) ship.speed = movef(ship.speed, top, 35 * (ship.boosting ? 2 : 1) * dt);
        else if (k_back) ship.speed = movef(ship.speed, -12, 35 * 1.3f * dt);
        else if (ship.speed > 95) ship.speed = movef(ship.speed, 95, 35 * dt);
        ship.fire_cd -= dt;
        if (k_fire && ship.fire_cd <= 0) {
            ship.fire_cd = 0.11f; ship.gun_side ^= 1;
            V3 org = vadd(vadd(ship.pos, vmul(ship.r, ship.gun_side ? 2.3f : -2.3f)), vadd(vmul(ship.u, -0.35f), vmul(ship.f, 2.0f)));
            for (int i = 0; i < MAXBOLT; i++) if (!bolts[i].active) { bolts[i] = (Bolt){org, vadd(vmul(ship.f, 700), ship.vel), 1.8f, 1}; break; }
            sfx(SD_LASER, 50);
        }
    } else if (!ship.autopilot) { float k = 1 - expf(-3 * dt); ship.ang_p -= ship.ang_p * k; ship.ang_y -= ship.ang_y * k; ship.ang_r -= ship.ang_r * k; }
    if (!ship.autopilot) {
        rot_pair(&ship.f, &ship.u, ship.ang_p * dt);        /* pitch */
        rot_pair(&ship.f, &ship.r, ship.ang_y * dt);        /* yaw */
        rot_pair(&ship.r, &ship.u, ship.ang_r * dt);        /* roll */
        ortho(&ship.f, &ship.r, &ship.u);
        V3 desired = vmul(ship.f, ship.speed);
        ship.vel = vlerp(ship.vel, desired, 1 - expf(-1.6f * dt));
        V3 np = vadd(ship.pos, vmul(ship.vel, dt)), n;
        int hit_i = rock_hit_sphere(np, 2.6f, &n);
        V3 hub_n = vsub(np, v3(0, 0, 0)); float hubl = vlen(hub_n);
        if (hit_i < 0 && hubl < 44) { n = vmul(hub_n, 1 / hubl); hit_i = -2; }
        for (int s = 0; s < 24 && hit_i == -1; s++) { V3 d = vsub(np, ring_pos(s, 150)); if (vlen(d) < 14) { n = vnorm(d); hit_i = -3; } }
        if (hit_i != -1) {
            float impact = -vdot(ship.vel, n);
            ship.vel = vmul(vsub(ship.vel, vmul(n, 2 * vdot(ship.vel, n))), 0.35f);
            ship.speed *= 0.25f; np = vadd(ship.pos, vmul(n, 0.4f));
            if (impact > 6) { ship_damage(impact * 0.45f * diff_parasite_damage()); sfx(SD_BOOM, 70); burst(np, 14, 10, 0.6f, 0xffc070); }
        }
        ship.pos = np;
        float thr = clampf(absf_(ship.speed) / 95.0f, 0, 1.6f);
        ship.thr_vis += (thr - ship.thr_vis) * (1 - expf(-5 * dt));
        ship.since_hurt += dt;
        if (ship.since_hurt > 4 && ship.hull < 100) ship.hull = minf_(ship.hull + diff_regen() * 0.5f * dt, 100);
        if (ship.thr_vis > 0.5f && rndf() < 0.7f) spark_add(vadd(ship.pos, vmul(ship.f, -6.5f)), vadd(vmul(ship.f, -8), v3(rndr(-1, 1), rndr(-1, 1), rndr(-1, 1))), 0.35f, 0.6f, ship.boosting ? 0xa0d0ff : 0x70a0ff);
    }
    /* bolts */
    for (int i = 0; i < MAXBOLT; i++) if (bolts[i].active) {
        Bolt *b = &bolts[i];
        b->life -= dt; if (b->life <= 0) { b->active = 0; continue; }
        V3 from = b->p, to = vadd(from, vmul(b->v, dt)), seg = vsub(to, from);
        float segl = vlen(seg); V3 dir = vmul(seg, segl > 0 ? 1 / segl : 0);
        int hit_any = 0;
        for (int j = 0; j < npar && !hit_any; j++) if (par[j].alive) {                 /* a ray against each parasite */
            V3 d = vsub(par[j].p, from); float t = clampf(vdot(d, dir), 0, segl);
            if (vlen(vsub(par[j].p, vadd(from, vmul(dir, t)))) < 3.4f) {
                par[j].hp -= 1; par[j].awake = 1; hit_any = 1; burst(vadd(from, vmul(dir, t)), 6, 8, 0.5f, par[j].col);
                if (par[j].hp <= 0) { par[j].alive = 0; burst(par[j].p, 26, 14, 1.0f, par[j].col); sfx(SD_SQUELCH, 90); }
            }
        }
        for (int j = 0; j < nrocks && !hit_any; j++) {
            if (rocks[j].kind == 2) continue;
            V3 d = vsub(rocks[j].p, from); float t = clampf(vdot(d, dir), 0, segl);
            if (vlen(vsub(rocks[j].p, vadd(from, vmul(dir, t)))) < rocks[j].r * 0.85f) { hit_any = 1; burst(vadd(from, vmul(dir, t)), 5, 9, 0.5f, 0xffa050); }
        }
        if (hit_any) { b->active = 0; continue; }
        b->p = to;
    }
    /* parasites */
    for (int i = 0; i < npar; i++) {
        Para *p = &par[i]; if (!p->alive) continue;
        float tt = sp_t + p->phase;
        V3 to = vsub(ship.pos, p->p); float dist = vlen(to);
        if (!p->awake && dist < p->wake) p->awake = 1;
        if (p->awake) {
            if (!p->screeched && dist < 160) { p->screeched = 1; sfx(SD_SCREECH, 80); }
            p->speed = movef(p->speed, 52 * diff_monster_speed(), 18 * dt);
            V3 lead = vmul(ship.vel, clampf(dist / 120.0f, 0, 1.5f));
            V3 desired = vmul(vnorm(vadd(to, lead)), p->speed);
            p->vel = vlerp(p->vel, desired, 1 - expf(-1.4f * dt));
            if (dist < 7) {
                ship_damage(14 * diff_parasite_damage()); p->alive = 0; burst(p->p, 22, 12, 0.9f, p->col); sfx(SD_SQUELCH, 100);
                continue;
            }
        } else p->vel = v3(sinf(tt * 0.3f) * 2, sinf(tt * 0.5f) * 1.2f, cosf(tt * 0.27f) * 2);
        p->p = vadd(p->p, vmul(p->vel, dt));
    }
    /* the script of the original */
    float z = ship.pos.z;
    if (sp_t > 2 && once(SF_R1)) { say(L_CER1, 0); say(L_RYAB1, 0.6f); say(L_PIL1, 0.4f); say(L_CER2, 0.8f); }
    if (sp_t > 3 && once(SF_TUT)) { msg(sp_hint, sizeof(sp_hint), "Мышь - курс  |  W / S - тяга  |  Shift - форсаж  |  A / D - крен  |  ЛКМ - лазеры"); sp_hint_t = 14; }
    if (z < 1750 && sp_t > 26 && once(SF_STATIC)) { sp_glitch = 1; subs_clear(); say(L_UNK1, 0); say(L_RYAB2, 0.8f); sfx(SD_STING, 60); }
    if (!(sp_flags & SF_CONTACT)) for (int i = 0; i < npar; i++) if (par[i].alive && par[i].awake) {
        sp_flags |= SF_CONTACT; sfx(SD_STING, 90); subs_clear(); say(L_PIL_CONTACT, 0); say(L_RYAB3, 0.2f); say(L_CER3, 3); break;
    }
    if (ship.hull < 30 && once(SF_HULL)) { subs_clear(); say(L_HULL, 0); }
    if (z < 650 && once(SF_REQUEST)) { say(L_PIL2, 0); sp_dock_lights_at = sp_t + 7; }
    if (sp_dock_lights_at > 0 && sp_t >= sp_dock_lights_at) {
        sp_dock_lights_at = -1; sp_dock_ready = 1; sfx(SD_BEEP, 60); say(L_PIL3, 0); say(L_RYAB4, 0.4f);
        msg(sp_objective, sizeof(sp_objective), "Подлетите к стыковочному узлу (зелёные огни)");
    }
    sp_prompt[0] = 0;
    if (sp_dock_ready && !sp_docking) {
        float d = vlen(vsub(ship.pos, DOCK_POINT)), spd = vlen(ship.vel);
        if (d < 110) {
            if (spd > 45) msg(sp_prompt, sizeof(sp_prompt), "Сбросьте скорость для стыковки");
            else {
                msg(sp_prompt, sizeof(sp_prompt), "[E]  Начать стыковку");
                if (k_e) { sp_docking = 1; ship.autopilot = 1; ship.controls = 0; dock_start = ship.pos; dock_f = ship.f; sp_dock_t = 0; sp_dock_phase = 0; sp_objective[0] = 0; subs_clear(); sp_prompt[0] = 0;
                    for (int i = 0; i < npar; i++) par[i].alive = 0; }
            }
        }
    }
    if (sp_docking) {                                      /* autopilot: align with the axis, then slide into the tube */
        sp_dock_t += dt;
        V3 f0 = v3(0, 0, -1);
        if (sp_dock_phase == 0) {
            float u = clampf(sp_dock_t / 5.0f, 0, 1); u = u * u * (3 - 2 * u);
            ship.pos = vlerp(dock_start, v3(0, 0, 90), u);
            ship.f = vnorm(vlerp(dock_f, f0, u)); ship.u = v3(0, 1, 0); ortho(&ship.f, &ship.r, &ship.u);
            ship.speed = movef(ship.speed, 6, 10 * dt);
            if (sp_dock_t >= 5) { sp_dock_phase = 1; sp_dock_t = 0; say(L_DOCK1, 0); }
        } else if (sp_dock_phase == 1) {
            float u = clampf(sp_dock_t / 5.0f, 0, 1); u = u * u * (3 - 2 * u);
            ship.pos = vlerp(v3(0, 0, 90), v3(0, 0, 54), u);
            if (sp_dock_t >= 5) { sp_dock_phase = 2; sp_dock_t = 0; ship.shake = 1.2f; sfx(SD_DOOR, 120); say(L_DOCK2, 0); }
        } else if (sp_dock_t > 5.5f) sp_done = 1;
        ship.vel = v3(0, 0, 0);
    }
    /* the chase camera */
    if (!sp_docking) {
        float k = 1 - expf(-7 * dt);
        cf_s = vnorm(vlerp(cf_s, ship.f, k)); cu_s = vlerp(cu_s, ship.u, k);
        cam_f = cf_s; cam_u = cu_s; ortho(&cam_f, &cam_r, &cam_u);
        float back = 15.5f + clampf(ship.speed, 0, 200) * 0.025f;
        V3 sh = v3(rndr(-1, 1), rndr(-1, 1), 0); sh = vmul(sh, ship.shake * 0.6f + (ship.boosting ? 0.06f : 0));
        cam_pos = vadd(vadd(vadd(ship.pos, vmul(cam_f, -back)), vmul(cam_u, 3.8f)), vadd(vmul(cam_r, sh.x), vmul(cam_u, sh.y)));
        V3 look = vadd(vadd(ship.pos, vmul(cam_u, 2.0f)), vmul(cam_f, 30));
        V3 fw = vnorm(vsub(look, cam_pos)); cam_r = vnorm(vcross(fw, cam_u)); cam_u = vcross(cam_r, fw); cam_f = fw;
    } else {
        cam_pos = sp_dock_phase == 0 ? vadd(ship.pos, v3(28, 12, 30)) : vlerp(v3(28, 12, 120), v3(22, 9, 78), clampf(sp_dock_t / 5.0f, 0, 1));
        if (sp_dock_phase == 0) cam_pos = vadd(dock_start, v3(28, 12, 30));
        V3 fw = vnorm(vsub(ship.pos, cam_pos)); cam_f = fw; cam_r = vnorm(vcross(fw, v3(0, 1, 0))); cam_u = vcross(cam_r, fw);
    }
}

/* ---------------------------------------------------------------- drawing */
static float cam_dist_to(V3 p) { return vlen(vsub(p, cam_pos)); }
static int in_front(V3 p, float margin) { return vdot(vsub(p, cam_pos), cam_f) > -margin; }
static void rock_draw(const Rock *r)
{
    float s = r->r;
    if (tx_rock && r->kind == 0) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_rock); sg_uv = 0.09f; }
    glPushMatrix(); glTranslatef(r->p.x, r->p.y, r->p.z); glRotatef(r->ang * 57.2958f, r->axis.x, r->axis.y, r->axis.z);
    glBegin(GL_QUADS);
    float cr = (r->col >> 16 & 255) / 255.0f, cg = (r->col >> 8 & 255) / 255.0f, cb = (r->col & 255) / 255.0f;
    if (r->kind == 0) {
        sg_box(-s * 0.8f, -s * 0.7f, -s * 0.75f, s * 0.8f, s * 0.7f, s * 0.75f, cr, cg, cb);
        sg_box(-s * 0.55f, -s * 0.95f * r->lump, -s * 0.5f, s * 0.9f, s * 0.5f, s * 0.6f, cr * 0.9f, cg * 0.9f, cb * 0.9f);
        sg_box(-s * 0.9f, -s * 0.3f, -s * 0.2f, s * 0.35f, s * 0.9f, s * 0.8f, cr * 1.1f, cg * 1.1f, cb * 1.1f);
    } else if (r->kind == 1) {
        sg_box(-s, -s * 0.2f, -s * 0.6f, s, s * 0.2f, s * 0.6f, cr, cg, cb); sg_box(-s * 0.2f, -s * r->lump, -s * 0.9f, s * 0.2f, s * 0.3f, s * 0.9f, cr * 0.8f, cg * 0.8f, cb * 0.9f);
    } else {
        sg_box(-0.3f, -0.8f, -0.2f, 0.3f, 0.5f, 0.2f, 0.9f, 0.9f, 0.95f); sg_box(-0.2f, 0.5f, -0.2f, 0.2f, 0.9f, 0.2f, 0.85f, 0.7f, 0.5f);
        sg_box(-0.7f, 0.0f, -0.12f, -0.3f, 0.35f, 0.12f, 0.9f, 0.9f, 0.95f); sg_box(0.3f, -0.4f, -0.12f, 0.7f, -0.05f, 0.12f, 0.9f, 0.9f, 0.95f);
    }
    glEnd(); glPopMatrix(); glDisable(GL_TEXTURE_2D); sg_uv = 0.25f;
}
static void ribbon(V3 a, V3 b, float w, float r, float g, float bl)    /* a quad facing the camera along a segment */
{
    V3 d = vsub(b, a), mid = vmul(vadd(a, b), 0.5f), side = vnorm(vcross(d, vsub(mid, cam_pos)));
    side = vmul(side, w);
    glColor3f(r, g, bl);
    sg_quad(a.x - side.x, a.y - side.y, a.z - side.z, a.x + side.x, a.y + side.y, a.z + side.z, b.x + side.x, b.y + side.y, b.z + side.z, b.x - side.x, b.y - side.y, b.z - side.z);
}
static void draw_station(void)
{
    if (tx_hull) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_hull); }
    sg_uv = 0.06f;
    glBegin(GL_QUADS);
    /* the hub: a stack of boxes, the lit windows face the ring */
    sg_box(-34, -34, -40, 34, 34, 40, 0.5f, 0.52f, 0.56f);
    sg_box(-26, -26, 40, 26, 26, 52, 0.42f, 0.44f, 0.5f);
    sg_box(-14, -14, 52, 14, 14, 56, 0.38f, 0.4f, 0.46f);
    sg_box(-8, -60, -8, 8, 60, 8, 0.45f, 0.46f, 0.5f); sg_box(-60, -8, -8, 60, 8, 8, 0.45f, 0.46f, 0.5f);
    for (int k = 0; k < 6; k++) { float a = -30 + k * 12; sg_box(a - 2, 34, -6, a + 2, 35, 6, 1.0f, 0.85f, 0.4f); sg_box(a - 2, -35, -6, a + 2, -34, 6, 1.0f, 0.85f, 0.4f); }
    /* the dock tube along +Z with its rails */
    sg_box(-10, -10, 56, -8, 10, 112, 0.4f, 0.42f, 0.46f); sg_box(8, -10, 56, 10, 10, 112, 0.4f, 0.42f, 0.46f);
    sg_box(-10, 8, 56, 10, 10, 112, 0.4f, 0.42f, 0.46f); sg_box(-10, -10, 56, 10, -8, 112, 0.4f, 0.42f, 0.46f);
    glEnd();
    /* the spinning ring of 24 segments with the spokes */
    for (int s = 0; s < 24; s++) {
        V3 p = ring_pos(s, 150); float a = 2 * PI_F * s / 24.0f + sp_ring;
        glPushMatrix(); glTranslatef(p.x, p.y, 0); glRotatef(a * 57.2958f, 0, 0, 1); glBegin(GL_QUADS);
        sg_box(-4, -17, -16, 4, 17, 16, 0.52f, 0.54f, 0.58f);
        sg_box(-4.2f, -6, -3, -3.8f, 6, 3, s % 3 ? 0.9f : 0.3f, s % 3 ? 0.8f : 0.3f, 0.5f);
        glEnd(); glPopMatrix();
    }
    glBegin(GL_QUADS);
    for (int k = 0; k < 4; k++) {
        float a = k * PI_F / 2 + sp_ring;
        V3 e = v3(cosf(a) * 134, sinf(a) * 134, 0), s0 = v3(cosf(a) * 36, sinf(a) * 36, 0);
        V3 d = vsub(e, s0), side = vmul(vnorm(vcross(d, v3(0, 0, 1))), 3.0f);
        glColor3f(0.4f, 0.42f, 0.47f); sg_quad(s0.x - side.x, s0.y - side.y, -3, s0.x + side.x, s0.y + side.y, -3, e.x + side.x, e.y + side.y, -3, e.x - side.x, e.y - side.y, -3);
        sg_quad(s0.x - side.x, s0.y - side.y, 3, e.x - side.x, e.y - side.y, 3, e.x + side.x, e.y + side.y, 3, s0.x + side.x, s0.y + side.y, 3);
    }
    glEnd();
    glDisable(GL_TEXTURE_2D); sg_uv = 0.25f;
    /* the dock lights: green running lights along the approach once they come on */
    glBegin(GL_QUADS);
    for (int k = 0; k < 8; k++) {
        float z = 60 + k * 22; int on = sp_dock_ready && ((int)(sp_t * 6) % 8 != k);
        float g = on ? 1.0f : 0.25f;
        for (int sgn = -1; sgn <= 1; sgn += 2) { sg_box(sgn * 11.0f - 0.6f, -0.6f, z, sgn * 11.0f + 0.6f, 0.6f, z + 1.2f, sp_dock_ready ? 0.2f : 0.15f, g * (sp_dock_ready ? 1 : 0.3f), 0.25f); }
    }
    glEnd();
}
static void ship_light(float x, float y, float z, float nx, float ny, float nz, float *rgb)
{
    (void)x; (void)y; (void)z;
    float d = nx * 0.45f + ny * 0.7f + nz * -0.4f; float k = 0.32f + (d > 0 ? d : 0) * 0.75f;
    rgb[0] = k; rgb[1] = k; rgb[2] = k * 1.05f;
}
static void draw_ship_model(void)
{
    if (mesh_ship) {
        float m[12] = {ship.r.x, ship.u.x, -ship.f.x, ship.pos.x, ship.r.y, ship.u.y, -ship.f.y, ship.pos.y, ship.r.z, ship.u.z, -ship.f.z, ship.pos.z};
        mesh_light_fn = ship_light; mesh_draw(mesh_ship, m, -1, 0); mesh_light_fn = 0;
        glBegin(GL_QUADS);                                                       /* the engine flames stay procedural */
        float fl = 0.5f + ship.thr_vis * 1.2f; V3 e0 = vadd(vadd(ship.pos, vmul(ship.f, -6.2f)), vmul(ship.r, -1.55f)), e1 = vadd(vadd(ship.pos, vmul(ship.f, -6.2f)), vmul(ship.r, 1.55f)), e2 = vadd(ship.pos, vmul(ship.f, -5.8f));
        ribbon(e0, vadd(e0, vmul(ship.f, -fl * 2.5f)), 0.35f, 0.4f, 0.65f, 1.0f); ribbon(e1, vadd(e1, vmul(ship.f, -fl * 2.5f)), 0.35f, 0.4f, 0.65f, 1.0f); ribbon(e2, vadd(e2, vmul(ship.f, -fl * 2.8f)), 0.4f, 0.5f, 0.75f, 1.0f);
        glEnd();
        return;
    }
    glPushMatrix();
    float m[16] = {ship.r.x, ship.r.y, ship.r.z, 0, ship.u.x, ship.u.y, ship.u.z, 0, -ship.f.x, -ship.f.y, -ship.f.z, 0, ship.pos.x, ship.pos.y, ship.pos.z, 1};
    glMultMatrixf(m);
    glBegin(GL_QUADS);
    sg_box(-1.4f, -0.7f, -5.5f, 1.4f, 0.9f, 5.0f, 0.78f, 0.8f, 0.84f);               /* fuselage */
    sg_box(-0.9f, 0.9f, -3.5f, 0.9f, 1.5f, -0.2f, 0.25f, 0.45f, 0.65f);               /* cockpit glass */
    sg_box(-5.2f, -0.2f, 0.0f, -1.4f, 0.15f, 4.2f, 0.62f, 0.66f, 0.72f); sg_box(1.4f, -0.2f, 0.0f, 5.2f, 0.15f, 4.2f, 0.62f, 0.66f, 0.72f);   /* wings */
    sg_box(-5.4f, -0.3f, -0.6f, -4.9f, 0.3f, 3.0f, 0.8f, 0.3f, 0.2f); sg_box(4.9f, -0.3f, -0.6f, 5.4f, 0.3f, 3.0f, 0.8f, 0.3f, 0.2f);
    sg_box(-1.9f, -0.5f, 2.5f, -1.2f, 0.5f, 6.0f, 0.5f, 0.52f, 0.58f); sg_box(1.2f, -0.5f, 2.5f, 1.9f, 0.5f, 6.0f, 0.5f, 0.52f, 0.58f);   /* engines */
    float fl = 0.5f + ship.thr_vis * 1.2f;
    sg_box(-1.7f, -0.25f, 6.0f, -1.4f, 0.25f, 6.0f + fl * 2.5f, 0.4f, 0.65f, 1.0f); sg_box(1.4f, -0.25f, 6.0f, 1.7f, 0.25f, 6.0f + fl * 2.5f, 0.4f, 0.65f, 1.0f);
    glEnd(); glPopMatrix();
}
static void draw_parasite(const Para *p)
{
    float tt = sp_t + p->phase, r = (p->col >> 16 & 255) / 255.0f, g = (p->col >> 8 & 255) / 255.0f, b = (p->col & 255) / 255.0f;
    V3 up = p->awake && vlen(p->vel) > 1 ? vnorm(p->vel) : v3(sinf(p->phase) * 0.3f, 1, cosf(p->phase) * 0.3f); up = vnorm(up);
    V3 rr = vnorm(vcross(up, absf_(up.x) < 0.9f ? v3(1, 0, 0) : v3(0, 0, 1))); V3 ff = vcross(rr, up);
    float m[16] = {rr.x, rr.y, rr.z, 0, up.x, up.y, up.z, 0, ff.x, ff.y, ff.z, 0, p->p.x, p->p.y, p->p.z, 1};
    glPushMatrix(); glMultMatrixf(m); glBegin(GL_QUADS);
    float pulse = 0.8f + 0.2f * sinf(tt * (p->awake ? 12 : 3));
    sg_box(-2.6f, 0, -2.6f, 2.6f, 1.4f, 2.6f, r * 0.7f * pulse, g * 0.7f * pulse, b * 0.7f * pulse);
    sg_box(-1.9f, 1.4f, -1.9f, 1.9f, 2.4f, 1.9f, r * 0.8f * pulse, g * 0.8f * pulse, b * 0.8f * pulse);
    sg_box(-0.8f, 2.4f, -0.8f, 0.8f, 3.0f, 0.8f, r, g, b);
    sg_box(-0.9f, 0.3f, -0.9f, 0.9f, 1.4f, 0.9f, 1, 1, 1);
    for (int i = 0; i < 7; i++) {
        float a = 6.2832f * i / 7.0f, sw = sinf(tt * 1.7f + i) * 0.8f, len = 7 + (i % 3) * 2;
        sg_box(cosf(a) * 1.8f - 0.12f + sw * 0.4f, -len, sinf(a) * 1.8f - 0.12f, cosf(a) * 1.8f + 0.12f + sw * 0.4f, 0, sinf(a) * 1.8f + 0.12f, r * 0.6f, g * 0.6f, b * 0.6f);
    }
    glEnd(); glPopMatrix();
}
static void draw_planet(void)
{
    /* a gas giant: banded lat-long sphere far away, and the sun as a bright quad */
    V3 c = v3(-5200, -2600, -9500); float R = 3300;
    glBegin(GL_QUADS);
    for (int j = 0; j < 14; j++) for (int i = 0; i < 24; i++) {
        float la0 = PI_F * (j / 14.0f - 0.5f), la1 = PI_F * ((j + 1) / 14.0f - 0.5f), lo0 = 2 * PI_F * i / 24.0f, lo1 = 2 * PI_F * (i + 1) / 24.0f;
        float band = 0.5f + 0.5f * sinf((la0 + 0.3f) * 9);
        float shade = clampf(0.35f + 0.65f * (cosf(lo0 + 0.6f) * cosf(la0) * 0.5f + 0.5f), 0.1f, 1.0f);
        glColor3f((0.85f - band * 0.3f) * shade, (0.6f - band * 0.15f) * shade, (0.35f + band * 0.15f) * shade);
        sg_quad(c.x + R * cosf(la0) * cosf(lo0), c.y + R * sinf(la0), c.z + R * cosf(la0) * sinf(lo0), c.x + R * cosf(la0) * cosf(lo1), c.y + R * sinf(la0), c.z + R * cosf(la0) * sinf(lo1),
                c.x + R * cosf(la1) * cosf(lo1), c.y + R * sinf(la1), c.z + R * cosf(la1) * sinf(lo1), c.x + R * cosf(la1) * cosf(lo0), c.y + R * sinf(la1), c.z + R * cosf(la1) * sinf(lo0));
    }
    glEnd();
}
static void draw_space(BgxCanvas *screen, float scale_t)
{
    (void)scale_t;
    glClearColor(0.01f, 0.012f, 0.025f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(70 + clampf(vlen(ship.vel) - 60, 0, 150) * 0.1f, (double)view_w / view_h, 0.5, 30000);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    gluLookAt(cam_pos.x, cam_pos.y, cam_pos.z, cam_pos.x + cam_f.x, cam_pos.y + cam_f.y, cam_pos.z + cam_f.z, cam_u.x, cam_u.y, cam_u.z);
    /* stars: a fixed field around the camera */
    glPointSize(2);
    glBegin(GL_POINTS);
    unsigned int s = 12345;
    for (int i = 0; i < 260; i++) {
        s = s * 1664525u + 1013904223u; float a = (s >> 8 & 0xffff) / 65536.0f * 6.2832f; s = s * 1664525u + 1013904223u; float b = ((s >> 8 & 0xffff) / 65536.0f - 0.5f) * 3.0f;
        float k = 0.5f + (i % 5) * 0.12f; glColor3f(k, k, k * 1.1f);
        glVertex3f(cam_pos.x + cosf(a) * 9000 * cosf(b), cam_pos.y + sinf(b) * 9000, cam_pos.z + sinf(a) * 9000 * cosf(b));
    }
    glEnd();
    draw_planet();
    glBegin(GL_QUADS); glColor3f(1, 0.97f, 0.85f);                                   /* the sun */
    { V3 sc = v3(6000, 2500, -12000); sg_quad(sc.x - 500, sc.y - 500, sc.z, sc.x + 500, sc.y - 500, sc.z, sc.x + 500, sc.y + 500, sc.z, sc.x - 500, sc.y + 500, sc.z); }
    glEnd();
    draw_station();
    for (int i = 0; i < nrocks; i++) {
        float d = cam_dist_to(rocks[i].p), lim = rocks[i].kind == 0 ? 1100 + rocks[i].r * 25 : rocks[i].kind == 1 ? 380 : 260;
        if (d > lim || !in_front(rocks[i].p, rocks[i].r + 6)) continue;
        rock_draw(&rocks[i]);
    }
    for (int i = 0; i < npar; i++) if (par[i].alive && cam_dist_to(par[i].p) < 900 && in_front(par[i].p, 12)) draw_parasite(&par[i]);
    if (!ship.dead) draw_ship_model();
    glBegin(GL_QUADS);
    for (int i = 0; i < MAXBOLT; i++) if (bolts[i].active) ribbon(bolts[i].p, vadd(bolts[i].p, vmul(vnorm(bolts[i].v), -7)), 0.18f, 1.0f, 0.55f, 0.2f);
    for (int i = 0; i < MAXSPARK; i++) if (sparks[i].active) {
        Spark *sp = &sparks[i]; float k = 1 - sp->t / sp->life, z = sp->size * (0.3f + k);
        float r = (sp->col >> 16 & 255) / 255.0f, g = (sp->col >> 8 & 255) / 255.0f, b = (sp->col & 255) / 255.0f;
        sg_box(sp->p.x - z, sp->p.y - z, sp->p.z - z, sp->p.x + z, sp->p.y + z, sp->p.z + z, r * (0.4f + k), g * (0.4f + k), b * (0.4f + k));
    }
    glEnd();
    glFinish();
    (void)screen;
}
static int project(V3 p, int *sx, int *sy)
{
    V3 d = vsub(p, cam_pos); float zc = vdot(d, cam_f);
    if (zc < 1) return 0;
    float fov = (70 + clampf(vlen(ship.vel) - 60, 0, 150) * 0.1f) * PI_F / 180, t = tanf(fov * 0.5f);
    *sx = (int)((vdot(d, cam_r) / zc / (t * view_w / view_h) * 0.5f + 0.5f) * view_w);
    *sy = (int)((0.5f - vdot(d, cam_u) / zc / t * 0.5f) * view_h);
    return 1;
}
static void draw_space_hud(BgxCanvas *c)
{
    char t[120];
    int l = lh();
    /* hull and speed */
    bgx_fill(c, 10, 10, 160 * ui, 12 * ui, 0x202830);
    bgx_fill(c, 11, 11, (int)((160 * ui - 2) * ship.hull / 100.0f), 12 * ui - 2, ship.hull > 50 ? 0x40d070 : ship.hull > 25 ? 0xe0c030 : 0xe03030);
    text(c, 14, 10 + 12 * ui, "КОРПУС", 0xc0c8d0);
    msg(t, sizeof(t), "Скорость %d", (int)ship.speed); text(c, 10, 10 + 12 * ui + l, t, 0xc0c8d0);
    float dd = vlen(vsub(ship.pos, DOCK_POINT)); msg(t, sizeof(t), "До станции %d м", (int)dd); text(c, 10, 10 + 12 * ui + 2 * l, t, 0xc0c8d0);
    if (sp_objective[0]) { text(c, view_w - tw(sp_objective) - 12, 10, sp_objective, 0xffd070); }
    /* crosshair along the nose */
    int sx, sy;
    if (project(vadd(ship.pos, vmul(ship.f, 400)), &sx, &sy)) { bgx_fill(c, sx - 8, sy, 6, 1, 0xff9040); bgx_fill(c, sx + 3, sy, 6, 1, 0xff9040); bgx_fill(c, sx, sy - 8, 1, 6, 0xff9040); bgx_fill(c, sx, sy + 3, 1, 6, 0xff9040); }
    /* the dock marker once it is lit */
    if (project(DOCK_POINT, &sx, &sy) && sx > 20 && sx < view_w - 20 && sy > 20 && sy < view_h - 20) {
        int r = 10 * ui; bgx_fill(c, sx - r, sy - r, r * 2, 1, 0x60ff90); bgx_fill(c, sx - r, sy + r, r * 2, 1, 0x60ff90); bgx_fill(c, sx - r, sy - r, 1, r * 2, 0x60ff90); bgx_fill(c, sx + r, sy - r, 1, r * 2 + 1, 0x60ff90);
        msg(t, sizeof(t), "СТЫКОВКА %d", (int)dd); text(c, sx - tw(t) / 2, sy + r + 2, t, 0x60ff90);
    }
    for (int i = 0, shown = 0; i < npar && shown < 6; i++) if (par[i].alive && par[i].awake && project(par[i].p, &sx, &sy) && sx > 10 && sx < view_w - 10 && sy > 10 && sy < view_h - 10) {
        int r = 6 * ui; bgx_fill(c, sx - r, sy - r, r * 2, 1, 0xff5040); bgx_fill(c, sx - r, sy + r, r * 2, 1, 0xff5040); bgx_fill(c, sx - r, sy - r, 1, r * 2, 0xff5040); bgx_fill(c, sx + r, sy - r, 1, r * 2 + 1, 0xff5040); shown++;
    }
    if (sp_hint_t > 0) text(c, view_w / 2 - tw(sp_hint) / 2, view_h - 140 * ui, sp_hint, 0xa0e0ff);
    if (sp_prompt[0]) text(c, view_w / 2 - tw(sp_prompt) / 2, view_h / 2 + 60 * ui, sp_prompt, 0xffffff);
    if (sp_damage > 0.02f) { int a = (int)(sp_damage * 130); bgx_blend(c, 0, 0, view_w, 6 * ui, 0xff2010, a); bgx_blend(c, 0, view_h - 6 * ui, view_w, 6 * ui, 0xff2010, a); bgx_blend(c, 0, 0, 6 * ui, view_h, 0xff2010, a); bgx_blend(c, view_w - 6 * ui, 0, 6 * ui, view_h, 0xff2010, a); }
    if (sp_glitch > 0.05f) for (int i = 0; i < 6; i++) bgx_blend(c, 0, (int)(rndf() * view_h), view_w, 2 * ui, 0xa0ffc0, (int)(sp_glitch * 80));
    if (ship.dead) { bgx_blend(c, 0, 0, view_w, view_h, 0x400000, 120); const char *d = "КАТЕР УНИЧТОЖЕН"; text(c, view_w / 2 - tw(d) / 2, view_h / 2 - 8 * ui, d, 0xff5040); }
    if (sp_docking && sp_dock_phase >= 2) bgx_blend(c, 0, 0, view_w, view_h, 0x000000, (int)(clampf((sp_dock_t - 3.5f) / 2.0f, 0, 1) * 255));
}
