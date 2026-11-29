/* Skyforge missions beyond the ring course and the landing grade: cargo drop, photo safari, forest fire, rescue, soaring triangle.
 * Ported from skyforge-godot/scripts/game/missions.gd; the targets are placed procedurally on this world (the villages,
 * fire zones and victims of the Godot map do not exist here). Included by skyforge.c after the shared state. */

typedef struct { double x, z; const char *name; } Spot;

static int plane_allowed(int mission, int t)
{
    const Spec *s = &specs[t];
    switch (mission) {
    case MI_CARGO: return s->cargo || t == P_STRIZH || t == P_CHAIKA || t == P_MOLNIYA || t == P_AIST;
    case MI_FIRE: return s->scoop > 0 || s->bucket > 0;
    case MI_RESCUE: return s->engine == ENG_HELI;
    case MI_GLIDE: return s->glider;
    case MI_LANDING: return s->engine != ENG_HELI && !s->floats;
    case MI_RINGS: return s->engine != ENG_HELI && !s->floats && !s->glider;
    }
    return 1;
}
static const char *plane_need(int mission)
{
    switch (mission) {
    case MI_CARGO: return "cargo aircraft";
    case MI_FIRE: return "a firefighter: Chaika, Kulik or a helicopter";
    case MI_RESCUE: return "a helicopter";
    case MI_GLIDE: return "a glider";
    case MI_LANDING: return "a wheeled aircraft";
    case MI_RINGS: return "a plane with wheels";
    }
    return "";
}

/* ---------------------------------------------------------------- money */
static void reward(int amount, const char *what)
{
    if (amount <= 0) return;
    money += amount; earned_total += amount;
    char t[96]; msg(t, sizeof(t), "+%d cr  %s", amount, what);
    say(t, 5);
    cfg_save();
}
static int pick_plane(int mission, int current)
{
    if (plane_allowed(mission, current) && is_owned(current)) return current;
    for (int t = 0; t < P_COUNT; t++) if (plane_allowed(mission, t) && is_owned(t)) return t;
    return current;
}
/* a trip in free flight: takeoff point to a landing at least 2.5 km away */
static V3 trip_from;
static int trip_valid;
static int reward_flight(int type, double dist, double score)
{
    if (dist < 2500 || score < 25) return 0;
    return (int)((300 + dist * 0.15) * specs[type].pay * (0.4 + 0.6 * score / 100));
}
static int in_airfield(double x, double z)
{
    for (int i = 0; i < W.airport_count; i++) if (hypot(W.airports[i].x - x, W.airports[i].z - z) < W.airports[i].len / 2 + 200) return 1;
    return 0;
}

/* ---------------------------------------------------------------- targets */
static Spot cargo_t[5], photo_t[10], victim_t[5], glide_t[3];
static int photo_n, photo_taken[10], photo_count;
static int cargo_score[5], crates_left, mission_done, rescue_onboard, rescue_delivered, victim_done[5], glide_idx, glide_started, glide_home_done;
static double mission_t0, hover_t, glide_len;
typedef struct { V3 pos, vel; double t, age; int landed, open; } Crate;
static Crate crates[5];
typedef struct { double x, y, z, I; int out; } Fire;
static Fire fires[12];
static int fire_count;
typedef struct { V3 pos, vel; double mass, t, spread, h0; int alive; } Drop;
static Drop drops[6];
static double tank;
static double scoop_msg;
static const char *const cargo_names[5] = {"Bay village", "Hill farm", "North harbor", "Lake hamlet", "East cove"};
static const char *const victim_names[5] = {"hiker on the ridge", "boat crew", "lighthouse keeper", "camp by the lake", "climber near the crater"};
static const char *const glide_names[3] = {"Peak", "North point", "West point"};

