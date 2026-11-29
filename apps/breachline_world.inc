/* Breachline for Barnix: the environment. Baked sun light and shadows, ambient occlusion, wall
 * gradients, cornices, windows, modelled props (crates, barrels, barriers, lamp posts, bushes),
 * a sky with a sun and clouds, a distant skyline and ground beyond the map. */

typedef struct { float sdx, sdz, tan_el, sun[3], shade[3], zenith[3]; } Light;
static const Light lights[6] = {
    {0.6f, 0.8f, 0.85f, {1.0f, 0.92f, 0.76f}, {0.58f, 0.66f, 0.86f}, {0.26f, 0.48f, 0.88f}},   /* desert */
    {-0.5f, 0.85f, 0.75f, {0.96f, 0.96f, 1.0f}, {0.56f, 0.62f, 0.74f}, {0.32f, 0.42f, 0.58f}},  /* industrial */
    {0.9f, 0.4f, 0.32f, {1.0f, 0.6f, 0.34f}, {0.48f, 0.4f, 0.62f}, {0.26f, 0.22f, 0.5f}},      /* dusk */
    {0.5f, -0.8f, 0.8f, {1.0f, 0.98f, 0.95f}, {0.66f, 0.76f, 0.98f}, {0.36f, 0.58f, 0.9f}},    /* snow */
    {0.3f, 0.9f, 0.55f, {0.52f, 0.6f, 0.9f}, {0.3f, 0.34f, 0.56f}, {0.02f, 0.035f, 0.12f}},    /* night */
    {-0.7f, 0.5f, 0.9f, {1.0f, 0.96f, 0.8f}, {0.48f, 0.62f, 0.5f}, {0.22f, 0.52f, 0.8f}},      /* jungle */
};
static unsigned int hash2(int x, int z) { unsigned int h = (unsigned int)x * 374761393U + (unsigned int)z * 668265263U; h = (h ^ (h >> 13)) * 1274126177U; return h ^ (h >> 16); }
static float hashf(int x, int z, int k) { return (hash2(x + k * 131, z - k * 71) & 1023) / 1023.0f; }

static unsigned int cell_color(char c)
{
    if (c >= 'a' && c <= 'd') return container_colors[c - 'a'];
    if (c >= 'e' && c <= 'h') return container_colors[c - 'e'] & 0xe0e0e0;
    return theme->wall;
}
static int cell_texture(char c)
{
    if (c == 'H' || (c >= '1' && c <= '4')) return map->theme * 2 + 1;
    if (c >= 'a' && c <= 'd') return TX_CONTAINER0 + (c - 'a');
    if (c >= 'e' && c <= 'h') return TX_CONTAINER0 + (c - 'e');
    return map->theme * 2 + 1;
}
static int floor_like(char c) { return c == '.' || c == 'o' || c == 'k' || c == 'K' || c == 'l'; }
static int is_wall_cell(int x, int z) { return x < 0 || z < 0 || x >= map_w || z >= map_h || !floor_like(kind[z][x]); }

/* how much sun reaches a ground point (cell units): 1 lit, 0 in shadow */
static float sun_lit(float cx, float cz)
{
    const Light *L = &lights[map->theme];
    for (float t = 0.35f; t < 16; t += 0.45f) {
        int ix = (int)floorf(cx + L->sdx * t), iz = (int)floorf(cz + L->sdz * t);
        if (ix < 0 || iz < 0 || ix >= map_w || iz >= map_h) return 1;
        if (hmap[iz][ix] > L->tan_el * t * CELL * 0.98f) return 0;
    }
    return 1;
}
static void tint(const float *a, const float *b, float t, float *o) { for (int i = 0; i < 3; i++) o[i] = a[i] + (b[i] - a[i]) * t; }
/* baked light color of a floor corner (grid coordinates) */
static void floor_light(int i, int j, float out[3])
{
    const Light *L = &lights[map->theme];
    float lit = 0, ao = 1;
    static const float off[4][2] = {{-0.18f, -0.18f}, {0.18f, -0.18f}, {-0.18f, 0.18f}, {0.18f, 0.18f}};
    for (int k = 0; k < 4; k++) lit += sun_lit(i + off[k][0], j + off[k][1]) * 0.25f;
    int walls = is_wall_cell(i - 1, j - 1) + is_wall_cell(i, j - 1) + is_wall_cell(i - 1, j) + is_wall_cell(i, j);
    ao = 1.0f - 0.13f * walls;
    tint(L->shade, L->sun, lit, out);
    float g = ao * (0.72f + 0.28f * lit);
    for (int k = 0; k < 3; k++) out[k] *= g;
}
static void floor_vertex(int i, int j, float y, int flat, unsigned int base, int cx, int cz)
{
    float c[3];
    floor_light(i, j, c);
    float v = 0.9f + 0.12f * hashf(cx, cz, 1);
    if (flat) glColor3f(((base >> 16 & 255) / 255.0f) * c[0] * v, ((base >> 8 & 255) / 255.0f) * c[1] * v, ((base & 255) / 255.0f) * c[2] * v);
    else glColor3f(c[0] * v, c[1] * v, c[2] * v);
    glVertex3f(i * CELL, y, j * CELL);
}

