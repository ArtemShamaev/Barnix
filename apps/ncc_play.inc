/* NoCubeCraft for Barnix: the player, digging and building, drops, inventory and crafting, screens, saving and the main loop.
 * Included by nocubecraft.c. */

static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static unsigned char key_down[256], key_hit[256];
static int lmb, rmb, lmb_hit, rmb_hit, wheel_d, mouse_dx, mouse_dy, mouse_px, mouse_py;
static float notice_t;
static char notice[80];

/* ---------------------------------------------------------------- inventory and crafting */
static int add_item(int id, int n, int dur)
{
    int ms = max_stack(id);
    for (int i = 0; i < NSLOTS && n > 0 && ms > 1; i++) if (inv[i].id == id && inv[i].n < ms) { int t = ms - inv[i].n; if (t > n) t = n; inv[i].n += t; n -= t; }
    for (int i = 0; i < NSLOTS && n > 0; i++) if (!inv[i].id) { int t = ms < n ? ms : n; inv[i].id = id; inv[i].n = t; inv[i].dur = dur ? dur : tool_max(id); n -= t; }
    return n;
}
static int recipe_match(const Slot *grid, int gw, int *out_n)
{
    int minx = 9, maxx = -1, miny = 9, maxy = -1;
    for (int y = 0; y < gw; y++) for (int x = 0; x < gw; x++) if (grid[y * gw + x].id) { if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; if (y > maxy) maxy = y; }
    if (maxx < 0) return 0;
    int w = maxx - minx + 1, h = maxy - miny + 1;
    for (int r = 0; r < NRECIPES; r++) {
        const Recipe *rc = &recipes[r];
        if (rc->w != w || rc->h != h) continue;
        int ok = 1;
        for (int y = 0; y < h && ok; y++) for (int x = 0; x < w; x++) if (grid[(miny + y) * gw + minx + x].id != rc->pat[y * 3 + x]) { ok = 0; break; }
        if (ok) { *out_n = rc->n; return rc->out; }
    }
    return 0;
}
static void craft_take(Slot *grid, int gw) { for (int i = 0; i < gw * gw; i++) if (grid[i].id && --grid[i].n <= 0) { grid[i].id = 0; grid[i].n = 0; } }
/* one furnace for the whole world for now: input, fuel, output, burn time left, cooking progress */
static Slot fn_in, fn_fuel, fn_out;
static float fn_burn, fn_cook;
static void furnace_update(float dt)
{
    int res = smelt_of(fn_in.id);
    int can = res && fn_in.n > 0 && (!fn_out.id || (fn_out.id == res && fn_out.n < 999));
    if (fn_burn <= 0 && can && fn_fuel.n > 0 && fuel_of(fn_fuel.id) > 0) { fn_burn = fuel_of(fn_fuel.id) * 10; if (--fn_fuel.n == 0) fn_fuel.id = 0; }
    if (fn_burn > 0) {
        fn_burn -= dt;
        if (can) { fn_cook += dt; if (fn_cook >= 10) { fn_cook = 0; if (--fn_in.n == 0) fn_in.id = 0; fn_out.id = res; fn_out.n++; } } else fn_cook = 0;
    } else fn_cook = 0;
}
static void inv_close(void)
{
    inv_open = 0;
    if (held.id) { add_item(held.id, held.n, held.dur); held.id = 0; held.n = 0; }
    for (int i = 0; i < 9; i++) if (craft[i].id) { add_item(craft[i].id, craft[i].n, craft[i].dur); craft[i].id = 0; craft[i].n = 0; }
}

/* ---------------------------------------------------------------- the player */
#define PR 0.33f
#define PHT 1.8f
#define STEP_H 0.55f
static int hits(float x, float y, float z)
{
    for (int k = 0; k < 9; k++) {
        float sx = x + (k % 3 - 1) * PR, sz = z + (k / 3 - 1) * PR;
        for (float h = 0.03f; h < PHT; h += 0.3f) if (point_solid(sx, y + h, sz)) return 1;
        if (point_solid(sx, y + PHT - 0.02f, sz)) return 1;
    }
    return 0;
}
static float ground_h(float x, float ytop, float z)
{
    float g = -1000;
    for (int k = 0; k < 9; k++) { float s = surface_below(x + (k % 3 - 1) * PR, z + (k / 3 - 1) * PR, ytop); if (s > g) g = s; }
    return g;
}
static void hurt(int dmg) { if (dead || hurt_t > 0) return; health -= dmg; hurt_t = 0.6f; sfx(SD_HURT, 200); if (health <= 0) { health = 0; dead = 1; } }
static void spawn_player(void)
{
    float bx = 0, bz = 0;
    for (int r = 0; r < 60; r++) {
        float a = r * 2.4f, d = r * 14.0f;
        bx = cosf(a) * d; bz = sinf(a) * d;
        if (terrain_h(bx, bz) > SEA_M + 3) break;
    }
    px_ = bx + 0.5f; pz_ = bz + 0.5f; py_ = terrain_h(px_, pz_) + 3;
    vx_ = vy_ = vz_ = 0;
}
static void player_update(float dt)
{
    if (dead) { if (key_hit[BGX_KEY_SPACE] || lmb_hit) { health = 20; hunger = 20; dead = 0; spawn_player(); } return; }
    int blocked = inv_open || paused_menu;
    float fwd = (!blocked && key_down[BGX_KEY_W] ? 1.0f : 0) - (!blocked && key_down[BGX_KEY_S] ? 1.0f : 0), side = (!blocked && key_down[BGX_KEY_D] ? 1.0f : 0) - (!blocked && key_down[BGX_KEY_A] ? 1.0f : 0);
    float l = sqrtf(fwd * fwd + side * side);
    if (l > 1) { fwd /= l; side /= l; }
    sneaking = !blocked && key_down[BGX_KEY_SHIFT];
    sprinting = !blocked && key_down[BGX_KEY_CTRL] && fwd > 0 && hunger > 6 && !sneaking;
    float speed = sneaking ? 1.3f : sprinting ? 5.6f : 4.3f;
    in_water = BMAT(cell_get((int)floorf(px_ * 4), (int)floorf((py_ + 0.5f - WORLD_BOTTOM) * 4), (int)floorf(pz_ * 4))) == M_WATER;
    if (in_water) speed *= 0.55f;
    float tx = (-sinf(yaw) * fwd + cosf(yaw) * side) * speed, tz = (-cosf(yaw) * fwd - sinf(yaw) * side) * speed;
    float k = clampf(dt * (on_ground ? 14.0f : in_water ? 4.0f : 2.0f), 0, 1);
    vx_ += (tx - vx_) * k; vz_ += (tz - vz_) * k;
    int jump = !blocked && key_down[BGX_KEY_SPACE];
    if (in_water) { vy_ -= 6 * dt; vy_ *= 1 - 3 * dt; if (jump) vy_ += 16 * dt; if (vy_ > 3.5f) vy_ = 3.5f; }
    else vy_ -= 24 * dt;
    if (!in_water && on_ground && jump) { vy_ = 7.75f; on_ground = 0; }
    if (vy_ < -50) vy_ = -50;
    /* sideways: walk up steps and slopes, stop at walls, never drop off a ledge while sneaking */
    for (int axis = 0; axis < 2; axis++) {
        float nx = px_ + (axis == 0 ? vx_ * dt : 0), nz = pz_ + (axis == 1 ? vz_ * dt : 0);
        if (sneaking && on_ground && ground_h(nx, py_ + 0.05f, nz) < py_ - 0.6f) { if (axis) vz_ = 0; else vx_ = 0; continue; }
        if (!hits(nx, py_, nz)) { px_ = nx; pz_ = nz; continue; }
        float g = ground_h(nx, py_ + STEP_H, nz);
        if (g > py_ && g - py_ <= STEP_H + 0.02f && !hits(nx, g + 0.005f, nz)) { px_ = nx; pz_ = nz; py_ = g + 0.005f; }
        else if (axis) vz_ = 0; else vx_ = 0;
    }
    /* up and down */
    float ny = py_ + vy_ * dt;
    if (vy_ > 0) {
        if (hits(px_, ny, pz_)) vy_ = 0; else { py_ = ny; on_ground = 0; }
    } else {
        float g = ground_h(px_, py_ + 0.05f, pz_);
        if (ny <= g + 0.002f || (on_ground && py_ - g < 0.4f && !jump)) {
            if (vy_ < -14 && !in_water) { int d = (int)((-vy_ - 13) * 0.6f); if (d > 0) hurt(d); }
            py_ = g + 0.002f; vy_ = 0; on_ground = 1;
        } else { py_ = ny; on_ground = 0; }
    }
    if (py_ < WORLD_BOTTOM - 20) { hurt(20); }
    if (hurt_t > 0) hurt_t -= dt;
    float hs = sqrtf(vx_ * vx_ + vz_ * vz_);
    if (on_ground && hs > 1) { step_t += dt * hs * 0.55f; if (step_t > 1) { step_t -= 1; sfx(SD_STEP, 60); } }
    bob_t += dt;
    /* hunger: sprinting costs more; full hearts heal, an empty stomach hurts down to one heart */
    hunger_t += dt * (sprinting ? 3.0f : 1.0f);
    if (hunger_t > 80) { hunger_t = 0; if (hunger > 0) hunger--; }
    regen_t += dt;
    if (regen_t > 4) { regen_t = 0; if (hunger >= 18 && health < 20) health++; else if (hunger == 0 && health > 1) health--; }
    cam_x = px_; cam_y = py_ + (sneaking ? 1.32f : 1.62f); cam_z = pz_;
    { Col *cc = col_find(fdiv((int)floorf(cam_x * 4), 64), fdiv((int)floorf(cam_z * 4), 64)); cam_under = cc && cam_y < ground_at(cc, ((int)floorf(cam_x * 4)) & 63, ((int)floorf(cam_z * 4)) & 63) - 2.5f; }
    head_water = BMAT(cell_get((int)floorf(cam_x * 4), (int)floorf((cam_y - WORLD_BOTTOM) * 4), (int)floorf(cam_z * 4))) == M_WATER;
}

