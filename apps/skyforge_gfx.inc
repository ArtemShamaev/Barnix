/* Skyforge for Barnix: rendering on the BDK OpenGL. Terrain in chunks with levels of detail,
 * sky, clouds, aircraft models, airports and mission rings. Included by skyforge.c. */

/* ---------------------------------------------------------------- weather, seasons, time */
typedef struct { const char *name; float cover, overcast, fog, rain, storm, wind, dark, turb; } Weather;
static const Weather weathers[6] = {
    {"Clear", 0.22f, 0, 1.0f, 0, 0, 0.7f, 0, 0.6f},
    {"Cloudy", 0.62f, 0.22f, 1.2f, 0, 0, 1.0f, 0.12f, 1.0f},
    {"Overcast", 0.86f, 0.72f, 1.8f, 0, 0, 1.15f, 0.35f, 1.2f},
    {"Rain", 0.95f, 0.9f, 2.4f, 0.75f, 0, 1.4f, 0.55f, 1.6f},
    {"Storm", 1.0f, 1.0f, 2.9f, 1.0f, 1, 2.0f, 0.82f, 2.6f},
    {"Fog", 0.35f, 0.5f, 7.5f, 0, 0, 0.3f, 0.1f, 0.3f},
};
static const char *const season_names[3] = {"Summer", "Autumn", "Winter"};
static int season, weather_id;
static double tod = 17.0;                    /* hour of the day */
static double sun_y, day_f;                  /* sun height and daylight 0..1 */
static float sun_dir[3];

static void update_sun(void)
{
    double a = (tod - 6.0) / 12.0 * 3.141592653589793;
    double lat = season == 2 ? 0.5 : season == 1 ? 0.8 : 1.0;      /* the winter sun is lower */
    sun_y = sin(a) * lat;
    double h = sqrt(fmax(0, 1 - sun_y * sun_y)) * (cos(a) >= 0 ? 1 : -1);
    sun_dir[0] = (float)(h * 0.8); sun_dir[1] = (float)sun_y; sun_dir[2] = (float)(-h * 0.6 + 0.2);
    day_f = smooth(-0.08, 0.3, sun_y);
}
static void lerp3(float *o, const float *a, const float *b, float t) { for (int i = 0; i < 3; i++) o[i] = a[i] + (b[i] - a[i]) * t; }
static void sky_colors(float zenith[3], float horizon[3])
{
    static const float zn[3] = {0.015f, 0.025f, 0.07f}, hn[3] = {0.04f, 0.05f, 0.1f};
    static const float zd[3] = {0.22f, 0.45f, 0.85f}, hd[3] = {0.66f, 0.78f, 0.92f}, sunset[3] = {0.95f, 0.5f, 0.25f};
    lerp3(zenith, zn, zd, (float)day_f); lerp3(horizon, hn, hd, (float)day_f);
    float warm = (float)exp(-sun_y * sun_y / 0.03) * (float)(1 - weathers[weather_id].overcast * 0.6);
    lerp3(horizon, horizon, sunset, warm * 0.65f);
    const Weather *w = &weathers[weather_id];
    float gray = (0.55f - w->dark * 0.35f) * (0.25f + 0.75f * (float)day_f);
    float g3[3] = {gray, gray * 1.02f, gray * 1.08f};
    lerp3(zenith, zenith, g3, w->overcast * 0.85f); lerp3(horizon, horizon, g3, w->overcast * 0.8f);
}
static double fog_end(void) { return 26000.0 / weathers[weather_id].fog; }

/* ---------------------------------------------------------------- terrain */
#define CHUNK_CELLS 32
#define NCHUNK (GRID / CHUNK_CELLS)
static GLuint terrain_list[NCHUNK][NCHUNK];
static signed char terrain_lod[NCHUNK][NCHUNK];
static int view_range_km = 12, lod_bias = 1;

static float hgrid(int i, int j)
{
    i = i < 0 ? 0 : i > GRID ? GRID : i; j = j < 0 ? 0 : j > GRID ? GRID : j;
    return W.heights[j * GW + i];
}
static void vertex_color(int i, int j, float c[3])
{
    double h = hgrid(i, j), x = -WORLD_HALF + i * CELLM, z = -WORLD_HALF + j * CELLM;
    double gx = (hgrid(i + 1, j) - hgrid(i - 1, j)) / (2 * CELLM), gz = (hgrid(i, j + 1) - hgrid(i, j - 1)) / (2 * CELLM);
    double slope = hypot(gx, gz), tr = tropical(x, z);
    double shade = clampd(0.88 + (-gx * 0.55 - gz * 0.35) * 1.6 - slope * 0.12, 0.45, 1.25);
    float base[3];
    int autumn = season == 1, winter = season == 2;
    if (h <= 0) {
        double d = clampd(-h / 170, 0, 1);
        float shallow[3] = {(float)lerpd(0.28, 0.35, tr), (float)lerpd(0.62, 0.8, tr), (float)lerpd(0.78, 0.8, tr)}, deep[3] = {0.04f, 0.2f, 0.42f};
        lerp3(base, shallow, deep, (float)smooth(0, 0.5, d));
        double n = noise2(&W.noise, x * 0.004, z * 0.004);
        for (int k = 0; k < 3; k++) c[k] = base[k] * (float)(0.95 + 0.05 * n);
        if (winter && h > -25) { float ice[3] = {0.8f, 0.88f, 0.95f}; lerp3(c, c, ice, (float)(0.45 * (1 - smooth(-25, -2, -h) * 0)) * (h > -6 ? 1.0f : 0.0f)); }
        return;
    }
    float grass[3] = {0.36f, 0.56f, 0.22f}, forest[3] = {0.16f, 0.36f, 0.14f}, rock[3] = {0.48f, 0.43f, 0.38f}, sand[3] = {0.86f, 0.8f, 0.62f};
    if (autumn) { grass[0] = 0.62f; grass[1] = 0.56f; grass[2] = 0.24f; forest[0] = 0.62f; forest[1] = 0.3f; forest[2] = 0.1f; }
    if (tr > 0.3) { forest[0] = 0.1f; forest[1] = 0.4f; forest[2] = 0.14f; grass[0] = 0.3f; grass[1] = 0.58f; grass[2] = 0.2f; }
    double fn = fbm(&W.noise, x * 0.0009 + 20, z * 0.0009, 3) * 0.5 + 0.5;
    double forest_f = smooth(0.48, 0.58, fn) * (1 - smooth(0.35, 0.65, slope)) * (1 - smooth(520, 760, h)) * smooth(4, 12, h);
    lerp3(base, grass, forest, (float)forest_f);
    float mix_rock = (float)(smooth(0.5, 0.85, slope) * 0.9 + smooth(700, 1000, h) * 0.8);
    lerp3(base, base, rock, mix_rock > 1 ? 1 : mix_rock);
    double sandf = 1 - smooth(1.5, 5.5, h);
    if (sandf > 0) lerp3(base, base, sand, (float)(sandf * (0.4 + 0.6 * tr)));
    double vr = hypot(x - W.volcano.x, z - W.volcano.z);
    if (vr < W.volcano.r) { float ash[3] = {0.26f, 0.24f, 0.23f}; lerp3(base, base, ash, (float)(0.6 * (1 - smooth(W.volcano.r * 0.5, W.volcano.r, vr)))); }
    if (vr < W.volcano.cr * 1.1 && h < W.volcano.lava_y + 14) { float lava[3] = {1.0f, 0.38f, 0.08f}; lerp3(base, base, lava, 0.95f); shade = 1.1; }
    if (winter) {
        double snow = smooth(0.0, 0.1, 1 - smooth(0.4, 0.8, slope)) * (1 - tr * 1.2);
        if (vr < W.volcano.r * 0.55) snow *= 0.3;
        float white[3] = {0.93f, 0.95f, 0.98f};
        lerp3(base, base, white, (float)clampd(snow, 0, 1) * (h < 3 ? 0.4f : 0.95f));
    } else if (h > 1050) { float snow[3] = {0.94f, 0.95f, 0.97f}; lerp3(base, base, snow, (float)smooth(1050, 1150, h)); }
    for (int k = 0; k < 3; k++) { double v = base[k] * shade; c[k] = (float)(v > 1 ? 1 : v); }
}