/* vertical face with a darker bottom, lit by the sun side */
static void wall_quad(float x0, float z0, float x1, float z1, float y0, float y1, float nxs, float nzs, int flat, unsigned int base, int uv_mode)
{
    const Light *L = &lights[map->theme];
    float ndot = nxs * L->sdx + nzs * L->sdz, lit = ndot > 0 ? ndot : 0, c[3];
    tint(L->shade, L->sun, lit, c);
    float top = 0.82f + 0.3f * lit, bot = top * 0.58f;
    float len = fabsf(x1 - x0) + fabsf(z1 - z0);
    for (int k = 0; k < 4; k++) {
        int up = k >= 2;
        float s = up ? top : bot;
        if (flat) glColor3f(((base >> 16 & 255) / 255.0f) * c[0] * s, ((base >> 8 & 255) / 255.0f) * c[1] * s, ((base & 255) / 255.0f) * c[2] * s);
        else glColor3f(c[0] * s, c[1] * s, c[2] * s);
        float x = (k == 0 || k == 3) ? x0 : x1, z = (k == 0 || k == 3) ? z0 : z1, y = up ? y1 : y0;
        if (uv_mode == 2) glTexCoord2f((fabsf(nxs) > 0.5f ? z : x) * 0.25f, y * 0.25f);
        else glTexCoord2f((k == 0 || k == 3) ? 0.0f : 1.0f, up ? 1.0f : 0.0f);
        glVertex3f(x, y, z);
        (void)len;
    }
}

