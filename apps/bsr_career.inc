/* BS Racing career mode: drawing the city, the courier HUD, the depot shop and the career loop. Included by bsr_main.inc. */

static float bld_near = 120, bld_range = 260;
static void city_model_draw(const Bld *b, int full)
{
    if (b->model == 6) { if (mesh_tree && full) { float W[12]; mat_yaw(W, b->x, 0, b->z, b->yaw, b->sc); mesh_draw(mesh_tree, W, -1, 0); } else if (!full) box_draw(v3(b->x, 2.5f, b->z), v3(1.0f, 2.5f, 1.0f), 0.2f, 0.45f, 0.22f); return; }
    Mesh *m = city_mesh[b->model];
    if (full && m) {
        float bw = m->bbox[3] - m->bbox[0], bd = m->bbox[5] - m->bbox[2], bh = m->bbox[4] - m->bbox[1];
        float foot = b->hx * 2 / 0.82f * 0.82f; float sx = foot / (bw > 0.01f ? bw : 1), sz = foot / (bd > 0.01f ? bd : 1), sy = b->h / (bh > 0.01f ? bh : 1);
        if (b->model == 4) sy = sx;
        float cy = cosf(b->yaw), sn = sinf(b->yaw), cx0 = (m->bbox[0] + m->bbox[3]) * 0.5f * sx, cz0 = (m->bbox[2] + m->bbox[5]) * 0.5f * sz;
        float W[12] = {cy * sx, 0, sn * sz, b->x - (cy * cx0 + sn * cz0), 0, sy, 0, -m->bbox[1] * sy, -sn * sx, 0, cy * sz, b->z - (-sn * cx0 + cy * cz0)};
        mesh_draw(m, W, -1, 0);
    } else {
        static const float col[CITY_MODELS][3] = {{0.78f, 0.7f, 0.6f}, {0.62f, 0.7f, 0.8f}, {0.8f, 0.62f, 0.55f}, {0.7f, 0.74f, 0.6f}, {0.5f, 0.5f, 0.55f}, {0.58f, 0.6f, 0.66f}};
        box_draw(v3(b->x, b->h * 0.5f, b->z), v3(b->hx * 0.95f, b->h * 0.5f, b->hz * 0.95f), col[b->model][0], col[b->model][1], col[b->model][2]);
    }
}
static void draw_beam(V3 p, float r, float g, float b)
{
    glDepthMask(GL_FALSE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDisable(GL_CULL_FACE);
    float pulse = 0.55f + 0.25f * sinf(game_time * 4);
    glBegin(GL_QUADS);
    for (int k = 0; k < 2; k++) {
        V3 o = k ? v3(1, 0, 0) : v3(0, 0, 1);
        glColor4f(r, g, b, pulse * 0.6f); glVertex3f(p.x - o.x * 3, 0, p.z - o.z * 3); glVertex3f(p.x + o.x * 3, 0, p.z + o.z * 3);
        glColor4f(r, g, b, 0); glVertex3f(p.x + o.x * 3, 90, p.z + o.z * 3); glVertex3f(p.x - o.x * 3, 90, p.z - o.z * 3);
    }
    glColor4f(r, g, b, pulse); for (int i = 0; i < 16; i++) { float a0 = i * 0.3927f, a1 = (i + 1) * 0.3927f; glVertex3f(p.x + 7 * cosf(a0), 0.15f, p.z + 7 * sinf(a0)); glVertex3f(p.x + 9 * cosf(a0), 0.15f, p.z + 9 * sinf(a0)); glVertex3f(p.x + 9 * cosf(a1), 0.15f, p.z + 9 * sinf(a1)); glVertex3f(p.x + 7 * cosf(a1), 0.15f, p.z + 7 * sinf(a1)); }
    glEnd();
    glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE);
}
static void draw_city(V3 cam)
{
    ring_mode = 1;
    draw_track(cam);                         /* ground tiles and the ring highway */
    ring_mode = 0;
    glDisable(GL_CULL_FACE);
    glBegin(GL_QUADS);
    float rr = road_range;
    int bx0 = (int)floorf((cam.x - rr + CITY_HALF) / BLK), bx1 = (int)floorf((cam.x + rr + CITY_HALF) / BLK), bz0 = (int)floorf((cam.z - rr + CITY_HALF) / BLK), bz1 = (int)floorf((cam.z + rr + CITY_HALF) / BLK);
    for (int bz = bz0 < 0 ? 0 : bz0; bz <= bz1 && bz < GRID - 1; bz++) for (int bx = bx0 < 0 ? 0 : bx0; bx <= bx1 && bx < GRID - 1; bx++) {
        float x0 = sp_(bx) + RWID / 2, x1 = sp_(bx + 1) - RWID / 2, z0 = sp_(bz) + RWID / 2, z1 = sp_(bz + 1) - RWID / 2;
        int kd = block_kind[bz][bx]; if (kd == 0) continue;
        if (kd == 3) col3(0.25f, 0.5f, 0.28f, 1); else if (kd == 2) col3(0.32f, 0.55f, 0.3f, 1); else col3(0.62f, 0.62f, 0.6f, 1);
        glVertex3f(x0, 0.02f, z0); glVertex3f(x0, 0.02f, z1); glVertex3f(x1, 0.02f, z1); glVertex3f(x1, 0.02f, z0);
    }
    /* streets */
    for (int axis = 0; axis < 2; axis++) for (int k = 0; k < GRID; k++) {
        float line = sp_(k);
        if ((axis == 0 ? fabsf(line - cam.z) : fabsf(line - cam.x)) > rr) continue;
        for (int seg = 0; seg < 74; seg++) {
            float u0 = -CITY_HALF - RWID / 2 + seg * 30.0f, u1 = u0 + 30.0f, mid = (u0 + u1) * 0.5f;
            float dd = axis == 0 ? mid - cam.x : mid - cam.z; if (fabsf(dd) > rr) continue;
            if (sqrtf(mid * mid + line * line) > SUBURB_R + 20) continue;
            float hw = RWID / 2;
            #define P(u, w, y) (axis == 0 ? v3(u, y, line + (w)) : v3(line + (w), y, u))
            col3(0.18f, 0.19f, 0.21f, (seg & 1) ? 0.97f : 1.0f); quad3(P(u0, -hw, 0.04f), P(u0, hw, 0.04f), P(u1, hw, 0.04f), P(u1, -hw, 0.04f));
            col3(0.72f, 0.72f, 0.7f, 1);
            quad3(P(u0, -hw - WALK, 0.1f), P(u0, -hw, 0.1f), P(u1, -hw, 0.1f), P(u1, -hw - WALK, 0.1f));
            quad3(P(u0, hw, 0.1f), P(u0, hw + WALK, 0.1f), P(u1, hw + WALK, 0.1f), P(u1, hw, 0.1f));
            /* dashes, not inside the intersections */
            float rel = fmodf(mid + CITY_HALF, BLK); if (rel > 14 && rel < BLK - 14) { col3(0.95f, 0.85f, 0.3f, 1); quad3(P(mid - 5, -0.15f, 0.06f), P(mid - 5, 0.15f, 0.06f), P(mid + 5, 0.15f, 0.06f), P(mid + 5, -0.15f, 0.06f)); }
            #undef P
        }
    }
    /* the inner expressway: a square loop with lane marks, walls on both sides except where streets cross it */
    for (int side = 0; side < 4; side++) for (float u = -HW - HW_HALF; u < HW + HW_HALF; u += 10.0f) {
        float mid = u + 5; V3 c = side == 0 ? v3(HW, 0, mid) : side == 1 ? v3(-HW, 0, mid) : side == 2 ? v3(mid, 0, -HW) : v3(mid, 0, HW);
        float ddx = c.x - cam.x, ddz = c.z - cam.z; if (ddx * ddx + ddz * ddz > rr * rr) continue;
        #define H(uu, w, y) (side < 2 ? v3((side == 0 ? HW : -HW) + (w), y, uu) : v3(uu, y, (side == 2 ? -HW : HW) + (w)))
        col3(0.15f, 0.16f, 0.19f, ((int)(u / 10) & 1) ? 0.97f : 1.0f); quad3(H(u, -HW_HALF, 0.05f), H(u, HW_HALF, 0.05f), H(u + 10, HW_HALF, 0.05f), H(u + 10, -HW_HALF, 0.05f));
        col3(0.95f, 0.85f, 0.3f, 1); quad3(H(u, -0.3f, 0.07f), H(u, 0.3f, 0.07f), H(u + 10, 0.3f, 0.07f), H(u + 10, -0.3f, 0.07f));
        if (((int)((u + HW) / 10)) % 2 == 0) { col3(0.95f, 0.95f, 0.95f, 1); for (int l = -1; l <= 1; l += 2) quad3(H(u, l * 5.5f - 0.12f, 0.07f), H(u, l * 5.5f + 0.12f, 0.07f), H(u + 10, l * 5.5f + 0.12f, 0.07f), H(u + 10, l * 5.5f - 0.12f, 0.07f)); }
        if (!street_gap(mid)) {
            col3(0.62f, 0.65f, 0.68f, 1);
            for (int w = -1; w <= 1; w += 2) {
                if (fabsf(mid) >= HW - HW_HALF - 1 && ((side < 2 ? (side == 0 ? w < 0 : w > 0) : (side == 2 ? w > 0 : w < 0)))) continue;     /* no inner wall inside the corners */
                V3 a = H(u, w * (HW_HALF + 1), 0), b2 = H(u + 10, w * (HW_HALF + 1), 0), top = v3(0, 1.1f, 0); quad3(a, b2, vadd(b2, top), vadd(a, top));
            }
        }
        #undef H
    }
    /* the four spurs to the ring */
    for (int s = 0; s < 4; s++) {
        V3 a = spur_a[s], b = spur_b[s], d = vsub(b, a); float len = vlen(d); V3 f = vmul(d, 1.0f / len), r = v3(-f.z, 0, f.x);
        for (int i = 0; i < (int)(len / 30) + 1; i++) {
            float t0 = i * 30.0f, t1 = fminf(t0 + 30.0f, len); V3 p0 = vadd(a, vmul(f, t0)), p1 = vadd(a, vmul(f, t1));
            float dx = p0.x - cam.x, dz = p0.z - cam.z; if (dx * dx + dz * dz > rr * rr) continue;
            col3(0.18f, 0.19f, 0.21f, 1); quad3(vadd(vsub(p0, vmul(r, 7)), v3(0, 0.04f, 0)), vadd(vadd(p0, vmul(r, 7)), v3(0, 0.04f, 0)), vadd(vadd(p1, vmul(r, 7)), v3(0, 0.04f, 0)), vadd(vsub(p1, vmul(r, 7)), v3(0, 0.04f, 0)));
        }
    }
    glEnd();
    glEnable(GL_CULL_FACE);
    /* buildings */
    int nb = 0;
    for (int bz = bz0 < 0 ? 0 : bz0; bz <= bz1 && bz < GRID - 1; bz++) for (int bx = bx0 < 0 ? 0 : bx0; bx <= bx1 && bx < GRID - 1; bx++) {
        for (int k = 0; k < bld_count[bz][bx]; k++) {
            const Bld *b = &bld[bld_first[bz][bx] + k]; float dx = b->x - cam.x, dz = b->z - cam.z, d2 = dx * dx + dz * dz;
            if (d2 > bld_range * bld_range) continue;
            city_model_draw(b, d2 < bld_near * bld_near); nb++;
        }
        if (block_kind[bz][bx] == 3 && mesh_tree) {
            float cx = sp_(bx) + BLK / 2, cz = sp_(bz) + BLK / 2, dx = cx - cam.x, dz = cz - cam.z; if (dx * dx + dz * dz > 200 * 200) continue;
            for (int t = 0; t < 7; t++) { float W[12]; unsigned h = (unsigned)(bx * 131 + bz * 17 + t * 53); mat_yaw(W, cx + ((int)(h % 61) - 30), 0, cz + ((int)((h / 61) % 61) - 30), (float)(h % 6), 2.6f); mesh_draw(mesh_tree, W, -1, 0); }
        }
    }
    (void)nb;
    /* the depot sign */
    box_draw(v3(depot_pos.x, 5.0f, depot_pos.z + 8), v3(0.2f, 5.0f, 0.2f), 0.9f, 0.7f, 0.2f);
    box_draw(v3(depot_pos.x, 10.5f, depot_pos.z + 8), v3(3.5f, 1.0f, 0.3f), 0.9f, 0.7f, 0.2f);
    /* traffic */
    for (int i = 0; i < ntraf; i++) {
        Car *c = &traf[i].car; float dx = c->pos.x - cam.x, dz = c->pos.z - cam.z; if (dx * dx + dz * dz > scen_range * scen_range) continue;
        draw_shadow(c); draw_car(c);
    }
    if (job_stage == 1) draw_beam(job.pickup, 0.3f, 1.0f, 0.4f);
    else if (job_stage == 2) draw_beam(job.drop, 1.0f, 0.6f, 0.2f);
    for (int i = 0; i < NOFFER; i++) if (offers[i].active && !job_stage) draw_beam(offers[i].pickup, 0.4f, 0.6f, 1.0f);
}