static void build_chunk(int cx, int cz, int step)
{
    if (terrain_list[cz][cx]) glDeleteLists(terrain_list[cz][cx], 1);
    GLuint list = glGenLists(1);
    terrain_list[cz][cx] = list; terrain_lod[cz][cx] = (signed char)step;
    int i0 = cx * CHUNK_CELLS, j0 = cz * CHUNK_CELLS, n = CHUNK_CELLS / step + 1;
    static float col[33 * 33][3], hy[33 * 33];
    for (int b = 0; b < n; b++) for (int a = 0; a < n; a++) {
        int i = i0 + a * step, j = j0 + b * step;
        vertex_color(i, j, col[b * 33 + a]);
        double h = hgrid(i, j);
        hy[b * 33 + a] = (float)(h < 0 ? 0 : h);
    }
    glNewList(list, GL_COMPILE);
    glBegin(GL_QUADS);
    for (int b = 0; b + 1 < n; b++) for (int a = 0; a + 1 < n; a++) {
        int k[4] = {b * 33 + a, (b + 1) * 33 + a, (b + 1) * 33 + a + 1, b * 33 + a + 1};
        int da[4] = {0, 0, 1, 1}, db[4] = {0, 1, 1, 0};
        for (int q = 0; q < 4; q++) {
            glColor3fv(col[k[q]]);
            glVertex3f((float)(-WORLD_HALF + (i0 + (a + da[q]) * step) * CELLM), hy[k[q]], (float)(-WORLD_HALF + (j0 + (b + db[q]) * step) * CELLM));
        }
    }
    /* skirts hide the cracks between neighbors of different detail */
    for (int side = 0; side < 4; side++) for (int m = 0; m + 1 < n; m++) {
        int a0, b0, a1, b1;
        if (side == 0) { a0 = m; b0 = 0; a1 = m + 1; b1 = 0; }
        else if (side == 1) { a0 = m; b0 = n - 1; a1 = m + 1; b1 = n - 1; }
        else if (side == 2) { a0 = 0; b0 = m; a1 = 0; b1 = m + 1; }
        else { a0 = n - 1; b0 = m; a1 = n - 1; b1 = m + 1; }
        int p = b0 * 33 + a0, q = b1 * 33 + a1;
        float x0 = (float)(-WORLD_HALF + (i0 + a0 * step) * CELLM), z0 = (float)(-WORLD_HALF + (j0 + b0 * step) * CELLM);
        float x1 = (float)(-WORLD_HALF + (i0 + a1 * step) * CELLM), z1 = (float)(-WORLD_HALF + (j0 + b1 * step) * CELLM);
        glColor3fv(col[p]); glVertex3f(x0, hy[p], z0); glVertex3f(x0, hy[p] - 90, z0);
        glColor3fv(col[q]); glVertex3f(x1, hy[q] - 90, z1); glVertex3f(x1, hy[q], z1);
    }
    glEnd();
    glEndList();
}
static void terrain_invalidate(void)
{
    for (int z = 0; z < NCHUNK; z++) for (int x = 0; x < NCHUNK; x++) terrain_lod[z][x] = -1;
}
static int lod_for(double d)
{
    double f = lod_bias == 0 ? 0.7 : lod_bias == 1 ? 1.0 : 1.5;
    if (d < 1400 * f) return 1;
    if (d < 2800 * f) return 2;
    if (d < 5600 * f) return 4;
    if (d < 11000 * f) return 8;
    return 16;
}
static int terrain_budget;
static void draw_terrain(double cx, double cz, double yaw)
{
    double fx = -sin(yaw), fz = -cos(yaw), reach = view_range_km * 1000.0 + 800;
    glDisable(GL_CULL_FACE);
    for (int j = 0; j < NCHUNK; j++) for (int i = 0; i < NCHUNK; i++) {
        double mx = -WORLD_HALF + (i + 0.5) * CHUNK_CELLS * CELLM - cx, mz = -WORLD_HALF + (j + 0.5) * CHUNK_CELLS * CELLM - cz, d = sqrt(mx * mx + mz * mz);
        if (d > reach) continue;
        if (d > 1100 && (mx * fx + mz * fz) / d < -0.1) continue;
        int want = lod_for(d);
        if (terrain_lod[j][i] != want && (terrain_lod[j][i] < 0 || terrain_budget > 0)) { build_chunk(i, j, want); terrain_budget--; }
        glCallList(terrain_list[j][i]);
    }
    glEnable(GL_CULL_FACE);
}

/* ---------------------------------------------------------------- shapes */
static const float cube_v[6][4][3] = {
    {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}, {{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}},
    {{1, -1, 1}, {1, -1, -1}, {1, 1, -1}, {1, 1, 1}}, {{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}},
    {{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}}, {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}};