/* Emits (or counts) the faces of one cell that use texture tx. */
static int cell_faces(int x, int z, int tx, int emit)
{
    static const int nxs[4] = {1, -1, 0, 0}, nzs[4] = {0, 0, 1, -1};
    float h = hmap[z][x];
    char c = kind[z][x];
    int n = 0, flat = !textures_on;
    if (floor_like(c)) {
        if (tx != map->theme * 2) return 0;
        if (emit) {
            unsigned int base = ((x + z) & 1) ? theme->floor_a : theme->floor_b;
            int uvm = flat ? 0 : 2;
            static const int di[4] = {0, 0, 1, 1}, dj[4] = {0, 1, 1, 0};
            for (int q = 0; q < 4; q++) {
                if (uvm) glTexCoord2f((x + di[q]) * CELL * 0.25f, (z + dj[q]) * CELL * 0.25f);
                floor_vertex(x + di[q], z + dj[q], 0, flat, base, x, z);
            }
        }
        return 1;
    }
    int own = cell_texture(c);
    if (own != tx) return 0;
    float fx = x * CELL, fz = z * CELL;
    if (c >= '1' && c <= '4') {   /* a ramp: a sloped top and two triangular sides */
        n += 3;
        if (!emit) return n;
        const Light *L = &lights[map->theme];
        float lowy = rbase[z][x], highy = lowy + RISE, rc[3]; tint(L->shade, L->sun, 0.8f, rc);
        float y00, y10, y01, y11;   /* heights at the corners (x0,z0) (x1,z0) (x0,z1) (x1,z1) */
        y00 = c == '1' ? lowy : c == '2' ? highy : c == '3' ? lowy : highy;
        y10 = c == '1' ? highy : c == '2' ? lowy : c == '3' ? lowy : highy;
        y01 = c == '1' ? lowy : c == '2' ? highy : c == '3' ? highy : lowy;
        y11 = c == '1' ? highy : c == '2' ? lowy : c == '3' ? highy : lowy;
        float g = flat ? 1.0f : 1.0f;
        glColor3f(rc[0] * g, rc[1] * g, rc[2] * g);
        glTexCoord2f(fx * 0.25f, fz * 0.25f); glVertex3f(fx, y00, fz);
        glTexCoord2f(fx * 0.25f, (fz + CELL) * 0.25f); glVertex3f(fx, y01, fz + CELL);
        glTexCoord2f((fx + CELL) * 0.25f, (fz + CELL) * 0.25f); glVertex3f(fx + CELL, y11, fz + CELL);
        glTexCoord2f((fx + CELL) * 0.25f, fz * 0.25f); glVertex3f(fx + CELL, y10, fz);
        /* the sides (facing -z and +z, -x and +x): vertical quads from the ground to the slope */
        float sc = 0.7f;
        glColor3f(L->shade[0] * sc, L->shade[1] * sc, L->shade[2] * sc);
        glTexCoord2f(0, 0); glVertex3f(fx + CELL, 0, fz); glTexCoord2f(1, 0); glVertex3f(fx, 0, fz); glTexCoord2f(1, 1); glVertex3f(fx, y00, fz); glTexCoord2f(0, 1); glVertex3f(fx + CELL, y10, fz);
        glTexCoord2f(0, 0); glVertex3f(fx, 0, fz + CELL); glTexCoord2f(1, 0); glVertex3f(fx + CELL, 0, fz + CELL); glTexCoord2f(1, 1); glVertex3f(fx + CELL, y11, fz + CELL); glTexCoord2f(0, 1); glVertex3f(fx, y01, fz + CELL);
        glTexCoord2f(0, 0); glVertex3f(fx, 0, fz); glTexCoord2f(1, 0); glVertex3f(fx, 0, fz + CELL); glTexCoord2f(1, 1); glVertex3f(fx, y01, fz + CELL); glTexCoord2f(0, 1); glVertex3f(fx, y00, fz);
        glTexCoord2f(0, 0); glVertex3f(fx + CELL, 0, fz + CELL); glTexCoord2f(1, 0); glVertex3f(fx + CELL, 0, fz); glTexCoord2f(1, 1); glVertex3f(fx + CELL, y10, fz); glTexCoord2f(0, 1); glVertex3f(fx + CELL, y11, fz + CELL);
        return n;
    }
    n++;
    if (emit) {   /* roof: lit, with a little variation */
        const Light *L = &lights[map->theme];
        float v = 0.95f + 0.1f * hashf(x, z, 2);
        float rc[3]; tint(L->shade, L->sun, 0.9f, rc);
        if (flat) glColor3f(((theme->top >> 16 & 255) / 255.0f) * rc[0] * v, ((theme->top >> 8 & 255) / 255.0f) * rc[1] * v, ((theme->top & 255) / 255.0f) * rc[2] * v);
        else glColor3f(rc[0] * v, rc[1] * v, rc[2] * v);
        int uvm = flat ? 0 : 2;
        static const int di[4] = {0, 0, 1, 1}, dj[4] = {0, 1, 1, 0};
        for (int q = 0; q < 4; q++) { if (uvm) glTexCoord2f((fx + di[q] * CELL) * 0.25f, (fz + dj[q] * CELL) * 0.25f); glVertex3f(fx + di[q] * CELL, h, fz + dj[q] * CELL); }
    }
    for (int k = 0; k < 4; k++) {
        int ax = x + nxs[k], az = z + nzs[k];
        float nh = ax >= 0 && az >= 0 && ax < map_w && az < map_h ? hmap[az][ax] : WALL_H;
        if (floor_like(ax >= 0 && az >= 0 && ax < map_w && az < map_h ? kind[az][ax] : '#')) nh = 0;
        if (nh >= h) continue;
        n++;
        if (!emit) continue;
        unsigned int base = cell_color(c);
        /* counter-clockwise seen from outside */
        if (k == 0) wall_quad(fx + CELL, fz + CELL, fx + CELL, fz, nh, h, 1, 0, flat, base, flat ? 0 : 2);
        else if (k == 1) wall_quad(fx, fz, fx, fz + CELL, nh, h, -1, 0, flat, base, flat ? 0 : 2);
        else if (k == 2) wall_quad(fx, fz + CELL, fx + CELL, fz + CELL, nh, h, 0, 1, flat, base, flat ? 0 : 2);
        else wall_quad(fx + CELL, fz, fx, fz, nh, h, 0, -1, flat, base, flat ? 0 : 2);
    }
    return n;
}