static int find_land(Rng *r, double cx, double cz, double rmin, double rmax, double hmin, double hmax, double *ox, double *oz)
{
    for (int k = 0; k < 600; k++) {
        double an = rng_next(r) * 6.283185307179586, d = rmin + rng_next(r) * (rmax - rmin);
        double x = cx + cos(an) * d, z = cz + sin(an) * d, h = sample_height(x, z);
        if (h < hmin || h > hmax) continue;
        double n[3]; normal_at(x, z, n);
        if (n[1] < 0.9) continue;
        int near_air = 0;
        for (int i = 0; i < W.airport_count; i++) if (hypot(W.airports[i].x - x, W.airports[i].z - z) < 700) near_air = 1;
        if (near_air || hypot(x - W.volcano.x, z - W.volcano.z) < W.volcano.cr * 1.6) continue;
        *ox = x; *oz = z;
        return 1;
    }
    return 0;
}
static double heli_pad_x, heli_pad_z;

static void mission_start(int mission)
{
    const Airport *a0 = &W.airports[0];
    Rng r = {(unsigned int)(W.seed + 9100 + mission)};
    memset(crates, 0, sizeof(crates)); memset(drops, 0, sizeof(drops));
    memset(cargo_score, 0, sizeof(cargo_score)); memset(photo_taken, 0, sizeof(photo_taken)); memset(victim_done, 0, sizeof(victim_done));
    crates_left = 5; mission_done = 0; tank = 0; photo_count = 0; rescue_onboard = rescue_delivered = 0; hover_t = 0;
    glide_idx = glide_started = glide_home_done = 0; fire_count = 0; mission_t0 = -1; scoop_msg = -100;
    rwy_world(a0, -300, a0->width / 2 + 70, &heli_pad_x, &heli_pad_z);
    if (mission == MI_CARGO) {
        for (int i = 0; i < 5; i++) {
            double x = a0->x + 2500, z = a0->z;
            if (!find_land(&r, a0->x, a0->z, 1800 + i * 500, 3400 + i * 700, 4, 260, &x, &z)) { x = a0->x + 2000 + i * 900; z = a0->z + 1500; }
            cargo_t[i] = (Spot){x, z, cargo_names[i]};
        }
        say("Cargo drop: fly over the villages and press K. The crate opens a parachute after a second.", 7);
    } else if (mission == MI_FIRE) {
        for (int zi = 0; zi < 3; zi++) {
            double cx = a0->x + 3000, cz = a0->z;
            if (!find_land(&r, a0->x, a0->z, 2500, 5500, 25, 450, &cx, &cz)) { cx = a0->x + 3000 + zi * 600; cz = a0->z - 2000; }
            for (int k = 0; k < 4; k++) {
                double x = cx + (rng_next(&r) - 0.5) * 220, z = cz + (rng_next(&r) - 0.5) * 220;
                fires[fire_count++] = (Fire){x, ground_at(x, z), z, 0.85 + rng_next(&r) * 0.3, 0};
            }
        }
        mission_t0 = game_time;
        say("Forest fire: take water (floatplane: skim the sea at 50-150 km/h; helicopter: hover with the bucket over water) and press K over the flames.", 9);
    } else if (mission == MI_RESCUE) {
        for (int i = 0; i < 5; i++) {
            double x = a0->x, z = a0->z;
            double hmin = i == 1 ? -0.5 : 3, hmax = i == 4 ? 900 : 500;
            if (!find_land(&r, W.main_c.x, W.main_c.z, 1500, 6500, hmin, hmax, &x, &z)) { x = W.main_c.x + 2000 + i * 400; z = W.main_c.z; }
            victim_t[i] = (Spot){x, z, victim_names[i]};
        }
        mission_t0 = game_time;
        say("Rescue: hover 10-40 m above each person for a few seconds to winch them up, then land on the airport helipad.", 8);
    } else if (mission == MI_GLIDE) {
        glide_t[0] = (Spot){peak_x, peak_z, glide_names[0]};
        double an = atan2(peak_z - a0->z, peak_x - a0->x);
        glide_t[1] = (Spot){a0->x + cos(an + 1.7) * 6500, a0->z + sin(an + 1.7) * 6500, glide_names[1]};
        glide_t[2] = (Spot){a0->x + cos(an - 1.9) * 6000, a0->z + sin(an - 1.9) * 6000, glide_names[2]};
        glide_len = hypot(glide_t[0].x - a0->x, glide_t[0].z - a0->z) + hypot(glide_t[1].x - glide_t[0].x, glide_t[1].z - glide_t[0].z)
                  + hypot(glide_t[2].x - glide_t[1].x, glide_t[2].z - glide_t[1].z) + hypot(a0->x - glide_t[2].x, a0->z - glide_t[2].z);
        say("Soaring triangle: take off on the winch, use thermals and ridge lift, round three points and land at the airport.", 8);
    } else if (mission == MI_PHOTO) {
        int n = 0;
        photo_t[n++] = (Spot){W.volcano.x, W.volcano.z, "The volcano"};
        photo_t[n++] = (Spot){peak_x, peak_z, "Highest peak of the main island"};
        for (int i = 0; i < W.airport_count && n < 10; i++) photo_t[n++] = (Spot){W.airports[i].x, W.airports[i].z, W.airports[i].name};
        for (int i = 0; i < 3 && n < 10; i++) photo_t[n++] = (Spot){W.atolls[i].x, W.atolls[i].z, i == 0 ? "First atoll" : i == 1 ? "Second atoll" : "Third atoll"};
        photo_t[n++] = (Spot){W.main_c.x, W.main_c.z, "Heart of the main island"};
        photo_n = n;
        say("Photo safari: fly close to each place and look at it: the shot is taken by itself. 400 cr each.", 8);
    }
}