static const float face_shade[6] = {0.8f, 0.8f, 0.88f, 0.66f, 1.0f, 0.5f};
static void color_shade(unsigned int c, float shade) { glColor3f((c >> 16 & 255) / 255.0f * shade, (c >> 8 & 255) / 255.0f * shade, (c & 255) / 255.0f * shade); }
static void box(float x0, float y0, float z0, float x1, float y1, float z1, unsigned int color)
{
    glBegin(GL_QUADS);
    for (int f = 0; f < 6; f++) {
        color_shade(color, face_shade[f]);
        for (int k = 0; k < 4; k++) { const float *v = cube_v[f][k]; glVertex3f(v[0] > 0 ? x1 : x0, v[1] > 0 ? y1 : y0, v[2] > 0 ? z1 : z0); }
    }
    glEnd();
}
/* A tapered box: the front (-z) face has half sizes (fw, fh), the back (+z) face (bw, bh), centered on the axis. */
static void taper(float z0, float fw, float fh, float z1, float bw, float bh, float cy, unsigned int color)
{
    float v[8][3] = {{-fw, cy - fh, z0}, {fw, cy - fh, z0}, {fw, cy + fh, z0}, {-fw, cy + fh, z0}, {-bw, cy - bh, z1}, {bw, cy - bh, z1}, {bw, cy + bh, z1}, {-bw, cy + bh, z1}};
    static const int f[6][4] = {{1, 0, 3, 2}, {4, 5, 6, 7}, {5, 1, 2, 6}, {0, 4, 7, 3}, {3, 7, 6, 2}, {0, 1, 5, 4}};
    glBegin(GL_QUADS);
    for (int q = 0; q < 6; q++) { color_shade(color, face_shade[q]); for (int k = 0; k < 4; k++) glVertex3fv(v[f[q][k]]); }
    glEnd();
}
static void model_matrix(V3 pos, Quat q, float scale)
{
    double x = q.x, y = q.y, z = q.z, w = q.w;
    GLfloat m[16] = {
        (GLfloat)((1 - 2 * (y * y + z * z)) * scale), (GLfloat)(2 * (x * y + w * z) * scale), (GLfloat)(2 * (x * z - w * y) * scale), 0,
        (GLfloat)(2 * (x * y - w * z) * scale), (GLfloat)((1 - 2 * (x * x + z * z)) * scale), (GLfloat)(2 * (y * z + w * x) * scale), 0,
        (GLfloat)(2 * (x * z + w * y) * scale), (GLfloat)(2 * (y * z - w * x) * scale), (GLfloat)((1 - 2 * (x * x + y * y)) * scale), 0,
        (GLfloat)pos.x, (GLfloat)pos.y, (GLfloat)pos.z, 1};
    glMultMatrixf(m);
}

/* ---------------------------------------------------------------- aircraft models */
static const unsigned int liveries[6][2] = {{0xe8e8ee, 0xd02a2a}, {0xf2c230, 0x1c3c8a}, {0x2a6ad8, 0xf2f2f2}, {0x2f9a52, 0xf2f2f2}, {0xc8c8d0, 0xe85a1a}, {0xb05ad8, 0xf2f2f2}};
static int livery_id;
static void spinner(float cx, float cy, float cz, float r, float angle, int blades, unsigned int color, int blurred)
{
    glPushMatrix();
    glTranslatef(cx, cy, cz);
    glRotatef(angle * 57.2958f, 0, 0, 1);
    if (blurred) {
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
        glBegin(GL_QUADS);
        glColor4f(0.15f, 0.15f, 0.15f, 0.28f);
        glVertex3f(-r, -r, 0); glVertex3f(r, -r, 0); glVertex3f(r, r, 0); glVertex3f(-r, r, 0);
        glEnd();
        glEnable(GL_CULL_FACE); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    } else for (int b = 0; b < blades; b++) { glPushMatrix(); glRotatef(b * 360.0f / blades, 0, 0, 1); box(-0.06f, 0, -0.02f, 0.06f, r, 0.02f, color); glPopMatrix(); }
    glPopMatrix();
}
static void draw_wheel(float x, float y, float z, float r) { box(x - 0.07f, y - r, z - r, x + 0.07f, y + r, z + r, 0x1c1c1e); }