/* ---------------------------------------------------------------- courier HUD */
static void career_hud(const Car *p)
{
    char b[96]; int u = ui;
    hud_ex(p, 1);
    msg(b, sizeof b, "$%d", career.money);
    panel(10 * u, 10 * u, 160 * u, 40 * u, 0x07101a, 170, 0x4a5a6c); text(16 * u, 18 * u, b, 0x80ff98, 2);
    int by = 56 * u;
    if (job_stage) {
        V3 t = job_stage == 1 ? job.pickup : job.drop; float dist = vlen(vsub(t, p->pos));
        panel(10 * u, by, 230 * u, 70 * u, 0x07101a, 170, job_stage == 1 ? 0x40c060 : 0xe09030);
        msg(b, sizeof b, "%s: %s", kind_name[job.kind], job_stage == 1 ? "pick up" : "deliver"); text(16 * u, by + 5 * u, b, 0xffffff, 1);
        msg(b, sizeof b, "%d m", (int)dist); text(16 * u, by + 24 * u, b, 0xe8b846, 1);
        int mm = (int)(job_time / 60), ss = (int)job_time % 60; msg(b, sizeof b, "%d:%02d", mm, ss); text(100 * u, by + 24 * u, b, job_time < 20 ? 0xff6050 : 0xa0ffa0, 1);
        msg(b, sizeof b, "pay $%d", (int)(job.reward * cargo_factor())); text(16 * u, by + 44 * u, b, 0x80ff98, 1);
        /* the arrow: the direction to the target relative to where the car looks */
        V3 d = vsub(t, p->pos); float ang = atan2f(vdot(d, car_right(p)), vdot(d, car_fwd(p)));
        int cx = view_w / 2, cy = 60 * u; panel(cx - 30 * u, cy - 28 * u, 60 * u, 60 * u, 0x07101a, 150, 0x4a5a6c);
        for (int i = 1; i <= 6; i++) bgx_fill(g_screen, cx + (int)(sinf(ang) * i * 4 * u) - u, cy + (int)(-cosf(ang) * i * 4 * u) - u, 3 * u, 3 * u, i == 6 ? 0xffe080 : 0xe8b846);
        msg(b, sizeof b, "%d m", (int)dist); text(cx - text_w(b, 1) / 2, cy + 36 * u, b, 0xffffff, 1);
    } else {
        panel(10 * u, by, 230 * u, (22 + NOFFER * 18) * u, 0x07101a, 170, 0x4a5a6c);
        text(16 * u, by + 4 * u, "Orders (press 1-3)", 0xe8b846, 1);
        int y = by + 22 * u, any = 0;
        for (int i = 0; i < NOFFER; i++) {
            if (!offers[i].active) { msg(b, sizeof b, "%d: -", i + 1); text(16 * u, y, b, 0x707a86, 1); y += 18 * u; continue; }
            any = 1; msg(b, sizeof b, "%d: %s $%d %ds", i + 1, kind_name[offers[i].kind], (int)offers[i].reward, (int)offers[i].expire); text(16 * u, y, b, 0xffffff, 1); y += 18 * u;
        }
        (void)any;
    }
    /* the local map: 320 m around the car */
    float R = 320.0f; int mw = 100 * u, mx0 = view_w - mw - 10 * u, my0 = 10 * u; float sc = mw / (2 * R);
    panel(mx0, my0, mw, mw, 0x07101a, 190, 0x4a5a6c);
    #define MPX(wx) (mx0 + mw / 2 + (int)(((wx) - p->pos.x) * sc))
    #define MPZ(wz) (my0 + mw / 2 + (int)(((wz) - p->pos.z) * sc))
    for (int k = 0; k < GRID; k++) {
        int xs = MPX(sp_(k)), zs = MPZ(sp_(k));
        if (xs >= mx0 && xs < mx0 + mw) bgx_fill(g_screen, xs, my0, 1, mw, 0x586470);
        if (zs >= my0 && zs < my0 + mw) bgx_fill(g_screen, mx0, zs, mw, 1, 0x586470);
    }
    { int xs[2] = {MPX(HW), MPX(-HW)}, zs[2] = {MPZ(HW), MPZ(-HW)};
      for (int k = 0; k < 2; k++) {
        if (xs[k] >= mx0 && xs[k] < mx0 + mw) bgx_fill(g_screen, xs[k], my0, 2, mw, 0x8a7a40);
        if (zs[k] >= my0 && zs[k] < my0 + mw) bgx_fill(g_screen, mx0, zs[k], mw, 2, 0x8a7a40);
      } }
    for (int i = 0; i < NPT; i++) { int x = MPX(tp[i].x), z = MPZ(tp[i].z); if (x > mx0 && x < mx0 + mw - 2 && z > my0 && z < my0 + mw - 2) bgx_fill(g_screen, x, z, 2, 2, 0x9aa4b0); }
    { int x = MPX(depot_pos.x), z = MPZ(depot_pos.z); if (x > mx0 && x < mx0 + mw - 3 && z > my0 && z < my0 + mw - 3) bgx_fill(g_screen, x, z, 4, 4, 0xe8b846); }
    if (job_stage) {
        V3 t = job_stage == 1 ? job.pickup : job.drop; int x = MPX(t.x), z = MPZ(t.z); unsigned col = job_stage == 1 ? 0x40ff70 : 0xff9030;
        x = (int)clampf((float)x, (float)mx0 + 2, (float)(mx0 + mw - 5)); z = (int)clampf((float)z, (float)my0 + 2, (float)(my0 + mw - 5)); bgx_fill(g_screen, x, z, 5, 5, col);
    }
    bgx_fill(g_screen, mx0 + mw / 2 - 2, my0 + mw / 2 - 2, 5, 5, 0xffffff);
    #undef MPX
    #undef MPZ
}

