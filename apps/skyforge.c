/* Skyforge for Barnix: a flight simulator over a procedural volcanic archipelago.
 * A port of the browser game Skyforge: the same 30x30 km world (seed 1337), seven aircraft
 * (trainer, floatplane, aerobatic, glider, jet fighter, airliner, helicopter), weather,
 * seasons, time of day, thermals and slope lift, free flight, a ring course and landing grading.
 *
 *   skyforge [low|mid|high]     render size; F3 shows the frame rate
 * Fly: W/S pitch, A/D roll, Q/E rudder, Shift/X throttle, F flaps, G gear, B brakes, Space air brake,
 * Tab afterburner, K release (winch, glider), C camera, P pause, M chart, R restart, H help, Esc menu. */
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "command.h"
#include <barnix_opengl.h>
#include <barnix_sound.h>
#include <stdint.h>
#ifdef BREACH_HOST
#include <unistd.h>
void *plat_gl_memory(uint32_t *bytes);
#endif
void *memset(void *destination, int value, size_t size);
void *memcpy(void *destination, const void *source, size_t size);

#include "skyforge_world.inc"
#include "skyforge_phys.inc"
#include "skyforge_gfx.inc"
#include <stdarg.h>

/* ---------------------------------------------------------------- helpers */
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
        } else if (*fmt == 'f') {   /* %f: one decimal, takes a double */
            double v = va_arg(ap, double);
            if (v < 0) { out[n++] = '-'; v = -v; }
            int whole = (int)v, frac = (int)((v - whole) * 10 + 0.5);
            if (frac == 10) { whole++; frac = 0; }
            char d[12]; int m = 0;
            do d[m++] = (char)('0' + whole % 10); while (whole /= 10);
            while (m && n < size - 1) out[n++] = d[--m];
            if (n < size - 2) { out[n++] = '.'; out[n++] = (char)('0' + frac); }
        } else if (*fmt == '%') out[n++] = '%';
    }
    out[n] = 0;
    va_end(ap);
}
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }
static int abs_i(int v) { return v < 0 ? -v : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---------------------------------------------------------------- settings */
typedef struct { int range, detail, volume, imperial, invert, mouse_yoke, fps; } Settings;
static Settings cfg = {1, 1, 8, 0, 0, 0, 0};
static const char *const range_names[] = {"6 km", "12 km", "20 km"};
static const int range_km[] = {6, 12, 20};
static const char *const detail_names[] = {"Low", "Normal", "High"};
static char cfg_path[160];
static int best_ring_ms;
static int money = 2500, owned_mask = (1 << P_STRIZH) | (1 << P_ALBATROS), earned_total, flights_done, crashes_total;
static int is_owned(int t) { return (owned_mask >> t) & 1; }

static void cfg_locate(void)
{
#ifdef BREACH_HOST
    cfg_path[0] = 0;
#else
    BarnixDirEntry entry; unsigned int cursor = 0;
    const char *user = barnix->current_user();
    int at = 0;
    const char *prefix = "/home/";
    while (*prefix) cfg_path[at++] = *prefix++;
    while (*user && at < 125) cfg_path[at++] = *user++;
    cfg_path[at] = 0;
    if (barnix->directory(cfg_path, &cursor, &entry) < 0) at = 0;
    const char *suffix = at ? "/.skyforge.cfg" : "/skyforge.cfg";
    while (*suffix && at < (int)sizeof(cfg_path) - 1) cfg_path[at++] = *suffix++;
    cfg_path[at] = 0;
#endif
}
static void cfg_load(void)
{
#ifndef BREACH_HOST
    char data[160];
    int n = barnix->read(cfg_path, 0, data, sizeof(data) - 1);
    if (n <= 0) return;
    data[n] = 0;
    int v[12] = {cfg.range, cfg.detail, cfg.volume, cfg.imperial, cfg.invert, cfg.mouse_yoke, cfg.fps, 0, money, owned_mask, 0, 0}, k = 0;
    for (int i = 0; i < n && k < 12; ) {
        while (i < n && (data[i] < '0' || data[i] > '9')) i++;
        if (i >= n) break;
        int x = 0;
        while (i < n && data[i] >= '0' && data[i] <= '9') x = x * 10 + data[i++] - '0';
        v[k++] = x;
    }
    cfg = (Settings){clampi(v[0], 0, 2), clampi(v[1], 0, 2), clampi(v[2], 0, 10), v[3] != 0, v[4] != 0, v[5] != 0, v[6] != 0};
    best_ring_ms = v[7];
    if (k >= 10) { money = v[8]; owned_mask = v[9] | (1 << P_STRIZH) | (1 << P_ALBATROS); earned_total = v[10]; flights_done = v[11]; }
#endif
}
static void cfg_save(void)
{
#ifndef BREACH_HOST
    char text[160];
    msg(text, sizeof(text), "%d %d %d %d %d %d %d %d %d %d %d %d\n", cfg.range, cfg.detail, cfg.volume, cfg.imperial, cfg.invert, cfg.mouse_yoke, cfg.fps, best_ring_ms, money, owned_mask, earned_total, flights_done);
    barnix->write(cfg_path, text, (unsigned int)strlen(text));
#endif
}

/* ---------------------------------------------------------------- sound */
#define SND_RATE 22050
enum { SN_PROP, SN_JET = SN_PROP + 6, SN_HELI = SN_JET + 3, SN_STALL, SN_BUMP, SN_BOOM, SN_BEEP, SN_COUNT };
static short snd_pcm[SN_COUNT][SND_RATE / 5];
static unsigned int snd_frames[SN_COUNT];
static int snd_ready, snd_voice = -1, snd_current = -1;
static void snd_make(int id, int wave, unsigned int hz, unsigned int hz_end, unsigned int ms, int volume)
{
    BsndTone t = {wave, hz, hz_end, ms, 0, 0, volume};
    snd_frames[id] = bsnd_synth(snd_pcm[id], SND_RATE / 5, SND_RATE, &t);
}
static void snd_layer(int id, int wave, unsigned int hz, unsigned int ms, int volume)
{
    static short tmp[SND_RATE / 5];
    BsndTone t = {wave, hz, 0, ms, 0, 0, volume};
    unsigned int n = bsnd_synth(tmp, SND_RATE / 5, SND_RATE, &t);
    if (n > snd_frames[id]) snd_frames[id] = n;
    bsnd_mix(snd_pcm[id], tmp, n);
}
static void snd_init(void)
{
    if (bsnd_device(0, 0) != BARNIX_SOUND_CARD) return;
    for (int i = 0; i < 6; i++) { unsigned int hz = 50 + i * 14; snd_make(SN_PROP + i, BSND_SAW, hz * 2, 0, 200, 150); snd_layer(SN_PROP + i, BSND_NOISE, 300 + i * 80, 200, 60); }
    for (int i = 0; i < 3; i++) { snd_make(SN_JET + i, BSND_NOISE, 500 + i * 400, 0, 200, 190 - i * 20); snd_layer(SN_JET + i, BSND_SAW, 80 + i * 60, 200, 60); }
    snd_make(SN_HELI, BSND_NOISE, 140, 0, 200, 170); snd_layer(SN_HELI, BSND_SINE, 22, 200, 200);
    snd_make(SN_STALL, BSND_SQUARE, 880, 0, 180, 120);
    snd_make(SN_BUMP, BSND_NOISE, 200, 60, 150, 230);
    snd_make(SN_BOOM, BSND_NOISE, 160, 30, 200, 256);
    snd_make(SN_BEEP, BSND_SINE, 1200, 0, 120, 110);
    snd_ready = 1;
    bsnd_volume(cfg.volume * 256 / 10);
}
static void snd_once(int id, int vol) { if (snd_ready && cfg.volume) bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, vol, 0); }
static void snd_engine(const Aircraft *a, int on)
{
    if (!snd_ready || !cfg.volume) return;
    int id = -1, vol = 150;
    if (on && !a->crashed) {
        if (a->spec->engine == ENG_PROP) { id = SN_PROP + clampi((int)((a->rpm - 600) / 450), 0, 5); vol = 90 + (int)(a->throttle * 120); }
        else if (a->spec->engine == ENG_JET) { id = SN_JET + (a->spec->mass > 20000 ? 0 : a->ab > 0.3 ? 2 : 1); vol = 80 + (int)(a->rpm); }
        else if (a->spec->engine == ENG_HELI && a->rpm > 20) { id = SN_HELI; vol = 100 + (int)(a->rpm); }
        else if (a->spec->engine == ENG_NONE) { double w = a->tas; if (w > 5) { id = SN_JET; vol = (int)clampd(w * 2.2 - 10, 0, 120); } }
    }
    if (id < 0) return;
    if (snd_voice >= 0 && bsnd_playing(snd_voice) && snd_current == id) return;
    snd_voice = bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, clampi(vol, 0, 256), 0);
    snd_current = id;
}

/* ---------------------------------------------------------------- game state */
enum { MS_MENU, MS_FLY };
enum { MI_FREE, MI_RINGS, MI_CARGO, MI_PHOTO, MI_LANDING, MI_FIRE, MI_RESCUE, MI_GLIDE, MI_COUNT };
static const char *const mission_names[MI_COUNT] = {"Free flight", "Ring course", "Cargo drop", "Photo safari", "Crosswind landing", "Forest fire", "Rescue", "Soaring"};
static const char *const spawn_names[6] = {"Main runway", "Mountain strip", "Island airfield", "In the air", "On the water", "Helipad"};
static Aircraft ac;
static int state = MS_MENU, view_w, view_h, ui, paused, show_chart, show_help, hud_on = 1, cam_mode, settings_open, set_row, menu_row;
static int sel_plane, sel_spawn, sel_mission, sel_season, sel_weather, sel_tod = 17;
static double game_time, flight_t, respawn_t;
static Quat cam_q = {0, 0, 0, 1};
static double orbit_yaw, orbit_pitch = 0.3;
static V3 wind_vec;
static int wp_active;
static double wp_x, wp_z;
static double lift_now;
static double peak_x, peak_z, peak_h;
static unsigned char key_hit[256], key_down[256];
static int mouse_px, mouse_py;
static int ring_next, ring_active, ring_ms;
static double ring_t;
static char toast[3][96];
static float toast_t[3];
static int landing_grade_shown;
static double axis_pitch, axis_roll, axis_yaw, throttle_in;
static int auto_play;
static unsigned int chart_img[256 * 256];

static void say(const char *text, float life)
{
    for (int i = 2; i > 0; i--) { memcpy(toast[i], toast[i - 1], 96); toast_t[i] = toast_t[i - 1]; }
    int n = 0;
    while (text[n] && n < 94) { toast[0][n] = text[n]; n++; }
    toast[0][n] = 0; toast_t[0] = life;
}

