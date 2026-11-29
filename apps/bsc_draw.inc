/* BS: Cities for Barnix: camera, picking and the 3D scene. Included by bscities.c. */

static float eye[3], right_[3], upv[3], fwd[3];
static int overlay;
static int sel_tool = TL_ROAD1, sel_cat = -1, sel_rot, brush = 1, hov_x = -1, hov_z = -1;
static float hov_wx, hov_wz;

static void set_camera(void)
{
    float pitch = 0.9f, cy = cosf(cam_yaw), sy = sinf(cam_yaw), cp = cosf(pitch), sp = sinf(pitch);
    float ty = gh(cam_x, cam_z);
    float sx = shake > 0 ? (rndf() - 0.5f) * 0.25f * shake : 0, sz = shake > 0 ? (rndf() - 0.5f) * 0.25f * shake : 0;
    eye[0] = cam_x + sy * cp * cam_dist + sx; eye[1] = ty + sp * cam_dist; eye[2] = cam_z + cy * cp * cam_dist + sz;
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(55, (double)view_w / view_h, 0.6, 400);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glRotatef(pitch * 57.2958f, 1, 0, 0);
    glRotatef(-cam_yaw * 57.2958f, 0, 1, 0);
    glTranslatef(-eye[0], -eye[1], -eye[2]);
    fwd[0] = -sy * cp; fwd[1] = -sp; fwd[2] = -cy * cp;
    right_[0] = cy; right_[1] = 0; right_[2] = -sy;
    upv[0] = -sp * sy; upv[1] = cp; upv[2] = -sp * cy;
}
/* the point of the terrain under the cursor */
static int pick_ground(int mx, int my, float *wx, float *wz)
{
    float t = tanf(55 * 0.5f * PI_F / 180);
    float nx = ((mx + 0.5f) / view_w * 2 - 1) * t * view_w / view_h, ny = (1 - (my + 0.5f) / view_h * 2) * t;
    float d[3], p[3], q[3];
    float l = 0;
    for (int i = 0; i < 3; i++) { d[i] = fwd[i] + right_[i] * nx + upv[i] * ny; l += d[i] * d[i]; }
    l = sqrtf(l); for (int i = 0; i < 3; i++) d[i] /= l;
    for (int i = 0; i < 3; i++) p[i] = eye[i];
    float step = 0.5f;
    for (int n = 0; n < 700; n++) {
        for (int i = 0; i < 3; i++) q[i] = p[i];
        for (int i = 0; i < 3; i++) p[i] += d[i] * step;
        if (p[0] < -6 || p[0] > N + 6 || p[2] < -6 || p[2] > N + 6) { if (d[1] > 0 || p[1] < -2) return 0; continue; }
        float g = p[0] >= 0 && p[0] <= N && p[2] >= 0 && p[2] <= N ? gh(p[0], p[2]) : -100;
        float gw = g < 0 ? 0 : g;                 /* the water surface can be clicked too */
        if (p[1] <= gw) {
            for (int k = 0; k < 8; k++) {
                float m[3];
                for (int i = 0; i < 3; i++) m[i] = (p[i] + q[i]) * 0.5f;
                float gm = m[0] >= 0 && m[0] <= N && m[2] >= 0 && m[2] <= N ? gh(m[0], m[2]) : -100;
                if (m[1] <= (gm < 0 ? 0 : gm)) { for (int i = 0; i < 3; i++) p[i] = m[i]; } else { for (int i = 0; i < 3; i++) q[i] = m[i]; }
            }
            *wx = p[0]; *wz = p[2];
            return p[0] >= 0 && p[0] < N && p[2] >= 0 && p[2] < N;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- primitives */
static float lit_now = 1;
static void quad(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3)
{
    glVertex3f(x0, y0, z0); glVertex3f(x1, y1, z1); glVertex3f(x2, y2, z2); glVertex3f(x3, y3, z3);
}
static void box(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    float l = lit_now;
    glColor3f(r * l, g * l, b * l); quad(x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0);
    glColor3f(r * l * 0.82f, g * l * 0.82f, b * l * 0.82f); quad(x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1); quad(x1, y0, z0, x0, y0, z0, x0, y1, z0, x1, y1, z0);
    glColor3f(r * l * 0.68f, g * l * 0.68f, b * l * 0.68f); quad(x1, y0, z1, x1, y0, z0, x1, y1, z0, x1, y1, z1); quad(x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0);
}
static void boxc(unsigned int c, float x0, float y0, float z0, float x1, float y1, float z1) { box(x0, y0, z0, x1, y1, z1, (c >> 16 & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c & 255) / 255.0f); }
/* a gabled roof over x0..x1, z0..z1 with the ridge along x (axis 0) or z (axis 1) */
static void gable(float x0, float y0, float z0, float x1, float z1, float h, int axis, float r, float g, float b)
{
    float l = lit_now, cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f, y1 = y0 + h;
    glColor3f(r * l, g * l, b * l);
    if (axis == 0) {
        quad(x0, y0, z0, x1, y0, z0, x1, y1, cz, x0, y1, cz); glColor3f(r * l * 0.8f, g * l * 0.8f, b * l * 0.8f);
        quad(x0, y0, z1, x1, y0, z1, x1, y1, cz, x0, y1, cz);
        glColor3f(r * l * 0.65f, g * l * 0.65f, b * l * 0.65f); quad(x0, y0, z0, x0, y0, z1, x0, y1, cz, x0, y1, cz); quad(x1, y0, z0, x1, y0, z1, x1, y1, cz, x1, y1, cz);
    } else {
        quad(x0, y0, z0, x0, y0, z1, cx, y1, z1, cx, y1, z0); glColor3f(r * l * 0.8f, g * l * 0.8f, b * l * 0.8f);
        quad(x1, y0, z0, x1, y0, z1, cx, y1, z1, cx, y1, z0);
        glColor3f(r * l * 0.65f, g * l * 0.65f, b * l * 0.65f); quad(x0, y0, z0, x1, y0, z0, cx, y1, z0, cx, y1, z0); quad(x0, y0, z1, x1, y0, z1, cx, y1, z1, cx, y1, z1);
    }
}
static void flat4(float x, float z, float y0, float y1, float y2, float y3, float r, float g, float b)
{
    glColor3f(r, g, b);
    quad(x, y0, z, x + 1, y1, z, x + 1, y2, z + 1, x, y3, z + 1);
}

/* ---------------------------------------------------------------- layers */
static int happy_at(int x, int z) { int i = bld_at(x, z); return i >= 0 && !bl[i].svc ? (int)bl[i].happy : -1; }
static int overlay_color(int x, int z, float *r, float *g, float *b)
{
    float v = 0;
    switch (overlay) {
    case OV_POWER: case OV_WATER: {
        unsigned char s = overlay == OV_POWER ? pwr[z][x] : wtr[z][x];
        if (road[z][x]) { *r = 0.3f; *g = 0.5f; *b = 0.9f; return 1; }
        if (s == 1) { *r = 0.2f; *g = 0.8f; *b = 0.25f; return 1; }
        if (s == 2) { *r = 0.9f; *g = 0.2f; *b = 0.15f; return 1; }
        return 0;
    }
    case OV_POLL: v = pollu[z][x] / 255.0f; *r = 0.35f + v * 0.65f; *g = 0.65f - v * 0.55f; *b = 0.25f; return 1;
    case OV_NOISE: v = noise_[z][x] / 255.0f; *r = 0.35f + v * 0.65f; *g = 0.65f - v * 0.45f; *b = 0.3f + v * 0.2f; return 1;
    case OV_VALUE: v = lval[z][x] / 255.0f; *r = 1 - v; *g = 0.2f + v * 0.7f; *b = 0.2f; return 1;
    case OV_FIRE: case OV_POLICE: case OV_HEALTH: case OV_GARB: case OV_EDU: case OV_PARK:
        v = cov[overlay - OV_FIRE][z][x] / 255.0f;
        { static const float c[6][3] = {{0.9f, 0.3f, 0.2f}, {0.3f, 0.4f, 0.95f}, {0.95f, 0.95f, 0.95f}, {0.6f, 0.5f, 0.3f}, {0.95f, 0.75f, 0.25f}, {0.2f, 0.85f, 0.3f}};
          int k = overlay - OV_FIRE; *r = 0.25f + (c[k][0] - 0.25f) * v; *g = 0.25f + (c[k][1] - 0.25f) * v; *b = 0.25f + (c[k][2] - 0.25f) * v; }
        return 1;
    case OV_TRAFFIC: if (!road[z][x]) return 0; v = clampf(congestion(x, z) / 1.5f, 0, 1); *r = 0.2f + v * 0.8f; *g = 0.9f - v * 0.8f; *b = 0.2f; return 1;
    case OV_HAPPY: { int h = happy_at(x, z); if (h < 0) return 0; v = h / 100.0f; *r = 1 - v; *g = v; *b = 0.2f; return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- buildings */
static const float pal_wall[6][3] = {{0.93f, 0.86f, 0.7f}, {0.85f, 0.6f, 0.5f}, {0.92f, 0.92f, 0.86f}, {0.7f, 0.78f, 0.88f}, {0.8f, 0.85f, 0.6f}, {0.88f, 0.7f, 0.75f}};
static const float pal_roof[4][3] = {{0.65f, 0.25f, 0.2f}, {0.45f, 0.32f, 0.25f}, {0.35f, 0.4f, 0.45f}, {0.55f, 0.3f, 0.2f}};
static void windows(float x0, float y0, float z0, float x1, float z1, float h, int nightlit)
{
    /* rows of windows on the +z face and the +x face */
    float l = lit_now;
    if (nightlit) glColor3f(1.0f, 0.85f, 0.45f); else glColor3f(0.25f * l + 0.1f, 0.32f * l + 0.12f, 0.45f * l + 0.15f);
    for (float y = y0 + 0.35f; y + 0.2f < y0 + h - 0.1f; y += 0.5f) {
        quad(x0 + 0.15f, y, z1 + 0.004f, x1 - 0.15f, y, z1 + 0.004f, x1 - 0.15f, y + 0.2f, z1 + 0.004f, x0 + 0.15f, y + 0.2f, z1 + 0.004f);
        quad(x1 + 0.004f, y, z0 + 0.15f, x1 + 0.004f, y, z1 - 0.15f, x1 + 0.004f, y + 0.2f, z1 - 0.15f, x1 + 0.004f, y + 0.2f, z0 + 0.15f);
    }
}
static void draw_zone_building(const Bld *b, float time, int detail)
{
    float y0 = H[b->z][b->x] * HS, fx = (float)b->x, fz = (float)b->z, m = 0.1f;
    float x0 = fx + m, x1 = fx + b->sx - m, z0 = fz + m, z1 = fz + b->sz - m;
    unsigned s = b->seed;
    const float *wc = pal_wall[s % 6], *rc = pal_roof[(s >> 3) % 4];
    int lv = b->level, night = lit_now < 0.55f && b->powered;
    float h;
    if (b->build_days > 0) {       /* under construction */
        h = 0.5f;
        box(x0, y0, z0, x1, y0 + h, z1, 0.75f, 0.72f, 0.62f);
        box(x0 + 0.1f, y0 + h, z0 + 0.1f, x0 + 0.2f, y0 + h + 1.0f, z0 + 0.2f, 0.9f, 0.75f, 0.1f);
        box(x0 + 0.1f, y0 + h + 0.9f, z0 + 0.1f, x1 - 0.1f, y0 + h + 1.0f, z0 + 0.2f, 0.9f, 0.75f, 0.1f);
        return;
    }
    if (b->collapsed) {            /* ruins */
        for (int k = 0; k < 4; k++) { float ox = (float)((s >> (k * 3)) & 7) / 8.0f * (b->sx - 0.6f), oz = (float)((s >> (k * 3 + 12)) & 7) / 8.0f * (b->sz - 0.6f); box(fx + 0.2f + ox, y0, fz + 0.2f + oz, fx + 0.5f + ox, y0 + 0.2f + (k & 1) * 0.15f, fz + 0.5f + oz, 0.45f, 0.42f, 0.4f); }
        return;
    }
    float tint = b->abandoned ? 0.55f : 1.0f;
    switch (b->zone) {
    case Z_RL:
        h = 0.5f + 0.2f * lv + (s % 3) * 0.04f;
        box(x0, y0, z0, x1, y0 + h, z1, wc[0] * tint, wc[1] * tint, wc[2] * tint);
        gable(x0 - 0.04f, y0 + h, z0 - 0.04f, x1 + 0.04f, z1 + 0.04f, 0.4f + 0.1f * lv, (b->sx >= b->sz) ? 0 : 1, rc[0] * tint, rc[1] * tint, rc[2] * tint);
        if (lv >= 2) box(x1 - 0.35f, y0 + h, z0 + 0.1f, x1 - 0.2f, y0 + h + 0.6f, z0 + 0.25f, 0.5f, 0.4f, 0.35f);
        if (detail) windows(x0, y0, z0, x1, z1, h, night);
        break;
    case Z_RH:
        h = 1.0f + 0.8f * lv + (s % 4) * 0.1f;
        box(x0, y0, z0, x1, y0 + h, z1, wc[0] * 0.9f * tint, wc[1] * 0.9f * tint, wc[2] * 0.9f * tint);
        if (lv == 3) box(x0 + 0.2f, y0 + h, z0 + 0.2f, x1 - 0.2f, y0 + h + 0.7f, z1 - 0.2f, wc[0] * tint, wc[1] * tint, wc[2] * tint);
        box(x0 - 0.02f, y0 + h + (lv == 3 ? 0.7f : 0), z0 - 0.02f, x1 + 0.02f, y0 + h + 0.1f + (lv == 3 ? 0.7f : 0), z1 + 0.02f, 0.4f, 0.4f, 0.45f);
        if (detail) windows(x0, y0, z0, x1, z1, h, night);
        break;
    case Z_CL:
        h = 0.5f + 0.25f * lv;
        box(x0, y0, z0, x1, y0 + h, z1, 0.88f * tint, 0.82f * tint, 0.7f * tint);
        box(x0 - 0.03f, y0 + h * 0.55f, z0 - 0.12f, x1 + 0.03f, y0 + h * 0.68f, z0 + 0.06f, (0.9f - (s % 3) * 0.3f) * tint, (0.25f + (s % 3) * 0.3f) * tint, 0.25f * tint);
        box(x0, y0 + h, z0, x1, y0 + h + 0.08f, z1, 0.35f, 0.35f, 0.38f);
        if (detail) windows(x0, y0, z0, x1, z1, h, night);
        break;
    case Z_CH:
        h = 1.4f + 1.1f * lv + (s % 3) * 0.15f;
        box(x0, y0, z0, x1, y0 + h, z1, 0.32f * tint, 0.5f * tint, 0.72f * tint);
        if (lv >= 2) box(x0 + 0.2f, y0 + h, z0 + 0.2f, x1 - 0.2f, y0 + h + 0.6f, z1 - 0.2f, 0.38f * tint, 0.58f * tint, 0.8f * tint);
        if (lv == 3) box(x0 + 0.48f, y0 + h + 0.6f, z0 + 0.48f, x0 + 0.52f, y0 + h + 1.4f, z0 + 0.52f, 0.8f, 0.8f, 0.8f);
        if (detail) windows(x0, y0, z0, x1, z1, h, night);
        break;
    case Z_IND:
        h = 0.55f + 0.2f * lv;
        box(x0, y0, z0, x1, y0 + h, z1, 0.62f * tint, 0.6f * tint, 0.52f * tint);
        box(x0, y0 + h, z0, x1, y0 + h + 0.06f, z1, 0.3f, 0.3f, 0.32f);
        box(x1 - 0.3f, y0 + h, z0 + 0.15f, x1 - 0.12f, y0 + h + 0.9f + 0.2f * lv, z0 + 0.33f, 0.55f, 0.3f, 0.25f);
        if (!b->abandoned && detail) { float t = fmodf(time * 0.6f + (s & 15) * 0.2f, 1.0f); box(x1 - 0.32f + t * 0.1f, y0 + h + 1.0f + 0.2f * lv + t * 0.8f, z0 + 0.13f, x1 - 0.1f + t * 0.1f, y0 + h + 1.2f + 0.2f * lv + t * 0.8f, z0 + 0.35f, 0.6f, 0.6f, 0.62f); }
        if (lv >= 2 && b->sx * b->sz > 1) boxc(0xb8b8c0, x0 + 0.1f, y0, z0 + 0.1f, x0 + 0.5f, y0 + 0.5f + 0.2f * lv, z0 + 0.5f);
        break;
    case Z_OFF:
        h = 1.8f + 1.3f * lv + (s % 3) * 0.2f;
        box(x0, y0, z0, x1, y0 + h, z1, 0.5f * tint, 0.42f * tint, 0.72f * tint);
        box(x0 + 0.15f, y0 + h, z0 + 0.15f, x1 - 0.15f, y0 + h + 0.4f, z1 - 0.15f, 0.62f * tint, 0.55f * tint, 0.82f * tint);
        if (detail) windows(x0, y0, z0, x1, z1, h, night);
        break;
    case Z_AGR:
        box(fx + 0.05f, y0, fz + 0.05f, fx + b->sx - 0.05f, y0 + 0.03f, fz + b->sz - 0.05f, 0.6f * tint, 0.7f * tint, 0.28f * tint);
        for (int k = 0; k < b->sx * 2; k++) box(fx + 0.1f + k * 0.45f, y0 + 0.03f, fz + 0.1f, fx + 0.22f + k * 0.45f, y0 + 0.07f, fz + b->sz - 0.1f, 0.45f * tint, 0.62f * tint, 0.2f * tint);
        box(x0, y0, z1 - 0.5f, x0 + 0.6f, y0 + 0.5f, z1, 0.7f * tint, 0.2f * tint, 0.15f * tint);
        gable(x0, y0 + 0.5f, z1 - 0.5f, x0 + 0.6f, z1, 0.3f, 1, 0.4f, 0.2f, 0.18f);
        break;
    }
    if (b->abandoned) box(x0 + 0.2f, y0 + 0.1f, z1, x1 - 0.2f, y0 + 0.5f, z1 + 0.02f, 0.3f, 0.25f, 0.2f);
    if (!b->abandoned && ((b->prob & (PR_POWER | PR_WATER)) || b->fire)) {
        float top = y0 + (b->zone == Z_RH ? 2.5f : b->zone == Z_CH || b->zone == Z_OFF ? 3.2f : 1.4f) + 0.5f + sinf(time * 4) * 0.08f;
        float cx = fx + b->sx * 0.5f, cz = fz + b->sz * 0.5f;
        float r = (b->prob & PR_POWER) ? 1.0f : 0.2f, g = (b->prob & PR_POWER) ? 0.9f : 0.5f, bb = (b->prob & PR_POWER) ? 0.1f : 1.0f;
        if (b->prob & (PR_POWER | PR_WATER)) { glColor3f(r, g, bb); quad(cx - 0.18f, top, cz, cx, top + 0.18f, cz, cx + 0.18f, top, cz, cx, top - 0.18f, cz); }
    }
}
static void draw_service(const Bld *b, float time, int detail)
{
    float y0 = H[b->z][b->x] * HS, fx = (float)b->x, fz = (float)b->z, w = (float)b->sx, d = (float)b->sz;
    float x0 = fx + 0.1f, x1 = fx + w - 0.1f, z0 = fz + 0.1f, z1 = fz + d - 0.1f, cx = fx + w * 0.5f, cz = fz + d * 0.5f;
    unsigned int c = sdef[b->svc].color;
    if (b->build_days > 0) {
        box(x0, y0, z0, x1, y0 + 0.4f, z1, 0.75f, 0.72f, 0.62f);
        box(x0 + 0.1f, y0 + 0.4f, z0 + 0.1f, x0 + 0.2f, y0 + 1.4f, z0 + 0.2f, 0.9f, 0.75f, 0.1f);
        return;
    }
    switch (b->svc) {
    case S_WIND: {
        box(cx - 0.06f, y0, cz - 0.06f, cx + 0.06f, y0 + 1.7f, cz + 0.06f, 0.92f, 0.92f, 0.95f);
        float a = time * 2.2f + b->seed % 7, bx = cosf(a) * 0.6f, by = sinf(a) * 0.6f;
        for (int k = 0; k < 2; k++) { float s = k ? -1.0f : 1.0f; box(cx + bx * 0.5f * s - 0.03f, y0 + 1.7f + by * 0.5f * s - 0.03f, cz + 0.08f, cx + bx * 0.5f * s + 0.03f, y0 + 1.7f + by * 0.5f * s + 0.03f, cz + 0.16f, 1, 1, 1); }
        break; }
    case S_COAL:
        boxc(0x606064, x0, y0, z0, x1, y0 + 0.7f, z1);
        boxc(0x484848, x0 + 0.15f, y0 + 0.7f, z0 + 0.15f, x0 + 0.5f, y0 + 1.9f, z0 + 0.5f);
        boxc(0x484848, x1 - 0.5f, y0 + 0.7f, z0 + 0.15f, x1 - 0.15f, y0 + 1.7f, z0 + 0.5f);
        { float t = fmodf(time * 0.5f, 1.0f); box(x0 + 0.15f, y0 + 1.9f + t, z0 + 0.15f, x0 + 0.5f, y0 + 2.2f + t, z0 + 0.5f, 0.45f, 0.45f, 0.47f); }
        break;
    case S_SOLAR: {
        boxc(0x808890, x0, y0, z0, x1, y0 + 0.08f, z1);
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) box(fx + 0.15f + i * 0.62f, y0 + 0.12f, fz + 0.15f + j * 0.62f, fx + 0.65f + i * 0.62f, y0 + 0.2f, fz + 0.65f + j * 0.62f, 0.12f, 0.2f, 0.5f);
        break; }
    case S_NUKE:
        boxc(0xb0b0b4, x0, y0, z0, x1, y0 + 0.9f, cz);
        boxc(0xd8d8dc, fx + 0.3f, y0, cz + 0.1f, fx + 1.4f, y0 + 1.8f, z1);
        boxc(0xd8d8dc, fx + w - 1.4f, y0, cz + 0.1f, fx + w - 0.3f, y0 + 1.8f, z1);
        { float t = fmodf(time * 0.4f, 1.0f); box(fx + 0.6f, y0 + 1.8f + t, cz + 0.4f, fx + 1.1f, y0 + 2.1f + t, cz + 0.9f, 0.95f, 0.95f, 0.97f); }
        break;
    case S_TOWER:
        box(cx - 0.3f, y0, cz - 0.3f, cx - 0.2f, y0 + 1.1f, cz - 0.2f, 0.55f, 0.55f, 0.6f); box(cx + 0.2f, y0, cz + 0.2f, cx + 0.3f, y0 + 1.1f, cz + 0.3f, 0.55f, 0.55f, 0.6f);
        box(cx + 0.2f, y0, cz - 0.3f, cx + 0.3f, y0 + 1.1f, cz - 0.2f, 0.55f, 0.55f, 0.6f); box(cx - 0.3f, y0, cz + 0.2f, cx - 0.2f, y0 + 1.1f, cz + 0.3f, 0.55f, 0.55f, 0.6f);
        boxc(c, cx - 0.4f, y0 + 1.1f, cz - 0.4f, cx + 0.4f, y0 + 1.7f, cz + 0.4f);
        break;
    case S_PUMP: case S_WTREAT:
        boxc(0x808890, x0, y0, z0, x1, y0 + 0.5f, z1);
        boxc(c, cx - 0.25f, y0 + 0.5f, cz - 0.25f, cx + 0.25f, y0 + 1.0f, cz + 0.25f);
        if (b->svc == S_WTREAT) { boxc(0x3a70b0, fx + 0.2f, y0, fz + 0.2f, fx + 0.9f, y0 + 0.12f, fz + 0.9f); }
        break;
    case S_FIRE: case S_POLICE: case S_CLINIC: case S_HOSP: {
        boxc(c, x0, y0, z0, x1, y0 + 0.8f + (b->svc == S_HOSP ? 0.6f : 0), z1);
        float top = y0 + 0.8f + (b->svc == S_HOSP ? 0.6f : 0);
        boxc(0x606068, x0 - 0.03f, top, z0 - 0.03f, x1 + 0.03f, top + 0.08f, z1 + 0.03f);
        if (b->svc == S_FIRE) { boxc(0x202020, x0 + 0.15f, y0, z1 - 0.01f, x0 + 0.6f, y0 + 0.5f, z1 + 0.03f); boxc(0xe8e8e8, x0, y0 + 0.62f, z1 - 0.01f, x1, y0 + 0.7f, z1 + 0.03f); boxc(0xd8d8d8, x1 - 0.3f, top + 0.08f, z0 + 0.15f, x1 - 0.15f, top + 0.9f, z0 + 0.3f); }
        else if (b->svc == S_POLICE) { boxc(0xe8e8f0, x0, y0 + 0.5f, z1 - 0.01f, x1, y0 + 0.6f, z1 + 0.03f); { int on = (int)(time * 4) & 1; boxc(on ? 0xff3030 : 0x3030ff, cx - 0.1f, top + 0.08f, cz - 0.1f, cx + 0.1f, top + 0.25f, cz + 0.1f); } }
        else { boxc(0xe02020, cx - 0.06f, top + 0.08f, cz - 0.3f, cx + 0.06f, top + 0.5f, cz + 0.3f); boxc(0xe02020, cx - 0.06f, top + 0.2f, cz - 0.3f, cx + 0.06f, top + 0.38f, cz + 0.3f); boxc(0xe02020, cx - 0.3f, top + 0.2f, cz - 0.06f, cx + 0.3f, top + 0.38f, cz + 0.06f); }
        break; }
    case S_LANDFILL:
        boxc(0x6a5a3c, x0, y0, z0, x1, y0 + 0.25f, z1);
        boxc(0x7a6a48, x0 + 0.3f, y0 + 0.25f, z0 + 0.3f, x1 - 0.3f, y0 + 0.5f, z1 - 0.3f);
        boxc(0x8a7a58, x0 + 0.6f, y0 + 0.5f, z0 + 0.6f, x1 - 0.6f, y0 + 0.65f, z1 - 0.6f);
        break;
    case S_RECYCLE:
        boxc(0x4a8a5a, x0, y0, z0, x1, y0 + 0.7f, z1); boxc(0x70c080, x0 + 0.2f, y0 + 0.7f, z0 + 0.2f, x1 - 0.2f, y0 + 0.95f, z1 - 0.2f);
        break;
    case S_LIB: case S_SCHOOL: case S_COLLEGE: case S_UNIV: case S_MUSEUM: {
        float h = b->svc == S_LIB ? 0.7f : b->svc == S_UNIV ? 1.4f : 0.9f;
        boxc(c, x0, y0, z0, x1, y0 + h, z1);
        boxc(0x707078, x0 - 0.03f, y0 + h, z0 - 0.03f, x1 + 0.03f, y0 + h + 0.08f, z1 + 0.03f);
        if (b->svc == S_SCHOOL || b->svc == S_COLLEGE) { box(x1 - 0.1f, y0 + h, z0 + 0.1f, x1 - 0.06f, y0 + h + 0.9f, z0 + 0.14f, 0.8f, 0.8f, 0.8f); box(x1 - 0.06f, y0 + h + 0.55f, z0 + 0.1f, x1 + 0.3f, y0 + h + 0.85f, z0 + 0.12f, 0.9f, 0.2f, 0.2f); }
        if (b->svc == S_UNIV) { boxc(0xd8c8a0, cx - 0.5f, y0 + h + 0.08f, cz - 0.5f, cx + 0.5f, y0 + h + 0.7f, cz + 0.5f); }
        if (b->svc == S_MUSEUM) { for (int k = 0; k < 4; k++) boxc(0xf0e8d8, x0 + 0.1f + k * 0.4f, y0, z1, x0 + 0.22f + k * 0.4f, y0 + h, z1 + 0.14f); }
        break; }
    case S_PARK: case S_PLAY: case S_SPORTS: case S_BIGPARK: case S_PLAZA: {
        boxc(b->svc == S_PLAZA ? 0xd8d0b8 : 0x4aa84a, fx + 0.03f, y0, fz + 0.03f, fx + w - 0.03f, y0 + 0.03f, fz + d - 0.03f);
        if (b->svc == S_PLAZA) { boxc(0x4a90d0, cx - 0.5f, y0 + 0.03f, cz - 0.5f, cx + 0.5f, y0 + 0.2f, cz + 0.5f); boxc(0xd8d8e0, cx - 0.1f, y0 + 0.2f, cz - 0.1f, cx + 0.1f, y0 + 0.6f + sinf(time * 3) * 0.05f, cz + 0.1f); }
        else if (b->svc == S_SPORTS) { boxc(0xc06030, x0 + 0.1f, y0 + 0.03f, z0 + 0.1f, x1 - 0.1f, y0 + 0.05f, z1 - 0.1f); }
        else if (b->svc == S_PLAY) { boxc(0xe04040, cx - 0.2f, y0 + 0.03f, cz - 0.05f, cx + 0.2f, y0 + 0.4f, cz + 0.05f); }
        else { if (b->svc == S_BIGPARK) boxc(0x3f8fc0, fx + 0.9f, y0 + 0.03f, fz + 0.9f, fx + 1.6f, y0 + 0.06f, fz + 1.6f); int n = b->svc == S_BIGPARK ? 4 : 1; for (int k = 0; k < n; k++) { float tx = fx + 0.3f + (k & 1) * 1.4f * (w > 1), tz = fz + 0.3f + (k >> 1) * 1.4f * (d > 1); boxc(0x5a4028, tx, y0 + 0.03f, tz, tx + 0.1f, y0 + 0.4f, tz + 0.1f); boxc(0x2a8a38, tx - 0.15f, y0 + 0.4f, tz - 0.15f, tx + 0.25f, y0 + 0.85f, tz + 0.25f); } }
        break; }
    case S_HALL:
        boxc(0xe0d4b0, x0, y0, z0, x1, y0 + 0.9f, z1);
        for (int k = 0; k < 5; k++) boxc(0xf4f0e4, x0 + 0.1f + k * 0.55f, y0, z1, x0 + 0.26f + k * 0.55f, y0 + 0.9f, z1 + 0.15f);
        boxc(0xc8b078, cx - 0.6f, y0 + 0.9f, cz - 0.6f, cx + 0.6f, y0 + 1.3f, cz + 0.6f);
        boxc(0x4a7ac0, cx - 0.25f, y0 + 1.3f, cz - 0.25f, cx + 0.25f, y0 + 1.7f, cz + 0.25f);
        box(cx - 0.02f, y0 + 1.7f, cz - 0.02f, cx + 0.02f, y0 + 2.4f, cz + 0.02f, 0.9f, 0.9f, 0.9f);
        break;
    case S_STADIUM:
        boxc(0x4aa848, x0 + 0.5f, y0, z0 + 0.5f, x1 - 0.5f, y0 + 0.05f, z1 - 0.5f);
        boxc(0xc8c8d0, x0, y0, z0, x1, y0 + 0.7f, z0 + 0.5f); boxc(0xc8c8d0, x0, y0, z1 - 0.5f, x1, y0 + 0.7f, z1);
        boxc(0xb8b8c0, x0, y0, z0, x0 + 0.5f, y0 + 0.7f, z1); boxc(0xb8b8c0, x1 - 0.5f, y0, z0, x1, y0 + 0.7f, z1);
        break;
    case S_TVTOWER:
        box(cx - 0.08f, y0, cz - 0.08f, cx + 0.08f, y0 + 3.2f, cz + 0.08f, 0.85f, 0.85f, 0.9f);
        boxc(0xd0d0d8, cx - 0.28f, y0 + 2.0f, cz - 0.28f, cx + 0.28f, y0 + 2.35f, cz + 0.28f);
        box(cx - 0.02f, y0 + 3.2f, cz - 0.02f, cx + 0.02f, y0 + 4.2f, cz + 0.02f, 0.9f, 0.2f, 0.2f);
        break;
    case S_CATHEDRAL:
        boxc(0xf2eee2, x0, y0, z0 + 0.3f, x1, y0 + 0.9f, z1);
        gable(x0, y0 + 0.9f, z0 + 0.3f, x1, z1, 0.4f, 0, 0.45f, 0.4f, 0.38f);
        boxc(0xf8f4ea, x0, y0, z0, x0 + 0.5f, y0 + 1.7f, z0 + 0.5f); boxc(0xf8f4ea, x1 - 0.5f, y0, z0, x1, y0 + 1.7f, z0 + 0.5f);
        boxc(0xe0b830, x0 + 0.05f, y0 + 1.7f, z0 + 0.05f, x0 + 0.45f, y0 + 2.1f, z0 + 0.45f); boxc(0xe0b830, x1 - 0.45f, y0 + 1.7f, z0 + 0.05f, x1 - 0.05f, y0 + 2.1f, z0 + 0.45f);
        break;
    }
    if (b->prob & PR_ROAD) box(cx - 0.1f, y0 + 1.2f, cz - 0.1f, cx + 0.1f, y0 + 1.4f, cz + 0.1f, 1, 0.2f, 0.2f);
    (void)detail;
}
static void draw_fire(const Bld *b, float time)
{
    float y0 = H[b->z][b->x] * HS;
    for (int k = 0; k < b->sx * b->sz + 1; k++) {
        float ox = (float)((b->seed >> (k * 4)) & 7) / 8.0f * (b->sx - 0.5f), oz = (float)((b->seed >> (k * 4 + 3)) & 7) / 8.0f * (b->sz - 0.5f);
        float f = 0.5f + 0.5f * sinf(time * 12 + k * 2 + b->x);
        box(b->x + 0.1f + ox, y0 + 0.3f, b->z + 0.1f + oz, b->x + 0.45f + ox, y0 + 0.9f + f * 0.7f, b->z + 0.45f + oz, 1.0f, 0.35f + f * 0.4f, 0.05f);
    }
    float t = fmodf(time * 0.8f, 1.0f);
    box(b->x + b->sx * 0.5f - 0.2f, y0 + 1.4f + t * 2, b->z + b->sz * 0.5f - 0.2f, b->x + b->sx * 0.5f + 0.2f, y0 + 1.8f + t * 2, b->z + b->sz * 0.5f + 0.2f, 0.25f, 0.25f, 0.27f);
}

/* ---------------------------------------------------------------- the world */
static void ground_color(int x, int z, float *r, float *g, float *b)
{
    float ht = (H[z][x] + H[z][x + 1] + H[z + 1][x] + H[z + 1][x + 1]) * 0.25f * HS;
    if (ht < 0.25f) { *r = 0.8f; *g = 0.74f; *b = 0.5f; }
    else if (ht > 9.0f) { *r = 0.95f; *g = 0.96f; *b = 0.98f; }
    else if (ht > 6.0f) { *r = 0.52f; *g = 0.5f; *b = 0.48f; }
    else { float k = clampf(ht / 6.0f, 0, 1); *r = 0.36f - 0.1f * k; *g = 0.62f - 0.18f * k; *b = 0.27f - 0.08f * k; }
}
static int vcull(float x, float z, float R) { float dx = x - cam_x, dz = z - cam_z; return dx * dx + dz * dz > R * R; }
static void draw_scene(float time)
{
    float R = cam_dist * 1.45f + 14.0f, lit = clampf(0.5f - cosf(tod * 2 * PI_F) * 0.7f, 0.16f, 1.0f);
    lit_now = lit;
    int detail = cam_dist < 50, near_detail = cam_dist < 70;
    int x0 = clampi((int)(cam_x - R), 0, N - 1), x1 = clampi((int)(cam_x + R), 0, N - 1), z0 = clampi((int)(cam_z - R), 0, N - 1), z1 = clampi((int)(cam_z + R), 0, N - 1);
    glBegin(GL_QUADS);
    for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) {
        if (vcull(x + 0.5f, z + 0.5f, R)) continue;
        float fx = (float)x, fz = (float)z;
        float ya = H[z][x] * HS, yb = H[z][x + 1] * HS, yc = H[z + 1][x + 1] * HS, yd = H[z + 1][x] * HS;
        if (hmin(x, z) <= 0) {
            float w = 0.5f + 0.5f * sinf(time * 1.5f + x * 0.7f + z * 0.5f) * 0.08f;
            float r = 0.2f + w * 0.1f, g = 0.45f + w * 0.1f, b = 0.72f;
            if (overlay == OV_NONE || (overlay != OV_POWER && overlay != OV_WATER)) { glColor3f(r * lit, g * lit, b * lit); quad(fx, -0.04f, fz, fx + 1, -0.04f, fz, fx + 1, -0.04f, fz + 1, fx, -0.04f, fz + 1); }
            if (hmax(x, z) <= 0) continue;
        }
        float r, g, b;
        ground_color(x, z, &r, &g, &b);
        float sl = clampf(1.0f + ((ya + yd) - (yb + yc)) * 0.11f + ((ya + yb) - (yc + yd)) * 0.07f, 0.6f, 1.25f);
        int zn = zone[z][x];
        if (zn) { unsigned int c = zdef[zn].color; r = r * 0.55f + (c >> 16 & 255) / 255.0f * 0.45f; g = g * 0.55f + (c >> 8 & 255) / 255.0f * 0.45f; b = b * 0.55f + (c & 255) / 255.0f * 0.45f; }
        if (overlay) { float orr, og, ob; if (overlay_color(x, z, &orr, &og, &ob)) { r = orr; g = og; b = ob; sl = 1; } }
        if (road[z][x] && !watr[z][x]) {
            int rt = road[z][x];
            float v = rt == 1 ? 0.3f : rt == 2 ? 0.36f : 0.22f;
            if (!overlay) { r = g = b = v; sl = 1; }
        }
        float l = lit * sl;
        if (watr[z][x] && road[z][x]) continue;
        flat4(fx, fz, ya, yb, yc, yd, r * l, g * l, b * l);
        if (road[z][x] && !overlay && detail) {
            int rt = road[z][x];
            float my = (ya + yb + yc + yd) * 0.25f + 0.015f;
            int hx = is_road(x - 1, z) || is_road(x + 1, z), hz = is_road(x, z - 1) || is_road(x, z + 1);
            if (rt == 3) glColor3f(0.9f * lit, 0.9f * lit, 0.9f * lit); else if (rt == 2) glColor3f(0.35f * lit, 0.6f * lit, 0.3f * lit); else glColor3f(0.88f * lit, 0.82f * lit, 0.4f * lit);
            float hw = rt == 2 ? 0.07f : 0.03f;
            if (hx && !hz) quad(fx, my, fz + 0.5f - hw, fx, my, fz + 0.5f + hw, fx + 1, my, fz + 0.5f + hw, fx + 1, my, fz + 0.5f - hw);
            if (hz && !hx) quad(fx + 0.5f - hw, my, fz, fx + 0.5f - hw, my, fz + 1, fx + 0.5f + hw, my, fz + 1, fx + 0.5f + hw, my, fz);
            if (rt == 3) { if (hx) { quad(fx, my, fz + 0.05f, fx, my, fz + 0.1f, fx + 1, my, fz + 0.1f, fx + 1, my, fz + 0.05f); quad(fx, my, fz + 0.9f, fx, my, fz + 0.95f, fx + 1, my, fz + 0.95f, fx + 1, my, fz + 0.9f); } if (hz) { quad(fx + 0.05f, my, fz, fx + 0.05f, my, fz + 1, fx + 0.1f, my, fz + 1, fx + 0.1f, my, fz); quad(fx + 0.9f, my, fz, fx + 0.9f, my, fz + 1, fx + 0.95f, my, fz + 1, fx + 0.95f, my, fz); } }
        }
    }
    /* bridges, trees, buildings */
    for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) {
        if (vcull(x + 0.5f, z + 0.5f, R)) continue;
        float fx = (float)x, fz = (float)z;
        if (road[z][x] && watr[z][x]) {
            float y = 0.4f, v = road[z][x] == 3 ? 0.22f : 0.3f;
            if (overlay) { float orr, og, ob; if (!overlay_color(x, z, &orr, &og, &ob)) { orr = og = ob = v; } glColor3f(orr, og, ob); } else glColor3f(v * lit, v * lit, v * lit);
            quad(fx, y, fz, fx + 1, y, fz, fx + 1, y, fz + 1, fx, y, fz + 1);
            if (detail) { box(fx, y - 0.1f, fz, fx + 1, y, fz + 0.06f, 0.55f, 0.55f, 0.58f); box(fx, y - 0.1f, fz + 0.94f, fx + 1, y, fz + 1, 0.55f, 0.55f, 0.58f); if (((x + z) & 1) == 0) box(fx + 0.4f, -0.3f, fz + 0.4f, fx + 0.6f, y - 0.1f, fz + 0.6f, 0.5f, 0.5f, 0.52f); }
            continue;
        }
        if (watr[z][x]) continue;
        float y0 = (H[z][x] + H[z][x + 1] + H[z + 1][x] + H[z + 1][x + 1]) * 0.25f * HS;
        if (tree[z][x] && bid[z][x] < 0 && near_detail) {
            float o = (hash2(x, z, 7) & 255) / 255.0f;
            int pine = ((x + z) & 1) && y0 > 3.0f;
            float tx = fx + 0.3f + o * 0.4f, tz = fz + 0.3f + ((hash2(x, z, 9) & 255) / 255.0f) * 0.4f;
            if (pine) { box(tx - 0.05f, y0, tz - 0.05f, tx + 0.05f, y0 + 0.25f, tz + 0.05f, 0.35f, 0.25f, 0.15f); box(tx - 0.2f, y0 + 0.2f, tz - 0.2f, tx + 0.2f, y0 + 0.55f, tz + 0.2f, 0.12f, 0.4f, 0.2f); box(tx - 0.12f, y0 + 0.55f, tz - 0.12f, tx + 0.12f, y0 + 0.9f, tz + 0.12f, 0.12f, 0.42f, 0.22f); }
            else { box(tx - 0.05f, y0, tz - 0.05f, tx + 0.05f, y0 + 0.3f, tz + 0.05f, 0.4f, 0.28f, 0.15f); box(tx - 0.22f, y0 + 0.3f, tz - 0.22f, tx + 0.22f, y0 + 0.75f + o * 0.1f, tz + 0.22f, 0.18f + o * 0.1f, 0.5f, 0.2f); }
        }
    }
    for (int i = 0; i < nbl; i++) {
        const Bld *b = &bl[i];
        if (!b->alive || vcull(b->x + b->sx * 0.5f, b->z + b->sz * 0.5f, R)) continue;
        if (b->svc) draw_service(b, time, detail); else draw_zone_building(b, time, detail);
        if (b->fire) draw_fire(b, time);
    }
    if (lit < 0.6f && detail) {       /* street lamps */
        glColor3f(1, 0.9f, 0.6f);
        for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) if (road[z][x] && !watr[z][x] && ((x + z) & 1) == 0 && !vcull(x + 0.5f, z + 0.5f, R * 0.7f)) {
            float y = (H[z][x] + H[z + 1][x + 1]) * 0.5f * HS + 0.35f, fx = x + 0.08f, fz = z + 0.08f;
            quad(fx, y, fz, fx + 0.08f, y, fz, fx + 0.08f, y + 0.08f, fz, fx, y + 0.08f, fz);
        }
    }
    for (int i = 0; i < MAXV; i++) {          /* cars, trucks, people */
        const Veh *v = &veh[i];
        if (!v->alive) continue;
        float dx = (float)(v->tx - v->fx), dz = (float)(v->tz - v->fz), off = v->type == 2 ? 0.4f : 0.2f;
        float cx = v->fx + 0.5f + dx * v->t - dz * off, cz = v->fz + 0.5f + dz * v->t + dx * off;
        float y = gh(cx, cz) + 0.02f;
        if (vcull(cx, cz, R * 0.8f)) continue;
        if (v->type == 2) { static const unsigned int pc[4] = {0xd04040, 0x4060d0, 0xe0c040, 0x50b050}; boxc(pc[v->c & 3], cx - 0.03f, y, cz - 0.03f, cx + 0.03f, y + 0.16f, cz + 0.03f); continue; }
        float lx = dx != 0 ? 0.17f : 0.09f, lz = dz != 0 ? 0.17f : 0.09f;
        if (v->type == 1) { lx *= 1.4f; lz *= 1.4f; boxc(0xc8c8c0, cx - lx, y, cz - lz, cx + lx, y + 0.28f, cz + lz); continue; }
        static const unsigned int cc[6] = {0xe03030, 0x3050e0, 0xe0d030, 0xe8e8e8, 0x30b050, 0x222222};
        boxc(cc[v->c], cx - lx, y, cz - lz, cx + lx, y + 0.14f, cz + lz);
        boxc(0x90b0d0, cx - lx * 0.5f, y + 0.14f, cz - lz * 0.5f, cx + lx * 0.5f, y + 0.22f, cz + lz * 0.5f);
    }
    for (int t = 0; t < 6; t++) if (trucks[t].alive) {
        const Truck *k = &trucks[t];
        float dx = (float)(k->tx - k->fx), dz = (float)(k->tz - k->fz);
        float cx = k->fx + 0.5f + dx * k->t - dz * 0.2f, cz = k->fz + 0.5f + dz * k->t + dx * 0.2f, y = gh(cx, cz) + 0.02f;
        float lx = dx != 0 ? 0.3f : 0.14f, lz = dz != 0 ? 0.3f : 0.14f;
        boxc(0xe02020, cx - lx, y, cz - lz, cx + lx, y + 0.24f, cz + lz);
        boxc(((int)(time * 6) & 1) ? 0x4040ff : 0xff4040, cx - 0.05f, y + 0.24f, cz - 0.05f, cx + 0.05f, y + 0.32f, cz + 0.05f);
    }
    if (tornado.on) {
        for (int k = 0; k < 10; k++) {
            float y = k * 0.6f, r = 0.25f + k * 0.13f, a = time * 8 + k;
            float ox = cosf(a) * 0.15f * k, oz = sinf(a) * 0.15f * k;
            box(tornado.x - r + ox, gh(tornado.x, tornado.z) + y, tornado.z - r + oz, tornado.x + r + ox, gh(tornado.x, tornado.z) + y + 0.6f, tornado.z + r + oz, 0.5f, 0.5f, 0.55f);
        }
    }
    if (meteor.on) {
        box(meteor.x - 0.4f, meteor.y, meteor.z - 0.4f, meteor.x + 0.4f, meteor.y + 0.8f, meteor.z + 0.4f, 1.0f, 0.5f, 0.1f);
        for (int k = 1; k < 8; k++) box(meteor.x - 0.2f + k * 0.4f, meteor.y + k * 1.2f, meteor.z - 0.2f, meteor.x + 0.2f + k * 0.4f, meteor.y + k * 1.2f + 0.8f, meteor.z + 0.2f, 1.0f, 0.7f - k * 0.08f, 0.2f);
    }
    glEnd();
}

/* the footprint of the tool under the cursor */
static void draw_cursor(void)
{
    if (hov_x < 0) return;
    int tl = sel_tool, w = 1, d = 1, ok = 1, x = hov_x, z = hov_z;
    if (tl >= TL_SVC0 && tl <= TL_SVC_LAST) {
        int sv = tl - TL_SVC0, ax, az; const char *why;
        w = sel_rot ? sdef[sv].d : sdef[sv].w; d = sel_rot ? sdef[sv].w : sdef[sv].d;
        ok = svc_place_check(sv, x, z, sel_rot, &ax, &az, &why);
    }
    int rad = (tl >= TL_ZONE0 && tl <= TL_ZONE_LAST) || tl == TL_BULL || tl == TL_TREE ? brush - 1 : 0;
    if (tl >= TL_RAISE && tl <= TL_SMOOTH) rad = brush;
    float r = ok ? 1.0f : 1.0f, g = ok ? 1.0f : 0.25f, b = ok ? 1.0f : 0.25f;
    if (tl == TL_BULL) { g = 0.4f; b = 0.4f; }
    if (tl >= TL_RAISE && tl <= TL_SMOOTH) {   /* ring on the terrain around the vertex */
        glBegin(GL_QUADS);
        glColor3f(1, 0.9f, 0.3f);
        int cx = (int)floorf(hov_wx + 0.5f), cz = (int)floorf(hov_wz + 0.5f);
        for (int k = 0; k < 24; k++) {
            float a0 = k / 24.0f * 2 * PI_F, a1 = (k + 1) / 24.0f * 2 * PI_F, rr = rad + 0.3f;
            float px0 = cx + cosf(a0) * rr, pz0 = cz + sinf(a0) * rr, px1 = cx + cosf(a1) * rr, pz1 = cz + sinf(a1) * rr;
            quad(px0, gh(px0, pz0) + 0.1f, pz0, px1, gh(px1, pz1) + 0.1f, pz1, px1, gh(px1, pz1) + 0.2f, pz1, px0, gh(px0, pz0) + 0.2f, pz0);
        }
        glEnd();
        return;
    }
    glBegin(GL_QUADS);
    glColor3f(r, g, b);
    for (int zz = z - rad; zz < z + d + rad; zz++) for (int xx = x - rad; xx < x + w + rad; xx++) {
        if (!inb(xx, zz)) continue;
        float y = gh(xx + 0.5f, zz + 0.5f) + 0.06f, fx = (float)xx, fz = (float)zz;
        int ex = (xx == x - rad), ez = (zz == z - rad), fx2 = (xx == x + w + rad - 1), fz2 = (zz == z + d + rad - 1);
        if (ex) quad(fx, y, fz, fx, y, fz + 1, fx + 0.08f, y, fz + 1, fx + 0.08f, y, fz);
        if (fx2) quad(fx + 0.92f, y, fz, fx + 0.92f, y, fz + 1, fx + 1, y, fz + 1, fx + 1, y, fz);
        if (ez) quad(fx, y, fz, fx, y, fz + 0.08f, fx + 1, y, fz + 0.08f, fx + 1, y, fz);
        if (fz2) quad(fx, y, fz + 0.92f, fx, y, fz + 1, fx + 1, y, fz + 1, fx + 1, y, fz + 0.92f);
    }
    glEnd();
}