/* ---------------------------------------------------------------- navigation aid */
static void set_wp(double x, double z) { wp_x = x; wp_z = z; wp_active = 1; }
static void mission_nav(void)
{
    double best = 1e18; double bx = 0, bz = 0; int have = 0;
#define NEAREST(px, pz) do { double d_ = hypot((px) - ac.pos.x, (pz) - ac.pos.z); if (d_ < best) { best = d_; bx = (px); bz = (pz); have = 1; } } while (0)
    if (sel_mission == MI_CARGO) { for (int i = 0; i < 5; i++) if (!cargo_score[i]) NEAREST(cargo_t[i].x, cargo_t[i].z); }
    else if (sel_mission == MI_PHOTO) { for (int i = 0; i < photo_n; i++) if (!photo_taken[i]) NEAREST(photo_t[i].x, photo_t[i].z); }
    else if (sel_mission == MI_FIRE) {
        if (tank < 40) { double wx, wz; if (find_water(&wx, &wz)) NEAREST(wx, wz); }
        else for (int i = 0; i < fire_count; i++) if (!fires[i].out) NEAREST(fires[i].x, fires[i].z);
    } else if (sel_mission == MI_RESCUE) {
        if (rescue_onboard >= 5 - rescue_delivered && rescue_onboard > 0) NEAREST(heli_pad_x, heli_pad_z);
        else { for (int i = 0; i < 5; i++) if (!victim_done[i]) NEAREST(victim_t[i].x, victim_t[i].z); if (!have && rescue_onboard) NEAREST(heli_pad_x, heli_pad_z); }
    } else if (sel_mission == MI_GLIDE) {
        if (glide_idx < 3) NEAREST(glide_t[glide_idx].x, glide_t[glide_idx].z); else NEAREST(W.airports[0].x, W.airports[0].z);
    }
#undef NEAREST
    if (have) set_wp(bx, bz);
}