static void draw_aircraft_model(const Aircraft *a, int inside)
{
    const Spec *s = a->spec;
    int type = (int)(s - specs);
    unsigned int body = liveries[livery_id][0], trim = liveries[livery_id][1], glass = 0x7aa8d8, dark = 0x2a2a2e;
    glPushMatrix();
    model_matrix(a->pos, a->q, 1.0f);
    float spin = (float)a->prop_angle;
    int fast = a->rpm > 1100;
    int gear_out = a->gear_t < 0.5;
    if (inside) { /* cockpit view: only parts that can be seen from the cabin */ }
    if (type == P_STRIZH || type == P_CHAIKA) {
        taper(-4.0f, 0.35f, 0.4f, -2.0f, 0.62f, 0.75f, 0.05f, body);
        taper(-2.0f, 0.62f, 0.75f, 1.4f, 0.6f, 0.72f, 0.05f, body);
        taper(1.4f, 0.6f, 0.72f, 4.4f, 0.12f, 0.25f, 0.5f, body);
        box(-0.64f, -0.1f, -2.0f, 0.64f, 0.12f, 1.4f, trim);                          /* stripe */
        box(-0.5f, 0.55f, -1.6f, 0.5f, 1.0f, 0.5f, glass);                            /* cabin glass */
        box(-5.7f, 0.9f, -1.3f, 5.7f, 1.0f, 0.5f, body);                              /* wing */
        box(-5.7f, 0.9f, -1.3f, -4.6f, 1.0f, 0.5f, trim); box(4.6f, 0.9f, -1.3f, 5.7f, 1.0f, 0.5f, trim);
        box(-0.35f, -0.95f, -1.4f, -0.2f, 0.9f, -1.3f, dark); box(0.2f, -0.95f, -1.4f, 0.35f, 0.9f, -1.3f, dark);   /* struts */
        box(-1.9f, 0.5f, 3.6f, 1.9f, 0.58f, 4.5f, body);                              /* tailplane */
        box(-0.05f, 0.5f, 3.5f, 0.05f, 2.05f, 4.5f, trim);                            /* fin */
        if (type == P_CHAIKA) {
            for (int sx = -1; sx <= 1; sx += 2) {
                box(sx * 1.25f - 0.28f, -2.05f, -3.2f, sx * 1.25f + 0.28f, -1.6f, 2.8f, 0xf0f0f0);
                box(sx * 1.25f - 0.05f, -1.65f, -1.2f, sx * 1.25f + 0.05f, -0.5f, -1.0f, dark); box(sx * 1.25f - 0.05f, -1.65f, 1.0f, sx * 1.25f + 0.05f, -0.5f, 1.2f, dark);
            }
        } else {
            draw_wheel(-1.25f, -1.1f, 0.25f, 0.25f); draw_wheel(1.25f, -1.1f, 0.25f, 0.25f); draw_wheel(0, -1.1f, -2.75f, 0.2f);
            box(-1.27f, -1.0f, 0.2f, -1.2f, 0, 0.3f, dark); box(1.2f, -1.0f, 0.2f, 1.27f, 0, 0.3f, dark);
        }
        box(-0.2f, -0.2f, -4.3f, 0.2f, 0.28f, -3.9f, 0xb0b0b8);                      /* spinner */
        spinner(0, 0.05f, -4.35f, 1.0f, spin, 2, 0x202020, fast);
    } else if (type == P_MOLNIYA) {
        taper(-3.7f, 0.3f, 0.35f, -1.5f, 0.52f, 0.62f, 0.0f, body);
        taper(-1.5f, 0.52f, 0.62f, 1.5f, 0.5f, 0.55f, 0.0f, body);
        taper(1.5f, 0.5f, 0.55f, 3.7f, 0.08f, 0.2f, 0.1f, body);
        box(-0.55f, -0.05f, -1.2f, 0.55f, 0.08f, 1.6f, trim);
        box(-0.4f, 0.45f, -0.4f, 0.4f, 0.95f, 1.1f, glass);
        box(-4.1f, -0.35f, -1.4f, 4.1f, -0.22f, 0.5f, body);
        box(-4.1f, -0.35f, -1.4f, -3.2f, -0.22f, 0.5f, trim); box(3.2f, -0.35f, -1.4f, 4.1f, -0.22f, 0.5f, trim);
        box(-1.5f, 0.2f, 3.0f, 1.5f, 0.27f, 3.7f, body); box(-0.04f, 0.2f, 2.9f, 0.04f, 1.3f, 3.7f, trim);
        draw_wheel(-1.05f, -1.2f, -1.0f, 0.3f); draw_wheel(1.05f, -1.2f, -1.0f, 0.3f); draw_wheel(0, -0.5f, 3.4f, 0.1f);
        box(-1.07f, -1.2f, -1.05f, -1.0f, -0.4f, -0.95f, dark); box(1.0f, -1.2f, -1.05f, 1.07f, -0.4f, -0.95f, dark);
        spinner(0, 0, -3.8f, 1.3f, spin, 3, 0x202020, fast);
    } else if (type == P_ALBATROS) {
        taper(-1.6f, 0.2f, 0.25f, 0.0f, 0.34f, 0.42f, 0.0f, body);
        taper(0.0f, 0.34f, 0.42f, 3.6f, 0.08f, 0.1f, 0.2f, body);
        box(-0.3f, 0.3f, -1.3f, 0.3f, 0.6f, 0.2f, glass);
        box(-9.0f, 0.62f, -0.5f, 9.0f, 0.7f, 0.5f, body);
        box(-9.0f, 0.62f, -0.5f, -7.5f, 0.7f, 0.5f, trim); box(7.5f, 0.62f, -0.5f, 9.0f, 0.7f, 0.5f, trim);
        box(-1.1f, 0.85f, 3.2f, 1.1f, 0.9f, 3.9f, body); box(-0.04f, 0.2f, 3.0f, 0.04f, 1.5f, 3.9f, trim);
        draw_wheel(0, -0.6f, 0.1f, 0.2f);
    } else if (type == P_SOKOL) {
        taper(-7.7f, 0.05f, 0.05f, -3.0f, 0.55f, 0.5f, 0.0f, body);
        taper(-3.0f, 0.55f, 0.5f, 3.0f, 0.95f, 0.6f, 0.0f, body);
        box(-0.35f, 0.4f, -4.5f, 0.35f, 0.85f, -2.0f, glass);
        taper(0.0f, 0.2f, 0.02f, 5.2f, 5.3f, 0.06f, -0.1f, body);                       /* delta wing */
        box(-0.05f, 0.45f, 2.0f, 0.05f, 3.4f, 6.4f, trim);
        box(-1.3f, 0.3f, 3.0f, -0.7f, 1.5f, 6.0f, body); box(0.7f, 0.3f, 3.0f, 1.3f, 1.5f, 6.0f, body);
        box(-0.55f, -0.45f, 3.0f, 0.55f, 0.45f, 6.9f, 0x44454a);                       /* nozzle */
        if (a->ab > 0.3) box(-0.4f, -0.3f, 6.9f, 0.4f, 0.3f, 6.9f + 3.2f * (float)a->ab, 0xffa030);
        if (gear_out) { draw_wheel(0, -1.7f, -4.6f, 0.25f); draw_wheel(-1.6f, -1.75f, 0.9f, 0.4f); draw_wheel(1.6f, -1.75f, 0.9f, 0.4f); }
    } else if (type == P_AIST) {
        taper(-14.0f, 0.4f, 0.4f, -10.0f, 1.9f, 1.95f, 0.0f, body);
        taper(-10.0f, 1.9f, 1.95f, 10.0f, 1.9f, 1.95f, 0.0f, body);
        taper(10.0f, 1.9f, 1.95f, 16.0f, 0.3f, 0.5f, 0.5f, body);
        box(-1.92f, -0.3f, -10.0f, 1.92f, 0.3f, 14.0f, trim);
        box(-1.0f, 0.7f, -13.2f, 1.0f, 1.3f, -11.0f, glass);
        box(-13.9f, -0.2f, -2.0f, 13.9f, 0.1f, 5.5f, body);
        for (int sx = -1; sx <= 1; sx += 2) {
            taper(-2.0f, 0.7f, 0.7f, 3.0f, 0.6f, 0.6f, 0, 0x888890);
            glPushMatrix(); glTranslatef(sx * 5.2f, -1.2f, 0); taper(-3.0f, 0.75f, 0.75f, 2.0f, 0.65f, 0.65f, 0, 0xb0b0b8); glPopMatrix();
            box(sx * 4.2f - 0.1f, -0.2f, -1.5f, sx * 4.2f + 0.1f, 0, 1.0f, dark);
        }
        box(-5.2f, 1.0f, 12.0f, 5.2f, 1.15f, 15.0f, body); box(-0.1f, 0.5f, 10.5f, 0.1f, 7.2f, 15.2f, trim);
        if (gear_out) { draw_wheel(0, -3.0f, -11.5f, 0.45f); draw_wheel(-3.0f, -3.0f, 1.0f, 0.65f); draw_wheel(3.0f, -3.0f, 1.0f, 0.65f); }
    } else if (type == P_SHMEL) {
        taper(-2.4f, 0.35f, 0.5f, -1.0f, 0.95f, 1.0f, 0.1f, body);
        taper(-1.0f, 0.95f, 1.0f, 1.7f, 0.8f, 0.9f, 0.1f, body);
        taper(1.7f, 0.8f, 0.9f, 7.7f, 0.12f, 0.2f, 0.9f, body);
        box(-0.85f, 0.2f, -2.2f, 0.85f, 1.0f, -0.4f, glass);
        box(-0.2f, 1.0f, -0.4f, 0.2f, 2.5f, 0.6f, dark);
        box(-0.05f, 0.9f, 7.3f, 0.05f, 2.3f, 7.9f, trim);
        for (int sx = -1; sx <= 1; sx += 2) { box(sx * 1.2f - 0.05f, -1.45f, -1.9f, sx * 1.2f + 0.05f, -1.35f, 1.7f, dark); box(sx * 1.1f - 0.05f, -1.4f, -1.2f, sx * 1.1f + 0.05f, -0.7f, -1.0f, dark); box(sx * 1.1f - 0.05f, -1.4f, 0.9f, sx * 1.1f + 0.05f, -0.7f, 1.1f, dark); }
        glPushMatrix(); glTranslatef(0, 2.55f, 0); glRotatef(-spin * 57.2958f, 0, 1, 0);
        if (a->rpm > 40) { glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
            glBegin(GL_TRIANGLE_FAN); glColor4f(0.1f, 0.1f, 0.1f, 0.2f); glVertex3f(0, 0, 0); for (int k = 0; k <= 20; k++) glVertex3f(cosf(k * 0.31416f) * 6.4f, 0, sinf(k * 0.31416f) * 6.4f); glEnd();
            glDepthMask(GL_TRUE); glDisable(GL_BLEND); glEnable(GL_CULL_FACE); }
        box(-6.4f, -0.03f, -0.18f, 6.4f, 0.03f, 0.18f, 0x202020);
        glPopMatrix();
        glPushMatrix(); glTranslatef(0.15f, 2.0f, 7.8f); glRotatef(spin * 57.2958f * 4, 1, 0, 0); box(-0.02f, -0.9f, -0.06f, 0.02f, 0.9f, 0.06f, 0x202020); glPopMatrix();
    } else if (type == P_PCHELA) {
        taper(-5.4f, 0.5f, 0.55f, -2.5f, 0.7f, 0.8f, 0.1f, body);
        taper(-2.5f, 0.7f, 0.8f, 2.0f, 0.6f, 0.7f, 0.1f, body);
        taper(2.0f, 0.6f, 0.7f, 6.9f, 0.1f, 0.25f, 0.4f, body);
        box(-0.72f, 0.0f, -2.5f, 0.72f, 0.25f, 2.0f, trim);
        box(-0.4f, 0.8f, -0.9f, 0.4f, 1.15f, 0.5f, dark);                              /* open cockpit */
        box(-0.55f, -0.5f, -5.8f, 0.55f, 0.65f, -4.5f, 0x3a3a3e);                      /* engine cowl */
        box(-9.0f, 1.7f, -1.4f, 9.0f, 1.8f, 0.3f, body);                               /* upper wing */
        box(-9.0f, 1.7f, -1.4f, -7.4f, 1.8f, 0.3f, trim); box(7.4f, 1.7f, -1.4f, 9.0f, 1.8f, 0.3f, trim);
        box(-7.0f, -0.6f, -1.3f, 7.0f, -0.5f, 0.2f, body);                             /* lower wing */
        for (int sx = -1; sx <= 1; sx += 2) {
            box(sx * 3.0f - 0.05f, -0.5f, -0.8f, sx * 3.0f + 0.05f, 1.7f, -0.7f, dark);
            box(sx * 6.5f - 0.05f, -0.5f, -0.8f, sx * 6.5f + 0.05f, 1.7f, -0.7f, dark);
            box(sx * 0.7f - 0.05f, 0.7f, -1.4f, sx * 0.7f + 0.05f, 1.7f, -0.9f, dark);
            draw_wheel(sx * 1.75f, -1.8f, -1.45f, 0.28f);
            box(sx * 1.75f - 0.05f, -1.8f, -1.5f, sx * 1.75f + 0.05f, 0.0f, -1.4f, dark);
        }
        box(-2.4f, 0.45f, 5.6f, 2.4f, 0.55f, 6.9f, body); box(-0.05f, 0.4f, 5.5f, 0.05f, 2.75f, 6.9f, trim);
        draw_wheel(0, -0.95f, 6.35f, 0.12f);
        spinner(0, 0.05f, -5.85f, 1.6f, spin, 2, 0x202020, fast);
    } else if (type == P_KULIK) {
        taper(-6.4f, 0.4f, 0.5f, -2.0f, 0.95f, 0.95f, -0.4f, body);
        taper(-2.0f, 0.95f, 0.95f, 3.0f, 0.9f, 0.9f, -0.4f, body);
        taper(3.0f, 0.9f, 0.8f, 7.7f, 0.12f, 0.3f, 0.3f, body);
        box(-0.97f, -0.9f, -3.0f, 0.97f, -0.7f, 3.0f, trim);
        box(-0.5f, 0.45f, -4.8f, 0.5f, 0.9f, -3.0f, glass);
        box(-10.0f, 1.3f, -1.6f, 10.0f, 1.4f, 0.9f, body);
        box(-10.0f, 1.3f, -1.6f, -8.3f, 1.4f, 0.9f, trim); box(8.3f, 1.3f, -1.6f, 10.0f, 1.4f, 0.9f, trim);
        box(-0.3f, 0.4f, -1.2f, 0.3f, 1.3f, 0.6f, body);
        for (int sx = -1; sx <= 1; sx += 2) {
            box(sx * 3.2f - 0.5f, 1.4f, -2.6f, sx * 3.2f + 0.5f, 2.2f, 0.4f, 0x888890);
            box(sx * 7.6f - 0.2f, -1.0f, -0.9f, sx * 7.6f + 0.2f, -0.55f, 0.5f, 0xf0f0f0);
            box(sx * 7.6f - 0.04f, -0.6f, -0.3f, sx * 7.6f + 0.04f, 1.3f, -0.2f, dark);
            spinner(sx * 3.2f, 1.8f, -2.7f, 1.4f, spin, 3, 0x202020, fast);
        }
        box(-2.6f, 1.6f, 6.2f, 2.6f, 1.7f, 7.5f, body); box(-0.05f, 0.3f, 6.0f, 0.05f, 3.1f, 7.5f, trim);
    } else if (type == P_BERKUT) {
        taper(-6.0f, 0.08f, 0.08f, -3.0f, 0.55f, 0.5f, 0.0f, body);
        taper(-3.0f, 0.55f, 0.5f, 3.0f, 0.6f, 0.5f, 0.0f, body);
        taper(3.0f, 0.6f, 0.5f, 5.6f, 0.42f, 0.36f, 0.0f, 0x44454a);
        box(-0.38f, 0.45f, -3.6f, 0.38f, 0.9f, -1.7f, glass); box(-0.38f, 0.5f, -1.5f, 0.38f, 0.85f, 0.4f, glass);
        box(-1.1f, -0.3f, -2.4f, -0.6f, 0.3f, 0.8f, 0x44454a); box(0.6f, -0.3f, -2.4f, 1.1f, 0.3f, 0.8f, 0x44454a);
        box(-4.8f, -0.2f, 0.2f, 4.8f, -0.08f, 2.0f, body);
        box(-4.8f, -0.2f, 0.2f, -3.8f, -0.08f, 2.0f, trim); box(3.8f, -0.2f, 0.2f, 4.8f, -0.08f, 2.0f, trim);
        box(-0.05f, 0.4f, 2.8f, 0.05f, 2.8f, 5.6f, trim);
        box(-2.2f, -0.05f, 3.8f, 2.2f, 0.05f, 5.5f, body);
        if (a->throttle > 0.9) box(-0.2f, -0.12f, 5.6f, 0.2f, 0.12f, 5.6f + 0.8f, 0xff9a40);
        if (gear_out) { draw_wheel(0, -1.35f, -3.7f, 0.22f); draw_wheel(-1.35f, -1.4f, 0.55f, 0.3f); draw_wheel(1.35f, -1.4f, 0.55f, 0.3f); }
    } else if (type == P_LASTOCHKA) {
        taper(-8.4f, 0.2f, 0.2f, -6.0f, 0.9f, 0.9f, 0.0f, body);
        taper(-6.0f, 0.9f, 0.9f, 3.0f, 1.05f, 1.05f, 0.0f, body);
        taper(3.0f, 1.05f, 1.05f, 9.0f, 0.3f, 0.4f, 0.25f, body);
        box(-1.07f, -0.1f, -5.0f, 1.07f, 0.15f, 4.0f, trim);
        box(-0.8f, 0.55f, -7.0f, 0.8f, 0.95f, -5.8f, glass); box(-1.08f, 0.3f, -4.0f, 1.08f, 0.55f, 2.5f, glass);
        box(-8.0f, -0.2f, -0.5f, 8.0f, -0.08f, 3.0f, body);
        box(-8.0f, -0.2f, -0.5f, -6.6f, -0.08f, 3.0f, trim); box(6.6f, -0.2f, -0.5f, 8.0f, -0.08f, 3.0f, trim);
        for (int sx = -1; sx <= 1; sx += 2) box(sx * 1.6f - 0.35f, 0.25f, 3.5f, sx * 1.6f + 0.35f, 0.9f, 7.0f, 0x888890);
        box(-0.07f, 0.5f, 6.5f, 0.07f, 4.4f, 9.0f, trim); box(-2.6f, 4.2f, 7.6f, 2.6f, 4.3f, 9.0f, body);
        if (gear_out) { draw_wheel(0, -1.55f, -5.6f, 0.25f); draw_wheel(-1.65f, -1.6f, 0.9f, 0.35f); draw_wheel(1.65f, -1.6f, 0.9f, 0.35f); }
    } else if (type == P_SHERSHEN) {
        taper(-4.3f, 0.5f, 0.7f, -1.5f, 1.5f, 1.4f, 0.15f, body);
        taper(-1.5f, 1.5f, 1.4f, 3.0f, 1.4f, 1.3f, 0.15f, body);
        taper(3.0f, 0.7f, 0.8f, 10.6f, 0.15f, 0.3f, 0.7f, body);
        box(-1.1f, 0.3f, -4.1f, 1.1f, 1.2f, -2.0f, glass);
        box(-1.52f, -0.3f, -1.2f, 1.52f, 0.1f, 2.8f, trim);
        box(-1.0f, 1.3f, -1.0f, 1.0f, 2.3f, 2.5f, dark); box(-0.25f, 2.3f, -0.3f, 0.25f, 3.45f, 0.3f, dark);
        box(-0.05f, 0.9f, 9.5f, 0.05f, 3.0f, 10.8f, trim); box(-1.5f, 1.0f, 9.8f, 1.5f, 1.1f, 10.4f, body);
        for (int sx = -1; sx <= 1; sx += 2) {
            box(sx * 1.6f - 0.06f, -2.05f, -3.4f, sx * 1.6f + 0.06f, -1.95f, 2.5f, dark);
            box(sx * 1.5f - 0.05f, -2.0f, -2.7f, sx * 1.5f + 0.05f, -0.9f, -2.5f, dark); box(sx * 1.5f - 0.05f, -2.0f, 1.5f, sx * 1.5f + 0.05f, -0.9f, 1.7f, dark);
        }
        glPushMatrix(); glTranslatef(0, 3.5f, 0); glRotatef(-spin * 57.2958f, 0, 1, 0);
        if (a->rpm > 40) { glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
            glBegin(GL_TRIANGLE_FAN); glColor4f(0.1f, 0.1f, 0.1f, 0.2f); glVertex3f(0, 0, 0); for (int k = 0; k <= 20; k++) glVertex3f(cosf(k * 0.31416f) * 8.6f, 0, sinf(k * 0.31416f) * 8.6f); glEnd();
            glDepthMask(GL_TRUE); glDisable(GL_BLEND); glEnable(GL_CULL_FACE); }
        for (int b = 0; b < 5; b++) { glPushMatrix(); glRotatef(b * 72.0f, 0, 1, 0); box(-0.2f, -0.03f, -8.6f, 0.2f, 0.03f, 0.0f, 0x202020); glPopMatrix(); }
        glPopMatrix();
        glPushMatrix(); glTranslatef(0.15f, 3.0f, 10.7f); glRotatef(spin * 57.2958f * 4, 1, 0, 0); box(-0.02f, -1.1f, -0.07f, 0.02f, 1.1f, 0.07f, 0x202020); glPopMatrix();
    } else {   /* burevestnik */
        taper(-15.4f, 0.5f, 0.6f, -11.0f, 2.3f, 2.4f, 0.0f, body);
        taper(-11.0f, 2.3f, 2.4f, 6.0f, 2.4f, 2.4f, 0.0f, body);
        taper(6.0f, 2.4f, 2.4f, 15.6f, 0.5f, 0.8f, 1.6f, body);
        box(-2.42f, -0.6f, -9.0f, 2.42f, 0.2f, 6.0f, trim);
        box(-1.4f, 0.9f, -14.4f, 1.4f, 1.9f, -11.0f, glass);
        box(-19.0f, 1.5f, -3.0f, 19.0f, 1.7f, 3.5f, body);
        box(-19.0f, 1.5f, -3.0f, -16.0f, 1.7f, 3.5f, trim); box(16.0f, 1.5f, -3.0f, 19.0f, 1.7f, 3.5f, trim);
        for (int e = 0; e < 4; e++) {
            float x = (e < 2 ? -1 : 1) * (e % 2 ? 10.5f : 5.0f);
            box(x - 0.7f, 0.5f, -5.5f, x + 0.7f, 1.5f, 0.5f, 0x888890);
            spinner(x, 1.0f, -5.6f, 2.2f, spin, 4, 0x202020, fast);
        }
        box(-0.1f, 2.0f, 10.0f, 0.1f, 9.3f, 15.6f, trim); box(-6.0f, 9.0f, 12.5f, 6.0f, 9.2f, 15.6f, body);
        for (int sx = -1; sx <= 1; sx += 2) box(sx * 2.4f - 0.7f, -2.8f, -0.5f, sx * 2.4f + 0.7f, -1.6f, 3.5f, body);
        if (gear_out) { draw_wheel(0, -3.2f, -10.5f, 0.5f); draw_wheel(-2.4f, -3.0f, 1.4f, 0.8f); draw_wheel(2.4f, -3.0f, 1.4f, 0.8f); }
    }
    glPopMatrix();
}