/* ---------------------------------------------------------------- picking */
#define REACH 5.0f
static void pick_block(void)
{
    float dx = -sinf(yaw) * cosf(pitch), dy = sinf(pitch), dz = -cosf(yaw) * cosf(pitch);
    float x = cam_x, y = cam_y, z = cam_z;
    int pc[3] = {(int)floorf(x * 4), (int)floorf((y - WORLD_BOTTOM) * 4), (int)floorf(z * 4)};
    target = 0;
    for (float t = 0; t < REACH; t += 0.04f) {
        x = cam_x + dx * t; y = cam_y + dy * t; z = cam_z + dz * t;
        int c[3] = {(int)floorf(x * 4), (int)floorf((y - WORLD_BOTTOM) * 4), (int)floorf(z * 4)};
        if (point_solid(x, y, z) && BMAT(cell_get(c[0], c[1], c[2])) != M_WATER) {
            target = 1;
            for (int k = 0; k < 3; k++) { hit_c[k] = c[k]; place_c[k] = pc[k]; hit_n[k] = pc[k] - c[k]; }
            if (!hit_n[0] && !hit_n[1] && !hit_n[2]) {   /* entered through a slanted face: judge by the ray */
                float a[3] = {fabsf(dx), fabsf(dy), fabsf(dz)};
                int ax = a[0] > a[1] && a[0] > a[2] ? 0 : a[1] > a[2] ? 1 : 2;
                hit_n[ax] = (ax == 0 ? dx : ax == 1 ? dy : dz) > 0 ? -1 : 1;
            }
            for (int k = 0; k < 3; k++) if (hit_n[k] > 1) hit_n[k] = 1; else if (hit_n[k] < -1) hit_n[k] = -1;
            int big = 0;
            for (int k = 1; k < 3; k++) if (iabs(hit_n[k]) > iabs(hit_n[big])) big = k;
            int dom[3] = {0, 0, 0}; dom[big] = hit_n[big];
            for (int k = 0; k < 3; k++) hit_n[k] = dom[k];
            return;
        }
        for (int k = 0; k < 3; k++) pc[k] = c[k];
    }
}

/* ---------------------------------------------------------------- drops */
typedef struct { int id, n; float x, y, z, vx, vy, vz, age; } Drop;
#define MAXDROP 96
static Drop drops[MAXDROP];
static void drop_spawn(int id, int n, float x, float y, float z)
{
    for (int i = 0; i < MAXDROP; i++) if (!drops[i].n) {
        Drop *d = &drops[i];
        d->id = id; d->n = n; d->x = x; d->y = y; d->z = z; d->vx = (frand() - 0.5f) * 3; d->vz = (frand() - 0.5f) * 3; d->vy = 3 + frand() * 2; d->age = 0;
        return;
    }
    add_item(id, n, 0);
}
static void drops_update(float dt)
{
    for (int i = 0; i < MAXDROP; i++) {
        Drop *d = &drops[i];
        if (!d->n) continue;
        d->age += dt;
        d->vy -= 20 * dt;
        float nx = d->x + d->vx * dt, nz = d->z + d->vz * dt, ny = d->y + d->vy * dt;
        if (point_solid(nx, d->y + 0.1f, nz)) { d->vx = d->vz = 0; nx = d->x; nz = d->z; }
        float g = surface_below(nx, nz, d->y + 0.3f);
        if (ny < g + 0.001f) { ny = g + 0.001f; d->vy = 0; d->vx *= 0.8f; d->vz *= 0.8f; }
        d->x = nx; d->y = ny; d->z = nz;
        float dx = px_ - d->x, dy = py_ + 0.8f - d->y, dz = pz_ - d->z, r2 = dx * dx + dy * dy + dz * dz;
        if (d->age > 0.4f && r2 < 2.2f * 2.2f && !dead) {
            if (r2 < 0.9f * 0.9f) { int left = add_item(d->id, d->n, 0); if (left < d->n) sfx(SD_PICK, 120); d->n = left; }
            else { float l = 6 / sqrtf(r2); d->vx = dx * l * 0.5f; d->vy = dy * l * 0.5f; d->vz = dz * l * 0.5f; }
        }
        if (d->age > 300) d->n = 0;
    }
}