/* ---------------------------------------------------------------- environment */
static double fire_lift_at(double x, double y, double z);
static void environment(double dt, Env *env)
{
    const Weather *wx = &weathers[weather_id];
    double dir = 0.6, speed = 4;
    V3 base = vscale(v3(-sin(dir) * speed, 0, cos(dir) * speed), wx->wind);
    double gust = wx->storm * 4 * noise2(&W.noise, game_time * 0.3, 7.7) + wx->wind * 1.2 * noise2(&W.noise, game_time * 0.21, 3.1);
    double bl = fmax(vlen(base), 0.5);
    wind_vec = vadd(base, vscale(base, gust / bl));
    cloud_wind_x += wind_vec.x * dt * 3; cloud_wind_z += wind_vec.z * dt * 3;
    double agl = ac.pos.y - ground_at(ac.pos.x, ac.pos.z);
    double rough = fabs(sample_height(ac.pos.x + 300, ac.pos.z) - sample_height(ac.pos.x - 300, ac.pos.z)) / 600;
    double ws = vlen(wind_vec);
    double amp = (0.35 + ws * 0.1 + (agl < 700 ? rough * ws * 3 : 0)) * wx->turb;
    env->turb = v3(noise2(&W.noise, game_time * 0.7, ac.pos.x * 0.003) * amp, noise2(&W.noise, game_time * 0.9 + 50, ac.pos.z * 0.003) * amp * 0.8, noise2(&W.noise, game_time * 0.6 - 30, ac.pos.y * 0.01) * amp);
    V3 wind_alt = vscale(wind_vec, clampd(0.5 + agl / 400, 0.3, 1.6));
    /* vertical air: thermals under cumulus, slope lift */
    double tf = smooth(0.08, 0.5, sun_y) * (1 - wx->overcast * 0.85) * (1 - wx->rain) * (1 - (season == 2 ? 0.6 : 0));
    double thermal = 0;
    if (tf > 0.02) {
        int gx = (int)floor((ac.pos.x - cloud_wind_x) / CLOUD_CELL), gz = (int)floor((ac.pos.z - cloud_wind_z) / CLOUD_CELL);
        for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) {
            double x, y, z, r, k;
            if (!cloud_cluster(gx + i, gz + j, &x, &y, &z, &r, &k)) continue;
            double dx = ac.pos.x - x, dz = ac.pos.z - z, rr = clampd(r * 0.3, 90, 260), d2 = (dx * dx + dz * dz) / (rr * rr);
            if (d2 > 9 || sample_height(x, z) < 2) continue;
            double g = ground_at(x, z), base_y = y - r * 0.3;
            double S = (1.4 + (1 - k) * 2.6 + r / 600) * tf;
            double core = exp(-d2) * (1 - 0.25 * d2), ring = -0.28 * exp(-pow(sqrt(d2) - 1.7, 2) * 3);
            double vert = smooth(g + 10, g + 140, ac.pos.y) * (1 - smooth(base_y + 40, base_y + 320, ac.pos.y));
            thermal += S * (core + ring) * vert;
        }
    }
    double e = 45, p0 = ac.pos.x, p2 = ac.pos.z;
    double gx0 = (sample_height(p0 + e, p2) - sample_height(p0 - e, p2)) / (2 * e), gz0 = (sample_height(p0, p2 + e) - sample_height(p0, p2 - e)) / (2 * e);
    double wsl = hypot(wind_vec.x, wind_vec.z), wsl1 = wsl > 0.01 ? wsl : 1, ux = -wind_vec.x / wsl1, uz = -wind_vec.z / wsl1, up = 120;
    double gx2 = (sample_height(p0 + ux * up + e, p2 + uz * up) - sample_height(p0 + ux * up - e, p2 + uz * up)) / (2 * e);
    double gz2 = (sample_height(p0 + ux * up, p2 + uz * up + e) - sample_height(p0 + ux * up, p2 + uz * up - e)) / (2 * e);
    double slope_lift = (wind_vec.x * (gx0 + gx2) + wind_vec.z * (gz0 + gz2)) * 0.5;
    double gnd = ground_at(p0, p2);
    double ridge = clampd(slope_lift, -3.5, 7) * exp(-fmax(0, ac.pos.y - gnd) / 280) * smooth(0, 25, ac.pos.y - gnd) * (gnd > 1 ? 1 : 0);
    lift_now = thermal + ridge - 0.12 * tf + fire_lift_at(ac.pos.x, ac.pos.y, ac.pos.z);
    wind_alt.y += lift_now;
    if (sel_mission == MI_LANDING && state == MS_FLY) {   /* a gusty crosswind across the runway */
        const Airport *air = &W.airports[0];
        double side = 9 + 2 * noise2(&W.noise, game_time * 0.2, 11.0);
        wind_alt = vadd(wind_alt, v3(-air->dir[1] * side, 0, air->dir[0] * side));
    }
    env->wind = wind_alt;
    env->time = game_time;
    env->infinite_fuel = 0;
}

/* ---------------------------------------------------------------- spawns */
static int find_water(double *wx, double *wz)
{
    for (double r = 1200; r < 9000; r += 250) for (int k = 0; k < 24; k++) {
        double an = k / 24.0 * 6.283185307179586, x = W.main_c.x + cos(an) * r, z = W.main_c.z + sin(an) * r;
        if (sample_height(x, z) > -6) continue;
        int ok = 1;
        for (int q = 0; q < 8 && ok; q++) if (sample_height(x + cos(q * 0.785) * 220, z + sin(q * 0.785) * 220) > -3) ok = 0;
        if (ok) { *wx = x; *wz = z; return 1; }
    }
    return 0;
}
#include "skyforge_missions.inc"
static void start_flight(void)
{
    int mission = sel_mission;
    int type = pick_plane(mission, sel_plane);
    if (!plane_allowed(mission, type)) { for (int t = 0; t < P_COUNT; t++) if (plane_allowed(mission, t)) { type = t; break; } }
    if (!is_owned(type) && !auto_play) {
        if (money < specs[type].price) {
            char t[96]; msg(t, sizeof(t), "%s costs %d cr: you have %d", specs[type].name, specs[type].price, money);
            say(t, 4); state = MS_MENU; return;
        }
        money -= specs[type].price; owned_mask |= 1 << type; cfg_save();
        char t[96]; msg(t, sizeof(t), "Bought the %s for %d cr", specs[type].name, specs[type].price); say(t, 5);
    }
    const Spec *s = &specs[type];
    int spawn = mission == MI_FREE ? sel_spawn : mission == MI_PHOTO ? 3 : 0;
    if (s->floats && spawn < 3) spawn = 4;
    if (s->engine == ENG_HELI && spawn < 3) spawn = 5;
    const Airport *air = &W.airports[spawn == 1 && W.airport_count > 1 ? 1 : spawn == 2 && W.airport_count > 2 ? 2 : 0];
    double yaw, speed = 0; int ground = 1;
    V3 pos;
    if (mission == MI_LANDING) {
        double d = 5000, tdz = fmax(300, air->len * 0.15), x, z;
        rwy_world(air, air->app_sgn * (air->len / 2 + d), 0, &x, &z);
        pos = v3(x, air->elev + tan(3 * DEG) * (d + tdz), z);
        yaw = air->land_yaw; speed = s->glider ? 28 : s->engine == ENG_JET ? s->vso * 1.25 : s->vso * (s->mass > 5000 ? 1.5 : 1.7); ground = 0;
    } else if (spawn <= 2 || spawn == 5) {
        double x, z;
        if (spawn == 5) { rwy_world(air, -300, air->width / 2 + 70, &x, &z); pos = v3(x, air->elev + s->spawn_y + 0.3, z); yaw = atan2(-air->dir[0], -air->dir[1]); }
        else {
            rwy_world(air, -air->app_sgn * (air->len / 2 - 45), 0, &x, &z);
            pos = v3(x, air->elev + s->spawn_y + 0.05, z);
            yaw = atan2(-air->app_sgn * air->dir[0], -air->app_sgn * air->dir[1]);
        }
    } else if (spawn == 4) {
        double x, z;
        if (!find_water(&x, &z)) { x = W.main_c.x; z = W.main_c.z + 6000; }
        pos = v3(x, s->spawn_y - 0.3, z); yaw = 0.5;
    } else {
        double an = 0.7;
        pos = v3(peak_x + cos(an) * 4500, fmax(peak_h + 500, 1500), peak_z + sin(an) * 4500);
        yaw = atan2(-(peak_x - pos.x), -(peak_z - pos.z)) + 0.5;
        speed = s->glider ? 30 : s->engine == ENG_HELI ? 35 : s->engine == ENG_JET ? s->vne * 0.43 : fmax(55, s->vso * 1.9); ground = 0;
    }
    ac_reset(&ac, s, pos, yaw, speed, ground);
    if (mission == MI_LANDING) { ac.flaps_set = s->no_flaps ? 0 : (s->engine == ENG_JET ? 3 : 2); ac.flaps = ac.flaps_set / 3.0; ac.throttle = s->engine == ENG_JET ? 0.5 : s->mass > 5000 ? 0.5 : 0.4; }
    if (!ground && s->retract && mission != MI_LANDING) { ac.gear_down = 0; ac.gear_t = 1; }
    if (!ground && mission != MI_LANDING) ac.throttle = s->engine == ENG_JET ? 0.7 : s->engine == ENG_HELI ? 0.5 : 0.8;
    if (s->glider) { ac.flaps_set = 0; ac.flaps = 0; ac.parking = 0; }
    if (s->glider && ground && mission != MI_LANDING) {
        V3 f = v3(-sin(yaw), 0, -cos(yaw));
        double L = fmin(1200, air->len - 120);
        ac.winch.active = 1; ac.winch.t = 0; ac.winch.anchor = v3(pos.x + f.x * L, air->elev + 1, pos.z + f.z * L);
        say("Winch launch: the cable pulls you up. K releases it.", 5);
    }
    if (s->engine == ENG_HELI && ground) ac.rpm = 100;
    throttle_in = ac.throttle;
    cam_q = ac.q; flight_t = 0; paused = 0; show_chart = 0; landing_grade_shown = 0;
    axis_pitch = axis_roll = axis_yaw = 0;
    ring_next = 0; ring_active = 0; ring_ms = 0; ring_t = 0;
    trip_from = ac.pos; trip_valid = !ground;
    mission_start(mission);
    if (mission == MI_RINGS) say("Ring course: fly through the rings. The clock starts at liftoff.", 6);
    if (mission == MI_LANDING) say("Land on the runway: touch down near the threshold, on the centerline, softly.", 6);
    state = MS_FLY;
    sel_plane = type;
}

/* ---------------------------------------------------------------- missions */
static void mission_update(V3 prev)
{
    /* money: a free-flight trip pays when you land 2.5 km or more from where you took off */
    if (ac.ev_liftoff) { trip_from = ac.pos; trip_valid = 1; }
    if (ac.ev_touchdown && sel_mission == MI_FREE && trip_valid && !ac.crashed) {
        int ok = ac.touch.water ? ac.spec->floats : in_airfield(ac.touch.pos.x, ac.touch.pos.z);
        double vs = -ac.touch.vs, score = 100 - clampd(fmax(0, vs - 1.5) * 14, 0, 75) - clampd(fabs(ac.touch.bank) * 1.2, 0, 20);
        double dist = hypot(ac.touch.pos.x - trip_from.x, ac.touch.pos.z - trip_from.z);
        int pay = ok ? reward_flight((int)(ac.spec - specs), dist, score) : 0;
        if (pay) { flights_done++; char t[64]; msg(t, sizeof(t), "Trip of %f km", dist / 1000); say(t, 4); reward(pay, "for the flight"); }
        if (ok) trip_from = ac.touch.pos;
    }
    mission_step(1.0 / 120);
    if (sel_mission == MI_RINGS) {
        if (!ring_active && ac.ev_liftoff) { ring_active = 1; ring_t = 0; }
        if (ring_active && ring_next < ring_count) {
            ring_t += 1.0 / 120;
            const Ring *r = &rings[ring_next];
            double d0 = vdot(vsub(prev, r->pos), r->dir), d1 = vdot(vsub(ac.pos, r->pos), r->dir);
            if (d0 < 0 && d1 >= 0) {
                double t = d0 / (d0 - d1);
                V3 p = vadd(prev, vscale(vsub(ac.pos, prev), t));
                if (vlen(vsub(p, r->pos)) < r->radius) {
                    ring_next++;
                    char t2[64]; msg(t2, sizeof(t2), "Ring %d / %d", ring_next, ring_count);
                    say(t2, 2); snd_once(SN_BEEP, 200);
                    if (ring_next == ring_count) {
                        ring_ms = (int)(ring_t * 1000);
                        char r2[96]; msg(r2, sizeof(r2), "Course complete: %f s%s", ring_t, best_ring_ms == 0 || ring_ms < best_ring_ms ? "  NEW BEST!" : "");
                        say(r2, 10);
                        if (best_ring_ms == 0 || ring_ms < best_ring_ms) { best_ring_ms = ring_ms; cfg_save(); }
                        ring_active = 0;
                    }
                }
            }
        }
    }
    if (sel_mission == MI_LANDING && ac.ev_touchdown && !landing_grade_shown) {
        const Airport *air = &W.airports[0];
        double u, v;
        rwy_local(air, ac.touch.pos.x, ac.touch.pos.z, &u, &v);
        double from_thr = air->app_sgn > 0 ? air->len / 2 - u : u + air->len / 2;   /* distance past the threshold */
        int score = 100;
        double vs = -ac.touch.vs;
        score -= (int)clampd(fabs(v) * 2.2, 0, 35);
        score -= (int)clampd(fmax(0, vs - 1.5) * 12, 0, 45);
        score -= (int)clampd(fabs(from_thr - 350) / 25, 0, 25);
        if (from_thr < 0 || from_thr > air->len || fabs(v) > air->width / 2 + 5 || ac.touch.water) score = 0;
        const char *grade = score >= 90 ? "PERFECT" : score >= 75 ? "Good landing" : score >= 50 ? "Rough landing" : score > 0 ? "Hard landing" : "Missed the runway";
        char t[96]; msg(t, sizeof(t), "%s: %d points", grade, score);
        say(t, 9);
        msg(t, sizeof(t), "sink %f m/s, %d m from the threshold, %d m off the centerline", vs, (int)from_thr, (int)fabs(v));
        say(t, 9);
        landing_grade_shown = 1;
    }
}