/* ---------------------------------------------------------------- sky and clouds */
static float cloud_wind_x, cloud_wind_z;
#define CLOUD_CELL 2600.0
static unsigned int cloud_hash(int x, int z) { unsigned int h = (unsigned int)x * 374761393U + (unsigned int)z * 668265263U + (unsigned int)W.seed; h = (h ^ (h >> 13)) * 1274126177U; return h ^ (h >> 16); }
/* cloud cluster in grid cell (cx, cz): returns 0 when empty */
static int cloud_cluster(int cx, int cz, double *x, double *y, double *z, double *r, double *k)
{
    unsigned int h = cloud_hash(cx, cz);
    if ((h & 1023) / 1023.0 > weathers[weather_id].cover) return 0;
    *x = (cx + ((h >> 10 & 255) / 255.0)) * CLOUD_CELL + cloud_wind_x;
    *z = (cz + ((h >> 18 & 255) / 255.0)) * CLOUD_CELL + cloud_wind_z;
    *y = 1500 + (h >> 4 & 255) / 255.0 * 700 + (weather_id >= 2 ? -350 : 0);
    *r = 380 + (h >> 20 & 255) / 255.0 * 520;
    *k = (h >> 8 & 255) / 255.0;
    return 1;
}
static void draw_sky(double cx, double cy, double cz)
{
    float zen[3], hor[3];
    sky_colors(zen, hor);
    glDisable(GL_FOG); glDisable(GL_CULL_FACE); glDepthMask(GL_FALSE);
    glPushMatrix();
    glTranslatef((float)cx, (float)cy, (float)cz);
    const int seg = 20;
    static const float ring_el[6] = {-0.35f, 0.0f, 0.12f, 0.35f, 0.7f, 1.45f};
    float R = 60000;
    for (int r = 0; r + 1 < 6; r++) {
        glBegin(GL_QUAD_STRIP);
        for (int i = 0; i <= seg; i++) {
            float an = i * 6.2831853f / seg;
            for (int k = 1; k >= 0; k--) {
                float el = ring_el[r + k], t = el <= 0 ? 0 : el / 1.45f;
                float c[3];
                lerp3(c, hor, zen, sqrtf(t > 1 ? 1 : t));
                if (el < 0) { for (int q = 0; q < 3; q++) c[q] = hor[q] * 0.9f; }
                glColor3fv(c);
                glVertex3f(cosf(an) * cosf(el) * R, sinf(el) * R, sinf(an) * cosf(el) * R);
            }
        }
        glEnd();
    }
    /* sun and stars */
    if (sun_y > -0.15) {
        float sx = sun_dir[0] * 50000, sy = sun_dir[1] * 50000, sz = sun_dir[2] * 50000, s = 2600 * (1 - (float)weathers[weather_id].overcast * 0.7f);
        glBegin(GL_QUADS);
        glColor3f(1.0f, 0.95f, 0.75f);
        glVertex3f(sx - s, sy - s, sz); glVertex3f(sx + s, sy - s, sz); glVertex3f(sx + s, sy + s, sz); glVertex3f(sx - s, sy + s, sz);
        glVertex3f(sx - s, sy, sz - s); glVertex3f(sx + s, sy, sz - s); glVertex3f(sx + s, sy, sz + s); glVertex3f(sx - s, sy, sz + s);
        glVertex3f(sx, sy - s, sz - s); glVertex3f(sx, sy + s, sz - s); glVertex3f(sx, sy + s, sz + s); glVertex3f(sx, sy - s, sz + s);
        glEnd();
    }
    if (day_f < 0.5 && weathers[weather_id].overcast < 0.6) {
        glPointSize(2);
        glBegin(GL_POINTS);
        for (int i = 0; i < 160; i++) {
            unsigned int h = cloud_hash(i, 777);
            float an = (h & 1023) / 1023.0f * 6.2831853f, el = 0.15f + (h >> 10 & 1023) / 1023.0f * 1.3f, b = (float)(1 - day_f * 2) * (0.5f + (h >> 20 & 15) / 30.0f);
            glColor3f(b, b, b);
            glVertex3f(cosf(an) * cosf(el) * 55000, sinf(el) * 55000, sinf(an) * cosf(el) * 55000);
        }
        glEnd();
    }
    glPopMatrix();
    glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE); glEnable(GL_FOG);
}
static void draw_clouds(double cx, double cz)
{
    const Weather *w = &weathers[weather_id];
    float lum = (0.35f + 0.65f * (float)day_f) * (1 - w->dark * 0.55f);
    int range = 4;
    int gx = (int)floor((cx - cloud_wind_x) / CLOUD_CELL), gz = (int)floor((cz - cloud_wind_z) / CLOUD_CELL);
    for (int j = -range; j <= range; j++) for (int i = -range; i <= range; i++) {
        double x, y, z, r, k;
        if (!cloud_cluster(gx + i, gz + j, &x, &y, &z, &r, &k)) continue;
        float tint = lum * 1.1f;
        for (int p = 0; p < 9; p++) {
            unsigned int h = cloud_hash(gx + i + p * 31, gz + j + 7 * p);
            double ox = ((h & 255) / 255.0 - 0.5) * r * 1.5, oz = ((h >> 8 & 255) / 255.0 - 0.5) * r * 1.5, s = r * (0.16 + (h >> 16 & 255) / 255.0 * 0.26), hy = s * (0.6 + 0.4 * k);
            float x0 = (float)(x + ox - s), x1 = (float)(x + ox + s), z0 = (float)(z + oz - s), z1 = (float)(z + oz + s), y0 = (float)(y - hy), y1 = (float)(y + hy);
            glBegin(GL_QUADS);
            for (int f = 0; f < 6; f++) {
                float sh = f == 4 ? 1.0f : f == 5 ? 0.62f : 0.82f;
                glColor3f(tint * sh, tint * sh * 1.0f, tint * sh * 1.02f);
                for (int q = 0; q < 4; q++) { const float *v = cube_v[f][q]; glVertex3f(v[0] > 0 ? x1 : x0, v[1] > 0 ? y1 : y0, v[2] > 0 ? z1 : z0); }
            }
            glEnd();
        }
    }
}
static void draw_rain(double cx, double cy, double cz, V3 vel, double t)
{
    float amount = weathers[weather_id].rain;
    if (amount <= 0) return;
    int n = (int)(220 * amount);
    glDisable(GL_FOG);
    glBegin(GL_LINES);
    float c = season == 2 ? 0.95f : 0.62f;
    glColor3f(c * 0.8f, c * 0.85f, c);
    for (int i = 0; i < n; i++) {
        unsigned int h = cloud_hash(i, 4242);
        double x = (h & 1023) / 1023.0 * 60 - 30, z = (h >> 10 & 1023) / 1023.0 * 60 - 30, y = fmod((h >> 20 & 1023) / 1023.0 * 40 - t * (season == 2 ? 3 : 18), 40.0);
        if (y < 0) y += 40;
        y -= 20;
        float px = (float)(cx + x - vel.x * 0.05), pz = (float)(cz + z - vel.z * 0.05), py = (float)(cy + y);
        glVertex3f(px, py, pz); glVertex3f(px - (float)vel.x * 0.012f, py + (season == 2 ? 0.25f : 1.2f) - (float)vel.y * 0.012f, pz - (float)vel.z * 0.012f);
    }
    glEnd();
    glEnable(GL_FOG);
}