/* ---------------------------------------------------------------- digging and building */
static int mine_key[4] = {-9999, 0, 0, 0};
static const int pick_tier_none = -1;
static int sel_pick_tier(void) { Slot *s = &inv[sel]; return s->id && is_tool(s->id) && tool_kind(s->id) == K_PICK ? tool_tier(s->id) : pick_tier_none; }
static float dig_time_for(int *cells, int *org)
{
    int n = size_cells;
    org[0] = fdiv(hit_c[0], n) * n; org[1] = fdiv(hit_c[1], n) * n; org[2] = fdiv(hit_c[2], n) * n;
    float t = 0;
    Slot *s = &inv[sel];
    int cnt = 0;
    for (int z = 0; z < n; z++) for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        blk b = cell_get(org[0] + x, org[1] + y, org[2] + z);
        int m = BMAT(b);
        if (b == UNKNOWN || m == M_AIR || m == M_WATER || m == M_BEDROCK) continue;
        float sp = 1;
        if (s->id && is_tool(s->id) && tool_kind(s->id) == mat_tool(m)) sp = tool_speed[tool_tier(s->id)];
        t += dig_sec[m] / sp; cnt++;
    }
    *cells = cnt;
    return t;
}
static void dig_region(const int *org)
{
    int n = size_cells, counts[NITEM] = {0}, used_tool = 0, tier = sel_pick_tier();
    Slot *s = &inv[sel];
    for (int z = 0; z < n; z++) for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        int gx = org[0] + x, gy = org[1] + y, gz = org[2] + z;
        blk b = cell_get(gx, gy, gz);
        int m = BMAT(b);
        if (b == UNKNOWN || m == M_AIR || m == M_WATER || m == M_BEDROCK) continue;
        int it = mined_item(m, tier);
        if (m == M_LEAVES && hash3(gx, gy, gz, 5) % 10 == 0) it = IT_STICK;
        if (it) counts[it]++;
        if (s->id && is_tool(s->id) && tool_kind(s->id) == mat_tool(m)) used_tool++;
        cell_set(gx, gy, gz, 0);
    }
    float cx = (org[0] + n * 0.5f) * 0.25f, cy = WORLD_BOTTOM + (org[1] + n * 0.5f) * 0.25f, cz = (org[2] + n * 0.5f) * 0.25f;
    for (int it = 1; it < NITEM; it++) if (counts[it]) drop_spawn(it, counts[it], cx, cy, cz);
    if (used_tool && s->id && is_tool(s->id)) { s->dur -= used_tool; if (s->dur <= 0) { s->id = 0; s->n = 0; sfx(SD_BREAK, 140); } }
    sfx(SD_BREAK, 150);
}
/* cells of a block of n cells and shape (compose in NoCubeCraft's building.rs): 0 none; fills out[] with (x, y, z, shape) */
static int compose(int shape, int n, int dir, int (*out)[4])
{
    int count = 0, half = n / 2 > 1 ? n / 2 : 1;
    for (int z = 0; z < n; z++) for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        int t = dir == 0 ? x : dir == 1 ? z : dir == 2 ? n - 1 - x : n - 1 - z, sh = -1;
        switch (shape) {
        case 0: sh = SH_CUBE; break;
        case 1: sh = n == 1 ? SH_SLAB : y < half ? SH_CUBE : -1; break;
        case 2: sh = n == 1 ? SH_TOP : y >= n - half ? SH_CUBE : -1; break;
        case 3: sh = y < t ? SH_CUBE : y == t ? SH_SLOPE + dir : -1; break;
        case 4: sh = n == 1 ? SH_SLAB : y < (t < half ? half : n) ? SH_CUBE : -1; break;
        default: sh = x >= n / 4 && x < n - n / 4 && z >= n / 4 && z < n - n / 4 ? SH_CUBE : -1; break;
        }
        if (sh >= 0) { out[count][0] = x; out[count][1] = y; out[count][2] = z; out[count][3] = sh; count++; }
    }
    return count;
}
static int facing(void) { float fx = -sinf(yaw), fz = -cosf(yaw); return fabsf(fx) > fabsf(fz) ? (fx > 0 ? 0 : 2) : (fz > 0 ? 1 : 3); }
static int cell_hits_player(int gx, int gy, int gz)
{
    float lx = gx * 0.25f, ly = WORLD_BOTTOM + gy * 0.25f, lz = gz * 0.25f;
    return lx < px_ + PR && lx + 0.25f > px_ - PR && lz < pz_ + PR && lz + 0.25f > pz_ - PR && ly < py_ + PHT && ly + 0.25f > py_ + 0.02f;
}
static void place_origin(int *org)
{
    int n = size_cells, adj[3] = {hit_c[0] + hit_n[0], hit_c[1] + hit_n[1], hit_c[2] + hit_n[2]};
    for (int k = 0; k < 3; k++) org[k] = hit_n[k] > 0 ? adj[k] : hit_n[k] < 0 ? adj[k] - (n - 1) : fdiv(adj[k], n) * n;
}
static void use_block(void)
{
    Slot *s = &inv[sel];
    if (!target) return;
    int hm = BMAT(cell_get(hit_c[0], hit_c[1], hit_c[2]));
    if (hm == M_CTABLE) { craft_mode = 1; inv_open = 1; return; }
    if (hm == M_FURNACE) { craft_mode = 2; inv_open = 1; return; }
    if (!s->id || s->id >= NMAT || !is_opaque_mat(s->id) || s->n <= 0) return;
    int org[3], cells[512][4], n = size_cells, shape = shape_sel, count;
    place_origin(org);
    if (s->id == M_CTABLE || s->id == M_FURNACE) { n = 4; shape = 0; org[0] = fdiv(hit_c[0] + hit_n[0], 4) * 4; org[1] = fdiv(hit_c[1] + hit_n[1], 4) * 4; org[2] = fdiv(hit_c[2] + hit_n[2], 4) * 4; }
    count = compose(shape, n, facing(), cells);
    int placed = 0, cost = (s->id == M_CTABLE || s->id == M_FURNACE) ? 1 : 0;
    for (int i = 0; i < count; i++) {
        int gx = org[0] + cells[i][0], gy = org[1] + cells[i][1], gz = org[2] + cells[i][2];
        blk b = cell_get(gx, gy, gz);
        if ((b != 0 && !is_water(b)) || b == UNKNOWN || gy < 1 || cell_hits_player(gx, gy, gz)) continue;
        if (!cost && placed >= s->n) break;
        cell_set(gx, gy, gz, BK(s->id, cells[i][3]));
        placed++;
    }
    if (!placed) return;
    s->n -= cost ? 1 : placed;
    if (s->n <= 0) { s->id = 0; s->n = 0; }
    sfx(SD_PLACE, 150);
}

/* a little house in front of the player, for screenshots and the host test: cubes, slabs, a slope roof, stairs and pillars */
static void demo_house(void)
{
    int ox = (int)floorf(px_ * 4) - 12 + (int)(-sinf(yaw) * 36), oz = (int)floorf(pz_ * 4) - 12 + (int)(-cosf(yaw) * 36), oy = (int)floorf((py_ - WORLD_BOTTOM) * 4);
    int cells[512][4];
    int gy = oy;
    for (int i = 0; i < 24; i++) for (int j = 0; j < 24; j++) { int h = (int)floorf((terrain_h((ox + i) * 0.25f, (oz + j) * 0.25f) - WORLD_BOTTOM) * 4); if (h < gy) gy = h; }
    gy += 1;
    for (int part = 0; part < 4; part++) {   /* walls, roof, stairs, pillars */
        int n = part == 0 ? 4 : 4, shape = part == 0 ? 0 : part == 1 ? 3 : part == 2 ? 4 : 5, count;
        for (int bx = 0; bx < 6; bx++) for (int bz = 0; bz < 6; bz++) {
            int wall = part == 0 && (bx == 0 || bx == 5 || bz == 0 || bz == 5) && !(bz == 0 && bx == 2), roof = part == 1 && bx >= 0 && bx < 6 && bz < 6;
            int stairs = part == 2 && bz == 0 && bx == 2, pillar = part == 3 && (bx == 0 || bx == 5) && bz == 6;
            if (!(wall || roof || stairs || pillar)) continue;
            for (int layer = 0; layer < (part == 0 ? 2 : 1); layer++) {
                int dir = bx < 3 ? 0 : 2;
                count = compose(shape, n, part == 1 ? dir : 1, cells);
                int by = gy + (part == 1 ? 2 * 4 : part == 0 ? layer * 4 : 0);
                if (part == 1 && ((bz == 0 && 0) || 0)) continue;
                for (int i = 0; i < count; i++) cell_set(ox + bx * 4 + cells[i][0], by + cells[i][1], oz + bz * 4 + cells[i][2], BK(part == 1 ? M_BRICKS : part == 3 ? M_WOOD : part == 2 ? M_COBBLE : (bx + bz) & 1 ? M_PLANKS : M_SANDSTONE, cells[i][3]));
            }
        }
    }
}

/* a shaft dug into the ground in front of the player, to look at the underground */
static void demo_tunnel(void)
{
    int gx = (int)floorf(px_ * 4), gz = (int)floorf(pz_ * 4), gy = (int)floorf((py_ - WORLD_BOTTOM) * 4) - 2;
    float fx = -sinf(yaw), fz = -cosf(yaw);
    for (int t = 0; t < 70; t++) for (int w = -6; w <= 6; w++) for (int h = 0; h < 12; h++) {
        int x = gx + (int)(fx * t) - (int)(fz * w * 0.5f) , z = gz + (int)(fz * t) + (int)(fx * w * 0.5f), y = gy - t / 3 + h;
        cell_set(x, y, z, 0);
    }
    px_ += fx * 9; pz_ += fz * 9; py_ = WORLD_BOTTOM + (gy - 3 + 2) * 0.25f;
}