/* ---------------------------------------------------------------- the actions (key K) */
static void drop_cargo(void)
{
    if (crates_left <= 0) { say("No crates left", 2); return; }
    if (ac.on_ground) { say("Drop only in the air", 2); return; }
    crates_left--;
    Crate *c = &crates[4 - crates_left];
    memset(c, 0, sizeof(*c));
    c->pos = vadd(ac.pos, q_rot(ac.q, v3(0, -1.6, 1.5)));
    c->vel = vadd(ac.vel, v3(0, -2, 0));
    snd_once(SN_BEEP, 120);
    char t[64]; msg(t, sizeof(t), "Crate %d dropped, %d left", 5 - crates_left, crates_left); say(t, 2);
}
static void drop_water(void)
{
    if (tank < 40) { say(ac.spec->bucket > 0 ? "Bucket empty: hover over water to fill it" : "Tank empty: skim the water at 50-150 km/h", 3); return; }
    for (int i = 0; i < 6; i++) if (!drops[i].alive) {
        Drop *d = &drops[i];
        d->alive = 1; d->mass = tank; d->t = 0; d->spread = 2;
        d->pos = ac.spec->bucket > 0 ? v3(ac.pos.x, ac.pos.y - 12, ac.pos.z) : vadd(ac.pos, q_rot(ac.q, v3(0, -2.2, 0.3)));
        d->vel = ac.vel;
        d->h0 = d->pos.y - ground_at(d->pos.x, d->pos.z);
        char t[48]; msg(t, sizeof(t), "Drop! %d l", (int)tank); say(t, 2);
        tank = 0; ac.payload = 0;
        return;
    }
}
static void mission_action(void)
{
    if (ac.winch.active) return;   /* the physics releases the cable */
    if (sel_mission == MI_CARGO) drop_cargo();
    else if (sel_mission == MI_FIRE) drop_water();
    else say("K: nothing to release in this mode", 2);
}