/* ---------------------------------------------------------------- airports */
static void draw_airports(double cx, double cz)
{
    for (int n = 0; n < W.airport_count; n++) {
        const Airport *a = &W.airports[n];
        if (hypot(a->x - cx, a->z - cz) > 9000) continue;
        glPushMatrix();
        glTranslatef((float)a->x, (float)a->elev + 0.35f, (float)a->z);
        glRotatef((float)(-atan2(a->dir[1], a->dir[0]) / DEG), 0, 1, 0);   /* local +x along the runway */
        float hl = (float)a->len / 2, hw = (float)a->width / 2;
        glDisable(GL_CULL_FACE);
        glBegin(GL_QUADS);
        glColor3f(0.2f, 0.2f, 0.22f); glVertex3f(-hl, 0, -hw); glVertex3f(hl, 0, -hw); glVertex3f(hl, 0, hw); glVertex3f(-hl, 0, hw);
        glColor3f(0.55f, 0.58f, 0.56f); glVertex3f(-hl * 0.5f, -0.05f, hw + 20); glVertex3f(hl * 0.5f, -0.05f, hw + 20); glVertex3f(hl * 0.5f, -0.05f, hw + 120); glVertex3f(-hl * 0.5f, -0.05f, hw + 120);
        glColor3f(0.9f, 0.9f, 0.9f);
        for (float x = -hl + 60; x < hl - 60; x += 60) { glVertex3f(x, 0.08f, -1); glVertex3f(x + 30, 0.08f, -1); glVertex3f(x + 30, 0.08f, 1); glVertex3f(x, 0.08f, 1); }
        for (int e = -1; e <= 1; e += 2) for (int k = -3; k <= 3; k++) { float x = e * (hl - 12); glVertex3f(x - 5, 0.08f, k * 5 - 1.5f); glVertex3f(x + 5, 0.08f, k * 5 - 1.5f); glVertex3f(x + 5, 0.08f, k * 5 + 1.5f); glVertex3f(x - 5, 0.08f, k * 5 + 1.5f); }
        glEnd();
        glEnable(GL_CULL_FACE);
        glTranslatef(0, -0.3f, hw + 70);
        box(-90, 0, -22, 90, 14, 22, 0xd8d4cc);                    /* terminal */
        box(-92, 14, -24, 92, 16, 24, 0x8a2a2a);
        box(-130, 0, -20, -100, 26, 4, 0xc8c8d0);                  /* tower shaft */
        box(-136, 26, -26, -94, 36, 10, 0x7aa8d8);
        glPopMatrix(); glPushMatrix();   /* helipad beside the terminal */
        glTranslatef((float)a->x, (float)a->elev + 0.3f, (float)a->z);
        glRotatef((float)(-atan2(a->dir[1], a->dir[0]) / DEG), 0, 1, 0);
        glTranslatef(-300, 0, hw + 70);
        glDisable(GL_CULL_FACE);
        glBegin(GL_QUADS);
        glColor3f(0.35f, 0.37f, 0.4f); glVertex3f(-14, 0, -14); glVertex3f(14, 0, -14); glVertex3f(14, 0, 14); glVertex3f(-14, 0, 14);
        glColor3f(0.95f, 0.95f, 0.95f);
        glVertex3f(-7, 0.06f, -8); glVertex3f(-5, 0.06f, -8); glVertex3f(-5, 0.06f, 8); glVertex3f(-7, 0.06f, 8);
        glVertex3f(5, 0.06f, -8); glVertex3f(7, 0.06f, -8); glVertex3f(7, 0.06f, 8); glVertex3f(5, 0.06f, 8);
        glVertex3f(-5, 0.06f, -1); glVertex3f(5, 0.06f, -1); glVertex3f(5, 0.06f, 1); glVertex3f(-5, 0.06f, 1);
        glEnd();
        glEnable(GL_CULL_FACE);
        glPopMatrix(); glPushMatrix();
        glTranslatef((float)a->x, (float)a->elev + 0.05f, (float)a->z);
        glRotatef((float)(-atan2(a->dir[1], a->dir[0]) / DEG), 0, 1, 0);
        glTranslatef(0, 0, hw + 70);
        if (a->town) for (int i = 0; i < 4; i++) box(110 + i * 70, 0, -30, 170 + i * 70, 18, 30, 0xaaa8a0);
        else box(110, 0, -25, 170, 14, 25, 0xaaa8a0);
        glPopMatrix();
    }
}