/* ---------------------------------------------------------------- drawing the hand, drops and the target */
static GLuint sprite_tex[NSPRITE];
static void sprites_init(void)
{
    glGenTextures(NSPRITE, sprite_tex);
    for (int t = 0; t < NSPRITE; t++) {
        glBindTexture(GL_TEXTURE_2D, sprite_tex[t]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, ncc_atlas + (NTEX * TEXELS * TEXELS + t * 256) * 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    }
}
static int sprite_of(int id) { return id == IT_STICK ? SP_STICK : id == IT_COAL ? SP_COAL : id == IT_INGOT ? SP_INGOT : id == IT_DIAMOND ? SP_DIAMOND : SP_TOOL0 + tool_kind(id) * 4 + tool_tier(id); }
static void tex_box(float x0, float y0, float z0, float x1, float y1, float z1, int m, float light)
{
    static const int sides[6] = {1, 1, 0, 2, 1, 1};
    static const float sh[6] = {0.8f, 0.7f, 1.0f, 0.5f, 0.75f, 0.65f};
    for (int f = 0; f < 6; f++) {
        glBindTexture(GL_TEXTURE_2D, tex_name[mat_tex[m][sides[f]]]);
        glBegin(GL_QUADS);
        float k = sh[f] * light;
        glColor3f(k, k, k);
        int a = f >> 1, pos = !(f & 1), ua = (a + 1) % 3, va = (a + 2) % 3;
        float lo[3] = {x0, y0, z0}, hi[3] = {x1, y1, z1};
        static const int cu[4] = {0, 1, 1, 0}, cv[4] = {0, 0, 1, 1};
        for (int i = 0; i < 4; i++) {
            int kk = pos ? i : (4 - i) & 3;
            float p[3];
            p[a] = pos ? hi[a] : lo[a]; p[ua] = cu[kk] ? hi[ua] : lo[ua]; p[va] = cv[kk] ? hi[va] : lo[va];
            glTexCoord2f(cu[kk], cv[kk]);
            glVertex3f(p[0], p[1], p[2]);
        }
        glEnd();
    }
}
static void draw_drops(void)
{
    glEnable(GL_TEXTURE_2D);
    for (int i = 0; i < MAXDROP; i++) {
        Drop *d = &drops[i];
        if (!d->n) continue;
        float dx = d->x - cam_x, dz = d->z - cam_z;
        if (dx * dx + dz * dz > 40 * 40) continue;
        float light = 1;
        glPushMatrix();
        glTranslatef(d->x, d->y + 0.18f + sinf(d->age * 2) * 0.03f, d->z);
        glRotatef(d->age * 80, 0, 1, 0);
        if (d->id < NMAT) tex_box(-0.12f, -0.12f, -0.12f, 0.12f, 0.12f, 0.12f, d->id, light);
        else {
            glBindTexture(GL_TEXTURE_2D, sprite_tex[sprite_of(d->id)]);
            glDisable(GL_CULL_FACE); glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f);
            glBegin(GL_QUADS); glColor3f(1, 1, 1);
            glTexCoord2f(0, 1); glVertex3f(-0.2f, -0.2f, 0); glTexCoord2f(1, 1); glVertex3f(0.2f, -0.2f, 0); glTexCoord2f(1, 0); glVertex3f(0.2f, 0.2f, 0); glTexCoord2f(0, 0); glVertex3f(-0.2f, 0.2f, 0);
            glEnd();
            glDisable(GL_ALPHA_TEST); glEnable(GL_CULL_FACE);
        }
        glPopMatrix();
    }
    glDisable(GL_TEXTURE_2D);
}
static void draw_wire(float x, float y, float z, float s, float r, float g, float b)
{
    static const int ed[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    float e = 0.004f;
    glBegin(GL_LINES);
    glColor3f(r, g, b);
    for (int k = 0; k < 12; k++) for (int p = 0; p < 2; p++) { int v = ed[k][p]; glVertex3f(x - e + (v & 1) * (s + 2 * e), y - e + (v >> 1 & 1) * (s + 2 * e), z - e + (v >> 2 & 1) * (s + 2 * e)); }
    glEnd();
}
static void draw_target(void)
{
    if (!target) return;
    glDisable(GL_TEXTURE_2D); glDepthMask(GL_FALSE);
    int n = size_cells, org[3];
    float s = n * 0.25f;
    org[0] = fdiv(hit_c[0], n) * n; org[1] = fdiv(hit_c[1], n) * n; org[2] = fdiv(hit_c[2], n) * n;
    draw_wire(org[0] * 0.25f, WORLD_BOTTOM + org[1] * 0.25f, org[2] * 0.25f, s, 0, 0, 0);
    place_origin(org);
    draw_wire(org[0] * 0.25f, WORLD_BOTTOM + org[1] * 0.25f, org[2] * 0.25f, s, 0.9f, 0.9f, 0.5f);
    glDepthMask(GL_TRUE);
}
static void draw_hand(void)
{
    Slot *s = &inv[sel];
    glClear(GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(60, (double)view_w / view_h, 0.05, 5);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_FOG); glEnable(GL_TEXTURE_2D);
    float swing = mine_need > 0 && lmb ? sinf(bob_t * 14) * 0.15f : 0;
    glPushMatrix();
    glTranslatef(0.38f, -0.32f + swing * 0.3f + sinf(step_t * 6.28f) * 0.008f, -0.6f);
    if (s->id == 0) {
        glRotatef(-20, 1, 0, 0); glRotatef(15, 0, 1, 0);
        glDisable(GL_TEXTURE_2D); glBegin(GL_QUADS);
        static const float hand[6][4][3] = {{{.08f, -.3f, -.1f}, {.08f, -.3f, .1f}, {.08f, .2f, .1f}, {.08f, .2f, -.1f}}, {{-.08f, -.3f, .1f}, {-.08f, -.3f, -.1f}, {-.08f, .2f, -.1f}, {-.08f, .2f, .1f}},
            {{-.08f, .2f, -.1f}, {.08f, .2f, -.1f}, {.08f, .2f, .1f}, {-.08f, .2f, .1f}}, {{-.08f, -.3f, -.1f}, {-.08f, -.3f, .1f}, {.08f, -.3f, .1f}, {.08f, -.3f, -.1f}},
            {{-.08f, -.3f, -.1f}, {.08f, -.3f, -.1f}, {.08f, .2f, -.1f}, {-.08f, .2f, -.1f}}, {{.08f, -.3f, .1f}, {-.08f, -.3f, .1f}, {-.08f, .2f, .1f}, {.08f, .2f, .1f}}};
        for (int f = 0; f < 6; f++) { float k = 0.55f + 0.08f * f; glColor3f(0.85f * k, 0.62f * k, 0.5f * k); for (int i = 0; i < 4; i++) glVertex3fv(hand[f][i]); }
        glEnd();
    } else if (s->id < NMAT) {
        glRotatef(25 - swing * 100, 1, 0, 0); glRotatef(30, 0, 1, 0);
        tex_box(-0.12f, -0.12f, -0.12f, 0.12f, 0.12f, 0.12f, s->id, 1);
    } else {
        glRotatef(-30 + swing * 120, 1, 0, 0); glRotatef(40, 0, 0, 1); glDisable(GL_CULL_FACE);
        glBindTexture(GL_TEXTURE_2D, sprite_tex[sprite_of(s->id)]);
        glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f);
        glBegin(GL_QUADS); glColor3f(1, 1, 1);
        glTexCoord2f(0, 1); glVertex3f(-0.18f, -0.18f, 0); glTexCoord2f(1, 1); glVertex3f(0.18f, -0.18f, 0); glTexCoord2f(1, 0); glVertex3f(0.18f, 0.18f, 0); glTexCoord2f(0, 0); glVertex3f(-0.18f, 0.18f, 0);
        glEnd();
        glDisable(GL_ALPHA_TEST); glEnable(GL_CULL_FACE);
    }
    glPopMatrix();
    glDisable(GL_TEXTURE_2D); glEnable(GL_FOG);
}

