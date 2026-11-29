/* Skyforge for Barnix: the procedural archipelago. A port of client/js/noise.js and the
 * terrain part of world.js: same seed, same noise, same islands, volcano, atolls and airports. */

#define WORLD_HALF 15360.0
#define GRID 1280
#define GW (GRID + 1)
#define CELLM ((WORLD_HALF * 2) / GRID)

static inline int ifloor(double x) { int i = (int)x; return (double)i > x ? i - 1 : i; }
static double clampd(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
static double lerpd(double a, double b, double t) { return a + (b - a) * t; }
static double smooth(double a, double b, double x) { double t = clampd((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
#define DEG (3.14159265358979323846 / 180.0)

/* mulberry32, as in math.js */
typedef struct { unsigned int a; } Rng;
static double rng_next(Rng *r)
{
    r->a += 0x6D2B79F5U;
    unsigned int t = r->a;
    t = (t ^ (t >> 15)) * (1U | t);
    t = (t + (t ^ (t >> 7)) * (61U | t)) ^ t;
    return (double)(t ^ (t >> 14)) / 4294967296.0;
}

/* 2D simplex noise */
typedef struct { unsigned char perm[512], mod12[512]; } Noise;
static const float noise_grad[36] = {1, 1, 0, -1, 1, 0, 1, -1, 0, -1, -1, 0, 1, 0, 1, -1, 0, 1, 1, 0, -1, -1, 0, -1, 0, 1, 1, 0, -1, 1, 0, 1, -1, 0, -1, -1};
static void noise_init(Noise *n, unsigned int seed)
{
    Rng r = {seed};
    unsigned char p[256];
    for (int i = 0; i < 256; i++) p[i] = (unsigned char)i;
    for (int i = 255; i > 0; i--) { int j = (int)floor(rng_next(&r) * (i + 1)); unsigned char t = p[i]; p[i] = p[j]; p[j] = t; }
    for (int i = 0; i < 512; i++) { n->perm[i] = p[i & 255]; n->mod12[i] = (unsigned char)(n->perm[i] % 12); }
}
static double noise2(const Noise *n, double xin, double yin)
{
    const double F2 = 0.5 * (1.7320508075688772 - 1), G2 = (3 - 1.7320508075688772) / 6;
    double s = (xin + yin) * F2;
    int i = ifloor(xin + s), j = ifloor(yin + s);
    double t = (i + j) * G2, x0 = xin - (i - t), y0 = yin - (j - t);
    int i1 = x0 > y0, j1 = !i1;
    double x1 = x0 - i1 + G2, y1 = y0 - j1 + G2, x2 = x0 - 1 + 2 * G2, y2 = y0 - 1 + 2 * G2;
    int ii = i & 255, jj = j & 255;
    double n0 = 0, n1 = 0, n2 = 0, t0 = 0.5 - x0 * x0 - y0 * y0;
    if (t0 > 0) { int g = n->mod12[ii + n->perm[jj]] * 3; t0 *= t0; n0 = t0 * t0 * (noise_grad[g] * x0 + noise_grad[g + 1] * y0); }
    double t1 = 0.5 - x1 * x1 - y1 * y1;
    if (t1 > 0) { int g = n->mod12[ii + i1 + n->perm[jj + j1]] * 3; t1 *= t1; n1 = t1 * t1 * (noise_grad[g] * x1 + noise_grad[g + 1] * y1); }
    double t2 = 0.5 - x2 * x2 - y2 * y2;
    if (t2 > 0) { int g = n->mod12[ii + 1 + n->perm[jj + 1]] * 3; t2 *= t2; n2 = t2 * t2 * (noise_grad[g] * x2 + noise_grad[g + 1] * y2); }
    return 70 * (n0 + n1 + n2);
}
static double fbm(const Noise *n, double x, double y, int oct)
{
    double s = 0, a = 1, f = 1, norm = 0;
    for (int i = 0; i < oct; i++) { s += a * noise2(n, x * f + i * 17.13, y * f - i * 9.71); norm += a; a *= 0.5; f *= 2.0; }
    return s / norm;
}
static double ridged(const Noise *n, double x, double y, int oct)
{
    double s = 0, a = 0.5, f = 1, w = 1;
    for (int i = 0; i < oct; i++) {
        double v = 1 - fabs(noise2(n, x * f + i * 31.7, y * f + i * 7.3));
        v *= v; v *= w; w = clampd(v * 2, 0, 1);
        s += v * a; a *= 0.5; f *= 2.03;
    }
    return s;
}

typedef struct { double x, z, heading, score, elev, len, width, dir[2], rwy_hdg, land_hdg, land_yaw; int app_sgn, town; const char *name, *short_name; } Airport;
typedef struct { double x, z, R, w; } Atoll;

typedef struct {
    int seed;
    Noise noise, n2;
    struct { double x, z; } main_c;
    struct { double x, z, r, cr, rim_h, lava_y; } volcano;
    Atoll atolls[3];
    float *heights;
    Airport airports[3];
    int airport_count;
} World;
static World W;

static double tropical(double x, double z) { return smooth(4000, 8000, z - x * 0.15); }

static double volcano_r(double x, double z)
{
    double dx = x - W.volcano.x, dz = z - W.volcano.z, r = hypot(dx, dz);
    double ang = atan2(dz, dx), w = smooth(W.volcano.cr * 1.5, W.volcano.r * 0.6, r);
    return r / (1 + w * (0.2 * fbm(&W.n2, cos(ang) * 1.3 + 7, sin(ang) * 1.3, 4) + 0.06 * noise2(&W.noise, dx * 0.0012, dz * 0.0012)));
}
static double cone_height(double r, double ang)
{
    double t = fmax(0, 1 - r / W.volcano.r);
    double g = ridged(&W.noise, cos(ang) * 9 + r * 0.0007, sin(ang) * 9 - r * 0.0007, 4);
    return -95 + 1430 * pow(t, 1.7) * (1 - 0.09 * g * sqrt(t)) + fbm(&W.noise, cos(ang) * 4 + r * 0.002, sin(ang) * 4, 3) * 25 * t;
}
static double volcano_height(double r, double ang)
{
    if (r >= W.volcano.cr) { double q = (r - W.volcano.cr) / 70; return cone_height(r, ang) + 22 * exp(-q * q); }
    double rim = cone_height(W.volcano.cr, ang) + 22;
    return rim - 235 * pow(1 - (r / W.volcano.cr) * (r / W.volcano.cr), 0.8);
}

static double raw_height(double x, double z)
{
    const Noise *n = &W.noise;
    double wx = x + 2000 * fbm(n, x * 0.0001 + 3.1, z * 0.0001, 3), wz = z + 2000 * fbm(n, x * 0.0001, z * 0.0001 - 7.7, 3);
    double d = hypot((wx - W.main_c.x) * 0.95, (wz - W.main_c.z) * 1.1) / 10800;
    double cont = 1 - smooth(0.3, 1.0, d);
    double f = fbm(n, wx * 0.00022, wz * 0.00022, 6);
    double isl = fmax(0, fbm(&W.n2, x * 0.00045, z * 0.00045, 4) - 0.2) * smooth(0.78, 1.0, d) * (1 - smooth(1.45, 1.6, d));
    double rv = volcano_r(x, z);
    double e = cont * 0.72 + f * 0.6 - 0.27 + isl;
    e -= 0.45 * (1 - smooth(W.volcano.r * 0.95, W.volcano.r + 2000, rv));
    double h;
    if (e <= 0) h = fmax(-170, e * 380);
    else {
        double lowland = e * 95 + fbm(n, x * 0.0025, z * 0.0025, 3) * 5 * smooth(0, 0.08, e);
        double mask = smooth(0.1, 0.42, e);
        double ridge = ridged(n, wx * 0.00029, wz * 0.00029, 6);
        h = lowland + (pow(ridge, 1.5) * 0.8 + 0.2 * ridge * (0.5 + 0.5 * fbm(n, wx * 0.0006, wz * 0.0006, 3))) * 1500 * mask;
    }
    for (int k = 0; k < 3; k++) {
        const Atoll *a = &W.atolls[k];
        double r = hypot(x - a->x, z - a->z);
        if (r > a->R + 900) continue;
        double ang = atan2(z - a->z, x - a->x), ca = cos(ang), sa = sin(ang);
        double R = a->R * (1 + 0.22 * fbm(n, ca * 1.4 + a->x * 0.001, sa * 1.4 + 3, 3)) + noise2(n, x * 0.004, z * 0.004) * 60;
        double brk = fbm(n, ca * 1.6 + a->z * 0.001, sa * 1.6 - 5, 3) + noise2(n, x * 0.006, z * 0.006) * 0.25;
        double ring = 1 - fabs(r - R) / (a->w * (1.1 + 0.8 * fmax(0, brk)));
        double reef = -4 - 64 * smooth(R + 60, R + 700 + 250 * brk, r);
        if (r < R) h = fmax(h, lerpd(-6.5, -2.5, smooth(R - 320, R, r)) + noise2(n, x * 0.01, z * 0.01) * 0.8);
        else h = fmax(h, reef);
        if (ring > 0) h = fmax(h, -3 + 12 * fmin(1, ring * 1.5) * smooth(-0.2, 0.15, brk));
    }
    return h;
}

static double sample_height(double x, double z)
{
    double fx = (x + WORLD_HALF) / CELLM, fz = (z + WORLD_HALF) / CELLM;
    if (fx < 0 || fz < 0 || fx >= GRID || fz >= GRID) return -170;
    int i = (int)fx, j = (int)fz;
    double u = fx - i, v = fz - j;
    const float *H = W.heights;
    double h00 = H[j * GW + i], h10 = H[j * GW + i + 1], h01 = H[(j + 1) * GW + i], h11 = H[(j + 1) * GW + i + 1];
    if (u + v <= 1) return h00 + (h10 - h00) * u + (h01 - h00) * v;
    return h11 + (h01 - h11) * (1 - u) + (h10 - h11) * (1 - v);
}
static double ground_at(double x, double z) { return fmax(0, sample_height(x, z)); }
static void normal_at(double x, double z, double n[3])
{
    double e = CELLM, hx = sample_height(x + e, z) - sample_height(x - e, z), hz = sample_height(x, z + e) - sample_height(x, z - e);
    double l = sqrt(hx * hx + 4 * e * e + hz * hz);
    n[0] = -hx / l; n[1] = 2 * e / l; n[2] = -hz / l;
}

static void thermal_erosion(int iters, double talus)
{
    float *H = W.heights;
    float *D = W.heights + (size_t)GW * GW;   /* scratch right after the heights */
    int nb[4] = {1, -1, GW, -GW};
    for (int it = 0; it < iters; it++) {
        for (int k = 0; k < GW * GW; k++) D[k] = 0;
        for (int j = 1; j < GRID; j++) for (int i = 1; i < GRID; i++) {
            int k = j * GW + i;
            double h = H[k];
            if (h < 40) continue;
            double maxd = 0, tot = 0;
            for (int o = 0; o < 4; o++) { double d = h - H[k + nb[o]]; if (d > talus) { tot += d - talus; if (d > maxd) maxd = d; } }
            if (!tot) continue;
            double move = 0.5 * (maxd - talus);
            for (int o = 0; o < 4; o++) { double d = h - H[k + nb[o]]; if (d > talus) { double m = move * (d - talus) / tot; D[k] -= (float)m; D[k + nb[o]] += (float)m; } }
        }
        for (int k = 0; k < GW * GW; k++) H[k] += D[k];
    }
}
static void smooth_mountains(void)
{
    float *H = W.heights, *T = W.heights + (size_t)GW * GW;
    for (int k = 0; k < GW * GW; k++) T[k] = H[k];
    for (int j = 1; j < GRID; j++) for (int i = 1; i < GRID; i++) {
        int k = j * GW + i;
        double h = T[k];
        if (h < 60) continue;
        double avg = (T[k - 1] + T[k + 1] + T[k - GW] + T[k + GW] + (T[k - GW - 1] + T[k - GW + 1] + T[k + GW - 1] + T[k + GW + 1]) * 0.7 + h * 2) / (6 + 2.8);
        H[k] = (float)(h + (avg - h) * fmin(1, (h - 60) / 200));
    }
}
static void apply_volcano(void)
{
    double rim = 0;
    for (int a = 0; a < 16; a++) rim += cone_height(W.volcano.cr, a / 16.0 * 6.283185307179586) + 22;
    W.volcano.rim_h = rim / 16; W.volcano.lava_y = W.volcano.rim_h - 180;
    double R = W.volcano.r * 1.35;
    int i0 = (int)fmax(0, floor((W.volcano.x - R + WORLD_HALF) / CELLM)), i1 = (int)fmin(GRID, ceil((W.volcano.x + R + WORLD_HALF) / CELLM));
    int j0 = (int)fmax(0, floor((W.volcano.z - R + WORLD_HALF) / CELLM)), j1 = (int)fmin(GRID, ceil((W.volcano.z + R + WORLD_HALF) / CELLM));
    for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) {
        double x = -WORLD_HALF + i * CELLM, z = -WORLD_HALF + j * CELLM, r = volcano_r(x, z);
        if (r > W.volcano.r * 1.05) continue;
        int k = j * GW + i;
        W.heights[k] = (float)fmax(W.heights[k], volcano_height(r, atan2(z - W.volcano.z, x - W.volcano.x)));
    }
}

/* ---- airports ---- */
static void rwy_world(const Airport *a, double u, double v, double *x, double *z)
{
    *x = a->x + a->dir[0] * u - a->dir[1] * v; *z = a->z + a->dir[1] * u + a->dir[0] * v;
}
static void rwy_local(const Airport *a, double x, double z, double *u, double *v)
{
    double dx = x - a->x, dz = z - a->z;
    *u = dx * a->dir[0] + dz * a->dir[1]; *v = -dx * a->dir[1] + dz * a->dir[0];
}
typedef int (*SiteTest)(double x, double z);
static double site_main_x, site_main_z;
static int accept_main(double x, double z) { return hypot(x - W.main_c.x, z - W.main_c.z) < 6000 && tropical(x, z) < 0.3; }
static int accept_mtn(double x, double z) { double h = sample_height(x, z); return h > 380 && h < 900 && hypot(x - site_main_x, z - site_main_z) > 3500 && hypot(x - W.main_c.x, z - W.main_c.z) < 8500; }
static double site_tr_min;
static int accept_isl(double x, double z) { double h = sample_height(x, z); return h > 4 && h < 90 && hypot(x - site_main_x, z - site_main_z) > 5500 && tropical(x, z) > site_tr_min; }
static int find_flat_site(double len, int tries, int ang_steps, SiteTest accept, int seed_off, Airport *out)
{
    Rng r = {(unsigned int)(W.seed * 31 + seed_off)};
    int found = 0;
    out->score = 1e18;
    for (int t = 0; t < tries; t++) {
        double x = (rng_next(&r) * 2 - 1) * WORLD_HALF * 0.85, z = (rng_next(&r) * 2 - 1) * WORLD_HALF * 0.85;
        if (!accept(x, z)) continue;
        double h0 = sample_height(x, z);
        if (h0 < 3) continue;
        for (int a = 0; a < ang_steps * 4; a++) {
            double ang = ((double)a / (ang_steps * 4)) * 3.141592653589793 + rng_next(&r) * 0.3, dx = cos(ang), dz = sin(ang);
            double mn = 1e9, mx = -1e9;
            for (int k = -6; k <= 6; k++) for (int s = -1; s <= 1; s++) {
                double side = s * 60, px = x + dx * len * 0.6 * k / 6 - dz * side, pz = z + dz * len * 0.6 * k / 6 + dx * side, h = sample_height(px, pz);
                if (h < mn) mn = h;
                if (h > mx) mx = h;
            }
            if (mn < 2) continue;
            double score = mx - mn;
            if (!found || score < out->score) { out->x = x; out->z = z; out->heading = ang; out->score = score; out->elev = fmax(8, (mn + mx) / 2); found = 1; }
        }
    }
    return found;
}
static void place_airports(void)
{
    W.airport_count = 0;
    Airport a = {0};
    if (find_flat_site(2100, 3600, 2, accept_main, 1, &a)) {
        a.len = 2100; a.width = 46; a.town = 1; a.name = "Northern Airport"; a.short_name = "USSN";
        W.airports[W.airport_count++] = a;
        site_main_x = a.x; site_main_z = a.z;
    }
    Airport m = {0};
    if (find_flat_site(800, 2600, 1, accept_mtn, 3, &m)) { m.len = 800; m.width = 28; m.name = "Mountain strip Pass"; m.short_name = "USGP"; W.airports[W.airport_count++] = m; }
    Airport isl = {0};
    static const double trs[3] = {0.5, 0.3, 0.0};
    static const int sos[3] = {4, 5, 6};
    int ok = 0;
    for (int k = 0; k < 3; k++) {
        site_tr_min = trs[k];
        Airport t = {0};
        if (find_flat_site(1600, 3000, 1, accept_isl, sos[k], &t)) { isl = t; ok = 1; if (t.score < 70) break; }
    }
    if (ok) { isl.len = 1600; isl.width = 36; isl.name = "South Cape airfield"; isl.short_name = "USSM"; W.airports[W.airport_count++] = isl; }
    for (int k = 0; k < W.airport_count; k++) {
        Airport *p = &W.airports[k];
        p->dir[0] = cos(p->heading); p->dir[1] = sin(p->heading);
        p->rwy_hdg = fmod(atan2(p->dir[0], -p->dir[1]) / DEG + 360, 360);
    }
}
static void flatten_airports(void)
{
    for (int n = 0; n < W.airport_count; n++) {
        const Airport *a = &W.airports[n];
        double half_l = a->len / 2 + 220, v_min = -170, v_max = a->town ? 900 : 190, blend = a->town ? 650 : 450;
        double R = half_l + fmax(-v_min, v_max) + blend;
        int i0 = (int)fmax(0, floor((a->x - R + WORLD_HALF) / CELLM)), i1 = (int)fmin(GRID, ceil((a->x + R + WORLD_HALF) / CELLM));
        int j0 = (int)fmax(0, floor((a->z - R + WORLD_HALF) / CELLM)), j1 = (int)fmin(GRID, ceil((a->z + R + WORLD_HALF) / CELLM));
        for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) {
            double u, v;
            rwy_local(a, -WORLD_HALF + i * CELLM, -WORLD_HALF + j * CELLM, &u, &v);
            double d = hypot(fmax(0, fabs(u) - half_l), fmax(0, fmax(v_min - v, v - v_max)));
            int k = j * GW + i;
            W.heights[k] = (float)lerpd(W.heights[k], a->elev, 1 - smooth(0, blend, d));
        }
    }
}
static void compute_approaches(void)
{
    for (int n = 0; n < W.airport_count; n++) {
        Airport *a = &W.airports[n];
        double best_clear = -1e18; int best_sgn = 1;
        for (int s = 0; s < 2; s++) {
            int sgn = s ? 1 : -1;
            double clear = 1e18;
            for (double d = 0; d <= 9000; d += 100) {
                double glide = a->elev + tan(3 * DEG) * (d + 300), t = -1e18;
                for (int o = -1; o <= 1; o++) { double x, z; rwy_world(a, sgn * (a->len / 2 + d), o * 150, &x, &z); t = fmax(t, sample_height(x, z)); }
                clear = fmin(clear, glide - t);
            }
            if (clear > best_clear) { best_clear = clear; best_sgn = sgn; }
        }
        a->app_sgn = best_sgn;
        double dx = -best_sgn * a->dir[0], dz = -best_sgn * a->dir[1];
        a->land_hdg = fmod(atan2(dx, -dz) / DEG + 360, 360);
        a->land_yaw = atan2(-dx, -dz);
    }
}

/* Generates the world; progress(text, 0..1) draws the loading bar. */
static void world_build(int seed, float *memory, void (*progress)(const char *, float))
{
    W.seed = seed;
    W.heights = memory;
    noise_init(&W.noise, (unsigned int)seed);
    noise_init(&W.n2, (unsigned int)(seed * 7 + 3));
    Rng r = {(unsigned int)(seed * 13 + 5)};
    W.main_c.x = -2600 + rng_next(&r) * 600; W.main_c.z = 200 + rng_next(&r) * 600;
    W.volcano.x = 10600 + rng_next(&r) * 900; W.volcano.z = -5400 + rng_next(&r) * 1800; W.volcano.r = 3700; W.volcano.cr = 420;
    W.atolls[0] = (Atoll){-7200 + rng_next(&r) * 1500, 11600 + rng_next(&r) * 800, 900 + rng_next(&r) * 300, 110};
    W.atolls[1] = (Atoll){600 + rng_next(&r) * 1500, 12600 + rng_next(&r) * 600, 1100 + rng_next(&r) * 300, 130};
    W.atolls[2] = (Atoll){7800 + rng_next(&r) * 1200, 10200 + rng_next(&r) * 900, 750 + rng_next(&r) * 250, 100};
    progress("Raising the archipelago from the ocean...", 0.02f);
    for (int j = 0; j <= GRID; j++) {
        double z = -WORLD_HALF + j * CELLM;
        for (int i = 0; i <= GRID; i++) W.heights[j * GW + i] = (float)raw_height(-WORLD_HALF + i * CELLM, z);
        if ((j & 31) == 0) progress("Raising the archipelago from the ocean...", 0.02f + 0.6f * j / GRID);
    }
    progress("Wind and rain wear the mountains...", 0.64f);
    thermal_erosion(12, 17);
    smooth_mountains();
    progress("The volcano erupts...", 0.8f);
    apply_volcano();
    progress("Building airports...", 0.88f);
    place_airports();
    flatten_airports();
    compute_approaches();
    progress("Ready", 1.0f);
}