/* ---------------------------------------------------------------- rings */
typedef struct { V3 pos, dir; double radius; } Ring;
static Ring rings[16];
static int ring_count;
static void draw_ring(const Ring *r, float cr, float cg, float cb, double t)
{
    glPushMatrix();
    glTranslatef((float)r->pos.x, (float)r->pos.y, (float)r->pos.z);
    /* face the ring toward its direction */
    V3 d = r->dir;
    double yaw = atan2(-d.x, -d.z), pitch = asin(clampd(d.y, -1, 1));
    glRotatef((float)(yaw / DEG), 0, 1, 0);
    glRotatef((float)(pitch / DEG), 1, 0, 0);
    glDisable(GL_CULL_FACE);
    float R = (float)r->radius, w = 3.5f, pulse = 1 + 0.06f * (float)sin(t * 4);
    glBegin(GL_QUAD_STRIP);
    for (int i = 0; i <= 24; i++) {
        float an = i * 6.2831853f / 24;
        glColor3f(cr, cg, cb);
        glVertex3f(cosf(an) * R * pulse, sinf(an) * R * pulse, 0);
        glVertex3f(cosf(an) * (R * pulse - w), sinf(an) * (R * pulse - w), 0);
    }
    glEnd();
    glEnable(GL_CULL_FACE);
    glPopMatrix();
}
static void gen_rings(void)
{
    const Airport *a = &W.airports[0];
    Rng r = {(unsigned int)(W.seed + 4242)};
    double px = 0, pz = 0, ph = -1;
    for (int k = 0; k < 6000; k++) {
        double x = W.main_c.x + (rng_next(&r) * 2 - 1) * 8000, z = W.main_c.z + (rng_next(&r) * 2 - 1) * 8000;
        if (hypot(x - W.volcano.x, z - W.volcano.z) < W.volcano.r * 1.2) continue;
        double h = sample_height(x, z);
        if (h > ph) { px = x; pz = z; ph = h; }
    }
    V3 pts[16];
    double sx = a->x + a->dir[0] * (a->len / 2 + 900), sz = a->z + a->dir[1] * (a->len / 2 + 900);
    const int N = 16;
    double ang0 = atan2(sz - pz, sx - px), R0 = hypot(sx - px, sz - pz);
    for (int k = 0; k < N; k++) {
        double t = (double)k / (N - 1), ang = ang0 + t * 6.283185307179586 * 0.92;
        double R = lerpd(fmin(R0, 6000), 1700, sin(t * 3.141592653589793)) + sin(t * 17) * 250;
        double x = px + cos(ang) * R, z = pz + sin(ang) * R;
        if (k == 0) { x = sx; z = sz; }
        double bx = x, bz = z, bh = sample_height(x, z);
        if (k) for (int s = 0; s < 24; s++) {
            double qx = x + (rng_next(&r) - 0.5) * 700, qz = z + (rng_next(&r) - 0.5) * 700, qh = sample_height(qx, qz);
            if (qh < bh) { bh = qh; bx = qx; bz = qz; }
        }
        x = bx; z = bz;
        double around = 0;
        for (int s = 0; s < 8; s++) around = fmax(around, sample_height(x + cos(s) * 60, z + sin(s) * 60));
        pts[k] = v3(x, fmax(around, 0) + 55 + rng_next(&r) * 50, z);
    }
    ring_count = N;
    for (int k = 0; k < N; k++) {
        V3 nx = pts[k + 1 < N ? k + 1 : N - 1], pv = pts[k > 0 ? k - 1 : 0];
        rings[k].pos = pts[k]; rings[k].dir = vnorm(vsub(nx, pv)); rings[k].radius = 28;
    }
}