/* ---------------------------------------------------------------- 2D */
static void text(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { bgx_text_shadow(c, x, y, s, color, scale); }
static void text_center(BgxCanvas *c, int x, int y, const char *s, unsigned int color, int scale) { text(c, x - bgx_text_width(s, scale) / 2, y, s, color, scale); }
static int hit_box(int mx, int my, int x, int y, int w, int h) { return mx >= x && my >= y && mx < x + w && my < y + h; }
static unsigned int shade_px(unsigned int p, float k) { return ((unsigned int)((p >> 16 & 255) * k) << 16) | ((unsigned int)((p >> 8 & 255) * k) << 8) | (unsigned int)((p & 255) * k); }
static void draw_icon(BgxCanvas *c, int id, int x, int y, int sc)
{
    if (!id) return;
    if (id >= NMAT) { bgx_image(c, x, y, icons[NTEX + sprite_of(id) - 0], 16, 16, sc); return; }
    const unsigned int *top = icons[mat_tex[id][0]], *side = icons[mat_tex[id][1]];
    for (int j = 0; j < 16; j++) for (int i = 0; i < 16; i++) {
        float u = i - 7.5f, au = u < 0 ? -u : u;
        unsigned int p;
        if (au * 0.5f + fabsf(j - 4.0f) <= 4.0f) {
            int a = clampi((int)((u / 8 + (j - 4) / 4.0f) * 8 + 8), 0, 15), b = clampi((int)((-u / 8 + (j - 4) / 4.0f) * 8 + 8), 0, 15);
            p = top[b * 16 + a];
        } else if (j >= 4 + au * 0.5f && j < 12 + au * 0.5f) {
            p = shade_px(side[clampi((int)((j - 4 - au * 0.5f) * 2), 0, 15) * 16 + clampi((int)((u + 8)), 0, 15)], u < 0 ? 0.78f : 0.55f);
        } else continue;
        bgx_fill(c, x + i * sc, y + j * sc, sc, sc, p & 0xffffff);
    }
}
static void draw_slot_icon(BgxCanvas *c, const Slot *s, int x, int y, int size)
{
    if (!s->id) return;
    int sc = size >= 32 ? 2 : 1;
    draw_icon(c, s->id, x + (size - 16 * sc) / 2, y + (size - 16 * sc) / 2, sc);
    char t[8];
    if (s->n > 1) { msg(t, sizeof(t), "%d", s->n); text(c, x + size - bgx_text_width(t, 1) - 2, y + size - 14, t, 0xffffff, 1); }
    int md = tool_max(s->id);
    if (md && s->dur < md) { int w = (size - 4) * s->dur / md; bgx_fill(c, x + 2, y + size - 5, size - 4, 3, 0x202020); bgx_fill(c, x + 2, y + size - 5, w, 3, w > (size - 4) / 2 ? 0x40d040 : 0xe0c030); }
}
static void draw_bars(BgxCanvas *c, int x, int y)
{
    for (int i = 0; i < 10; i++) {   /* hearts, and hunger from the right */
        int hx = x + i * 9 * ui, hy = y;
        bgx_fill(c, hx, hy, 8 * ui, 7 * ui, 0x300808);
        if (health >= (i + 1) * 2) bgx_fill(c, hx + 1, hy + 1, 8 * ui - 2, 7 * ui - 2, 0xe02828);
        else if (health == i * 2 + 1) bgx_fill(c, hx + 1, hy + 1, 4 * ui - 1, 7 * ui - 2, 0xe02828);
    }
    int W = c->width, right = (W + 9 * 22 * ui) / 2 - 8 * ui;
    for (int i = 0; i < 10; i++) {
        int hx = right - i * 9 * ui;
        bgx_fill(c, hx, y, 8 * ui, 7 * ui, 0x302008);
        if (hunger >= (i + 1) * 2) bgx_fill(c, hx + 1, y + 1, 8 * ui - 2, 7 * ui - 2, 0xd89030);
        else if (hunger == i * 2 + 1) bgx_fill(c, hx + 1, y + 1, 4 * ui - 1, 7 * ui - 2, 0xd89030);
    }
}
static void draw_hud(BgxCanvas *c, int fps)
{
    int W = c->width, H = c->height, S = 22 * ui, x0 = (W - 9 * S) / 2, y0 = H - S - 6;
    char t[128];
    bgx_blend(c, x0 - 3, y0 - 3, 9 * S + 6, S + 6, 0x000000, 140);
    for (int i = 0; i < 9; i++) {
        bgx_frame(c, x0 + i * S, y0, S, S, 1, i == sel ? 0xffffff : 0x606060);
        if (i == sel) bgx_frame(c, x0 + i * S - 1, y0 - 1, S + 2, S + 2, 1, 0xffffff);
        draw_slot_icon(c, &inv[i], x0 + i * S, y0, S);
    }
    draw_bars(c, x0, y0 - 14 * ui);
    int cx = W / 2, cy = H / 2;
    bgx_fill(c, cx - 8, cy - 1, 16, 2, 0xffffff); bgx_fill(c, cx - 1, cy - 8, 2, 16, 0xffffff);
    if (mine_need > 0 && lmb) { int w = (int)(60 * ui * clampf(mine_t / mine_need, 0, 1)); bgx_fill(c, cx - 30 * ui, cy + 20, 60 * ui, 4, 0x202020); bgx_fill(c, cx - 30 * ui, cy + 20, w, 4, 0xe0e0e0); }
    if (target) { int m = BMAT(cell_get(hit_c[0], hit_c[1], hit_c[2])); text(c, cx - bgx_text_width(mat_name[m], 1) / 2, cy + 32, mat_name[m], 0xffffff, 1); }
    msg(t, sizeof(t), "Блок: %s, %s", size_cells == 4 ? "1 м" : size_cells == 2 ? "50 см" : "25 см", shape_names[shape_sel]);
    text(c, 6, H - 22, t, 0xe0e0e0, 1);
    if (inv[sel].id) { const char *nm = id_name(inv[sel].id); text(c, W / 2 - bgx_text_width(nm, 1) / 2, y0 - 32 * ui, nm, 0xe0e0e0, 1); }
    if (notice_t > 0) text(c, W / 2 - bgx_text_width(notice, 1) / 2, H / 4, notice, 0xffe080, 1);
    if (hurt_t > 0.4f) bgx_blend(c, 0, 0, W, H, 0xc00000, 80);
    float d = sun_light();
    if (d < 0.9f) bgx_blend(c, 0, 0, W, H, 0x04061a, (int)((1 - d) * 175));
    if (head_water) bgx_blend(c, 0, 0, W, H, 0x103060, 90);
    if (show_fps) {
        msg(t, sizeof(t), "fps %d  %dx%d  x %d y %d z %d", fps, view_w, view_h, (int)floorf(px_), (int)floorf(py_), (int)floorf(pz_));
        text(c, 6, 6, t, 0xffff80, 1);
        msg(t, sizeof(t), "секций %d  плиток %d  колонн %d  кадр %d мс", stat_secs, stat_tiles, col_count, fps ? 1000 / fps : 0);
        text(c, 6, 24, t, 0xffff80, 1);
    }
    if (dead) {
        bgx_blend(c, 0, 0, W, H, 0x500000, 150);
        text_center(c, W / 2, H / 3, "ВЫ ПОГИБЛИ", 0xff4040, 4 * ui);
        text_center(c, W / 2, H / 3 + 70 * ui, "Пробел или щелчок: возродиться", 0xe0e0e0, ui);
    }
}

/* ---------------------------------------------------------------- inventory screen */
static int slot_click(BgxCanvas *c, Slot *s, int x, int y, int size, int kind, int lclick, int rclick)
{
    int hover = hit_box(mouse_px, mouse_py, x, y, size, size), changed = 0;
    bgx_fill(c, x, y, size, size, hover ? 0x606a78 : 0x3a424e);
    bgx_frame(c, x, y, size, size, 1, 0x161a20);
    draw_slot_icon(c, s, x, y, size);
    if (!hover || (!lclick && !rclick)) return 0;
    sfx(SD_CLICK, 60);
    if (kind == 1 || kind == 2) {   /* take-only output: 1 crafting result, 2 furnace output */
        if (!s->id) return 0;
        if (held.id == 0 || (held.id == s->id && held.n + s->n <= max_stack(s->id))) { if (held.id == 0) held = *s; else held.n += s->n; if (kind == 2) { s->id = 0; s->n = 0; } return 2; }
        return 0;
    }
    if (kind == 3 && held.id && !smelt_of(held.id)) return 0;
    if (kind == 4 && held.id && fuel_of(held.id) <= 0) return 0;
    if (lclick) {
        if (held.id == 0) { held = *s; s->id = 0; s->n = 0; }
        else if (s->id == 0) { *s = held; held.id = 0; held.n = 0; }
        else if (s->id == held.id && max_stack(s->id) > 1) { int t = max_stack(s->id) - s->n; if (t > held.n) t = held.n; s->n += t; held.n -= t; if (!held.n) held.id = 0; }
        else { Slot t = *s; *s = held; held = t; }
        changed = 1;
    } else if (rclick) {
        if (held.id == 0 && s->id) { int h = (s->n + 1) / 2; held = *s; held.n = h; s->n -= h; if (!s->n) s->id = 0; }
        else if (held.id && (s->id == 0 || (s->id == held.id && s->n < max_stack(s->id) && max_stack(s->id) > 1))) {
            if (!s->id) { *s = held; s->n = 0; }
            s->n++; if (--held.n == 0) held.id = 0;
        }
        changed = 1;
    }
    return changed;
}
static void draw_inventory(BgxCanvas *c, int lclick, int rclick)
{
    int W = c->width, H = c->height, S = 34 * ui > 40 ? 40 : 34 * ui, P = S + 2, pw = 9 * P + 20, ph = 4 * P + 3 * P + 90;
    if (ph > H - 10) ph = H - 10;
    int x0 = (W - pw) / 2, y0 = (H - ph) / 2, gw = craft_mode == 1 ? 3 : 2, top = y0 + 26;
    bgx_blend(c, 0, 0, W, H, 0x000000, 140);
    bgx_fill(c, x0, y0, pw, ph, 0x2a303a);
    bgx_frame(c, x0, y0, pw, ph, 2, 0x8a94a4);
    text(c, x0 + 10, y0 + 6, craft_mode == 2 ? "Печь" : craft_mode == 1 ? "Верстак" : "Инвентарь", 0xffffff, 1);
    int gx = x0 + 20;
    if (craft_mode == 2) {
        slot_click(c, &fn_in, gx, top, S, 3, lclick, rclick);
        slot_click(c, &fn_fuel, gx, top + 2 * P, S, 4, lclick, rclick);
        slot_click(c, &fn_out, gx + 4 * P, top + P, S, 2, lclick, rclick);
        bgx_fill(c, gx + P + 4, top + P + S / 2 - 3, 2 * P, 6, 0x181c22);
        bgx_fill(c, gx + P + 4, top + P + S / 2 - 3, (int)(2 * P * fn_cook / 10), 6, 0xf0a030);
        if (fn_burn > 0) bgx_fill(c, gx + S / 2 - 4, top + P + 2, 8, 14, 0xff8020);
    } else {
        for (int y = 0; y < gw; y++) for (int x = 0; x < gw; x++) slot_click(c, &craft[y * gw + x], gx + x * P, top + y * P, S, 0, lclick, rclick);
        int out_n = 0, res = recipe_match(craft, gw, &out_n);
        Slot out = {res, out_n, tool_max(res)};
        bgx_fill(c, gx + gw * P + 8, top + P * gw / 2 - 2, 20, 4, 0x8a94a4);
        if (slot_click(c, &out, gx + gw * P + 40, top + (gw * P - S) / 2, S, 1, lclick, rclick) == 2) craft_take(craft, gw);
    }
    int iy = top + 3 * P + 20;
    text(c, x0 + 10, iy - 16, "Рюкзак", 0xc0c8d4, 1);
    for (int r = 0; r < 3; r++) for (int i = 0; i < 9; i++) slot_click(c, &inv[9 + r * 9 + i], x0 + 10 + i * P, iy + r * P, S, 0, lclick, rclick);
    for (int i = 0; i < 9; i++) slot_click(c, &inv[i], x0 + 10 + i * P, iy + 3 * P + 8, S, 0, lclick, rclick);
    if (held.id) draw_slot_icon(c, &held, mouse_px - S / 2, mouse_py - S / 2, S);
    bgx_cursor(c, mouse_px, mouse_py);
}
static int button(BgxCanvas *c, int x, int y, int w, int h, const char *label, int lclick)
{
    int hover = hit_box(mouse_px, mouse_py, x, y, w, h);
    bgx_fill(c, x, y, w, h, hover ? 0x5a6a80 : 0x3a4252);
    bgx_frame(c, x, y, w, h, 2, hover ? 0xffffff : 0x8a94a4);
    text_center(c, x + w / 2, y + (h - 16 * (ui > 1 ? 2 : 1)) / 2, label, 0xffffff, ui > 1 ? 2 : 1);
    return hover && lclick;
}
static int has_save;
static int menu_frame(BgxCanvas *c, int lclick, int in_game)
{
    int W = c->width, H = c->height, bw = 260 * ui, bh = 30 * ui, x = (W - bw) / 2, y = H / 3, r = 0;
    char t[48];
    if (!in_game) {
        for (int j = 0; j < H; j += 4) bgx_fill(c, 0, j, W, 4, 0x203040 + (((j / 4) % 3) * 0x020201) + (j * 24 / H) * 0x010100);
        text_center(c, W / 2, y - 70 * ui, "NOCUBECRAFT", 0xffe080, 4 * ui);
        text_center(c, W / 2, y - 24 * ui, "для Barnix", 0x80c0ff, 2 * ui);
        if (button(c, x, y, bw, bh, has_save ? "Продолжить" : "Новый мир", lclick)) r = has_save ? 1 : 2;
        if (button(c, x, y + bh + 8, bw, bh, "Новый мир", lclick)) r = 2;
        if (button(c, x, y + 2 * (bh + 8), bw, bh, "Выход", lclick)) r = 3;
    } else {
        bgx_blend(c, 0, 0, W, H, 0x000000, 160);
        text_center(c, W / 2, y - 40 * ui, "Пауза", 0xffffff, 3 * ui);
        if (button(c, x, y, bw, bh, "Вернуться в игру", lclick)) r = 1;
        msg(t, sizeof(t), "Дальность: %s", cfg_far ? "дальняя" : "ближняя");
        if (button(c, x, y + bh + 8, bw, bh, t, lclick)) { cfg_far = !cfg_far; vox_r = cfg_far ? 26.0f : 20.0f; view_far = cfg_far ? 220.0f : 150.0f; }
        msg(t, sizeof(t), "Угол обзора: %d", cfg_fov);
        if (button(c, x, y + 2 * (bh + 8), bw, bh, t, lclick)) cfg_fov = cfg_fov >= 100 ? 60 : cfg_fov + 10;
        msg(t, sizeof(t), "Чувствительность: %d", cfg_sens);
        if (button(c, x, y + 3 * (bh + 8), bw, bh, t, lclick)) cfg_sens = cfg_sens >= 10 ? 1 : cfg_sens + 1;
        if (button(c, x, y + 4 * (bh + 8), bw, bh, "Сохранить и выйти в меню", lclick)) r = 4;
    }
    bgx_cursor(c, mouse_px, mouse_py);
    return r;
}

/* ---------------------------------------------------------------- saving */
static char save_path[160];
static void save_locate(void)
{
#ifdef BREACH_HOST
    const char *p = getenv("NCC_SAVE");
    int n = 0;
    while (p && p[n] && n < 150) { save_path[n] = p[n]; n++; }
    save_path[n] = 0;
#else
    BarnixDirEntry entry; unsigned int cursor = 0;
    const char *user = barnix->current_user();
    int at = 0;
    const char *prefix = "/home/";
    while (*prefix) save_path[at++] = *prefix++;
    while (*user && at < 125) save_path[at++] = *user++;
    save_path[at] = 0;
    if (barnix->directory(save_path, &cursor, &entry) < 0) at = 0;
    const char *suffix = at ? "/.nocubecraft.sav" : "/nocubecraft.sav";
    while (*suffix && at < (int)sizeof(save_path) - 1) save_path[at++] = *suffix++;
    save_path[at] = 0;
#endif
}
typedef struct { unsigned int magic, seed; float px, py, pz, yaw, pitch, tod; int health, hunger, sel, edit_count; Slot inv[NSLOTS]; } SaveHead;
#define SAVE_MAGIC 0x3143434eU
#define EDIT_BYTES (12 + 8192)
static void world_save(void)
{
    if (!save_path[0]) return;
    static SaveHead head;
    head.magic = SAVE_MAGIC; head.seed = world_seed; head.px = px_; head.py = py_; head.pz = pz_; head.yaw = yaw; head.pitch = pitch; head.tod = tod;
    head.health = health; head.hunger = hunger; head.sel = sel; head.edit_count = edit_count;
    memcpy(head.inv, inv, sizeof(inv));
    unsigned int total = sizeof(head) + (unsigned int)edit_count * EDIT_BYTES;
    unsigned char *buf = bxgl_alloc(total);
    if (!buf) return;
    memcpy(buf, &head, sizeof(head));
    for (int i = 0; i < edit_count; i++) {
        unsigned char *p = buf + sizeof(head) + (unsigned int)i * EDIT_BYTES;
        memcpy(p, &edits[i].sx, 12); memcpy(p + 12, edits[i].cells, 8192);
    }
#ifdef BREACH_HOST
    int fd = open(save_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { if (write(fd, buf, total) < 0) {} close(fd); }
#else
    barnix->write(save_path, (const char *)buf, total);
#endif
    bxgl_free(buf);
}
static int world_load(void)
{
    static SaveHead head;
    if (!save_path[0]) return 0;
#ifdef BREACH_HOST
    int fd = open(save_path, O_RDONLY);
    if (fd < 0) return 0;
    if (read(fd, &head, sizeof(head)) != (int)sizeof(head) || head.magic != SAVE_MAGIC) { close(fd); return 0; }
#else
    if (barnix->size(save_path) < (int)sizeof(head)) return 0;
    if (barnix->read(save_path, 0, (char *)&head, sizeof(head)) != (int)sizeof(head) || head.magic != SAVE_MAGIC) return 0;
#endif
    noise_init(head.seed);
    G.valid = 0;
    for (int i = 0; i < head.edit_count && i < MAXEDIT; i++) {
        int hdr[3];
        blk *cells = bxgl_alloc(8192);
        if (!cells) break;
#ifdef BREACH_HOST
        if (read(fd, hdr, 12) != 12 || read(fd, cells, 8192) != 8192) { bxgl_free(cells); break; }
#else
        unsigned int off = sizeof(head) + (unsigned int)i * EDIT_BYTES;
        if (barnix->read(save_path, off, (char *)hdr, 12) != 12 || barnix->read(save_path, off + 12, (char *)cells, 8192) != 8192) { bxgl_free(cells); break; }
#endif
        edit_add(hdr[0], hdr[1], hdr[2], cells);
    }
#ifdef BREACH_HOST
    close(fd);
#endif
    px_ = head.px; py_ = head.py; pz_ = head.pz; yaw = head.yaw; pitch = head.pitch; tod = head.tod; health = head.health; hunger = head.hunger; sel = head.sel;
    memcpy(inv, head.inv, sizeof(inv));
    return 1;
}
static void world_reset(unsigned int seed)
{
    for (int i = 0; i < NCOLP; i++) if (colpool[i].used) col_free(&colpool[i]);
    for (int i = 0; i < edit_count; i++) bxgl_free(edits[i].cells);
    memset(edits, 0, sizeof(edits)); memset(edit_hash, 0, sizeof(edit_hash)); edit_count = 0;
    memset(&fn_in, 0, sizeof(fn_in)); memset(&fn_fuel, 0, sizeof(fn_fuel)); memset(&fn_out, 0, sizeof(fn_out)); fn_burn = fn_cook = 0;
    memset(inv, 0, sizeof(inv)); memset(&held, 0, sizeof(held)); memset(craft, 0, sizeof(craft)); memset(drops, 0, sizeof(drops));
    noise_init(seed); G.valid = 0;
    health = 20; hunger = 20; dead = 0; tod = 0.3f; sel = 0;
}
static void new_game(unsigned int seed)
{
    world_reset(seed);
    spawn_player();
    add_item(M_WOOD, 16, 0); add_item(M_CTABLE, 1, 0);
}
static void load_area(void)   /* everything near the player generated and meshed before play starts */
{
    cam_x = px_; cam_y = py_ + 1.6f; cam_z = pz_;
    for (int i = 0; i < 400 && !world_ready(); i++) world_update(40, 400);
}

/* ---------------------------------------------------------------- the main loop */
static int nc_open(int target_w)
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
    uint32_t buffers = (uint32_t)w * h * 8;
    if (!memory || bytes < buffers + (48U << 20)) return -1;
    unsigned int *color = (unsigned int *)memory;
    float *depth = (float *)(memory + (uint32_t)w * h * 4);
    if (bxgl_context(color, depth, w, h, memory + buffers, bytes - buffers)) return -1;
    return bgx_open(bxgl_canvas(), color, w, h);
}
#ifdef BREACH_HOST
static double now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }
#endif