/* ---- details drawn flat (no texture): cornices, windows ---- */
static void quad4(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3)
{
    glVertex3f(x0, y0, z0); glVertex3f(x1, y1, z1); glVertex3f(x2, y2, z2); glVertex3f(x3, y3, z3);
}
static void cell_details(int x, int z)
{
    static const int nxs[4] = {1, -1, 0, 0}, nzs[4] = {0, 0, 1, -1};
    char c = kind[z][x];
    float h = hmap[z][x];
    if ((c != '#' && c != 'H') || h < 3.5f) return;
    const Light *L = &lights[map->theme];
    float fx = x * CELL, fz = z * CELL;
    for (int k = 0; k < 4; k++) {
        int ax = x + nxs[k], az = z + nzs[k];
        if (!(ax >= 0 && az >= 0 && ax < map_w && az < map_h && floor_like(kind[az][ax]))) continue;
        float ndot = nxs[k] * L->sdx + nzs[k] * L->sdz, lit = ndot > 0 ? ndot : 0, col[3];
        tint(L->shade, L->sun, lit, col);
        /* outward direction and the two ends of the face (counter-clockwise from outside) */
        float ox = nxs[k] * 0.12f, oz = nzs[k] * 0.12f;
        float ax0, az0, ax1, az1;
        if (k == 0) { ax0 = fx + CELL; az0 = fz + CELL; ax1 = fx + CELL; az1 = fz; }
        else if (k == 1) { ax0 = fx; az0 = fz; ax1 = fx; az1 = fz + CELL; }
        else if (k == 2) { ax0 = fx; az0 = fz + CELL; ax1 = fx + CELL; az1 = fz + CELL; }
        else { ax0 = fx + CELL; az0 = fz; ax1 = fx; az1 = fz; }
        /* cornice: front, soffit and cap */
        float cs = 0.95f + 0.2f * lit;
        glColor3f(((theme->top >> 16 & 255) / 255.0f) * col[0] * cs, ((theme->top >> 8 & 255) / 255.0f) * col[1] * cs, ((theme->top & 255) / 255.0f) * col[2] * cs);
        quad4(ax0 + ox, h - 0.45f, az0 + oz, ax1 + ox, h - 0.45f, az1 + oz, ax1 + ox, h + 0.08f, az1 + oz, ax0 + ox, h + 0.08f, az0 + oz);
        glColor3f(col[0] * 0.55f, col[1] * 0.55f, col[2] * 0.55f);
        quad4(ax0, h - 0.45f, az0, ax1, h - 0.45f, az1, ax1 + ox, h - 0.45f, az1 + oz, ax0 + ox, h - 0.45f, az0 + oz);
        glColor3f(((theme->top >> 16 & 255) / 255.0f) * col[0] * 1.1f, ((theme->top >> 8 & 255) / 255.0f) * col[1] * 1.1f, ((theme->top & 255) / 255.0f) * col[2] * 1.1f);
        quad4(ax0 + ox, h + 0.08f, az0 + oz, ax1 + ox, h + 0.08f, az1 + oz, ax1, h + 0.08f, az1, ax0, h + 0.08f, az0);
        /* a window on some faces */
        if (hash2(x * 4 + k, z) % 3 == 0 && h >= 3.9f) {
            float u0 = 0.35f, u1 = 1.65f, wy0 = 1.7f, wy1 = 3.0f;
            float dx = ax1 - ax0, dz = az1 - az0, ll = sqrtf(dx * dx + dz * dz);
            dx /= ll; dz /= ll;
            float px0 = ax0 + dx * u0, pz0 = az0 + dz * u0, px1 = ax0 + dx * u1, pz1 = az0 + dz * u1, e = 0.03f;
            float ex = nxs[k] * e, ez = nzs[k] * e;
            glColor3f(0.5f * col[0], 0.5f * col[1], 0.5f * col[2]);   /* frame */
            quad4(px0 - dx * 0.1f + ex, wy0 - 0.1f, pz0 - dz * 0.1f + ez, px1 + dx * 0.1f + ex, wy0 - 0.1f, pz1 + dz * 0.1f + ez, px1 + dx * 0.1f + ex, wy1 + 0.1f, pz1 + dz * 0.1f + ez, px0 - dx * 0.1f + ex, wy1 + 0.1f, pz0 - dz * 0.1f + ez);
            float gl = 0.12f + 0.25f * lit;
            glColor3f(0.1f + gl * 0.3f, 0.14f + gl * 0.4f, 0.2f + gl * 0.6f);   /* glass */
            quad4(px0 + ex * 2, wy0, pz0 + ez * 2, px1 + ex * 2, wy0, pz1 + ez * 2, px1 + ex * 2, wy1, pz1 + ez * 2, px0 + ex * 2, wy1, pz0 + ez * 2);
            glColor3f(0.1f, 0.1f, 0.12f);   /* mullion */
            float mx = (px0 + px1) * 0.5f, mz = (pz0 + pz1) * 0.5f;
            quad4(mx - dx * 0.03f + ex * 3, wy0, mz - dz * 0.03f + ez * 3, mx + dx * 0.03f + ex * 3, wy0, mz + dz * 0.03f + ez * 3, mx + dx * 0.03f + ex * 3, wy1, mz + dz * 0.03f + ez * 3, mx - dx * 0.03f + ex * 3, wy1, mz - dz * 0.03f + ez * 3);
        }
    }
}