/* ---------------------------------------------------------------- per-step updates */
static void clock_text(char *out, int size, double t)
{
    int m = (int)(t / 60), s = (int)t % 60;
    msg(out, size, "%d:%d%d", m, s / 10, s % 10);
}
static void mission_finish(int reward_cr, const char *text)
{
    mission_done = 1;
    say("MISSION COMPLETE", 8);
    say(text, 8);
    reward(reward_cr, "mission reward");
}
static void update_cargo(double dt)
{
    int landed_all = 1;
    for (int i = 0; i < 5; i++) {
        Crate *c = &crates[i];
        if (!c->t && !c->landed && i < 5 - crates_left) { /* first step */ }
        if (i >= 5 - crates_left) { landed_all = 0; continue; }
        if (c->landed) { c->age += dt; continue; }
        landed_all = 0;
        c->t += dt;
        int open = c->t > 1.1;
        V3 rel = vsub(c->vel, open ? wind_vec : v3(0, 0, 0));
        double sp = vlen(rel), k = open ? 0.9 : 0.004;
        c->vel = vadd(vadd(c->vel, v3(0, -9.81 * dt, 0)), vscale(rel, -k * sp * dt / (open ? 6.0 : 1.0)));
        c->pos = vadd(c->pos, vscale(c->vel, dt));
        c->open = open;
        double g = ground_at(c->pos.x, c->pos.z);
        if (c->pos.y <= g + 0.6) {
            c->pos.y = g + 0.6; c->landed = 1; c->age = 0;
            int best = 0; double bd = 1e18;
            for (int j = 0; j < 5; j++) { double d = hypot(cargo_t[j].x - c->pos.x, cargo_t[j].z - c->pos.z); if (d < bd) { bd = d; best = j; } }
            int pts = (int)(100 * pow(fmax(0, 1 - bd / 150), 1.3));
            if (pts > cargo_score[best]) cargo_score[best] = pts;
            char t[96];
            if (pts > 0) msg(t, sizeof(t), "%s: %d m, %d points", cargo_t[best].name, (int)bd, pts); else msg(t, sizeof(t), "Missed: %d m from the nearest village", (int)bd);
            say(t, 4);
        }
    }
    int total = 0, all_landed = crates_left == 0;
    for (int i = 0; i < 5; i++) { total += cargo_score[i]; if (i < 5 - crates_left && !crates[i].landed) all_landed = 0; }
    (void)landed_all;
    if (!mission_done && all_landed) { char t[64]; msg(t, sizeof(t), "Delivery finished: %d of 500 points", total); mission_finish(750 + total * 10, t); }
}
static void update_photo(void)
{
    if (mission_done || ac.crashed) return;
    for (int i = 0; i < photo_n; i++) {
        if (photo_taken[i]) continue;
        double gy = ground_at(photo_t[i].x, photo_t[i].z);
        V3 p = v3(photo_t[i].x, gy + 60, photo_t[i].z);
        double r = i == 0 ? 2800 : 1400, d = vlen(vsub(p, ac.pos));
        double facing = vdot(vnorm(vsub(p, ac.pos)), ac_fwd(&ac));
        if (d < r && (facing > 0.35 || d < r * 0.45)) {
            photo_taken[i] = 1; photo_count++;
            if (mission_t0 < 0) mission_t0 = game_time;
            char t[96]; msg(t, sizeof(t), "Photo: %s  (%d of %d)", photo_t[i].name, photo_count, photo_n);
            say(t, 3); snd_once(SN_BEEP, 150);
            reward(400, "snapshot");
            if (photo_count == photo_n) { char c[32]; clock_text(c, sizeof(c), game_time - mission_t0); char m[64]; msg(m, sizeof(m), "Album complete in %s", c); mission_finish(4000 + (int)fmax(0, (900 - (game_time - mission_t0)) * 5), m); }
        }
    }
}
static void splash_fire(const Drop *d)
{
    double R = 26 + d->mass / 32 + d->h0 * 0.12, E = d->mass / 320 * clampd(1.25 - d->h0 / 220, 0.3, 1.1);
    int hit = 0, killed = 0, left = 0;
    for (int i = 0; i < fire_count; i++) {
        Fire *f = &fires[i];
        if (f->out) continue;
        double dist = hypot(f->x - d->pos.x, f->z - d->pos.z);
        if (dist > R) continue;
        f->I -= E * sqrt(1 - dist / R);
        hit++;
        if (f->I <= 0) { f->out = 1; killed++; }
    }
    for (int i = 0; i < fire_count; i++) if (!fires[i].out) left++;
    char t[96];
    if (killed) { msg(t, sizeof(t), "%d fire(s) out, %d left", killed, left); say(t, 3); }
    else if (hit) { msg(t, sizeof(t), "Hit! The fire weakens, %d left", left); say(t, 3); }
    else {
        double md = 1e18;
        for (int i = 0; i < fire_count; i++) if (!fires[i].out) md = fmin(md, hypot(fires[i].x - d->pos.x, fires[i].z - d->pos.z));
        msg(t, sizeof(t), "Missed: the nearest fire is %d m away", (int)md); say(t, 3);
    }
}
static double fire_lift_at(double x, double y, double z)
{
    double lift = 0;
    for (int i = 0; i < fire_count; i++) {
        if (fires[i].out) continue;
        double d = hypot(fires[i].x - x, fires[i].z - z);
        if (d < 260 && y - fires[i].y < 700) lift += 2.2 * fires[i].I * exp(-d * d / (110.0 * 110.0));
    }
    return lift;
}
static void update_fire(double dt)
{
    for (int i = 0; i < fire_count; i++) if (!fires[i].out) fires[i].I = fmin(1.3, fires[i].I + dt * 0.0025);
    double cap = ac.spec->scoop > 0 ? ac.spec->scoop : ac.spec->bucket;
    if (ac.spec->bucket > 0) {
        double bx = ac.pos.x - ac.vel.x * 0.5, bz = ac.pos.z - ac.vel.z * 0.5, by = ac.pos.y - 12;
        double hs = hypot(ac.vel.x, ac.vel.z);
        if (sample_height(bx, bz) < 0 && by < 1.0 && hs < 9 && tank < cap) {
            tank = fmin(cap, tank + 320 * dt);
            if (game_time - scoop_msg > 6) { scoop_msg = game_time; say("Filling the bucket...", 1.5f); }
            if (tank >= cap) say("Bucket full", 2);
        }
    } else if (ac.on_water && ac.ias > 13 && ac.ias < 42 && tank < cap) {
        tank = fmin(cap, tank + 75 * dt);
        if (game_time - scoop_msg > 6) { scoop_msg = game_time; say("Scooping water: keep your speed", 2); }
        if (tank >= cap) say("Tank full: take off!", 2.5f);
    }
    ac.payload = tank;
    for (int i = 0; i < 6; i++) {
        Drop *d = &drops[i];
        if (!d->alive) continue;
        d->t += dt;
        d->vel = vadd(d->vel, v3(0, -9.81 * dt, 0));
        double k = exp(-dt * 0.55);
        d->vel.x *= k; d->vel.z *= k;
        d->pos = vadd(d->pos, vscale(d->vel, dt));
        d->spread += dt * 4;
        double g = ground_at(d->pos.x, d->pos.z);
        if (d->pos.y <= g + 1) { d->alive = 0; splash_fire(d); }
    }
    int left = 0;
    for (int i = 0; i < fire_count; i++) if (!fires[i].out) left++;
    if (!mission_done && fire_count && !left) {
        char c[32]; clock_text(c, sizeof(c), game_time - mission_t0);
        char m[64]; msg(m, sizeof(m), "All fires out in %s", c);
        mission_finish(6500 + (int)fmax(0, (600 - (game_time - mission_t0)) * 10), m);
    }
}
static void update_rescue(double dt)
{
    if (mission_done) return;
    double agl = ac.pos.y - ground_at(ac.pos.x, ac.pos.z), hs = hypot(ac.vel.x, ac.vel.z);
    int near = -1;
    for (int i = 0; i < 5; i++) {
        if (victim_done[i]) continue;
        if (hypot(victim_t[i].x - ac.pos.x, victim_t[i].z - ac.pos.z) < 25 && agl > 6 && agl < 45 && hs < 7) near = i;
    }
    if (near >= 0 && rescue_onboard < 5) {
        hover_t += dt;
        if (hover_t > 4) {
            victim_done[near] = 1; rescue_onboard++; hover_t = 0;
            char t[96]; msg(t, sizeof(t), "Winched up: %s (%d aboard)", victim_t[near].name, rescue_onboard);
            say(t, 4); snd_once(SN_BEEP, 150);
        }
    } else hover_t = 0;
    if (rescue_onboard > 0 && ac.on_ground && hs < 1.5 && hypot(heli_pad_x - ac.pos.x, heli_pad_z - ac.pos.z) < 45) {
        rescue_delivered += rescue_onboard;
        char t[64]; msg(t, sizeof(t), "Delivered %d: %d of 5 saved", rescue_onboard, rescue_delivered); say(t, 4);
        rescue_onboard = 0;
        if (rescue_delivered >= 5) { char c[32]; clock_text(c, sizeof(c), game_time - mission_t0); char m[64]; msg(m, sizeof(m), "Everyone saved in %s", c); mission_finish(8000 + (int)fmax(0, (900 - (game_time - mission_t0)) * 7.5), m); }
    }
}
static void update_glide(void)
{
    if (mission_done) return;
    if (!glide_started && !ac.on_ground && !ac.winch.active && ac.air_time > 1) {
        glide_started = 1; mission_t0 = game_time;
        char t[64]; msg(t, sizeof(t), "Task started: 3 points, %f km", glide_len / 1000); say(t, 4);
    }
    if (!glide_started) return;
    if (glide_idx < 3 && hypot(ac.pos.x - glide_t[glide_idx].x, ac.pos.z - glide_t[glide_idx].z) < 700) {
        char t[96]; msg(t, sizeof(t), "Point %d of 3: %s", glide_idx + 1, glide_names[glide_idx]);
        glide_idx++; say(t, 3); snd_once(SN_BEEP, 150);
        if (glide_idx >= 3) say("Home: land at the main airport", 4);
    }
    if (glide_idx >= 3 && ac.on_ground && hypot(ac.vel.x, ac.vel.z) < 1.5 && in_airfield(ac.pos.x, ac.pos.z)) {
        double t = game_time - mission_t0;
        char c[32]; clock_text(c, sizeof(c), t);
        char m[96]; msg(m, sizeof(m), "Triangle %f km in %s, average %d km/h", glide_len / 1000, c, (int)(glide_len / t * 3.6));
        mission_finish(5500 + (int)fmax(0, (1500 - t) * 4), m);
    }
}
static void mission_step(double dt)
{
    if (state != MS_FLY || ac.crashed) return;
    switch (sel_mission) {
    case MI_CARGO: update_cargo(dt); break;
    case MI_PHOTO: update_photo(); break;
    case MI_FIRE: update_fire(dt); break;
    case MI_RESCUE: update_rescue(dt); break;
    case MI_GLIDE: update_glide(); break;
    }
}

