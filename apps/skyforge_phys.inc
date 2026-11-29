/* Skyforge for Barnix: flight physics. A port of client/js/physics.js: 6DOF rigid body,
 * angle of attack with stall, induced and wave drag, ground effect, propeller and jet thrust,
 * gear springs, floats, a glider winch and a helicopter rotor (inflow, ground effect,
 * vortex ring, autorotation, attitude hold). The carrier, catapult and hook are not ported. */

#define GRAV 9.81
typedef struct { double x, y, z; } V3;
typedef struct { double x, y, z, w; } Quat;
static V3 v3(double x, double y, double z) { return (V3){x, y, z}; }
static V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 vscale(V3 a, double s) { return v3(a.x * s, a.y * s, a.z * s); }
static V3 vaddS(V3 a, V3 b, double s) { return v3(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s); }
static double vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 vcross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static double vlen(V3 a) { return sqrt(vdot(a, a)); }
static V3 vnorm(V3 a) { double l = vlen(a); if (l < 1e-12) l = 1; return vscale(a, 1 / l); }
static Quat q_mul(Quat a, Quat b)
{
    return (Quat){a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                  a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
static Quat q_axis(V3 ax, double ang) { double s = sin(ang / 2); return (Quat){ax.x * s, ax.y * s, ax.z * s, cos(ang / 2)}; }
static Quat q_norm(Quat q) { double l = sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w); if (l < 1e-12) l = 1; return (Quat){q.x / l, q.y / l, q.z / l, q.w / l}; }
static Quat q_conj(Quat q) { return (Quat){-q.x, -q.y, -q.z, q.w}; }
static V3 q_rot(Quat q, V3 v)
{
    double tx = 2 * (q.y * v.z - q.z * v.y), ty = 2 * (q.z * v.x - q.x * v.z), tz = 2 * (q.x * v.y - q.y * v.x);
    return v3(v.x + q.w * tx + (q.y * tz - q.z * ty), v.y + q.w * ty + (q.z * tx - q.x * tz), v.z + q.w * tz + (q.x * ty - q.y * tx));
}
static Quat q_euler(double yaw, double pitch, double roll)
{
    return q_mul(q_mul(q_axis(v3(0, 1, 0), yaw), q_axis(v3(1, 0, 0), pitch)), q_axis(v3(0, 0, 1), roll));
}

enum { ENG_PROP, ENG_JET, ENG_NONE, ENG_HELI };
enum { C_WHEEL, C_FLOAT, C_SKID };
typedef struct { V3 p; int type; double k, c, steer; int brake, gear; } Contact;
typedef struct { V3 p; int soft, rotor; } Hard;
typedef struct { double pitch, roll, yaw, q_ref, alpha_stab, beta_stab, damp_p, damp_r, damp_y, dihedral, trim; } Ctl;
typedef struct {
    const char *id, *name, *kind, *desc;
    int engine, stats[3], price, tier, military, cargo;
    double pay, scoop, bucket;
    double mass, S, I[3], power, t_static, v_prop, t_dry, t_ab;
    double cl0, cla, stall, cd0, k;
    double flaps[4][3];
    double gear_cd; int retract, no_flaps, floats, glider, spoilers, hook;
    double airbrake;
    Ctl ctl;
    double vne, vso, v_rot, g_limit, spawn_y, fuel_flow;
    int contact_count, hard_count;
    Contact contacts[8];
    Hard hard[8];
    /* helicopter */
    double rotor_r, rotor_y, t_max, cda[3];
} Spec;

enum { P_STRIZH, P_CHAIKA, P_MOLNIYA, P_ALBATROS, P_SOKOL, P_AIST, P_SHMEL, P_PCHELA, P_KULIK, P_BERKUT, P_LASTOCHKA, P_SHERSHEN, P_BUREVESTNIK, P_COUNT };
#include "skyforge_specs.inc"

typedef struct {
    const Spec *spec;
    V3 pos, vel, w;
    Quat q;
    double throttle, ab, flaps, gear_t, brakes, trim, rpm, prop_angle, speedbrake, fuel, max_g, vrs, te, last_e, thrust, downwash, splash, skid;
    double g, g_smooth, aoa, beta, ias, tas, mach, stall, air_time, ground_time, payload;
    double el, ail, rud;                      /* smoothed controls */
    int ab_on, flaps_set, gear_down, parking, crashed, on_ground, wheels, on_water, engine_off, has_last_e;
    char reason[80];
    struct { int active; V3 anchor; double t, tension; } winch;
    int ev_touchdown, ev_liftoff, ev_release;
    struct { double vs, bank, speed; int water; V3 pos; } touch;
    Hard hard[16];
    int hard_count;
} Aircraft;
typedef struct { V3 wind, turb; double time; int infinite_fuel; } Env;
typedef struct { double elev, ail, rud, throttle; int ab, brakes, release; } Input;

typedef struct { double h; int water; V3 n; } Surf;
static Surf surface_at(double x, double z)
{
    double h = sample_height(x, z);
    Surf s;
    if (h < 0) { s.h = 0; s.water = 1; s.n = v3(0, 1, 0); return s; }
    double n[3]; normal_at(x, z, n);
    s.h = h; s.water = 0; s.n = v3(n[0], n[1], n[2]);
    return s;
}

static V3 ac_fwd(const Aircraft *a) { return q_rot(a->q, v3(0, 0, -1)); }
static V3 ac_up(const Aircraft *a) { return q_rot(a->q, v3(0, 1, 0)); }
static V3 ac_right(const Aircraft *a) { return q_rot(a->q, v3(1, 0, 0)); }
static double ac_heading(const Aircraft *a) { V3 f = ac_fwd(a); return fmod(atan2(f.x, -f.z) / DEG + 360, 360); }
static double ac_pitch(const Aircraft *a) { return asin(clampd(ac_fwd(a).y, -1, 1)) / DEG; }
static double ac_bank(const Aircraft *a) { V3 r = ac_right(a), u = ac_up(a); return atan2(-r.y, u.y) / DEG; }
static double ac_mass(const Aircraft *a) { return a->spec->mass + a->payload; }

static void ac_reset(Aircraft *a, const Spec *s, V3 pos, double yaw, double speed, int on_ground)
{
    memset(a, 0, sizeof(*a));
    a->spec = s;
    a->hard_count = 0;
    for (int i = 0; i < s->hard_count; i++) { a->hard[a->hard_count].p = s->hard[i].p; a->hard[a->hard_count].soft = s->hard[i].soft; a->hard_count++; }
    if (s->engine == ENG_HELI)
        for (int k = 0; k < 8; k++) { double an = k / 8.0 * 6.283185307179586; a->hard[a->hard_count].p = v3(cos(an) * s->rotor_r, s->rotor_y, sin(an) * s->rotor_r); a->hard[a->hard_count].rotor = 1; a->hard_count++; }
    a->pos = pos;
    a->q = q_euler(yaw, 0, 0);
    a->vel = vscale(q_rot(a->q, v3(0, 0, -1)), speed);
    a->throttle = on_ground ? 0 : s->engine == ENG_HELI ? 0.5 : 0.75;
    a->flaps_set = on_ground && !s->no_flaps && s->engine != ENG_HELI && !s->glider ? 1 : 0;
    a->flaps = a->flaps_set / 3.0;
    a->gear_down = 1; a->gear_t = 0;
    if (!on_ground && s->retract && speed > 100) { a->gear_down = 0; a->gear_t = 1; }
    a->parking = on_ground && s->engine != ENG_HELI;
    a->rpm = s->engine == ENG_JET ? (on_ground ? 40 : 85) : s->engine == ENG_HELI ? (on_ground ? 22 : 100) : s->engine == ENG_NONE ? 0 : (on_ground ? 700 : 2300);
    a->on_ground = on_ground;
    a->g = a->g_smooth = 1; a->ias = a->tas = speed; a->fuel = 1; a->max_g = 1;
}

static void ac_crash(Aircraft *a, const char *why)
{
    if (a->crashed) return;
    a->crashed = 1;
    int n = 0;
    while (why[n] && n < 78) { a->reason[n] = why[n]; n++; }
    a->reason[n] = 0;
}

typedef struct { V3 F, torque; int wheels, water, any; } Contacts;
static void do_contact(Aircraft *a, Contacts *c, V3 pb, const Contact *cfg, const Hard *hard)
{
    const Spec *s = a->spec;
    double M = ac_mass(a), mk = M / s->mass;
    if (cfg && cfg->gear && a->gear_t > 0.1) return;
    V3 pw = vadd(a->pos, q_rot(a->q, pb));
    Surf sf = surface_at(pw.x, pw.z);
    double pen = sf.h - pw.y;
    if (pen <= 0) return;
    if (hard && hard->rotor) { ac_crash(a, sf.water ? "rotor blades hit the water" : "the main rotor hit an obstacle"); return; }
    c->any = 1;
    V3 n = sf.n, fwd = ac_fwd(a);
    int isw = sf.water;
    V3 vp = vadd(a->vel, q_rot(a->q, vcross(a->w, pb)));
    double vn = vdot(vp, n);
    int heli = s->engine == ENG_HELI;
    if (hard || ((cfg->type == C_WHEEL || cfg->type == C_SKID) && isw)) {
        double speed = vlen(vp);
        if (isw) {
            if (hard && hard->soft) { }
            else if (speed > (heli ? 2.5 : 8) || vn < -4 || (heli && pen > 0.6)) { ac_crash(a, hard ? "crashed into the water" : heli ? "the helicopter landed on water" : "landed on water without floats"); return; }
        } else if (!(hard && hard->soft) && (vn < -2.5 || speed > 12)) {
            int idx = hard - a->hard;
            ac_crash(a, hard ? (idx <= 1 && !heli ? "a wing hit the ground" : (a->gear_t > 0.5 ? "belly landing" : "crashed into the ground")) : "gear failure");
            return;
        }
    }
    double k = hard ? 80000 * (s->mass / 1000) * mk : cfg->k * mk, cc = hard ? 8000 * (s->mass / 1000) * mk : cfg->c * sqrt(mk);
    if (cfg && cfg->type == C_FLOAT && !isw) { k *= 1.4; cc *= 1.2; }
    if (cfg && cfg->type == C_WHEEL && vn < -7 * (s->mass > 5000 ? 0.85 : 1)) { ac_crash(a, "the gear broke on a hard landing"); return; }
    if (cfg && cfg->type == C_SKID && vn < -4.2) { ac_crash(a, "hard landing: the skids broke"); return; }
    double Fn = fmax(0, k * fmin(pen, 1.5) - cc * vn);
    V3 Fc = vscale(n, Fn);
    V3 t1 = vnorm(vsub(fwd, vscale(n, vdot(fwd, n)))), t2 = vcross(n, t1);
    double vl = vdot(vp, t1), vs = vdot(vp, t2);
    if (cfg && cfg->type == C_WHEEL) {
        V3 dirL = t1, dirS = t2;
        if (cfg->steer) {
            double sa = -a->rud * cfg->steer * clampd(1 - fabs(vl) / 40, 0.15, 1), cs = cos(sa), sn = sin(sa);
            dirL = vadd(vscale(t1, cs), vscale(t2, sn)); dirS = vcross(n, dirL);
            vl = vdot(vp, dirL); vs = vdot(vp, dirS);
        }
        double br = cfg->brake ? a->brakes : 0;
        double fl = -(0.018 + br * 0.65) * Fn * tanh(vl / 0.4), fs = -0.85 * Fn * tanh(vs / 0.6);
        Fc = vadd(Fc, vadd(vscale(dirL, fl), vscale(dirS, fs)));
        c->wheels++;
        if (fabs(vs) > 2.5 || (br > 0.5 && fabs(vl) > 8)) a->skid = fmax(a->skid, fmin(1, fabs(vs) / 8 + br * 0.4));
    } else if (cfg && cfg->type == C_SKID) {
        double fl = -0.55 * Fn * tanh(vl / 0.3), fs = -0.65 * Fn * tanh(vs / 0.3);
        Fc = vadd(Fc, vadd(vscale(t1, fl), vscale(t2, fs)));
        c->wheels++;
    } else if (cfg && cfg->type == C_FLOAT) {
        if (isw) {
            double hydro = 1 + clampd(fabs(vl) / 12, 0, 1.8);
            double fl = -(0.03 * hydro) * Fn * tanh(vl / 1.5) - 18 * vl * fmin(pen, 0.6) * (M / 1000), fs = -0.9 * Fn * tanh(vs / 0.8);
            Fc = vadd(Fc, vadd(vscale(t1, fl), vscale(t2, fs)));
            c->water = 1; a->splash = fmax(a->splash, fmin(1, fmax(0, fabs(vl) - 1.5) / 25));
        } else {
            double fl = -0.35 * Fn * tanh(vl / 0.5), fs = -0.8 * Fn * tanh(vs / 0.5);
            Fc = vadd(Fc, vadd(vscale(t1, fl), vscale(t2, fs)));
        }
        c->wheels++;
    } else {
        double fr = -0.6 * Fn;
        Fc = vadd(Fc, vadd(vscale(t1, fr * tanh(vl / 0.5)), vscale(t2, fr * tanh(vs / 0.5))));
        if (isw) a->splash = fmax(a->splash, fmin(0.6, hypot(vl, vs) / 15));
    }
    c->F = vadd(c->F, Fc);
    V3 tq = vcross(pb, q_rot(q_conj(a->q), Fc));
    c->torque = vadd(c->torque, tq);
}
static Contacts ac_contacts(Aircraft *a)
{
    Contacts c = {{0, 0, 0}, {0, 0, 0}, 0, 0, 0};
    const Spec *s = a->spec;
    a->skid = 0; a->splash = 0;
    for (int i = 0; i < s->contact_count; i++) { do_contact(a, &c, s->contacts[i].p, &s->contacts[i], 0); if (a->crashed) return c; }
    for (int i = 0; i < a->hard_count; i++) { do_contact(a, &c, a->hard[i].p, 0, &a->hard[i]); if (a->crashed) return c; }
    return c;
}
static void ac_touch(Aircraft *a, double dt, int wheels, int water, double min_air)
{
    int was = a->on_ground;
    a->on_ground = wheels > 0; a->wheels = wheels; a->on_water = water;
    if (a->on_ground) {
        a->ground_time += dt;
        if (!was && a->air_time > min_air) { a->ev_touchdown = 1; a->touch.vs = a->vel.y; a->touch.bank = ac_bank(a); a->touch.speed = a->ias; a->touch.water = water; a->touch.pos = a->pos; }
        a->air_time = 0;
    } else {
        a->air_time += dt;
        if (was) { if (a->ground_time > 1) a->ev_liftoff = 1; a->ground_time = 0; }
    }
    if (a->pos.y < -40 || !isfinite(a->pos.y)) ac_crash(a, "drowned");
}

static void ac_step_heli(Aircraft *a, double dt, const Input *in, const Env *env)
{
    const Spec *s = a->spec;
    double M = ac_mass(a), mk = M / s->mass, rate = 4 * dt;
    a->el += clampd(in->elev - a->el, -rate, rate);
    a->ail += clampd(in->ail - a->ail, -rate * 1.3, rate * 1.3);
    a->rud += clampd(in->rud - a->rud, -rate, rate);
    double col = clampd(in->throttle, 0, 1);
    a->throttle = col; a->brakes = 0; a->parking = 0;
    int engine = a->fuel > 0 && !a->engine_off;
    double alt = a->pos.y, rho = 1.225 * exp(-fmax(alt, 0) / 8500), rr = rho / 1.225;
    V3 vair = vsub(a->vel, vadd(env->wind, env->turb));
    double V = vlen(vair);
    a->tas = V; a->ias = V * sqrt(rr); a->mach = V / 340;
    V3 vb = q_rot(q_conj(a->q), vair), up = ac_up(a);
    double vax = vdot(vair, up), vh = hypot(vb.x, vb.z);
    a->beta = atan2(vb.x, fmax(fabs(vb.z), 1)); a->aoa = 0; a->stall = 0;
    double gnd = ground_at(a->pos.x, a->pos.z), agl = alt - gnd - s->spawn_y;
    if (engine) a->rpm += (100 - a->rpm) * dt * (a->rpm < 70 ? 0.09 : 1.6) + (a->rpm < 70 ? dt * 1.5 : 0);
    else a->rpm = clampd(a->rpm + dt * (-vax * 3.0 - 3.5 - col * 20), 0, 112);
    if (a->rpm > 104) a->rpm -= (a->rpm - 104) * dt * 2;
    double rr2 = pow(clampd(a->rpm, 0, 115) / 100, 2);
    a->prop_angle = fmod(a->prop_angle + a->rpm / 100 * 6.6 * 6.283185307179586 * dt, 6.283185307179586);
    double inflow = clampd(1 - vax / 24, 0.55, 1.4);
    double etl = 1 + 0.16 * smooth(4, 14, vh) - 0.32 * smooth(58, 82, vh);
    double ge = 1 + 0.2 * (1 - smooth(0, s->rotor_r * 1.3, agl + s->rotor_y));
    a->vrs = smooth(4.5, 8.5, -vax) * (1 - smooth(7, 15, vh));
    double shake = 0.7 + 0.3 * sin(env->time * 9.0) * sin(env->time * 3.7);
    double T = s->t_max * s->mass * GRAV * col * rr2 * pow(rr, 0.9) * inflow * etl * ge * (1 - 0.5 * a->vrs * shake);
    a->thrust = T;
    V3 tdir = q_rot(a->q, vnorm(v3(a->ail * 0.05, 1, a->el * 0.05)));
    V3 F = v3(0, -M * GRAV, 0);
    F = vadd(F, vscale(tdir, T));
    double h = 0.5 * rho;
    V3 db = v3(-h * s->cda[0] * fabs(vb.x) * vb.x, -h * s->cda[1] * fabs(vb.y) * vb.y, -h * s->cda[2] * fabs(vb.z) * vb.z);
    F = vadd(F, q_rot(a->q, db));
    V3 nong = v3(F.x, F.y + M * GRAV, F.z);
    a->fuel = fmax(0, a->fuel - dt * s->fuel_flow * (0.35 + col * 0.8) * (env->infinite_fuel ? 0 : 1) / 60);
    a->downwash = clampd(T / (s->mass * GRAV) * (1 - smooth(4, 30, agl + 2)), 0, 1.5) * (rr2 > 0.3 ? 1 : 0);
    double pitch_now = ac_pitch(a) * DEG, bank_now = ac_bank(a) * DEG;
    double tgt_pitch = clampd(a->el * 0.85 + a->trim * 0.35, -1, 1) * 30 * DEG, tgt_bank = a->ail * 40 * DEG;
    double auth = clampd(a->rpm / 85, 0, 1) * (a->on_ground && col < 0.35 ? 0.15 : 1);
    double turn_rate = vh > 10 ? GRAV * tan(clampd(bank_now, -1.2, 1.2)) / fmax(vh, 15) * smooth(10, 25, vh) : 0;
    double tgt_yaw = -a->rud * 1.15 - turn_rate;
    double ang[3] = {(5.5 * (tgt_pitch - pitch_now) - 4.0 * a->w.x) * auth / sqrt(mk),
                     (3.8 * (tgt_yaw - a->w.y) - 1.6 * a->beta * clampd(vh / 30, 0, 1.4)) * auth,
                     (-5.5 * (tgt_bank - bank_now) - 4.0 * a->w.z) * auth / sqrt(mk)};
    if (auth < 0.2) { ang[0] -= a->w.x * 1.5; ang[1] -= a->w.y * 1.5; ang[2] -= a->w.z * 1.5; }
    Contacts ct = ac_contacts(a);
    if (a->crashed) return;
    F = vadd(F, ct.F);
    a->vel = vaddS(a->vel, F, dt / M);
    a->pos = vaddS(a->pos, a->vel, dt);
    a->w.x += (ang[0] + ct.torque.x / (s->I[0] * mk)) * dt;
    a->w.y += (ang[1] + ct.torque.y / (s->I[1] * mk)) * dt;
    a->w.z += (ang[2] + ct.torque.z / (s->I[2] * mk)) * dt;
    if (ct.wheels >= 2 && col < 0.3) { double k = exp(-dt * 3); a->vel.x *= k; a->vel.z *= k; a->w = vscale(a->w, exp(-dt * 4)); }
    double wl = vlen(a->w);
    if (wl > 1e-6) a->q = q_norm(q_mul(a->q, q_axis(vscale(a->w, 1 / wl), wl * dt)));
    double gn = vdot(nong, up) / M / GRAV;
    a->g = ct.any ? 1 : gn;
    a->g_smooth = lerpd(a->g_smooth, a->g, dt * 5);
    a->max_g = fmax(a->max_g, a->g_smooth);
    ac_touch(a, dt, ct.wheels, ct.water, 2);
}

static void ac_step(Aircraft *a, double dt, const Input *in, const Env *env)
{
    if (a->crashed) return;
    const Spec *s = a->spec;
    if (s->engine == ENG_HELI) { ac_step_heli(a, dt, in, env); return; }
    const Ctl *c = &s->ctl;
    double M = ac_mass(a), mk = M / s->mass, rate = 6 * dt;
    a->el += clampd(in->elev - a->el, -rate, rate);
    a->ail += clampd(in->ail - a->ail, -rate * 1.4, rate * 1.4);
    a->rud += clampd(in->rud - a->rud, -rate, rate);
    a->throttle = s->engine == ENG_NONE ? 0 : clampd(in->throttle, 0, 1);
    if (a->fuel <= 0) a->throttle = 0;
    a->ab_on = s->engine == ENG_JET && s->t_ab > s->t_dry && in->ab && a->throttle > 0.95;
    a->ab = lerpd(a->ab, a->ab_on ? 1 : 0, dt * 3);
    a->brakes = (in->brakes || a->parking) ? 1 : 0;
    if (a->throttle > 0.3 || a->winch.active) a->parking = 0;
    a->flaps += clampd(a->flaps_set / 3.0 - a->flaps, -dt * 0.25, dt * 0.25);
    if (s->retract) a->gear_t = clampd(a->gear_t + (a->gear_down ? -1 : 1) * dt / 4, 0, 1);
    int auto_spoil = s->spoilers && !s->glider && a->on_ground && a->throttle < 0.08 && a->ias > 15;
    a->speedbrake = lerpd(a->speedbrake, ((in->brakes && !a->on_ground && s->airbrake > 0) || auto_spoil || (s->glider && in->brakes)) ? 1 : 0, dt * 2);

    double alt = a->pos.y, rho = 1.225 * exp(-fmax(alt, 0) / 8500), rr = rho / 1.225;
    V3 vair = vsub(a->vel, vadd(env->wind, env->turb));
    double V = vlen(vair);
    V3 vb = q_rot(q_conj(a->q), vair);
    double u = -vb.z;
    a->tas = V; a->ias = V * sqrt(rr);
    a->mach = V / (340 - fmin(alt, 11000) * 0.0041);
    double alpha = 0, beta = 0;
    if (V > 2) { alpha = atan2(-vb.y, fmax(u, 0.1)); beta = atan2(vb.x, fmax(fabs(u), 0.1)); }
    if (u < 0 && V > 5) alpha = atan2(-vb.y, u);
    a->aoa = alpha; a->beta = beta;
    double qd = 0.5 * rho * V * V;

    double fidx = a->flaps * 3;
    int f0 = (int)floor(fidx), f1 = f0 + 1 < 3 ? f0 + 1 : 3;
    double ft = fidx - f0;
    double flap_cl = lerpd(s->flaps[f0][0], s->flaps[f1][0], ft), flap_cd = lerpd(s->flaps[f0][1], s->flaps[f1][1], ft);
    double stall_a = s->stall - flap_cl * 0.06, aabs = fabs(alpha);
    double lin_cl = s->cl0 + flap_cl + s->cla * clampd(alpha, -stall_a, stall_a);
    double st = smooth(stall_a, stall_a + 7 * DEG, aabs);
    a->stall = smooth(stall_a - 3 * DEG, stall_a + 2 * DEG, aabs) * (V > 8 ? 1 : 0);
    double CL = lerpd(lin_cl, 1.1 * sin(2 * alpha) * 0.75, st);
    if (s->spoilers) CL *= 1 - 0.45 * a->speedbrake;
    double mach_drag = s->engine == ENG_JET ? 0.045 * smooth(0.82, 1.02, a->mach) + 0.02 * smooth(1.0, 1.4, a->mach) : 0.03 * smooth(0.55, 0.7, a->mach);
    double gear_drag = s->gear_cd * (1 - a->gear_t);
    double CD = s->cd0 + flap_cd + gear_drag + mach_drag + s->k * CL * CL + st * 1.1 * sin(alpha) * sin(alpha) + s->airbrake * a->speedbrake;
    double agl = alt - ground_at(a->pos.x, a->pos.z);
    CL *= 1 + 0.25 * (1 - smooth(0, s->glider ? 16 : 10, agl));

    V3 F = v3(0, -M * GRAV, 0);
    V3 fwd = ac_fwd(a), right = ac_right(a), up = ac_up(a);
    V3 aero = v3(0, 0, 0);
    if (V > 0.5) {
        V3 vdir = vscale(vair, 1 / V), lift_dir = vcross(right, vdir);
        double ll = vlen(lift_dir);
        lift_dir = ll > 1e-4 ? vscale(lift_dir, 1 / ll) : up;
        aero = vadd(vscale(lift_dir, qd * s->S * CL), vscale(vdir, -qd * s->S * CD));
        aero = vaddS(aero, right, -qd * s->S * 0.55 * beta);
    }
    double thrust = 0;
    if (s->engine == ENG_PROP) {
        double uu = fmax(u, 0), pT = a->throttle * s->power * 0.82 / fmax(uu, 18);
        thrust = fmin(a->throttle * s->t_static, pT) * pow(rr, 0.85) * (1 - smooth(s->v_prop * 0.9, s->v_prop * 1.35, uu));
        thrust -= (1 - a->throttle) * 0.014 * qd * s->S;
        double target = 650 + a->throttle * 1750 + uu * 6;
        a->rpm = lerpd(a->rpm, a->fuel > 0 ? target : uu * 10, dt * 2.5);
    } else if (s->engine == ENG_JET) {
        double spool = a->throttle * s->t_dry + a->ab * (s->t_ab - s->t_dry);
        thrust = spool * pow(rr, 0.7) * (1 + 0.25 * fmin(a->mach, 1.4));
        a->rpm = lerpd(a->rpm, 40 + a->throttle * 60 + a->ab * 5, dt * (s->mass > 20000 ? 0.6 : 1.2));
        thrust *= clampd((a->rpm - 35) / 65, 0.05, 1.1);
    }
    a->thrust = thrust;
    a->fuel = fmax(0, a->fuel - dt * (s->fuel_flow * a->throttle * (1 + a->ab * 3)) * (env->infinite_fuel ? 0 : 1) / 60);
    V3 nong = vadd(aero, vscale(fwd, thrust));
    F = vadd(F, nong);

    if (a->winch.active) {
        V3 d = vsub(a->winch.anchor, a->pos);
        double dist = vlen(d);
        a->winch.t += dt;
        double ramp = smooth(0, 2.5, a->winch.t), weak = clampd((36 - a->ias) / 7, 0, 1);
        double T = M * GRAV * 1.45 * ramp * weak;
        a->winch.tension = T;
        if (dist > 30) F = vadd(F, vscale(d, T / dist));
        double climb = atan2(a->pos.y - a->winch.anchor.y, hypot(d.x, d.z));
        if (climb > 68 * DEG || dist < 140 || a->winch.t > 70 || in->release) { a->winch.active = 0; a->ev_release = 1; }
    }

    double eff = clampd(qd / c->q_ref, 0, 2.6);
    double wash = s->engine == ENG_PROP ? a->throttle * 0.45 * (1 - smooth(10, 35, u)) : 0;
    double eff_tail = eff + wash, damp = sqrt(fmax(eff, 0)) + 0.25;
    double stall_roll = a->stall * (sin(env->time * 3.1) * 0.6 + sin(env->time * 7.3) * 0.4) * 2.2 * fmin(eff, 1);
    double trim_a = c->trim + lerpd(s->flaps[f0][2], s->flaps[f1][2], ft) * DEG;
    double elev = clampd(a->el + a->trim * 0.45, -1, 1);
    double ang[3] = {
        (c->pitch * elev * eff_tail - c->alpha_stab * (alpha - trim_a) * eff * (1 - st * 0.6) - c->damp_p * a->w.x * damp) / sqrt(mk),
        -c->yaw * a->rud * eff_tail - c->beta_stab * beta * eff - c->damp_y * a->w.y * damp,
        -c->roll * a->ail * eff * (1 - a->stall * 0.5) - c->damp_r * a->w.z * damp + c->dihedral * beta * eff + stall_roll};

    Contacts ct = ac_contacts(a);
    if (a->crashed) return;
    F = vadd(F, ct.F);
    a->vel = vaddS(a->vel, F, dt / M);
    a->pos = vaddS(a->pos, a->vel, dt);
    a->w.x += (ang[0] + ct.torque.x / (s->I[0] * mk)) * dt;
    a->w.y += (ang[1] + ct.torque.y / (s->I[1] * mk)) * dt;
    a->w.z += (ang[2] + ct.torque.z / (s->I[2] * mk)) * dt;
    if (ct.wheels >= 2 && vlen(a->vel) < 1 && a->throttle < 0.05 && !a->winch.active) { a->vel = vscale(a->vel, 0.9); a->w = vscale(a->w, 0.9); }
    double wl = vlen(a->w);
    if (wl > 1e-6) a->q = q_norm(q_mul(a->q, q_axis(vscale(a->w, 1 / wl), wl * dt)));
    a->prop_angle = fmod(a->prop_angle + a->rpm / 60 * 6.283185307179586 * dt, 6.283185307179586);
    double e = a->pos.y + a->tas * a->tas / (2 * GRAV);
    a->te = lerpd(a->te, a->has_last_e ? (e - a->last_e) / dt : 0, dt * 2.5);
    a->last_e = e; a->has_last_e = 1;
    double gn = vdot(nong, up) / M / GRAV;
    a->g = ct.any ? 1 : gn;
    a->g_smooth = lerpd(a->g_smooth, a->g, dt * 5);
    a->max_g = fmax(a->max_g, a->g_smooth);
    if (!ct.any && a->g_smooth > s->g_limit * 1.35) { ac_crash(a, "the airframe broke from overload"); return; }
    ac_touch(a, dt, ct.wheels, ct.water, 4);
}