/* ---- props with their own geometry ---- */
static void prism(float cx, float cy, float cz, float r, float hgt, int n, unsigned int color, int tx)
{
    int use = tx >= 0 && textures_on;
    if (use) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tex_id[tx]); } else glDisable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    for (int i = 0; i < n; i++) {
        float a0 = i * 6.2831853f / n, a1 = (i + 1) * 6.2831853f / n, sh = 0.7f + 0.3f * cosf((a0 + a1) * 0.5f - 0.8f);
        color_shade(color, sh);
        glTexCoord2f(i / (float)n, 0); glVertex3f(cx + cosf(a0) * r, cy, cz + sinf(a0) * r);
        glTexCoord2f((i + 1) / (float)n, 0); glVertex3f(cx + cosf(a1) * r, cy, cz + sinf(a1) * r);
        glTexCoord2f((i + 1) / (float)n, 1); glVertex3f(cx + cosf(a1) * r, cy + hgt, cz + sinf(a1) * r);
        glTexCoord2f(i / (float)n, 1); glVertex3f(cx + cosf(a0) * r, cy + hgt, cz + sinf(a0) * r);
    }
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glBegin(GL_TRIANGLE_FAN);
    color_shade(color, 1.0f);
    glVertex3f(cx, cy + hgt, cz);
    for (int i = n; i >= 0; i--) glVertex3f(cx + cosf(i * 6.2831853f / n) * r, cy + hgt, cz + sinf(i * 6.2831853f / n) * r);
    glEnd();
}
static void crate(float cx, float cy, float cz, float size, float angle, unsigned int tint_color)
{
    glPushMatrix();
    glTranslatef(cx, cy, cz); glRotatef(angle, 0, 1, 0);
    boxt(-size * 0.5f, 0, -size * 0.5f, size * 0.5f, size, size * 0.5f, tint_color, TX_CRATE);
    glPopMatrix();
}
static void cell_props(int x, int z)
{
    char c = kind[z][x];
    float cx = (x + 0.5f) * CELL, cz = (z + 0.5f) * CELL;
    int seed = (int)(hash2(x, z) & 0xffff);
    float j1 = hashf(x, z, 3) - 0.5f, j2 = hashf(x, z, 4) - 0.5f, ang = hashf(x, z, 5) * 90;
    if (c == 'k') crate(cx + j1 * 0.5f, 0, cz + j2 * 0.5f, 1.3f, ang, 0xffffff);
    else if (c == 'K') { crate(cx + j1 * 0.3f, 0, cz + j2 * 0.3f, 1.55f, ang, 0xffffff); crate(cx + j2 * 0.4f, 1.55f, cz + j1 * 0.4f, 1.25f, ang + 35, 0xd8d0c8); }
    else if (c == 'o') {
        prism(cx - 0.45f, 0, cz - 0.3f, 0.4f, 1.1f, 10, seed & 1 ? 0xffffff : 0xc0d8ff, TX_BARREL);
        prism(cx + 0.45f, 0, cz + 0.35f, 0.4f, 1.1f, 10, 0xffffff, TX_BARREL);
        if (seed & 2) prism(cx + 0.35f, 0, cz - 0.55f, 0.38f, 1.0f, 10, 0xe0c8c0, TX_BARREL);
    } else if (c == 'l') {
        int along_x = seed & 1;
        glPushMatrix(); glTranslatef(cx, 0, cz); glRotatef(along_x ? 0.0f : 90.0f, 0, 1, 0);
        boxt(-0.95f, 0, -0.32f, 0.95f, 0.32f, 0.32f, 0xd8d8d8, map->theme * 2 + 1);
        boxt(-0.95f, 0.32f, -0.2f, 0.95f, 0.7f, 0.2f, 0xe8e8e8, map->theme * 2 + 1);
        boxt(-0.95f, 0.7f, -0.11f, 0.95f, 1.0f, 0.11f, 0xf0f0f0, map->theme * 2 + 1);
        glPopMatrix();
    }
}
static void cell_decor(int x, int z)
{
    if (kind[z][x] != '.') return;
    float cx = (x + 0.5f) * CELL, cz = (z + 0.5f) * CELL;
    unsigned int h = hash2(x * 3 + 1, z * 7 + 2);
    int wall_n = is_wall_cell(x + 1, z) + is_wall_cell(x - 1, z) + is_wall_cell(x, z + 1) + is_wall_cell(x, z - 1);
    if (wall_n == 1 && h % 29 == 0) {   /* a street lamp against a wall */
        float dx = is_wall_cell(x + 1, z) ? 0.8f : is_wall_cell(x - 1, z) ? -0.8f : 0, dz = is_wall_cell(x, z + 1) ? 0.8f : is_wall_cell(x, z - 1) ? -0.8f : 0;
        float px = cx + dx, pz = cz + dz;
        prism(px, 0, pz, 0.09f, 4.2f, 6, 0x35383c, -1);
        box(px - 0.45f * (dz != 0), 4.1f, pz - 0.45f * (dx != 0), px + 0.45f * (dz != 0) + 0.1f, 4.22f, pz + 0.45f * (dx != 0) + 0.1f, 0x35383c);
        box(px - 0.2f - dx * 0.5f, 3.95f, pz - 0.2f - dz * 0.5f, px + 0.2f - dx * 0.5f, 4.1f, pz + 0.2f - dz * 0.5f, 0xfff0b0);
    } else if (h % 37 == 3 && wall_n >= 1) {   /* a bush */
        glDisable(GL_TEXTURE_2D);
        for (int k = 0; k < 3; k++) {
            float bx = cx + (hashf(x, z, 6 + k) - 0.5f) * 1.2f, bz = cz + (hashf(x, z, 9 + k) - 0.5f) * 1.2f, s = 0.35f + 0.25f * hashf(x, z, 12 + k);
            glBegin(GL_TRIANGLES);
            for (int f = 0; f < 4; f++) {
                float a0 = f * 1.5708f, a1 = (f + 1) * 1.5708f;
                glColor3f(0.1f + 0.1f * f / 4, 0.32f + 0.1f * (f & 1), 0.1f);
                glVertex3f(bx + cosf(a0) * s, 0, bz + sinf(a0) * s); glVertex3f(bx + cosf(a1) * s, 0, bz + sinf(a1) * s); glVertex3f(bx, s * 1.3f, bz);
            }
            glEnd();
        }
    } else if (h % 11 == 0) {   /* an oil stain or patch on the ground */
        glDisable(GL_TEXTURE_2D);
        float a = hashf(x, z, 20) * 6.28f, r = 0.5f + 0.5f * hashf(x, z, 21), s = 0.12f + 0.1f * hashf(x, z, 22);
        glBegin(GL_TRIANGLE_FAN);
        glColor3f(s, s, s * 1.1f); glVertex3f(cx + (hashf(x, z, 23) - 0.5f), 0.025f, cz + (hashf(x, z, 24) - 0.5f));
        for (int k = 0; k <= 8; k++) { float t = k * 0.785f + a; glVertex3f(cx + cosf(t) * r * (1 + 0.3f * sinf(t * 3)), 0.025f, cz + sinf(t) * r); }
        glEnd();
    }
}