/* ---------------------------------------------------------------- camera */
static Quat q_slerp(Quat a, Quat b, double t)
{
    double d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0) { d = -d; b = (Quat){-b.x, -b.y, -b.z, -b.w}; }
    if (d > 0.9995) return q_norm((Quat){lerpd(a.x, b.x, t), lerpd(a.y, b.y, t), lerpd(a.z, b.z, t), lerpd(a.w, b.w, t)});
    double th = acos(d), s = sin(th), wa = sin((1 - t) * th) / s, wb = sin(t * th) / s;
    return (Quat){a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
}
static V3 cam_eye;
static void setup_camera(double dt, float fov)
{
    V3 target = ac.pos, eye, look, up;
    int type = (int)(ac.spec - specs);
    static const double dist[P_COUNT] = {11, 12, 9, 14, 19, 38, 15, 14, 16, 15, 22, 22, 46};
    static const V3 cockpit[P_COUNT] = {{0, 0.75, -1.0}, {0, 0.75, -1.0}, {0, 0.55, -0.4}, {0, 0.35, -1.2}, {0, 0.65, -3.5}, {0, 1.0, -12.5}, {0, 0.55, -1.7}, {0, 1.0, -0.6}, {0, 0.9, -3.4}, {0, 0.7, -3.0}, {0, 0.8, -6.5}, {0, 1.0, -2.6}, {0, 1.5, -13.6}};
    if (cam_mode == 1) {
        eye = vadd(ac.pos, q_rot(ac.q, cockpit[type]));
        look = q_rot(ac.q, v3(0, 0, -1)); up = q_rot(ac.q, v3(0, 1, 0));
        cam_q = ac.q;
    } else if (cam_mode == 2) {
        double d = dist[type] * 1.5;
        eye = vadd(target, v3(sin(orbit_yaw) * cos(orbit_pitch) * d, sin(orbit_pitch) * d, cos(orbit_yaw) * cos(orbit_pitch) * d));
        look = vsub(target, eye); up = v3(0, 1, 0);
    } else {
        cam_q = q_slerp(cam_q, ac.q, 1 - exp(-dt * 5));
        eye = vadd(ac.pos, q_rot(cam_q, v3(0, dist[type] * 0.22, dist[type])));
        look = vsub(vadd(ac.pos, q_rot(cam_q, v3(0, 0.6, -4))), eye); up = q_rot(cam_q, v3(0, 1, 0));
    }
    double g = ground_at(eye.x, eye.z) + 2;
    if (eye.y < g) eye.y = g;
    cam_eye = eye;
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(fov, (double)view_w / view_h, cam_mode == 1 ? 0.3 : 1.0, 60000);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    gluLookAt(eye.x, eye.y, eye.z, eye.x + look.x, eye.y + look.y, eye.z + look.z, up.x, up.y, up.z);
}