int main(int argc, const char *const *argv)
{
    int target_w = 800, max_frames = 0, auto_play = 0, still = 0, opt_tod = -1, opt_x = 0, opt_z = 0, opt_yaw = 0, opt_pitch = -15, has_pos = 0, opt_up = 3, demo = 0, save_at_end = 0, load_first = 0;
    for (int i = 1; i < argc; i++) {
        if (same(argv[i], "low")) target_w = 560;
        else if (same(argv[i], "mid")) target_w = 800;
        else if (same(argv[i], "high")) target_w = 1024;
        else if (same(argv[i], "far")) cfg_far = 1;
        else if (same(argv[i], "near")) cfg_far = 0;
        else if (same(argv[i], "auto")) auto_play = 1;
        else if (starts(argv[i], "frames=")) max_frames = number(argv[i] + 7);
        else if (same(argv[i], "still")) still = 1;
        else if (same(argv[i], "demo")) demo = 1;
        else if (same(argv[i], "tunnel")) demo = 2;
        else if (same(argv[i], "save")) save_at_end = 1;
        else if (same(argv[i], "load")) load_first = 1;
        else if (starts(argv[i], "tod=")) opt_tod = number(argv[i] + 4);
        else if (starts(argv[i], "x=")) { opt_x = signed_number(argv[i] + 2); has_pos = 1; }
        else if (starts(argv[i], "z=")) { opt_z = signed_number(argv[i] + 2); has_pos = 1; }
        else if (starts(argv[i], "up=")) opt_up = signed_number(argv[i] + 3);
        else if (starts(argv[i], "yaw=")) opt_yaw = signed_number(argv[i] + 4);
        else if (starts(argv[i], "pitch=")) opt_pitch = signed_number(argv[i] + 6);
        else return fail("nocubecraft [low|mid|high] [far|near]");
    }
    vox_r = cfg_far ? 26.0f : 20.0f; view_far = cfg_far ? 220.0f : 150.0f;
    if (nc_open(target_w)) return fail("nocubecraft: this display has no graphics mode or not enough memory");
    BgxCanvas *screen = bxgl_canvas();
    view_w = bxgl_width(); view_h = bxgl_height();
    ui = view_h >= 700 ? 2 : 1;
    colpool = bxgl_alloc(sizeof(Col) * NCOLP);
    qv = bxgl_alloc(sizeof(Vert) * 4 * MAXQ); sq = bxgl_alloc(sizeof(Vert) * 4 * MAXQ); tv = bxgl_alloc(sizeof(Vert) * 3 * MAXT); st = bxgl_alloc(sizeof(Vert) * 3 * MAXT);
    qtex = bxgl_alloc(MAXQ); ttex = bxgl_alloc(MAXT);
    if (!colpool || !qv || !sq || !tv || !st || !qtex || !ttex) return fail("nocubecraft: not enough memory");
    shapes_init(); lists_init(); textures_init(); sprites_init(); snd_init(); save_locate();
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_FOG); glFogi(GL_FOG_MODE, GL_LINEAR);
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glViewport(0, 0, view_w, view_h);
    mouse_px = view_w / 2; mouse_py = view_h / 2;