/* ---------------------------------------------------------------- the HUD line */
static void text_center(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale);
static void mission_hud(BgxCanvas *c, int W2)
{
    char s[128], t[32];
    if (sel_mission == MI_FREE || sel_mission == MI_RINGS || sel_mission == MI_LANDING) return;
    int total = 0;
    switch (sel_mission) {
    case MI_CARGO: for (int i = 0; i < 5; i++) total += cargo_score[i]; msg(s, sizeof(s), "CARGO  crates %d  score %d / 500", crates_left, total); break;
    case MI_PHOTO: msg(s, sizeof(s), "PHOTO SAFARI  %d / %d places", photo_count, photo_n); break;
    case MI_FIRE: {
        int left = 0; for (int i = 0; i < fire_count; i++) if (!fires[i].out) left++;
        clock_text(t, sizeof(t), game_time - mission_t0);
        msg(s, sizeof(s), "FOREST FIRE  fires %d  water %d l  %s", left, (int)tank, t); break;
    }
    case MI_RESCUE: clock_text(t, sizeof(t), game_time - mission_t0); msg(s, sizeof(s), "RESCUE  aboard %d  saved %d / 5  %s", rescue_onboard, rescue_delivered, t); break;
    default: if (glide_started) { clock_text(t, sizeof(t), game_time - mission_t0); msg(s, sizeof(s), "SOARING  point %d / 3  %s  lift %f m/s", glide_idx < 3 ? glide_idx + 1 : 3, t, lift_now); } else msg(s, sizeof(s), "SOARING  winch launch, then round 3 points (%f km)", glide_len / 1000); break;
    }
    text_center(c, W2 / 2, 62 + 30 * (ui - 1), s, mission_done ? 0x60ff60 : 0xffe080, ui);
}