/* ---------------------------------------------------------------- scene */
static void render_scene(double dt, float fov, int menu_scene)
{
    float zen[3], hor[3];
    sky_colors(zen, hor);
    glClearColor(hor[0], hor[1], hor[2], 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    GLfloat fc[4] = {hor[0], hor[1], hor[2], 1};
    double fe = fog_end() * (0.5 + 0.5 * range_km[cfg.range] / 12.0);
    glFogfv(GL_FOG_COLOR, fc); glFogf(GL_FOG_START, (float)(fe * 0.25)); glFogf(GL_FOG_END, (float)fe);
    glDisable(GL_TEXTURE_2D);
    setup_camera(dt, fov);
    draw_sky(cam_eye.x, cam_eye.y, cam_eye.z);
    V3 look = q_rot(cam_mode == 1 ? ac.q : cam_q, v3(0, 0, -1));
    terrain_budget = state == MS_FLY ? 3 : 40;
    draw_terrain(cam_eye.x, cam_eye.z, atan2(-look.x, -look.z));
    draw_airports(cam_eye.x, cam_eye.z);
    draw_mission_props(cam_eye.x, cam_eye.z);
    if (sel_mission == MI_RINGS && state == MS_FLY) {
        for (int k = ring_next; k < ring_count && k < ring_next + 4; k++) {
            if (vlen(vsub(rings[k].pos, cam_eye)) > 14000) continue;
            if (k == ring_next) draw_ring(&rings[k], 1.0f, 0.85f, 0.1f, game_time); else draw_ring(&rings[k], 0.9f, 0.4f, 0.1f, game_time);
        }
    }
    draw_clouds(cam_eye.x, cam_eye.z);
    if (!(cam_mode == 1 && state == MS_FLY) || menu_scene) draw_aircraft_model(&ac, 0);
    draw_rain(cam_eye.x, cam_eye.y, cam_eye.z, ac.vel, game_time);
    glFinish();
}

/* ---------------------------------------------------------------- 2D */
static void text(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { bgx_text_shadow(c, x, y, s, color, scale); }
static void text_center(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { text(c, x - bgx_text_width(s, scale) / 2, y, s, color, scale); }
static void text_right(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { text(c, x - bgx_text_width(s, scale), y, s, color, scale); }
static int hit_box(int mx, int my, int x, int y, int w, int h) { return mx >= x && my >= y && mx < x + w && my < y + h; }
static int text_wrap(BgxCanvas *c, int x, int y, int max_w, const char *s, unsigned int color, int scale)
{
    char line[96];
    int n = 0;
    while (*s) {
        int e = 0;
        while (s[e] && s[e] != ' ') e++;
        if (n && bgx_text_width(line, scale) + (e + 1) * 8 * scale > max_w) { line[n] = 0; text(c, x, y, line, color, scale); y += 18 * scale; n = 0; }
        if (n) line[n++] = ' ';
        for (int i = 0; i < e && n < 94; i++) line[n++] = s[i];
        s += e;
        while (*s == ' ') s++;
    }
    if (n) { line[n] = 0; text(c, x, y, line, color, scale); y += 18 * scale; }
    return y;
}
static int button(BgxCanvas *c, int x, int y, int w, int h, const char *label, int hover, int selected)
{
    bgx_fill(c, x, y, w, h, selected ? 0x3a5a7a : hover ? 0x2a4058 : 0x18222e);
    bgx_frame(c, x, y, w, h, 1, selected ? 0xe0c060 : 0x506070);
    text_center(c, x + w / 2, y + (h - 16 * (ui > 1 ? 2 : 1)) / 2, label, 0xffffff, ui > 1 ? 2 : 1);
    return hover;
}

static void build_chart(void)
{
    for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {
        double h = sample_height(-WORLD_HALF + (x + 0.5) * 120.0, -WORLD_HALF + (y + 0.5) * 120.0);
        float r, g, b;
        if (h <= 0) { double d = clampd(-h / 170, 0, 1); r = (float)lerpd(0.7, 0.45, d); g = (float)lerpd(0.84, 0.66, d); b = (float)lerpd(0.92, 0.84, d); }
        else if (h < 60) { r = 0.69f; g = 0.82f; b = 0.58f; }
        else if (h < 200) { r = 0.82f; g = 0.82f; b = 0.6f; }
        else if (h < 500) { r = 0.82f; g = 0.72f; b = 0.54f; }
        else if (h < 900) { r = 0.68f; g = 0.58f; b = 0.46f; }
        else { r = 0.93f; g = 0.93f; b = 0.95f; }
        if (h > 0) {   /* hill shading */
            double hr = sample_height(-WORLD_HALF + (x + 1.5) * 120.0, -WORLD_HALF + (y + 0.5) * 120.0), hd = sample_height(-WORLD_HALF + (x + 0.5) * 120.0, -WORLD_HALF + (y + 1.5) * 120.0);
            float sh = (float)clampd(1 - ((hr - h) + (hd - h)) / 120.0 * 0.5, 0.6, 1.25);
            r *= sh; g *= sh; b *= sh;
        }
        chart_img[y * 256 + x] = (unsigned int)(clampd(r, 0, 1) * 255) << 16 | (unsigned int)(clampd(g, 0, 1) * 255) << 8 | (unsigned int)(clampd(b, 0, 1) * 255);
    }
}
/* ---------------------------------------------------------------- interface */
static int mouse_down, mouse_click, drag_throttle, drag_trim, ui_brake;
static unsigned char pending_hit[256];
static const char *const cam_names[3] = {"chase", "cockpit", "orbit"};

static void line2(BgxCanvas *c, int x0, int y0, int x1, int y1, unsigned int col, int th)
{
    int n = abs_i(x1 - x0) > abs_i(y1 - y0) ? abs_i(x1 - x0) : abs_i(y1 - y0);
    if (n == 0) n = 1;
    for (int i = 0; i <= n; i++) bgx_fill(c, x0 + (x1 - x0) * i / n - th / 2, y0 + (y1 - y0) * i / n - th / 2, th, th, col);
}
static void circle_line(BgxCanvas *c, int cx, int cy, int r, unsigned int col)
{
    for (int i = 0; i < 72; i++) { double a = i * 0.0872665; bgx_fill(c, cx + (int)(cos(a) * r), cy + (int)(sin(a) * r), 2, 2, col); }
}
static double to_speed(double ms) { return cfg.imperial ? ms * 1.944 : ms * 3.6; }
static double to_alt(double m) { return cfg.imperial ? m * 3.281 : m; }
static void wp_bearing(double *dist, double *brg)
{
    double dx = wp_x - ac.pos.x, dz = wp_z - ac.pos.z;
    *dist = hypot(dx, dz); *brg = fmod(atan2(dx, -dz) / DEG + 360, 360);
}
static void draw_chart(BgxCanvas *c, int clicked)
{
    int size = (view_h - 40) / 256 * 256;
    if (size < 256) size = 256;
    int sc = size / 256, x0 = (view_w - size) / 2, y0 = (view_h - size) / 2;
    bgx_blend(c, 0, 0, view_w, view_h, 0x000000, 170);
    for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) bgx_fill(c, x0 + x * sc, y0 + y * sc, sc, sc, chart_img[y * 256 + x]);
    bgx_frame(c, x0, y0, size, size, 2, 0xffffff);
    for (int g = 1; g < 6; g++) { bgx_blend(c, x0 + g * size / 6, y0, 1, size, 0x000000, 50); bgx_blend(c, x0, y0 + g * size / 6, size, 1, 0x000000, 50); }
    for (int n = 0; n < W.airport_count; n++) {
        int px = x0 + (int)((W.airports[n].x + WORLD_HALF) / (WORLD_HALF * 2) * size), py = y0 + (int)((W.airports[n].z + WORLD_HALF) / (WORLD_HALF * 2) * size);
        bgx_fill(c, px - 3, py - 3, 7, 7, 0xffffff); bgx_frame(c, px - 4, py - 4, 9, 9, 1, 0x000000);
        text(c, px + 8, py - 8, W.airports[n].short_name, 0xffffff, 1);
        text(c, px + 8, py + 4, W.airports[n].name, 0xffe8a0, 1);
    }
    if (sel_mission == MI_RINGS) for (int k = ring_next; k < ring_count; k++) {
        int px = x0 + (int)((rings[k].pos.x + WORLD_HALF) / (WORLD_HALF * 2) * size), py = y0 + (int)((rings[k].pos.z + WORLD_HALF) / (WORLD_HALF * 2) * size);
        bgx_fill(c, px - 2, py - 2, 5, 5, k == ring_next ? 0xffd800 : 0xe86a1a);
    }
    int vx = x0 + (int)((W.volcano.x + WORLD_HALF) / (WORLD_HALF * 2) * size), vy = y0 + (int)((W.volcano.z + WORLD_HALF) / (WORLD_HALF * 2) * size);
    text(c, vx - 24, vy - 6, "volcano", 0xff6030, 1);
    int px = x0 + (int)((ac.pos.x + WORLD_HALF) / (WORLD_HALF * 2) * size), py = y0 + (int)((ac.pos.z + WORLD_HALF) / (WORLD_HALF * 2) * size);
    if (clicked && hit_box(mouse_px, mouse_py, x0, y0, size, size)) {
        wp_x = ((mouse_px - x0) / (double)size) * WORLD_HALF * 2 - WORLD_HALF; wp_z = ((mouse_py - y0) / (double)size) * WORLD_HALF * 2 - WORLD_HALF; wp_active = 1;
    }
    if (wp_active) {
        int wx = x0 + (int)((wp_x + WORLD_HALF) / (WORLD_HALF * 2) * size), wy = y0 + (int)((wp_z + WORLD_HALF) / (WORLD_HALF * 2) * size);
        line2(c, px, py, wx, wy, 0x40e0ff, 2);
        bgx_fill(c, wx - 4, wy - 4, 9, 9, 0x40e0ff); bgx_frame(c, wx - 5, wy - 5, 11, 11, 1, 0x000000);
        double d, b; wp_bearing(&d, &b);
        char s[64]; msg(s, sizeof(s), "waypoint: %f km, bearing %d", d / 1000, (int)b);
        text(c, wx + 10, wy - 6, s, 0x40e0ff, 1);
    }
    V3 f = ac_fwd(&ac);
    for (int i = 0; i < 14; i++) bgx_fill(c, px + (int)(f.x * i), py + (int)(f.z * i), 2, 2, 0xff2020);
    bgx_fill(c, px - 3, py - 3, 6, 6, 0xff2020);
    text_center(c, view_w / 2, y0 - 18, "Flight chart: click sets a waypoint, Backspace clears, M closes", 0xffffff, 1);
    bgx_cursor(c, mouse_px, mouse_py);
}

/* pitch/roll sphere with a pitch ladder */
static void draw_attitude(BgxCanvas *c, int cx, int cy, int r, double k)
{
    double bank = ac_bank(&ac) * DEG, pitch = ac_pitch(&ac);
    double cb = cos(bank), sb = sin(bank), off = pitch * k;
    for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
        if (dx * dx + dy * dy > r * r) continue;
        int px = cx + dx, py = cy + dy;
        if (px < 0 || py < 0 || px >= c->width || py >= c->height) continue;
        double t = dy * cb + dx * sb, u = dx * cb - dy * sb, s = t - off;
        unsigned int col = s > 0 ? 0x7a4a22 : 0x2a6bd1;
        if (fabs(s) < 1.0) col = 0xffffff;
        for (int d = -20; d <= 20; d += 10) {
            if (!d) continue;
            double tl = off - d * k;
            if (fabs(t - tl) < 0.8 && fabs(u) < (abs_i(d) == 10 ? 12 : 7) * ui) col = 0xffffff;
        }
        c->pixels[py * c->width + px] = col;
    }
    circle_line(c, cx, cy, r, 0x8090a0);
    bgx_fill(c, cx - 30 * r / 50, cy - 1, 20 * r / 50, 3, 0xffd400); bgx_fill(c, cx + 10 * r / 50, cy - 1, 20 * r / 50, 3, 0xffd400); bgx_fill(c, cx - 2, cy - 2, 5, 5, 0xffd400);
}

static void draw_tape(BgxCanvas *c, int x, int y, int h, double value, double per_unit, int step, int right, const char *unit)
{
    int w = 66 * ui;
    bgx_blend(c, x, y, w, h, 0x08101a, 130);
    double lo = value - (h / 2.0) / per_unit, hi = value + (h / 2.0) / per_unit;
    for (int v = (int)(lo / step) * step; v <= hi; v += step) {
        if (v < 0 && value >= 0 && v < -step) continue;
        int py = y + h / 2 - (int)((v - value) * per_unit);
        if (py < y + 2 || py > y + h - 4) continue;
        int major = ((v / step) % 2) == 0;
        bgx_fill(c, right ? x : x + w - (major ? 12 : 7), py, major ? 12 : 7, 1, 0xd0e0f0);
        if (major) { char s[16]; msg(s, sizeof(s), "%d", v); text(c, right ? x + 16 : x + 6, py - 8, s, 0xc0d0e0, 1); }
    }
    char s[16]; msg(s, sizeof(s), "%d", (int)value);
    int bw = 50 * ui, bx = right ? x + w - bw : x;
    bgx_fill(c, bx, y + h / 2 - 11 * ui, bw, 22 * ui, 0x0a1a28); bgx_frame(c, bx, y + h / 2 - 11 * ui, bw, 22 * ui, 1, 0xffffff);
    text_center(c, bx + bw / 2, y + h / 2 - 8 * ui, s, 0xffffff, ui);
    text_center(c, x + w / 2, y - 14, unit, 0x90a8c0, 1);
}

static int small_button(BgxCanvas *c, int x, int y, int w, int h, const char *label, int on, int *hover_out)
{
    int hover = hit_box(mouse_px, mouse_py, x, y, w, h);
    bgx_fill(c, x, y, w, h, on ? 0x2a6a4a : hover ? 0x2a4058 : 0x101c28);
    bgx_frame(c, x, y, w, h, 1, on ? 0x60e090 : 0x506070);
    text_center(c, x + w / 2, y + (h - 16) / 2, label, 0xffffff, 1);
    if (hover_out) *hover_out = hover;
    return hover && mouse_click;
}

static void dial(BgxCanvas *c, int cx, int cy, int r, const char *label)
{
    bgx_fill(c, cx - r, cy - r, 2 * r + 1, 2 * r + 1, 0x0c1218);
    circle_line(c, cx, cy, r, 0xc0c8d0);
    text_center(c, cx, cy + r / 2, label, 0x8090a0, 1);
}
static void needle(BgxCanvas *c, int cx, int cy, int r, double ang, unsigned int col)
{
    line2(c, cx, cy, cx + (int)(sin(ang) * r), cy - (int)(cos(ang) * r), col, 2);
}
static void dial_ticks(BgxCanvas *c, int cx, int cy, int r, int n, double a0, double a1)
{
    for (int i = 0; i <= n; i++) { double a = a0 + (a1 - a0) * i / n; line2(c, cx + (int)(sin(a) * (r - 5)), cy - (int)(cos(a) * (r - 5)), cx + (int)(sin(a) * r), cy - (int)(cos(a) * r), 0xe0e8f0, 1); }
}
static void draw_dials(BgxCanvas *c)
{
    int r = 34 * ui / 2 + 6, y = view_h - r - 10, gap = 2 * r + 8, x0 = 392 + r;
    bgx_blend(c, 380, y - r - 6, view_w - 380, 2 * r + 16, 0x14181c, 215);
    const Spec *s = ac.spec;
    double vne = s->vne > 0 ? s->vne : 80;
    char t[16];
    /* airspeed */
    dial(c, x0, y, r, "ASI"); dial_ticks(c, x0, y, r, 10, -2.4, 2.4);
    needle(c, x0, y, r - 6, -2.4 + 4.8 * clampd(ac.ias / (vne * 1.1), 0, 1), 0xffffff);
    msg(t, sizeof(t), "%d", (int)to_speed(ac.ias)); text_center(c, x0, y - r / 2, t, 0xffd060, 1);
    /* attitude */
    draw_attitude(c, x0 + gap, y, r, 1.2 * r / 28);
    /* altimeter */
    dial(c, x0 + 2 * gap, y, r, "ALT"); dial_ticks(c, x0 + 2 * gap, y, r, 10, 0, 6.283);
    needle(c, x0 + 2 * gap, y, r - 6, fmod(ac.pos.y / 1000.0, 1.0) * 6.283, 0xffffff);
    needle(c, x0 + 2 * gap, y, r - 14, fmod(ac.pos.y / 10000.0, 1.0) * 6.283, 0xffd060);
    /* heading */
    dial(c, x0 + 3 * gap, y, r, "HDG");
    double hd = ac_heading(&ac) * DEG;
    for (int i = 0; i < 12; i++) { double a = i * 0.5236 - hd; line2(c, x0 + 3 * gap + (int)(sin(a) * (r - 6)), y - (int)(cos(a) * (r - 6)), x0 + 3 * gap + (int)(sin(a) * r), y - (int)(cos(a) * r), i == 0 ? 0xff4040 : 0xe0e8f0, 1); }
    needle(c, x0 + 3 * gap, y, r - 12, 0, 0xffd060);
    if (wp_active) { double d, b; wp_bearing(&d, &b); needle(c, x0 + 3 * gap, y, r - 8, b * DEG - hd, 0x40e0ff); }
    /* vertical speed */
    dial(c, x0 + 4 * gap, y, r, "VSI");
    double vs = s->glider ? ac.te : ac.vel.y;
    dial_ticks(c, x0 + 4 * gap, y, r, 10, -2.4, 2.4);
    needle(c, x0 + 4 * gap, y, r - 6, clampd(vs / 15.0, -1, 1) * 2.4, vs >= 0 ? 0x80ff90 : 0xff9070);
    /* engine */
    dial(c, x0 + 5 * gap, y, r, s->engine == ENG_HELI ? "ROTOR" : s->engine == ENG_JET ? "N1" : s->engine == ENG_NONE ? "G" : "RPM");
    dial_ticks(c, x0 + 5 * gap, y, r, 8, -2.4, 2.4);
    double ev = s->engine == ENG_PROP ? ac.rpm / 3000.0 : s->engine == ENG_NONE ? (ac.g_smooth + 2) / 8.0 : ac.rpm / 110.0;
    needle(c, x0 + 5 * gap, y, r - 6, -2.4 + 4.8 * clampd(ev, 0, 1), 0xffffff);
}

static void draw_radar(BgxCanvas *c, int x0, int y0, int size)
{
    int half = size / 2, cx = (int)((ac.pos.x + WORLD_HALF) / 120.0), cz = (int)((ac.pos.z + WORLD_HALF) / 120.0);
    for (int j = 0; j < size; j++) for (int i = 0; i < size; i++) {
        int mx = cx - half / 2 + i / 2, mz = cz - half / 2 + j / 2;
        unsigned int col = 0x101820;
        if (mx >= 0 && mz >= 0 && mx < 256 && mz < 256) col = chart_img[mz * 256 + mx];
        int px = x0 + i, py = y0 + j;
        if (px < c->width && py < c->height) c->pixels[py * c->width + px] = ((col & 0xfefefe) >> 1) + ((c->pixels[py * c->width + px] & 0xfefefe) >> 1) + 0x101010;
    }
    for (int n = 0; n < W.airport_count; n++) {
        int px = x0 + half + (int)((W.airports[n].x - ac.pos.x) / 60.0), py = y0 + half + (int)((W.airports[n].z - ac.pos.z) / 60.0);
        if (px > x0 + 2 && py > y0 + 2 && px < x0 + size - 3 && py < y0 + size - 3) bgx_fill(c, px - 2, py - 2, 5, 5, 0xffffff);
    }
    if (sel_mission == MI_RINGS && ring_next < ring_count) {
        int px = x0 + half + (int)((rings[ring_next].pos.x - ac.pos.x) / 60.0), py = y0 + half + (int)((rings[ring_next].pos.z - ac.pos.z) / 60.0);
        if (px > x0 + 2 && py > y0 + 2 && px < x0 + size - 3 && py < y0 + size - 3) bgx_fill(c, px - 2, py - 2, 5, 5, 0xffd800);
    }
    if (wp_active) {
        int px = x0 + half + (int)((wp_x - ac.pos.x) / 60.0), py = y0 + half + (int)((wp_z - ac.pos.z) / 60.0);
        if (px > x0 + 2 && py > y0 + 2 && px < x0 + size - 3 && py < y0 + size - 3) bgx_fill(c, px - 2, py - 2, 5, 5, 0x40e0ff);
    }
    V3 f = ac_fwd(&ac);
    line2(c, x0 + half, y0 + half, x0 + half + (int)(f.x * 10), y0 + half + (int)(f.z * 10), 0xff3030, 2);
    bgx_fill(c, x0 + half - 2, y0 + half - 2, 5, 5, 0xff3030);
    bgx_frame(c, x0, y0, size, size, 1, 0x8090a0);
    text(c, x0 + 3, y0 + 2, "N", 0xffffff, 1);
}

static void draw_warnings(BgxCanvas *c, double agl)
{
    const char *list[4]; int level[4], n = 0;
    const Spec *s = ac.spec;
    if (ac.fuel <= 0) { list[n] = "OUT OF FUEL"; level[n++] = 2; } else if (ac.fuel < 0.15) { list[n] = "LOW FUEL"; level[n++] = 1; }
    if (ac.stall > 0.5) { list[n] = "STALL"; level[n++] = 2; }
    if (agl < 120 && ac.vel.y < -6 && !ac.on_ground) { list[n] = "PULL UP"; level[n++] = 2; }
    if (s->vne > 0 && ac.ias > s->vne * 0.98 && s->engine != ENG_HELI) { list[n] = "OVERSPEED"; level[n++] = 2; }
    if (s->retract && !ac.gear_down && agl < 150 && ac.ias < s->vso * 1.6 && !ac.on_ground && n < 4) { list[n] = "GEAR!"; level[n++] = 1; }
    if (s->engine == ENG_HELI && ac.vrs > 0.4 && n < 4) { list[n] = "VORTEX RING: push the stick forward"; level[n++] = 2; }
    int blink = (int)(game_time * 3.3) % 2 == 0;
    for (int i = 0; i < n && i < 4; i++) {
        if (level[i] == 2 && !blink) continue;
        int tw = bgx_text_width(list[i], 2 * ui / 1) + 30, y = view_h / 5 + i * 34 * ui;
        bgx_blend(c, view_w / 2 - tw / 2, y - 4, tw, 28 * ui, level[i] == 2 ? 0x780000 : 0x5a3c00, 170);
        bgx_frame(c, view_w / 2 - tw / 2, y - 4, tw, 28 * ui, 2, level[i] == 2 ? 0xff4040 : 0xffb020);
        text_center(c, view_w / 2, y + 2 * ui, list[i], level[i] == 2 ? 0xff5050 : 0xffb020, 2 * ui > 2 ? 2 : 1 + (ui > 1));
    }
}

static void draw_hud(BgxCanvas *c)
{
    char s[128];
    int W2 = c->width, H = c->height;
    const Spec *sp = ac.spec;
    double agl = ac.pos.y - ground_at(ac.pos.x, ac.pos.z);
    if (hud_on && !ac.crashed) {
        int cockpit = cam_mode == 1;
        /* tapes */
        int th = 200 * ui > H / 2 ? H / 2 : 200 * ui;
        if (!cockpit || sp->engine != ENG_PROP) {
            draw_tape(c, 14, H / 2 - th / 2 - 20, th, to_speed(ac.ias), cfg.imperial ? 1.6 : 0.9 * ui, cfg.imperial ? 10 : 20, 0, cfg.imperial ? "kt" : "km/h");
            draw_tape(c, W2 - 14 - 66 * ui, H / 2 - th / 2 - 20, th, to_alt(ac.pos.y), cfg.imperial ? 0.12 * ui : 0.4 * ui, cfg.imperial ? 200 : 50, 1, cfg.imperial ? "ft" : "m");
            double vs = sp->glider ? ac.te : ac.vel.y;
            msg(s, sizeof(s), cfg.imperial ? "VS %d fpm" : "VS %f m/s", cfg.imperial ? (int)(vs * 196.85) : vs);
            text_right(c, W2 - 14, H / 2 + th / 2 - 8, s, vs >= 0 ? 0x80ff90 : 0xff9070, 1);
            msg(s, sizeof(s), "AGL %d", (int)to_alt(agl)); text_right(c, W2 - 14, H / 2 + th / 2 + 6, s, 0xa0c0e0, 1);
        }
        /* heading strip */
        double hd = ac_heading(&ac);
        bgx_blend(c, W2 / 2 - 110 * ui, 8, 220 * ui, 22 * ui, 0x08101a, 130);
        for (int d = -50; d <= 50; d += 5) {
            int deg = ((int)floor(hd / 5) * 5 + d + 360) % 360, px = W2 / 2 + (int)((deg - hd + (d < -180 ? 360 : 0)) * 1.6 * ui + (hd - floor(hd / 5) * 5) * 0);
            (void)px;
        }
        for (int d = -60; d <= 60; d++) {
            double deg = floor(hd) + d;
            int dd = ((int)deg % 360 + 360) % 360, px = W2 / 2 + (int)((deg - hd) * 2.6 * ui);
            if (abs_i(px - W2 / 2) > 105 * ui) continue;
            if (dd % 10 == 0) { bgx_fill(c, px, 8, 1, 10, 0xd0e0f0); char t[8]; msg(t, sizeof(t), "%d", dd / 10 % 36 == 0 ? 36 : dd / 10); text_center(c, px, 17, dd % 90 == 0 ? (dd == 0 ? "N" : dd == 90 ? "E" : dd == 180 ? "S" : "W") : t, dd % 90 == 0 ? 0xffd060 : 0x90a8c0, 1); }
            else if (dd % 5 == 0) bgx_fill(c, px, 8, 1, 5, 0xa0b0c0);
        }
        bgx_fill(c, W2 / 2 - 1, 30, 3, 5, 0xffd400);
        msg(s, sizeof(s), "%d", (int)hd); text_center(c, W2 / 2, 36, s, 0xffffff, 1);
        if (wp_active) { double d, b; wp_bearing(&d, &b); msg(s, sizeof(s), "WP %f km  brg %d", d / 1000, (int)b); text_center(c, W2 / 2, 52, s, 0x40e0ff, 1); }
        /* flight path marker */
        if (cam_mode != 1 && vlen(ac.vel) > 15) {
            /* project the velocity direction: use a point 400 m ahead along the velocity */
        }
        /* panel (bottom left) */
        int pw = 360, ph = 128, x = 16, y = H - ph - 12;
        if (cockpit && sp->engine == ENG_PROP) draw_dials(c);
        {
            bgx_blend(c, x, y, pw, ph, 0x08101a, 160);
            bgx_frame(c, x, y, pw, ph, 1, 0x405060);
            draw_attitude(c, x + 64, y + ph / 2, 50, 2.2);
            int tx = x + 136, tt = y + 18, tht = ph - 40;
            const char *lever = sp->engine == ENG_HELI ? "COLL" : sp->glider ? "BRAKE" : "THR";
            text_center(c, tx + 9, y + 3, lever, 0x90a8c0, 1);
            bgx_fill(c, tx, tt, 18, tht, 0x1a2430); bgx_frame(c, tx - 1, tt - 1, 20, tht + 2, 1, 0x506070);
            double tv = sp->glider ? ac.speedbrake : ac.throttle;
            int fy = tt + (int)(tht * (1 - tv));
            bgx_fill(c, tx, fy, 18, tt + tht - fy, tv > 0.8 ? 0xe0a030 : 0x30c060);
            int knob = tt + (int)(tht * (1 - (sp->glider ? ac.speedbrake : throttle_in)));
            bgx_fill(c, tx - 8, knob - 5, 34, 10, drag_throttle ? 0xffffff : 0xc0d0e0); bgx_frame(c, tx - 8, knob - 5, 34, 10, 1, 0x101820);
            if (sp->engine == ENG_JET && ac.ab > 0.05) bgx_fill(c, tx - 3, tt - 6, 24, 5, 0x60a0ff);
            msg(s, sizeof(s), "%d%%", (int)(tv * 100)); text_center(c, tx + 9, y + ph - 16, s, 0xffffff, 1);
            if (mouse_click && hit_box(mouse_px, mouse_py, tx - 10, tt - 8, 40, tht + 16) && !sp->glider) drag_throttle = 1;
            if (!mouse_down) drag_throttle = 0;
            if (drag_throttle) throttle_in = clampd(1 - (mouse_py - tt) / (double)tht, 0, 1);
            /* rows */
            int px = x + 172, py = y + 22;
            #define ROW(k, v, col) do { text(c, px, py - 6, k, 0x90a8c0, 1); text_right(c, px + 170, py - 6, v, col, 1); py += 17; } while (0)
            if (sp->engine == ENG_HELI) {
                msg(s, sizeof(s), "%d%%", (int)ac.rpm); ROW("Rotor rpm", s, ac.rpm < 88 ? 0xff5050 : ac.rpm < 97 ? 0xffb020 : 0xffffff);
                msg(s, sizeof(s), "%f", ac.thrust / (ac_mass(&ac) * GRAV)); ROW("Thrust / weight", s, ac.vrs > 0.4 ? 0xff5050 : 0xffffff);
            } else if (sp->glider) {
                msg(s, sizeof(s), "%f m/s", ac.te); ROW("Variometer", s, ac.te > 0.5 ? 0x60ff60 : 0xffffff);
                ROW("Winch", ac.winch.active ? "attached" : "released", ac.winch.active ? 0xffd23f : 0xffffff);
                msg(s, sizeof(s), "%f m/s", lift_now); ROW("Air", s, lift_now > 0.5 ? 0x60ff60 : lift_now < -0.8 ? 0xffb020 : 0xffffff);
            } else {
                if (sp->engine == ENG_PROP) { msg(s, sizeof(s), "%d rpm", (int)ac.rpm); ROW("Engine", s, ac.rpm > 2650 ? 0xffb020 : 0xffffff); }
                else { msg(s, sizeof(s), "%d%%%s", (int)ac.rpm, ac.ab > 0.5 ? " AB" : ""); ROW("N1", s, ac.ab > 0.5 ? 0x6ab8ff : 0xffffff); }
                static const char *const fl[4] = {"UP", "10", "20", "30"};
                ROW("Flaps", sp->no_flaps ? "none" : fl[ac.flaps_set], 0xffffff);
                const char *g = !sp->retract ? (sp->floats ? "floats" : "fixed") : ac.gear_t < 0.02 ? "DOWN" : ac.gear_t > 0.98 ? "UP" : "moving";
                ROW("Gear", g, ac.gear_t < 0.02 && sp->retract ? 0x60ff60 : 0xffffff);
            }
            msg(s, sizeof(s), "%d%%", (int)(ac.fuel * 100)); ROW("Fuel", s, ac.fuel < 0.15 ? 0xff5050 : 0xffffff);
            msg(s, sizeof(s), "%f g", ac.g_smooth); ROW("G load", s, ac.g_smooth > sp->g_limit ? 0xff5050 : 0xffffff);
            #undef ROW
            /* trim slider */
            int trx = x + pw - 14, trt = y + 14, trh = ph - 28;
            bgx_fill(c, trx - 3, trt, 6, trh, 0x1a2430);
            int ty2 = trt + trh / 2 - (int)(ac.trim * trh / 2);
            bgx_fill(c, trx - 7, ty2 - 2, 14, 5, fabs(ac.trim) > 0.02 ? 0x6ab8ff : 0x90a0b0);
            text_center(c, trx, trt - 12, "T", 0x90a8c0, 1);
            if (mouse_click && hit_box(mouse_px, mouse_py, trx - 10, trt, 20, trh)) drag_trim = 1;
            if (!mouse_down) drag_trim = 0;
            if (drag_trim) ac.trim = clampd(1 - 2 * (mouse_py - trt) / (double)trh, -1, 1);
            /* status flags */
            char fl2[128]; int n = 0; fl2[0] = 0;
            #define FLAG(t) do { const char *q = t; if (n) { fl2[n++] = ' '; fl2[n++] = '|'; fl2[n++] = ' '; } while (*q && n < 120) fl2[n++] = *q++; fl2[n] = 0; } while (0)
            if (ac.brakes > 0.5) FLAG(ac.parking ? "PARKING BRAKE" : "BRAKE");
            if (ac.speedbrake > 0.5) FLAG(sp->spoilers ? "SPOILERS" : "AIR BRAKE");
            if (ac.winch.active) FLAG("WINCH");
            if (sp->engine == ENG_HELI && ac.on_ground && ac.rpm < 95) FLAG("ROTOR SPIN-UP");
            #undef FLAG
            text(c, x + 8, y - 14, fl2, 0xffb020, 1);
            /* click buttons above the panel */
            int bx = x, by = y - 34, bw = 56, bh = 18, hov;
            if (small_button(c, bx, by, bw, bh, "FLAPS", 0, &hov) && !sp->no_flaps && sp->engine != ENG_HELI) pending_hit[0x21] = 1;
            if (small_button(c, bx + 60, by, bw, bh, "GEAR", sp->retract && ac.gear_down, &hov) && sp->retract) pending_hit[0x22] = 1;
            small_button(c, bx + 120, by, bw, bh, "BRAKE", 0, &hov); if (hov && mouse_down) ui_brake = 1;
            if (small_button(c, bx + 180, by, bw, bh, "CAM", 0, &hov)) pending_hit[0x2e] = 1;
            if (small_button(c, bx + 240, by, bw, bh, "MAP", 0, &hov)) pending_hit[0x32] = 1;
            if (small_button(c, bx + 300, by, bw, bh, "HELP", 0, &hov)) pending_hit[0x23] = 1;
            if (sp->glider && small_button(c, bx + 364, by, 80, bh, "RELEASE", 0, &hov)) pending_hit[0x25] = 1;
            if (sp->engine == ENG_JET && sp->t_ab > sp->t_dry) { small_button(c, bx + 364, by, 90, bh, "AFTERBURN", ac.ab_on, &hov); if (hov && mouse_down) pending_hit[0x0f] = 1; }
        }
        /* radar and top info */
        if (!cockpit || sp->engine != ENG_PROP) draw_radar(c, W2 - 14 - 110 * ui, 40 + (ui > 1 ? 10 : 0), 110 * ui > 150 ? 150 : 110 * ui);
        bgx_blend(c, 12, 8, 250, 56, 0x08101a, 130);
        msg(s, sizeof(s), "%s  |  %s", sp->name, cam_names[cam_mode]); text(c, 20, 12, s, 0xffffff, 1);
        msg(s, sizeof(s), "%d:00  %s  %s  %d fps", (int)tod, season_names[season], weathers[weather_id].name, bxgl_fps()); text(c, 20, 28, s, 0x90a8c0, 1);
        const char *place = agl > 1000 ? "high altitude" : sample_height(ac.pos.x, ac.pos.z) < 0 ? "over the sea" : "over land";
        for (int n = 0; n < W.airport_count; n++) if (hypot(W.airports[n].x - ac.pos.x, W.airports[n].z - ac.pos.z) < 2500) place = W.airports[n].name;
        text(c, 20, 44, place, 0x90a8c0, 1);
        if (sel_mission == MI_RINGS) {
            double t = ring_active ? ring_t : ring_ms / 1000.0;
            bgx_blend(c, W2 / 2 - 100 * ui, 62, 200 * ui, 40 * ui, 0x281e00, 150);
            msg(s, sizeof(s), "%d:%d%d", (int)t / 60, (int)fmod(t, 60) / 10, (int)fmod(t, 10)); text_center(c, W2 / 2, 66, s, 0xffd23f, 2);
            msg(s, sizeof(s), "RING %d / %d%s", ring_next < ring_count ? ring_next + 1 : ring_count, ring_count, ring_active || ring_next >= ring_count ? "" : "  (liftoff starts the clock)");
            text_center(c, W2 / 2, 66 + 18 * ui, s, 0xffd23f, 1);
            if (ring_next < ring_count) {   /* arrow toward the next ring */
                V3 d = vsub(rings[ring_next].pos, ac.pos);
                double brg = fmod(atan2(d.x, -d.z) / DEG + 360, 360) - hd;
                msg(s, sizeof(s), "next ring %d m, %s %d deg", (int)vlen(d), brg > 180 || (brg < 0 && brg > -180) ? "left" : "right", (int)fabs(brg > 180 ? 360 - brg : brg < -180 ? 360 + brg : brg));
                text_center(c, W2 / 2, 66 + 32 * ui, s, 0xc0c8d0, 1);
            }
            if (best_ring_ms) { msg(s, sizeof(s), "record %f s", best_ring_ms / 1000.0); text_right(c, W2 - 14, H - 14, s, 0xffd23f, 1); }
        }
        /* hints */
        if (ac.on_ground && ac.parking && ac.throttle < 0.05 && !paused) text_center(c, W2 / 2, H * 3 / 4 - 10, "Parking brake on. Raise the throttle: hold Shift (or PgUp), or drag the lever on the panel.", 0xffffff, 1);
        if (sp->engine == ENG_HELI && ac.on_ground && ac.rpm < 95) { msg(s, sizeof(s), "Rotor spin-up: %d%%", (int)ac.rpm); text_center(c, W2 / 2, H * 0.7, s, 0xffd23f, 1); }
        else if (sp->engine == ENG_HELI && ac.on_ground && ac.throttle < 0.3 && ac.ground_time > 1) text_center(c, W2 / 2, H * 3 / 4 - 10, "Shift: collective up   W/S/A/D: tilt the disc   Q/E: pedals", 0xffffff, 1);
        if (ac.winch.active) text_center(c, W2 / 2, H * 0.7, ac.on_ground ? "The winch pulls the cable..." : "WINCH: pull back gently (S) to about 35 degrees. K releases the cable.", 0xffd23f, 1);
        draw_warnings(c, agl);
    }
    for (int i = 0; i < 3; i++) if (toast_t[i] > 0) text_center(c, W2 / 2, H / 4 + i * 20, toast[i], 0xffffff, 1 + (ui > 1));
    if (ac.crashed) {
        bgx_blend(c, 0, 0, W2, H, 0x300000, 130);
        text_center(c, W2 / 2, H / 3, "CRASHED", 0xff4040, 4 * ui);
        text_center(c, W2 / 2, H / 3 + 70 * ui, ac.reason, 0xffffff, 2 * ui);
        text_center(c, W2 / 2, H / 3 + 110 * ui, "Space: fly again    Esc: menu", 0xc0c8d0, ui);
    }
    if (cfg.fps) { msg(s, sizeof(s), "fps %d  %dx%d", bxgl_fps(), view_w, view_h); text(c, W2 - 160 * ui, H - 30, s, 0xffff80, 1); }
    if (paused) {
        bgx_blend(c, 0, 0, W2, H, 0x000000, 140);
        text_center(c, W2 / 2, H / 2 - 30 * ui, "PAUSED", 0xffffff, 3 * ui);
        text_center(c, W2 / 2, H / 2 + 20 * ui, "P: resume   S: settings   Esc: menu", 0xc0c8d0, ui);
    }
    bgx_cursor(c, mouse_px, mouse_py);
}

static void draw_help(BgxCanvas *c)
{
    int W2 = c->width, y = 40;
    bgx_blend(c, 0, 0, W2, c->height, 0x000000, 190);
    static const char *const lines[] = {
        "W / S pitch (S = nose up)    A / D roll    Q / E rudder", "Shift / X more / less throttle (collective for the helicopter)",
        "F flaps    G gear    B brakes    Space air brake / spoilers", "Tab afterburner (Sokol)    K release the winch cable",
        ", . / trim    O hover assist is not in this version", "C camera: chase, cockpit, orbit (mouse in orbit view)",
        "M chart    U units    I hide the instruments    P pause", "[ ] time of day    R restart    Y mouse yoke    F3 frame rate", "Esc: back to the menu",
        "", "Helicopter: throttle is the collective. Do not descend fast without forward speed:", "the rotor falls into its own wash (vortex ring). Push the stick forward to recover.",
        "Glider: the winch pulls you up; K releases. Fly under cumulus clouds for thermals,", "and along windward slopes for ridge lift."};
    text_center(c, W2 / 2, 14, "SKYFORGE - controls", 0xffe080, 2 * ui);
    for (unsigned int i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) { text_center(c, W2 / 2, y + 40 * ui, lines[i], 0xe0e8f0, ui); y += 20 * ui; }
}

/* ---------------------------------------------------------------- settings panel */
static void settings_panel(BgxCanvas *c, int clicked, int dir, int updown, int enter, int esc)
{
    int W2 = c->width, H = c->height, pw = 440 * ui, rowh = 30 * ui, ph = rowh * 8 + 60 * ui, x0 = (W2 - pw) / 2, y0 = (H - ph) / 2;
    bgx_blend(c, 0, 0, W2, H, 0x000000, 120);
    bgx_fill(c, x0, y0, pw, ph, 0x101820);
    bgx_frame(c, x0, y0, pw, ph, 1, 0x607080);
    text_center(c, W2 / 2, y0 + 10 * ui, "SETTINGS", 0xffe080, 2 * ui);
    static char r[8][64];
    msg(r[0], 64, "View distance: %s", range_names[cfg.range]);
    msg(r[1], 64, "Terrain detail: %s", detail_names[cfg.detail]);
    msg(r[2], 64, "Volume: %d / 10", cfg.volume);
    msg(r[3], 64, "Units: %s", cfg.imperial ? "knots, feet" : "km/h, meters");
    msg(r[4], 64, "Invert pitch: %s", cfg.invert ? "On" : "Off");
    msg(r[5], 64, "Mouse as yoke: %s", cfg.mouse_yoke ? "On" : "Off");
    msg(r[6], 64, "Show FPS: %s", cfg.fps ? "On" : "Off");
    msg(r[7], 64, "Back");
    for (int i = 0; i < 8; i++) {
        int y = y0 + 40 * ui + i * rowh, hover = hit_box(mouse_px, mouse_py, x0 + 10 * ui, y, pw - 20 * ui, rowh - 4 * ui);
        button(c, x0 + 10 * ui, y, pw - 20 * ui, rowh - 4 * ui, r[i], hover, set_row == i);
        if (hover && clicked) { set_row = i; if (i == 7) enter = 1; else dir = mouse_px > x0 + pw / 2 ? 1 : -1; }
    }
    if (updown) set_row = (set_row + 8 + updown) % 8;
    if (dir) {
        switch (set_row) {
        case 0: cfg.range = (cfg.range + 3 + dir) % 3; view_range_km = range_km[cfg.range]; break;
        case 1: cfg.detail = (cfg.detail + 3 + dir) % 3; lod_bias = cfg.detail; terrain_invalidate(); break;
        case 2: cfg.volume = clampi(cfg.volume + dir, 0, 10); if (snd_ready) bsnd_volume(cfg.volume * 256 / 10); break;
        case 3: cfg.imperial = !cfg.imperial; break;
        case 4: cfg.invert = !cfg.invert; break;
        case 5: cfg.mouse_yoke = !cfg.mouse_yoke; break;
        case 6: cfg.fps = !cfg.fps; break;
        }
    }
    if (enter || esc) { if (set_row == 7 || esc) { settings_open = 0; cfg_save(); } }
    bgx_cursor(c, mouse_px, mouse_py);
}

/* ---------------------------------------------------------------- menu */
static void menu_frame(BgxCanvas *c, double dt, int clicked, int dir, int enter, int updown)
{
    static double orbit;
    orbit += dt * 0.35;
    int W2 = c->width, H = c->height;
    /* the aircraft turns over the main airport */
    const Airport *air = &W.airports[0];
    ac_reset(&ac, &specs[sel_plane], v3(air->x, air->elev + 220, air->z), 0, 0, 0);
    ac.q = q_euler(orbit * 0.5, 0.08, 0.0);
    ac.rpm = 2200; ac.prop_angle = orbit * 30; ac.gear_t = 0; ac.pos.y = air->elev + 220;
    cam_mode = 2; orbit_yaw = orbit * 0.5 + 0.6; orbit_pitch = 0.12;
    render_scene(dt, 55, 1);
    bgx_blend(c, 0, 0, W2, H, 0x000000, 70);
    int pw = 340 * ui, x0 = 36 * ui, y0 = 100 * ui, rowh = 30 * ui;
    text(c, x0, 24 * ui, "SKYFORGE", 0xffe080, 4 * ui);
    text(c, x0, 24 * ui + 66 * ui, "flight simulator for Barnix", 0xc0c8d0, ui);
    static char l[9][80];
    msg(l[0], 80, "Aircraft: %s", specs[sel_plane].name);
    msg(l[1], 80, "Start: %s", spawn_names[sel_spawn]);
    msg(l[2], 80, "Mode: %s", mission_names[sel_mission]);
    msg(l[3], 80, "Season: %s", season_names[sel_season]);
    msg(l[4], 80, "Weather: %s", weathers[sel_weather].name);
    msg(l[5], 80, "Time: %d:00", sel_tod);
    const char *rows[9] = {"FLY", l[0], l[1], l[2], l[3], l[4], l[5], "SETTINGS", "QUIT"};
    for (int i = 0; i < 9; i++) {
        int y = y0 + i * rowh, hover = hit_box(mouse_px, mouse_py, x0, y, pw, rowh - 4 * ui);
        button(c, x0, y, pw, rowh - 4 * ui, rows[i], hover, menu_row == i);
        if (hover && clicked) { menu_row = i; if (i == 0) enter = 4; else if (i == 7) enter = 3; else if (i == 8) enter = 2; else dir = mouse_px > x0 + pw / 2 ? 1 : -1; }
    }
    if (updown) menu_row = (menu_row + 9 + updown) % 9;
    if (dir) {
        switch (menu_row) {
        case 1: sel_plane = (sel_plane + P_COUNT + dir) % P_COUNT; break;
        case 2: sel_spawn = (sel_spawn + 6 + dir) % 6; break;
        case 3: sel_mission = (sel_mission + MI_COUNT + dir) % MI_COUNT; break;
        case 4: sel_season = (sel_season + 3 + dir) % 3; season = sel_season; terrain_invalidate(); break;
        case 5: sel_weather = (sel_weather + 6 + dir) % 6; weather_id = sel_weather; break;
        case 6: sel_tod = (sel_tod + 24 + dir) % 24; tod = sel_tod; break;
        }
        update_sun();
    }
    if (enter == 4 && menu_row == 7) settings_open = 1;
    else if (enter == 4 && menu_row == 8) state = -1;
    else if (enter == 4 || enter == 1) { season = sel_season; weather_id = sel_weather; tod = sel_tod; update_sun(); start_flight(); }
    else if (enter == 2) state = -1;
    else if (enter == 3) settings_open = 1;
    const Spec *s = &specs[sel_plane];
    int ix = x0 + pw + 30 * ui, y = y0;
    text(c, ix, y, s->name, 0xffe080, 2 * ui);
    text(c, ix, y + 34 * ui, s->kind, 0xc0c8d0, ui);
    y = text_wrap(c, ix, y + 58 * ui, W2 - ix - 20 * ui, s->desc, 0xe0e8f0, ui);
    static const char *const stat_names[3] = {"speed", "agility", "easy"};
    for (int i = 0; i < 3; i++) {
        text(c, ix, y + 8 * ui + i * 18 * ui, stat_names[i], 0xa0c0e0, ui);
        bgx_fill(c, ix + 80 * ui, y + 10 * ui + i * 18 * ui, 120 * ui, 8 * ui, 0x101820);
        bgx_fill(c, ix + 80 * ui + 1, y + 11 * ui + i * 18 * ui, (120 * ui - 2) * s->stats[i] / 100, 8 * ui - 2, 0x40b8e0);
    }
    static char info[96];
    msg(info, 96, "Never exceed %d km/h   stall %d km/h", (int)(s->vne * 3.6), (int)(s->vso * 3.6));
    if (s->engine != ENG_HELI) text(c, ix, y + 70 * ui, info, 0xa0a8b0, ui);
    if (is_owned(sel_plane)) text(c, ix, y + 92 * ui, "In your hangar", 0x60e080, ui);
    else { msg(info, 96, "Price: %d cr%s", s->price, money >= s->price ? "  (Enter buys it)" : "  (not enough credits)"); text(c, ix, y + 92 * ui, info, money >= s->price ? 0xffd060 : 0xff7060, ui); }
    if (!plane_allowed(sel_mission, sel_plane)) { msg(info, 96, "%s needs %s: a suitable aircraft is picked", mission_names[sel_mission], plane_need(sel_mission)); text(c, ix, y + 112 * ui, info, 0xffb040, ui); }
    msg(info, 96, "Credits: %d   trips: %d", money, flights_done);
    text(c, ix, H - 70 * ui, info, 0xffe080, ui);
    text(c, 36 * ui, H - 30 * ui, "Up/Down: select   Left/Right: change   Enter: fly   in flight H shows the controls", 0xa0a8b0, ui);
    if (best_ring_ms) { msg(info, 96, "Ring course record: %f s", best_ring_ms / 1000.0); text(c, 36 * ui, H - 50 * ui, info, 0xffd060, ui); }
    bgx_cursor(c, mouse_px, mouse_py);
}

/* ---------------------------------------------------------------- loading screen */
static BgxCanvas *g_screen;
static void progress(const char *label, float f)
{
    BgxCanvas *c = g_screen;
    bgx_fill(c, 0, 0, c->width, c->height, 0x0a1420);
    text_center(c, c->width / 2, c->height / 2 - 60 * ui, "SKYFORGE", 0xffe080, 4 * ui);
    text_center(c, c->width / 2, c->height / 2 + 10 * ui, label, 0xc0c8d0, ui);
    int bw = 300 * ui;
    bgx_fill(c, (c->width - bw) / 2, c->height / 2 + 40 * ui, bw, 10 * ui, 0x18222e);
    bgx_fill(c, (c->width - bw) / 2, c->height / 2 + 40 * ui, (int)(bw * f), 10 * ui, 0x40b8e0);
    bxgl_swap();
}

/* ---------------------------------------------------------------- display */
static int sf_open(int target_w, float **world_memory)
{
    int w = target_w, h = target_w * 10 / 16;
    uint32_t bytes = 0;
#ifdef BREACH_HOST
    unsigned char *memory = plat_gl_memory(&bytes);
#else
    int dw = 640, dh = 400;
    if (!bgx_display(&dw, &dh)) { w = dw < target_w ? dw : target_w; h = (int)((long long)w * dh / dw) & ~1; }
    bytes = 112U << 20;
    unsigned char *memory = barnix->memory(&bytes);
#endif
    uint32_t buffers = (uint32_t)w * h * 8, world_bytes = 2U * GW * GW * 4;
    if (!memory || bytes < buffers + world_bytes + (24U << 20)) return -1;
    unsigned int *color = (unsigned int *)memory;
    float *depth = (float *)(memory + (uint32_t)w * h * 4);
    *world_memory = (float *)(memory + buffers);
    unsigned char *heap = memory + buffers + world_bytes;
    if (bxgl_context(color, depth, w, h, heap, bytes - buffers - world_bytes)) return -1;
    return bgx_open(bxgl_canvas(), color, w, h);
}

/* ---------------------------------------------------------------- the autopilot for tests */
static Input auto_input(void)
{
    Input in = {0, 0, 0, 1, 0, 0, 0};
    double pitch = ac_pitch(&ac), bank = ac_bank(&ac), agl = ac.pos.y - ground_at(ac.pos.x, ac.pos.z);
    if (ac.on_ground && ac.ias < ac.spec->v_rot) { in.throttle = 1; }
    else {
        double target_pitch = ac.spec->engine == ENG_HELI ? 0 : agl < 150 ? 8 : 4;
        in.elev = clampd((target_pitch - pitch) * 0.06, -0.6, 0.6);
        in.ail = clampd(-bank * 0.04, -0.5, 0.5);
        in.throttle = ac.spec->engine == ENG_HELI ? (agl < 80 ? 0.6 : 0.5) : 1;
        if (ac.spec->engine == ENG_HELI) in.elev = clampd((ac.vel.y > 2 ? 0.0 : 0.0), -1, 1);
    }
    return in;
}

int main(int argc, const char *const *argv)
{
    int target_w = 800, max_frames = 0, sim = 1;
    for (int i = 1; i < argc; i++) {
        if (same(argv[i], "low")) target_w = 560;
        else if (same(argv[i], "mid")) target_w = 800;
        else if (same(argv[i], "high")) target_w = 1024;
        else if (same(argv[i], "ultra")) target_w = 4096;   /* the display size: sharp, no upscaling */
        else if (same(argv[i], "auto")) auto_play = 1;
        else if (starts(argv[i], "frames=")) max_frames = number(argv[i] + 7);
        else if (starts(argv[i], "sim=")) sim = number(argv[i] + 4);
        else if (starts(argv[i], "plane=")) sel_plane = number(argv[i] + 6) % P_COUNT;
        else if (starts(argv[i], "spawn=")) sel_spawn = number(argv[i] + 6) % 6;
        else if (starts(argv[i], "mission=")) sel_mission = number(argv[i] + 8) % MI_COUNT;
        else if (starts(argv[i], "season=")) sel_season = number(argv[i] + 7) % 3;
        else if (starts(argv[i], "weather=")) sel_weather = number(argv[i] + 8) % 6;
        else if (starts(argv[i], "time=")) sel_tod = number(argv[i] + 5) % 24;
        else if (starts(argv[i], "cam=")) cam_mode = number(argv[i] + 4) % 3;
        else return fail("skyforge [low|mid|high|ultra]");
    }
    float *world_memory = 0;
    if (sf_open(target_w, &world_memory)) return fail("skyforge: this display has no graphics mode or not enough memory");
    g_screen = bxgl_canvas();
    view_w = bxgl_width(); view_h = bxgl_height();
    ui = view_h >= 700 ? 2 : 1;
    cfg_locate(); cfg_load();
    view_range_km = range_km[cfg.range]; lod_bias = cfg.detail;
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glViewport(0, 0, view_w, view_h);
    world_build(1337, world_memory, progress);
    {   /* highest point of the main island: the target of the "in the air" start */
        Rng r = {(unsigned int)(W.seed + 4242)};
        peak_h = -1;
        for (int k = 0; k < 6000; k++) {
            double x = W.main_c.x + (rng_next(&r) * 2 - 1) * 8000, z = W.main_c.z + (rng_next(&r) * 2 - 1) * 8000;
            if (hypot(x - W.volcano.x, z - W.volcano.z) < W.volcano.r * 1.2) continue;
            double h = sample_height(x, z);
            if (h > peak_h) { peak_x = x; peak_z = z; peak_h = h; }
        }
    }
    gen_rings();
    build_chart();
    season = sel_season; weather_id = sel_weather; tod = sel_tod; update_sun();
    terrain_invalidate();
    snd_init();
    mouse_px = view_w / 2; mouse_py = view_h / 2;
    ac_reset(&ac, &specs[0], v3(W.airports[0].x, W.airports[0].elev + 60, W.airports[0].z), 0, 0, 0);
    if (auto_play) { owned_mask = (1 << P_COUNT) - 1; start_flight(); }

    unsigned int last = bgx_millis(), started = last; (void)started;
    int frame = 0;
    double phys_acc = 0;
    for (;;) {
        unsigned int now = bgx_millis();
        double dt = (now - last) * 0.001;
        last = now;
        if (dt > 0.25) dt = 0.25;
        if (dt < 0.0005) dt = 0.0005;
        dt *= sim;
        if (dt > 0.25) dt = 0.25;
        memset(key_hit, 0, sizeof(key_hit));
        BgxEvent e;
        while (bgx_poll(&e)) if (e.type == BGX_PRESS && !e.repeat) key_hit[e.code] = 1;
        for (int i = 0; i < 256; i++) key_down[i] = (unsigned char)bgx_key_held(i);
        for (int i = 0; i < 256; i++) if (pending_hit[i]) { if (i == 0x0f) key_down[i] = 1; else key_hit[i] = 1; pending_hit[i] = 0; }
        BgxMouse m;
        bgx_mouse(&m);
        mouse_px = clampi(mouse_px + m.dx, 0, view_w - 1); mouse_py = clampi(mouse_py + m.dy, 0, view_h - 1);
        int clicked = (m.pressed & 1) != 0;
        mouse_click = clicked && !show_chart && !settings_open; mouse_down = (m.buttons & 1) && !show_chart && !settings_open;
        for (int i = 0; i < 3; i++) if (toast_t[i] > 0) toast_t[i] -= (float)dt;
        if (key_hit[0x3d]) cfg.fps = !cfg.fps;
        int s_dir = (key_hit[BGX_KEY_RIGHT] ? 1 : 0) - (key_hit[BGX_KEY_LEFT] ? 1 : 0), s_ud = (key_hit[BGX_KEY_DOWN] ? 1 : 0) - (key_hit[BGX_KEY_UP] ? 1 : 0);
        int s_enter = key_hit[BGX_KEY_ENTER], s_esc = key_hit[BGX_KEY_ESC];
        int panel = settings_open;
        if (panel) { key_hit[BGX_KEY_ESC] = 0; key_hit[BGX_KEY_ENTER] = 0; key_hit[0x1f] = 0; key_hit[0x19] = 0; }
        game_time += dt;
        if (state == MS_MENU) {
            if (!panel && s_esc) break;
            menu_frame(g_screen, dt, panel ? 0 : clicked, panel ? 0 : s_dir, panel ? 0 : s_enter * 4, panel ? 0 : s_ud);
            if (state == -1) break;
            if (settings_open) settings_panel(g_screen, panel ? clicked : 0, panel ? s_dir : 0, panel ? s_ud : 0, panel ? s_enter : 0, panel ? s_esc : 0);
        } else {
            if (key_hit[BGX_KEY_ESC]) { if (show_chart || show_help) show_chart = show_help = 0; else if (!auto_play) { state = MS_MENU; paused = 0; } }
            if (key_hit[0x19]) paused = !paused;
            if (key_hit[0x32]) show_chart = !show_chart;
            if (key_hit[0x23]) show_help = !show_help;
            if (key_hit[0x2e]) { cam_mode = (cam_mode + 1) % 3; }
            if (key_hit[0x16]) cfg.imperial = !cfg.imperial;
            if (key_hit[0x17]) hud_on = !hud_on;
            if (key_hit[0x15]) { cfg.mouse_yoke = !cfg.mouse_yoke; say(cfg.mouse_yoke ? "Mouse yoke on" : "Mouse yoke off", 1.5f); }
            if (key_hit[0x1b]) { tod = fmod(tod + 1, 24); update_sun(); }
            if (key_hit[0x1a]) { tod = fmod(tod + 23, 24); update_sun(); }
            if (key_hit[0x13] || (ac.crashed && key_hit[BGX_KEY_SPACE])) { sel_tod = (int)tod; start_flight(); }
            if (paused && key_down[0x1f] && !panel) { settings_open = 1; key_down[0x1f] = 0; }
            if (!ac.crashed && !paused) {
                if (key_hit[0x21]) { if (ac.spec->no_flaps || ac.spec->engine == ENG_HELI) say("No flaps on this aircraft", 1.5f); else ac.flaps_set = (ac.flaps_set + 1) % 4; }
                if (key_hit[0x22] && ac.spec->retract) { if (ac.on_ground && ac.gear_down) say("Cannot retract the gear on the ground", 2); else ac.gear_down = !ac.gear_down; }
                if (key_down[0x33]) ac.trim = clampd(ac.trim - dt * 0.35, -1, 1);
                if (key_down[0x34]) ac.trim = clampd(ac.trim + dt * 0.35, -1, 1);
                if (key_hit[0x35]) ac.trim = 0;
            }
            /* controls */
            Input in;
            double tp = (key_down[0x1f] || key_down[BGX_KEY_DOWN] ? 1 : 0) - (key_down[0x11] || key_down[BGX_KEY_UP] ? 1 : 0), tr = (key_down[0x20] || key_down[BGX_KEY_RIGHT] ? 1 : 0) - (key_down[0x1e] || key_down[BGX_KEY_LEFT] ? 1 : 0);
            double ty = (key_down[0x12] ? 1 : 0) - (key_down[0x10] ? 1 : 0);
            if (cfg.invert) tp = -tp;
            double rt = 6.0 * dt;
            axis_pitch += clampd(tp - axis_pitch, -(tp == 0 ? 4 : 2.2) * dt, (tp == 0 ? 4 : 2.2) * dt);
            axis_roll += clampd(tr - axis_roll, -(tr == 0 ? 6 : 3.5) * dt, (tr == 0 ? 6 : 3.5) * dt);
            axis_yaw += clampd(ty - axis_yaw, -(ty == 0 ? 4 : 2.5) * dt, (ty == 0 ? 4 : 2.5) * dt);
            (void)rt;
            in.elev = axis_pitch; in.ail = axis_roll; in.rud = axis_yaw;
            if (cfg.mouse_yoke && cam_mode != 2) {
                double mx = clampd((m.x / 640.0 - 0.5) / 0.3, -1, 1), my = clampd((m.y / 400.0 - 0.5) / 0.3, -1, 1);
                if (!tr) in.ail = mx * fabs(mx);
                if (!tp) in.elev = (cfg.invert ? -1 : 1) * my * fabs(my);
            }
            double thr = (key_down[BGX_KEY_SHIFT] || key_down[0x36] || key_down[0x0d] || key_down[0xc9] ? 1 : 0) - (key_down[0x2d] || key_down[0x0c] || key_down[0xd1] ? 1 : 0);
            throttle_in = clampd(throttle_in + thr * dt * 0.55, 0, 1);
            in.throttle = throttle_in; in.ab = key_down[0x0f]; in.brakes = key_down[0x30] || key_down[BGX_KEY_SPACE]; in.release = key_hit[0x25];
            if (key_hit[0x25] && !paused && !ac.crashed) mission_action();
            if (ui_brake) { in.brakes = 1; ui_brake = 0; }
            if (key_hit[0x0e]) wp_active = 0;
            if (cam_mode == 2 && !panel && (m.buttons & 2)) { orbit_yaw -= m.dx * 0.005; orbit_pitch = clampd(orbit_pitch + m.dy * 0.005, -0.2, 1.4); }
            if (auto_play) in = auto_input();
            Env env;
            environment(dt, &env);
            if (!paused) {
                V3 prev = ac.pos;
                phys_acc += dt;
                int steps = 0;
                while (phys_acc >= 1.0 / 120 && steps < 30) { ac_step(&ac, 1.0 / 120, &in, &env); phys_acc -= 1.0 / 120; steps++; mission_update(prev); prev = ac.pos; ac.ev_liftoff = 0; if (ac.ev_touchdown) { snd_once(SN_BUMP, 200); } ac.ev_touchdown = 0; ac.ev_release = 0; }
                if (steps >= 30) phys_acc = 0;
                flight_t += dt;
                if (ac.crashed && respawn_t == 0) {
                    snd_once(SN_BOOM, 256); respawn_t = 1;
                    if (!auto_play) { int cost = specs[ac.spec - specs].price * 6 / 100; if (cost < 150) cost = 150; if (cost > money) cost = money; money -= cost; crashes_total++; cfg_save(); char t[64]; msg(t, sizeof(t), "Repairs: -%d cr", cost); say(t, 6); }
                }
                if (!ac.crashed) respawn_t = 0;
                if (ac.on_ground && vlen(ac.vel) < 1 && ac.fuel < 0.97) ac.fuel = fmin(1, ac.fuel + dt * 0.08);
                if (ac.stall > 0.6 && (int)(game_time * 4) % 2 == 0) { static int last_beep; if (last_beep != (int)(game_time * 4)) { last_beep = (int)(game_time * 4); snd_once(SN_STALL, 120); } }
            }
            snd_engine(&ac, !paused);
            render_scene(dt, cam_mode == 1 ? 70 : 62, 0);
            /* night and dusk tint over the 3D frame */
            if (day_f < 0.95) bgx_blend(g_screen, 0, 0, view_w, view_h, 0x0a1030, (int)((1 - day_f) * 130));
            if (cam_mode == 1 && !hud_on) { }
            draw_hud(g_screen);
            mission_hud(g_screen, view_w);
            mission_nav();
            if (show_chart) draw_chart(g_screen, clicked);
            if (show_help) draw_help(g_screen);
            if (settings_open) settings_panel(g_screen, panel ? clicked : 0, panel ? s_dir : 0, panel ? s_ud : 0, panel ? s_enter : 0, panel ? s_esc : 0);
        }
        bxgl_swap();
        frame++;
        if (max_frames && frame >= max_frames) break;
    }
#ifdef BREACH_HOST
    {
        char t[256];
        msg(t, sizeof(t), "skyforge: plane %s  alt %d  ias %d km/h  pitch %d  bank %d hdg %d crashed %d (%s)  ground %d  rings %d\n", ac.spec->name, (int)ac.pos.y, (int)(ac.ias * 3.6), (int)ac_pitch(&ac), (int)ac_bank(&ac), (int)ac_heading(&ac), ac.crashed, ac.reason, ac.on_ground, ring_next);
        write(2, t, strlen(t));
    }
#else
    bxgl_close();
    barnix->clear();
    if (max_frames) {
        char t[96];
        unsigned int ms = bgx_millis() - started;
        msg(t, sizeof(t), "skyforge: %d frames in %d ms = %d fps at %dx%d", frame, (int)ms, ms ? (int)((unsigned long long)frame * 1000 / ms) : 0, view_w, view_h);
        barnix->println(15, t);
    }
#endif
    return 0;
}