static void build_map(void)
{
    theme = &themes[map->theme];
    chunks_x = (map_w + CHUNK - 1) / CHUNK; chunks_z = (map_h + CHUNK - 1) / CHUNK;
    if (lists_built) for (int z = 0; z < MAXCZ; z++) for (int x = 0; x < MAXCX; x++) if (chunk_list[z][x]) glDeleteLists(chunk_list[z][x], 1);
    for (int cz = 0; cz < chunks_z; cz++) for (int cx = 0; cx < chunks_x; cx++) {
        GLuint list = glGenLists(1);
        chunk_list[cz][cx] = list;
        glNewList(list, GL_COMPILE);
        int x0 = cx * CHUNK, x1 = (cx + 1) * CHUNK < map_w ? (cx + 1) * CHUNK : map_w, z0 = cz * CHUNK, z1 = (cz + 1) * CHUNK < map_h ? (cz + 1) * CHUNK : map_h;
        for (int tx = 0; tx < MAP_TEXTURES; tx++) {
            int count = 0;
            for (int z = z0; z < z1; z++) for (int x = x0; x < x1; x++) count += cell_faces(x, z, tx, 0);
            if (!count) continue;
            if (textures_on) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tex_id[tx]); } else glDisable(GL_TEXTURE_2D);
            glBegin(GL_QUADS);
            for (int z = z0; z < z1; z++) for (int x = x0; x < x1; x++) cell_faces(x, z, tx, 1);
            glEnd();
        }
        glDisable(GL_TEXTURE_2D);
        glBegin(GL_QUADS);
        for (int z = z0; z < z1; z++) for (int x = x0; x < x1; x++) cell_details(x, z);
        glEnd();
        for (int z = z0; z < z1; z++) for (int x = x0; x < x1; x++) { cell_props(x, z); cell_decor(x, z); }
        glDisable(GL_TEXTURE_2D);
        glEndList();
    }
    lists_built = 1;
}