/* ---------------------------------------------------------------- 3D props */
static void pole(double x, double z, float h, unsigned int color, unsigned int flag)
{
    float g = (float)ground_at(x, z);
    box((float)x - 0.8f, g, (float)z - 0.8f, (float)x + 0.8f, g + h, (float)z + 0.8f, color);
    box((float)x, g + h - 8, (float)z, (float)x + 12, g + h, (float)z + 0.5f, flag);
}
static void draw_mission_props(double cx, double cz)
{
    if (state != MS_FLY) return;
    if (sel_mission == MI_CARGO) {
        for (int i = 0; i < 5; i++) if (hypot(cargo_t[i].x - cx, cargo_t[i].z - cz) < 16000) pole(cargo_t[i].x, cargo_t[i].z, 90, 0xf0f0f0, cargo_score[i] ? 0x40d040 : 0xe03030);
        for (int i = 0; i < 5 - crates_left; i++) {
            const Crate *c = &crates[i];
            float x = (float)c->pos.x, y = (float)c->pos.y, z = (float)c->pos.z;
            box(x - 0.7f, y - 0.7f, z - 0.7f, x + 0.7f, y + 0.7f, z + 0.7f, 0x9a6a30);
            if (c->open && !c->landed) { box(x - 3.5f, y + 4.0f, z - 3.5f, x + 3.5f, y + 4.5f, z + 3.5f, i & 1 ? 0xf0f0f0 : 0xf08030); box(x - 0.03f, y + 0.7f, z - 0.03f, x + 0.03f, y + 4.0f, z + 0.03f, 0xdddddd); }
        }
    } else if (sel_mission == MI_PHOTO) {
        for (int i = 0; i < photo_n; i++) if (!photo_taken[i] && hypot(photo_t[i].x - cx, photo_t[i].z - cz) < 16000) pole(photo_t[i].x, photo_t[i].z, 160, 0xf0f0f0, 0x40a0ff);
    } else if (sel_mission == MI_FIRE) {
        for (int i = 0; i < fire_count; i++) {
            const Fire *f = &fires[i];
            if (f->out || hypot(f->x - cx, f->z - cz) > 16000) continue;
            float fl = 0.8f + 0.4f * (float)sin(game_time * 9 + i * 1.7), s = 2.5f + 3.0f * (float)f->I, x = (float)f->x, y = (float)f->y, z = (float)f->z;
            box(x - s, y, z - s, x + s, y + 7 * (float)f->I * fl, z + s, 0xff5010);
            box(x - s * 0.6f, y, z - s * 0.6f, x + s * 0.6f, y + 11 * (float)f->I * fl, z + s * 0.6f, 0xffc030);
            for (int k = 0; k < 5; k++) { float h = 14.0f + k * 38.0f, w = 5.0f + k * 7.0f; box(x - w + k * 2.5f, y + h, z - w, x + w + k * 2.5f, y + h + 30, z + w, k < 2 ? 0x303030 : 0x5a5a5a); }
        }
        for (int i = 0; i < 6; i++) if (drops[i].alive) { const Drop *d = &drops[i]; float s = (float)d->spread * 0.5f; box((float)d->pos.x - s, (float)d->pos.y - 1, (float)d->pos.z - s, (float)d->pos.x + s, (float)d->pos.y + 1, (float)d->pos.z + s, 0xbcdcff); }
        if (ac.spec->bucket > 0) {
            float x = (float)(ac.pos.x - ac.vel.x * 0.5), z = (float)(ac.pos.z - ac.vel.z * 0.5), y = (float)ac.pos.y - 12;
            box((float)ac.pos.x - 0.03f, y, (float)ac.pos.z - 0.03f, (float)ac.pos.x + 0.03f, (float)ac.pos.y - 1.5f, (float)ac.pos.z + 0.03f, 0x202020);
            box(x - 0.8f, y - 1.2f, z - 0.8f, x + 0.8f, y, z + 0.8f, tank > 40 ? 0x4080d0 : 0xe08020);
        }
    } else if (sel_mission == MI_RESCUE) {
        for (int i = 0; i < 5; i++) {
            if (victim_done[i] || hypot(victim_t[i].x - cx, victim_t[i].z - cz) > 16000) continue;
            pole(victim_t[i].x, victim_t[i].z, 70, 0xf08030, 0xf0f040);
            float g = (float)ground_at(victim_t[i].x, victim_t[i].z) + (sample_height(victim_t[i].x, victim_t[i].z) < 0 ? 0 : 0), x = (float)victim_t[i].x + 3, z = (float)victim_t[i].z;
            box(x - 0.3f, g, z - 0.2f, x + 0.3f, g + 1.7f, z + 0.2f, 0xe04020);
        }
        pole(heli_pad_x, heli_pad_z, 60, 0xf0f0f0, 0x40d040);
    } else if (sel_mission == MI_GLIDE) {
        for (int i = 0; i < 3; i++) {
            float g = (float)ground_at(glide_t[i].x, glide_t[i].z);
            for (int k = 0; k < 3; k++) box((float)glide_t[i].x - 6, g, (float)glide_t[i].z - 6 + k * 0.1f, (float)glide_t[i].x + 6, g + 300 + k * 30, (float)glide_t[i].z + 6 + k * 0.1f, i < glide_idx ? 0x40d040 : 0xffd23f);
        }
    }
}