/* ---------------------------------------------------------------- the depot shop */
static int shop_sel;
static const char *const up_name[3] = {"Engine", "Tyres", "Armor"};
static void draw_shop(int dir, int updown, int enter, int click)
{
    int u = ui, x = 40 * u; char b[96];
    bgx_blend(g_screen, 0, 0, view_w, view_h, 0x05080c, 200);
    text(x, 14 * u, "DEPOT", 0xe8b846, 2);
    msg(b, sizeof b, "$%d", career.money); text(view_w - 160 * u, 18 * u, b, 0x80ff98, 2);
    int n = 3 + 3 + NCAR_TYPES;
    shop_sel = (shop_sel + updown + n) % n;
    int y = 64 * u, bw = 460 * u, bh = 30 * u;
    for (int i = 0; i < n; i++) {
        char lab[96]; int cost = 0, can = 1, hit;
        if (i == 0) { cost = repair_cost(); msg(lab, sizeof lab, "Repair the car (%d%%)   $%d", (int)car_health(player), cost); can = cost > 0 && career.money >= cost; }
        else if (i <= 3) {
            int lvl = i == 1 ? career.up_engine : i == 2 ? career.up_tire : career.up_armor; cost = upgrade_cost(lvl);
            if (lvl >= 3) { msg(lab, sizeof lab, "%s level 3 (max)", up_name[i - 1]); can = 0; } else { msg(lab, sizeof lab, "%s level %d  ->  %d   $%d", up_name[i - 1], lvl, lvl + 1, cost); can = career.money >= cost; }
        } else if (i <= 5) { msg(lab, sizeof lab, " "); can = 0; }
        else { int c = i - 6; cost = car_price[c];
            if (career.owned & (1 << c)) { msg(lab, sizeof lab, "%s - %s", car_name[c], career.ccar == c ? "driving" : "owned: drive"); can = career.ccar != c; }
            else { msg(lab, sizeof lab, "%s - buy  $%d", car_name[c], cost); can = career.money >= cost; } }
        if (i == 4 || i == 5) continue;
        hit = button(x, y + (i > 3 ? (i - 4) * 0 : 0), bw, bh, lab, shop_sel == i, 0);
        int go = (hit && click) || (enter && shop_sel == i); if (hit && click) shop_sel = i;
        if (go && can) {
            if (i == 0) { career.money -= cost; car_repair(player); say("Repaired", 2); }
            else if (i <= 3) { career.money -= cost; if (i == 1) career.up_engine++; else if (i == 2) career.up_tire++; else career.up_armor++; apply_upgrades(player); say("Upgraded", 2); }
            else { int c = i - 6; if (career.owned & (1 << c)) { career.ccar = c; } else { career.money -= cost; career.owned |= 1 << c; career.ccar = c; }
                float hp = car_health(player); (void)hp; V3 pos = player->pos; float yw = player->yaw; pool_used = pool_mark; car_init(player, career.ccar, 0, "You"); apply_upgrades(player); car_place(player, pos, yw); player->hint = 0; }
            cfg.career = career; cfg_save();
        }
        y += 34 * u;
    }
    (void)dir;
    text(x, view_h - 40 * u, "Up/Down choose, Enter buy, Esc leave", 0xb0bccc, 1);
}