/* ---- sky, skyline and the ground beyond the map ---- */
static void draw_backdrop(float cx, float cy, float cz)
{
    const Light *L = &lights[map->theme];
    float hor[3] = {theme->sky[0], theme->sky[1], theme->sky[2]};
    glDisable(GL_FOG); glDisable(GL_CULL_FACE); glDisable(GL_TEXTURE_2D); glDepthMask(GL_FALSE); glDisable(GL_DEPTH_TEST);
    glPushMatrix();
    glTranslatef(cx, cy, cz);
    static const float ring_el[6] = {-0.2f, 0.0f, 0.1f, 0.3f, 0.65f, 1.45f};
    const int seg = 18;
    float R = 900;
    for (int r = 0; r + 1 < 6; r++) {
        glBegin(GL_QUAD_STRIP);
        for (int i = 0; i <= seg; i++) {
            float an = i * 6.2831853f / seg;
            for (int k = 1; k >= 0; k--) {
                float el = ring_el[r + k], t = el <= 0 ? 0 : sqrtf(el / 1.45f), c[3];
                tint(hor, L->zenith, t, c);
                if (el < 0) for (int q = 0; q < 3; q++) c[q] = hor[q] * 0.85f;
                glColor3fv(c);
                glVertex3f(cosf(an) * cosf(el) * R, sinf(el) * R, sinf(an) * cosf(el) * R);
            }
        }
        glEnd();
    }
    /* sun (or moon) and a few clouds */
    float sl = sqrtf(L->sdx * L->sdx + L->sdz * L->sdz + L->tan_el * L->tan_el), sx = L->sdx / sl * 800, sy = L->tan_el / sl * 800, sz = L->sdz / sl * 800, s = map->theme == 4 ? 22.0f : 38.0f;
    glBegin(GL_QUADS);
    glColor3f(1.0f, 0.97f, 0.85f);
    glVertex3f(sx - s, sy - s, sz); glVertex3f(sx + s, sy - s, sz); glVertex3f(sx + s, sy + s, sz); glVertex3f(sx - s, sy + s, sz);
    glVertex3f(sx - s, sy, sz - s); glVertex3f(sx + s, sy, sz - s); glVertex3f(sx + s, sy, sz + s); glVertex3f(sx - s, sy, sz + s);
    glEnd();
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBegin(GL_QUADS);
    for (int i = 0; i < 16; i++) {
        float an = hashf(i, 99, 1) * 6.2831853f, el = 0.18f + 0.5f * hashf(i, 98, 2), w = 70 + 90 * hashf(i, 97, 3), hh = w * 0.18f;
        float px = cosf(an) * cosf(el) * 700, py = sinf(el) * 700, pz = sinf(an) * cosf(el) * 700;
        float bright = map->theme == 4 ? 0.22f : 0.95f;
        glColor4f(bright, bright, bright * 1.02f, 0.75f);
        float tx2 = -sinf(an) * w, tz2 = cosf(an) * w;
        glVertex3f(px - tx2, py - hh, pz - tz2); glVertex3f(px + tx2, py - hh, pz + tz2); glVertex3f(px + tx2 * 0.7f, py + hh, pz + tz2 * 0.7f); glVertex3f(px - tx2 * 0.7f, py + hh, pz - tz2 * 0.7f);
    }
    glEnd();
    glDisable(GL_BLEND);
    /* a skyline of far buildings and hills, tinted by the haze */
    glBegin(GL_QUADS);
    for (int i = 0; i < 56; i++) {
        float an = i * 6.2831853f / 56 + hashf(i, 50, 4) * 0.05f, d = 230 + 70 * hashf(i, 51, 5), w = 12 + 26 * hashf(i, 52, 6), hh = 10 + 46 * hashf(i, 53, 7) * hashf(i, 54, 8);
        float c[3]; float dark[3] = {hor[0] * 0.55f, hor[1] * 0.55f, hor[2] * 0.58f}; tint(hor, dark, 0.45f + 0.3f * hashf(i, 55, 9), c);
        float px = cosf(an) * d, pz = sinf(an) * d, tx2 = -sinf(an) * w, tz2 = cosf(an) * w, y0 = -cy - 1;
        glColor3fv(c);
        glVertex3f(px - tx2, y0, pz - tz2); glVertex3f(px + tx2, y0, pz + tz2); glVertex3f(px + tx2, hh - cy * 0.0f, pz + tz2); glVertex3f(px - tx2, hh, pz - tz2);
        for (int f = 0; f < 2; f++) { }
    }
    glEnd();
    glPopMatrix();
    /* the ground beyond the walls */
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
    glEnable(GL_FOG);
    glBegin(GL_QUADS);
    float gc[3]; tint(L->shade, L->sun, 0.6f, gc);
    color_shade(theme->floor_b, 0.7f);
    glColor3f(((theme->floor_b >> 16 & 255) / 255.0f) * gc[0] * 0.8f, ((theme->floor_b >> 8 & 255) / 255.0f) * gc[1] * 0.8f, ((theme->floor_b & 255) / 255.0f) * gc[2] * 0.8f);
    glVertex3f(cx - 700, -0.12f, cz - 700); glVertex3f(cx - 700, -0.12f, cz + 700); glVertex3f(cx + 700, -0.12f, cz + 700); glVertex3f(cx + 700, -0.12f, cz - 700);
    glEnd();
    glEnable(GL_CULL_FACE);
}