#ifndef BREACH_HOST
    has_save = barnix->size(save_path) >= (int)sizeof(SaveHead);
#else
    { int fd = save_path[0] ? open(save_path, O_RDONLY) : -1; has_save = fd >= 0; if (fd >= 0) close(fd); }
#endif
    noise_init(1337);
    if (auto_play) {
        state = PLAY;
        if (load_first && world_load()) { for (int i = 0; i < NCOLP; i++) if (colpool[i].used) col_free(&colpool[i]); }
        else new_game(1337);
        if (has_pos) { px_ = opt_x + 0.5f; pz_ = opt_z + 0.5f; py_ = terrain_h(px_, pz_) + opt_up; }
        if (opt_tod >= 0) tod = opt_tod / 100.0f;
        yaw = opt_yaw * PI_F / 180; pitch = opt_pitch * PI_F / 180;
        load_area();
        if (demo == 2) demo_tunnel();
        if (demo == 1) demo_house();
        if (demo) { for (int i = 0; i < 20; i++) world_update(10, 400); }
    }
    unsigned int last = bgx_millis();
    int frame = 0, fps = 0, fps_frames = 0, stuck_frames = 0;
    float stuck_x = 0, stuck_z = 0;
    unsigned int fps_start = last;
#ifdef BREACH_HOST
    const int bench_from = 60;
    double bench_t0 = 0, t_upd = 0, t_draw = 0, t_hud = 0;