/* ---------------------------------------------------------------- career flow */
static void start_career(void)
{
    mode = 3; cfg_save(); career = cfg.career;
    city_build(); world_scenery(); nscen = 0;
    damage_on = cfg.damage; memset(puffs, 0, sizeof puffs); memset(skids, 0, sizeof skids); memset(debris, 0, sizeof debris);
    pool_used = pool_mark; preview_type = -1;
    ncars = 1; if (!(career.owned & (1 << career.ccar))) career.ccar = 0;
    car_init(&cars[0], career.ccar, 0, "You"); player = &cars[0]; apply_upgrades(player);
    car_place(player, v3(depot_pos.x, 0, depot_pos.z - 6), 0);
    traffic_init(); orders_reset();
    race_state = 1; race_time = 0; cam_mode = 0; paused = 0; shake = 0; repair_line[0] = 0; toast_t = 0; laps_total = 0;
    V3 f = car_fwd(player); cam_pos[0] = player->pos.x - f.x * 9; cam_pos[1] = 3.5f; cam_pos[2] = player->pos.z - f.z * 9;
    screen_state = S_RACE; say("Welcome! Orders appear in the left panel: press 1-3", 4);
}
static void career_step(float dt)
{
    float steer = ((key_down[0x20] || key_down[0xcd]) ? 1.f : 0.f) - ((key_down[0x1e] || key_down[0xcb]) ? 1.f : 0.f);
    player->throttle = (key_down[0x11] || key_down[0xc8]) ? 1.f : 0.f; player->braking = (key_down[0x1f] || key_down[0xd0]) ? 1.f : 0.f; player->handbrake = key_down[0x39];
    car_step(player, dt, steer);
    float impact = city_collide(player, dt);
    if (impact > 6 && impact_cool <= 0) { impact_cool = 0.45f; play_impact(impact); }
    traffic_step(dt); traffic_hit_player();
    if (impact_cool > 0) impact_cool -= dt;
    if (autopilot && job_stage) { V3 t = job_stage == 1 ? job.pickup : job.drop; player->pos = vadd(t, v3(0, 0, 3)); player->vel = v3(0, 0, 0); }   /* test hook: arrive at once */
    orders_step(dt, &career.money);
    if (autopilot && !job_stage) accept_offer(0);
    if (job_stage == 0 && key_hit[0x02]) accept_offer(0);
    if (job_stage == 0 && key_hit[0x03]) accept_offer(1);
    if (job_stage == 0 && key_hit[0x04]) accept_offer(2);
    if (job_stage && key_hit[0x2d]) { int fine = career.money >= 25 ? 25 : career.money; career.money -= fine; job_stage = 0; say("Order cancelled (-$25)", 3); }
    repair_line[0] = 0;
    float dx = player->pos.x - depot_pos.x, dz = player->pos.z - depot_pos.z;
    if (dx * dx + dz * dz < 14.0f * 14.0f && car_speed(player) < 4.0f) { msg(repair_line, sizeof repair_line, "Depot: press G for repairs, upgrades and cars"); if (key_hit[0x22]) { screen_state = S_SHOP; shop_sel = 0; } }
    fx_update(dt); if (toast_t > 0) toast_t -= dt;
    if (jobs_done != 0 && ((int)(game_time) % 20 == 0)) { cfg.career = career; }
}
static void reset_career_car(void)
{
    TQ q = track_query(player->pos, player->hint);
    if (fabsf(player->pos.x) < CITY_HALF && fabsf(player->pos.z) < CITY_HALF) {
        float lx = player->pos.x - sp_((int)floorf((player->pos.x + CITY_HALF) / BLK + 0.5f)), lz = player->pos.z - sp_((int)floorf((player->pos.z + CITY_HALF) / BLK + 0.5f));
        if (fabsf(lx) < fabsf(lz)) player->pos.x -= lx; else player->pos.z -= lz;
    } else if (fabsf(q.off) < 40) { player->pos = tp[q.i]; player->yaw = atan2f(-tt[q.i].x, -tt[q.i].z); }
    else { player->pos = v3(depot_pos.x, 0, depot_pos.z - 6); player->yaw = 0; }
    player->vel = v3(0, 0, 0); say("Car reset", 1.5f);
}