#endif
    for (;;) {
        unsigned int now = bgx_millis();
        float dt = (now - last) * 0.001f;
        last = now;
        if (dt > 0.25f) dt = 0.25f;
        if (dt < 0.0005f) dt = 0.0005f;
        if (auto_play) dt = 1.0f / 30;   /* the same walk on every machine */
        memset(key_hit, 0, sizeof(key_hit));
        BgxEvent e;
        while (bgx_poll(&e)) if (e.type == BGX_PRESS && !e.repeat) key_hit[e.code] = 1;
        for (int i = 0; i < 256; i++) key_down[i] = (unsigned char)bgx_key_held(i);
        BgxMouse m;
        bgx_mouse(&m);
        int lclick = (m.pressed & 1) != 0, rclick = (m.pressed & 2) != 0;
        lmb = (m.buttons & 1) != 0; rmb = (m.buttons & 2) != 0; lmb_hit = lclick; rmb_hit = rclick; wheel_d = m.wheel;
        mouse_dx = m.dx; mouse_dy = m.dy;
        mouse_px = clampi(mouse_px + m.dx, 0, view_w - 1); mouse_py = clampi(mouse_py + m.dy, 0, view_h - 1);
        if (key_hit[BGX_KEY_F3]) show_fps = !show_fps;
        if (notice_t > 0) notice_t -= dt;
        fps_frames++;
        if (now - fps_start >= 1000) { fps = fps_frames * 1000 / (int)(now - fps_start); fps_frames = 0; fps_start = now; }
        if (state == TITLE) {
            glClearColor(0.1f, 0.1f, 0.15f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glFinish();
            int r = menu_frame(screen, lclick, 0);
            if (key_hit[BGX_KEY_ENTER]) r = has_save ? 1 : 2;
            if (r == 1 || r == 2) {
                if (r == 1 && has_save && world_load()) { for (int i = 0; i < NCOLP; i++) if (colpool[i].used) col_free(&colpool[i]); }
                else new_game((unsigned int)(now & 0xffff) + 1);
                state = PLAY; paused_menu = 0; inv_open = 0;
                load_area();
                last = bgx_millis();
            } else if (r == 3 || key_hit[BGX_KEY_ESC]) break;
        } else {
            if (key_hit[BGX_KEY_ESC]) { if (inv_open) inv_close(); else paused_menu = !paused_menu; }
            if (key_hit[BGX_KEY_E] && !paused_menu && !dead) { if (inv_open) inv_close(); else { inv_open = 1; craft_mode = 0; } }
            if (!inv_open && !paused_menu) {
                for (int i = 0; i < 9; i++) if (key_hit[BGX_KEY_1 + i]) sel = i;
                if (wheel_d) sel = (sel + 9 + (wheel_d > 0 ? 1 : -1)) % 9;
                if (key_hit[BGX_KEY_R]) size_cells = size_cells == 4 ? 2 : size_cells == 2 ? 1 : 4;
                if (key_hit[BGX_KEY_F]) shape_sel = (shape_sel + 1) % 6;
                yaw -= mouse_dx * 0.0022f * cfg_sens / 5.0f;
                pitch = clampf(pitch - mouse_dy * 0.0022f * cfg_sens / 5.0f, -1.55f, 1.55f);
            }
#ifdef BREACH_HOST
            double t0 = now_ms();
#endif
            if (!paused_menu) {
                tod += dt / 600.0f; if (tod >= 1) tod -= 1;
                if (auto_play && !still) {   /* walk and look around; jump, and turn away from walls; now and then dig and build */
                    key_down[BGX_KEY_W] = 1;
                    if ((frame / 70) % 3 == 2 || in_water) key_down[BGX_KEY_SPACE] = 1;
                    if (in_water && frame % 45 == 0) yaw += 2.2f;
                    yaw += dt * 0.12f * ((frame / 150) % 2 ? -1 : 1);
                    if (frame % 60 == 0) { float dx = px_ - stuck_x, dz = pz_ - stuck_z; stuck_frames = dx * dx + dz * dz < 1.0f ? stuck_frames + 1 : 0; stuck_x = px_; stuck_z = pz_; if (stuck_frames > 1) { yaw += 1.6f; stuck_frames = 0; } }
                }
                int steps = (int)(dt / 0.04f) + 1;
                for (int st_ = 0; st_ < steps; st_++) player_update(dt / steps);
                drops_update(dt); furnace_update(dt);
                pick_block();
                if (!inv_open && !dead) {
                    int al = lmb, ar = rclick;
                    if (auto_play && !still) { if (frame % 240 > 100 && frame % 240 < 160) al = 1; if (frame % 240 == 200) ar = 1; if (frame == 30) add_item(M_STONE, 50, 0); if (frame % 240 == 230) pitch = -0.25f; }
                    if (auto_play && !still && frame % 240 == 199) { pitch = -0.8f; for (int i = 0; i < NSLOTS; i++) if (inv[i].id == M_STONE) { sel = i < 9 ? i : 0; if (i >= 9) inv[0] = inv[i]; } }
                    if (al && target) {
                        int cells, org[3];
                        float need = dig_time_for(&cells, org);
                        if (mine_key[0] != org[0] || mine_key[1] != org[1] || mine_key[2] != org[2] || mine_key[3] != size_cells) { mine_key[0] = org[0]; mine_key[1] = org[1]; mine_key[2] = org[2]; mine_key[3] = size_cells; mine_t = 0; }
                        mine_need = cells ? (need < 0.05f ? 0.05f : need) : 0;
                        if (cells) {
                            mine_t += dt;
                            if (mine_t >= mine_need) { dig_region(org); mine_key[0] = -9999; mine_t = 0; }
                        }
                    } else { mine_t = 0; mine_need = 0; mine_key[0] = -9999; }
                    if (ar) use_block();
                }
            }
            world_update(frame < 3 ? 40 : 2, frame < 3 ? 400 : 10);
#ifdef BREACH_HOST
            t_upd += now_ms() - t0; t0 = now_ms();
#endif
            /* ---- drawing ---- */
            float zen[3], hor[3];
            sky_colors(zen, hor);
            if (head_water) { hor[0] = 0.05f; hor[1] = 0.2f; hor[2] = 0.35f; }
            glClearColor(hor[0], hor[1], hor[2], 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            GLfloat fc[4] = {hor[0], hor[1], hor[2], 1};
            glFogfv(GL_FOG_COLOR, fc); glFogf(GL_FOG_START, head_water ? 2.0f : view_far * 0.55f); glFogf(GL_FOG_END, head_water ? 22.0f : view_far);
            glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(cfg_fov, (double)view_w / view_h, 0.1, 420);
            glMatrixMode(GL_MODELVIEW); glLoadIdentity();
            glRotatef(-pitch * 57.2958f, 1, 0, 0); glRotatef(-yaw * 57.2958f, 0, 1, 0); glTranslatef(-cam_x, -cam_y, -cam_z);
            frustum_set(cam_x, cam_y, cam_z, yaw, pitch, cfg_fov * PI_F / 180, (float)view_w / view_h);
            frame_no = frame; builds_left = frame < 3 ? 80 : 3;
            draw_terrain(0);
            draw_drops();
            draw_sky();
            draw_target();
            if (!dead) draw_hand();
            glFinish();
#ifdef BREACH_HOST
            t_draw += now_ms() - t0; t0 = now_ms();
#endif
            if (inv_open) draw_inventory(screen, lclick, rclick);
            else draw_hud(screen, fps);
            if (paused_menu) {
                int r = menu_frame(screen, lclick, 1);
                if (r == 1) paused_menu = 0;
                else if (r == 4) { world_save(); state = TITLE; paused_menu = 0; has_save = save_path[0] != 0; }
            }
#ifdef BREACH_HOST
            t_hud += now_ms() - t0;
#endif
        }
        bxgl_swap();
        frame++;
#ifdef BREACH_HOST
        if (frame == bench_from) { bench_t0 = now_ms(); t_upd = t_draw = t_hud = 0; prof_gen = prof_mesh = 0; prof_secs = prof_rows = 0; }
#endif
        if (max_frames && frame >= max_frames) break;
    }
    if (state == PLAY && (!auto_play || save_at_end)) world_save();
#if defined(BREACH_HOST) && defined(NCC_DUMP)
    for (int i = 0; i < nvis && i < 60; i++) { char u[160]; msg(u, sizeof(u), "vis %d: y %d cube %d shaped %d dist %d\n", i, (int)vis[i].y, vis[i].s->tri_cube, vis[i].s->tri_shape, (int)sqrtf((vis[i].x - cam_x) * (vis[i].x - cam_x) + (vis[i].z - cam_z) * (vis[i].z - cam_z))); if (write(2, u, strlen(u)) < 0) {} }
#endif
#ifdef BREACH_HOST
    {
        double ms = now_ms() - bench_t0;
        int n = frame - bench_from;
        char t[300];
        msg(t, sizeof(t), "ncc: visible tris per frame: cube %d shaped %d (incl. loading)\n", stat_tri_cube_sum / (stat_frames ? stat_frames : 1), stat_tri_shape_sum / (stat_frames ? stat_frames : 1));
        if (write(2, t, strlen(t)) < 0) {}
        msg(t, sizeof(t), "ncc: built %d sections: cube quads %d shaped quads %d shaped tris %d\n", (int)stat_builds, (int)stat_q_cube, (int)stat_q_shape, (int)stat_t_shape);
        if (write(2, t, strlen(t)) < 0) {}
        msg(t, sizeof(t), "ncc: gen %d us/frame, mesh %d us/frame, sections meshed %d, rows %d\n", (int)(prof_gen * 1000 / n), (int)(prof_mesh * 1000 / n), prof_secs, prof_rows);
        if (write(2, t, strlen(t)) < 0) {}
        if (n > 0) {
            msg(t, sizeof(t), "ncc: %dx%d frames %d avg %d us (%d fps); update %d draw %d hud %d us; cols %d secs %d tiles %d edits %d\n", view_w, view_h, n, (int)(ms * 1000 / n), (int)(n * 1000.0 / ms),
                (int)(t_upd * 1000 / n), (int)(t_draw * 1000 / n), (int)(t_hud * 1000 / n), col_count, stat_secs, stat_tiles, edit_count);
            if (write(2, t, strlen(t)) < 0) {}
        }
        msg(t, sizeof(t), "nocubecraft: x %d y %d z %d health %d hunger %d hotbar %d edits %d\n", (int)floorf(px_), (int)floorf(py_), (int)floorf(pz_), health, hunger, inv[0].id, edit_count);
        if (write(2, t, strlen(t)) < 0) {}
    }
#else
    bxgl_close();
    barnix->clear();
    if (max_frames) { char t[96]; msg(t, sizeof(t), "nocubecraft: %d frames, %d fps at %dx%d", frame, fps, view_w, view_h); barnix->println(15, t); }
#endif
    return 0;
}
