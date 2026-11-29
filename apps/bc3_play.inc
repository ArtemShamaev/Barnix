/* Barnocraft 3D for Barnix: the player, interaction, screens and the main loop. Included by barnocraft3.c. */

static unsigned char key_down[256], key_hit[256];
static int lmb, rmb, lmb_hit, rmb_hit, wheel_d, mouse_dx, mouse_dy;
static float hit_cool, notice_t;
static char notice[80];
static void say(const char *t, float life) { int n = 0; while (t[n] && n < 78) { notice[n] = t[n]; n++; } notice[n] = 0; notice_t = life; }

static float mine_time_for(int b, const Slot *tool, int *drops)
{
    int cls = blk_class[b], need = blk_req[b];
    float t = blk_hard[b] / 10.0f;
    int tc = tool_class_of(tool->id), tier = tc ? tool_tier_of(tool->id) : -1;
    float speed = 1.0f;
    *drops = 1;
    if (tc && tc == cls) speed = (float)tier_speed[tier];
    if (need && !(tc == 1 && tier + 1 >= need)) { *drops = 0; t *= 2.5f; }
    return t / speed + 0.05f;
}
static int mob_under_crosshair(float *best_t)
{
    float dx = -sinf(yaw) * cosf(pitch), dy = sinf(pitch), dz = -cosf(yaw) * cosf(pitch);
    int found = -1;
    *best_t = 3.2f;
    for (int i = 0; i < MAXMOB; i++) {
        Mob *m = &mobs[i];
        if (!m->alive) continue;
        float cx = m->x - cam_x, cy = m->y + 0.8f - cam_y, cz = m->z - cam_z;
        float t = cx * dx + cy * dy + cz * dz;
        if (t < 0 || t > *best_t) continue;
        float ex = cx - dx * t, ey = cy - dy * t, ez = cz - dz * t;
        if (ex * ex + ey * ey + ez * ez < 0.45f * 0.45f + 0.2f) { *best_t = t; found = i; }
    }
    return found;
}
static void mob_hit(int i)
{
    Mob *m = &mobs[i];
    Slot *tool = &inv[sel];
    int dmg = tool_class_of(tool->id) ? tool_dmg[tool->id - TOOL0] : 1;
    m->hp -= dmg; m->hurt = 0.4f;
    float dx = m->x - px_, dz = m->z - pz_, d = sqrtf(dx * dx + dz * dz) + 0.01f;
    m->x += dx / d * 0.6f; m->z += dz / d * 0.6f; m->ai = 0;
    sfx(SD_HIT, 180);
    if (tool_class_of(tool->id) && --tool->dur <= 0) { tool->id = 0; tool->n = 0; sfx(SD_BREAK, 140); }
    if (m->hp <= 0) {
        m->alive = 0;
        if (m->type == PIG) add_item(RAWMEAT, 1 + (int)(rnd() % 2), 0);
        else if (m->type == SHEEP) { add_item(m->color ? WOOL0 + m->color : WOOL0, 1, 0); add_item(RAWMUTTON, 1, 0); }
        else if (rnd() % 3 == 0) add_item(STICK, 1, 0);
        sfx(SD_PICK, 150);
    }
}
static void break_block(int x, int y, int z, int drops)
{
    int b = get_block(x, y, z);
    if (b == FURNACE || b == FURNACE_ON) {
        int fi = furnace_at(x, y, z, 0);
        if (fi >= 0) {
            Furnace *f = &furnaces[fi];
            if (f->in_id) add_item(f->in_id, f->in_n, 0);
            if (f->fuel_id) add_item(f->fuel_id, f->fuel_n, 0);
            if (f->out_id) add_item(f->out_id, f->out_n, 0);
            furnaces[fi] = furnaces[--furnace_count];
        }
    }
    set_block(x, y, z, AIR);
    if (drops) { int d = block_drop(b); if (d) add_item(d, 1, 0); }
    sfx(SD_BREAK, 150);
    /* a flower or torch on top falls with the block below */
    int up = get_block(x, y + 1, z);
    if (up == TORCH || (up >= FLOWER0 && up < FLOWER0 + 4)) break_block(x, y + 1, z, 1);
}
static void use_item_or_block(void)
{
    Slot *s = &inv[sel];
    if (target) {
        int b = get_block(hit_b[0], hit_b[1], hit_b[2]);
        if (b == CTABLE) { craft_mode = 1; inv_open = 1; memset(craft, 0, sizeof(craft)); return; }
        if (b == FURNACE || b == FURNACE_ON) { cur_furnace = furnace_at(hit_b[0], hit_b[1], hit_b[2], 1); craft_mode = 2; inv_open = 1; return; }
        if (b >= BED0 && b < BED0 + 5) {
            spawn_x = px_; spawn_z = pz_; spawn_y = py_;
            if (daylight() < 0.45f) { tod = 0.3f; say("You slept until morning", 3); } else say("Spawn point set", 2);
            return;
        }
    }
    if (s->id == RAWMEAT || s->id == COOKMEAT || s->id == RAWMUTTON || s->id == COOKMUTTON) {
        if (health < 20) { health += (s->id == COOKMEAT || s->id == COOKMUTTON) ? 8 : 3; if (health > 20) health = 20; s->n--; if (!s->n) s->id = 0; sfx(SD_EAT, 160); }
        return;
    }
    if (!target || s->id == 0 || s->id >= 64) return;
    int x = prev_b[0], y = prev_b[1], z = prev_b[2];
    if (get_block(x, y, z) != AIR && get_block(x, y, z) != WATER) return;
    if (y < 1 || y >= WY) return;
    int old = get_block(x, y, z);
    set_raw(x, y, z, s->id);
    if (is_solid(s->id) && box_hits(px_, py_, pz_)) { set_raw(x, y, z, old); return; }
    set_raw(x, y, z, old);
    set_block(x, y, z, s->id);
    if (s->id == FURNACE) furnace_at(x, y, z, 1);
    if (!creative && --s->n <= 0) { s->id = 0; s->n = 0; }
    sfx(SD_PLACE, 150);
}

static void player_update(float dt)
{
    if (dead) { if (key_hit[0x39] || lmb_hit) { health = 20; dead = 0; px_ = spawn_x; py_ = spawn_y + 0.5f; pz_ = spawn_z; vx_ = vy_ = vz_ = 0; } return; }
    int blocked_ui = inv_open || paused_menu;
    float fwd = (!blocked_ui && key_down[0x11] ? 1.0f : 0) - (!blocked_ui && key_down[0x1f] ? 1.0f : 0), side = (!blocked_ui && key_down[0x20] ? 1.0f : 0) - (!blocked_ui && key_down[0x1e] ? 1.0f : 0);
    float l = sqrtf(fwd * fwd + side * side);
    if (l > 1) { fwd /= l; side /= l; }
    float speed = (key_down[BGX_KEY_SHIFT] ? 6.0f : 4.3f) * (in_water ? 0.6f : 1.0f);
    float tx = (-sinf(yaw) * fwd + cosf(yaw) * side) * speed, tz = (-cosf(yaw) * fwd - sinf(yaw) * side) * speed;
    float k = clampf(dt * (on_ground ? 14.0f : 3.0f), 0, 1);
    vx_ += (tx - vx_) * k; vz_ += (tz - vz_) * k;
    in_water = get_block((int)floorf(px_), (int)floorf(py_ + 0.6f), (int)floorf(pz_)) == WATER;
    if (in_water) { vy_ -= 6 * dt; vy_ *= 0.92f; if (!blocked_ui && key_down[0x39]) vy_ = 3.2f; }
    else vy_ -= 32 * dt;
    if (!in_water && on_ground && !blocked_ui && key_down[0x39]) { vy_ = 9.0f; on_ground = 0; }
    if (vy_ < -40) vy_ = -40;
    /* move per axis */
    float nx = px_ + vx_ * dt;
    if (!box_hits(nx, py_, pz_)) px_ = nx; else if (!box_hits(nx, py_ + 1.01f, pz_) && on_ground && !box_hits(nx, py_ + 0.5f, pz_) == 0) { py_ += 1.0f; px_ = nx; } else vx_ = 0;
    float nz = pz_ + vz_ * dt;
    if (!box_hits(px_, py_, nz)) pz_ = nz; else vz_ = 0;
    float ny = py_ + vy_ * dt;
    if (!box_hits(px_, ny, pz_)) { py_ = ny; on_ground = 0; }
    else {
        if (vy_ < 0) {
            on_ground = 1;
            if (vy_ < -14) { int dmg = (int)((-vy_ - 13) * 0.6f); if (dmg > 0) hurt_player(dmg, 0, 0); }
            py_ = floorf(ny) + 1.0f + 0.001f;
            while (box_hits(px_, py_, pz_) && py_ < WY + 2) py_ += 1.0f;
        }
        vy_ = 0;
    }
    if (py_ < -10) { hurt_player(20, 0, 0); }
    px_ = clampf(px_, 0.4f, WX - 0.4f); pz_ = clampf(pz_, 0.4f, WZ - 0.4f);
    if (hurt_t > 0) hurt_t -= dt;
    float hspeed = sqrtf(vx_ * vx_ + vz_ * vz_);
    if (on_ground && hspeed > 1) { step_t += dt * hspeed * 0.55f; if (step_t > 1.0f) { step_t -= 1.0f; sfx(SD_STEP, 70); } }
    bob_t += dt;
    cam_x = px_; cam_y = py_ + 1.62f; cam_z = pz_;
}

/* ---------------------------------------------------------------- inventory screens */
static int slot_click(BgxCanvas *c, Slot *s, int x, int y, int size, int kind, int lclick, int rclick)
{
    int hover = hit_box(mouse_px, mouse_py, x, y, size, size), changed = 0;
    bgx_fill(c, x, y, size, size, hover ? 0x606a78 : 0x3a424e);
    bgx_frame(c, x, y, size, size, 1, 0x161a20);
    draw_slot_icon(c, s, x, y, size);
    if (!hover || (!lclick && !rclick)) return 0;
    sfx(SD_CLICK, 60);
    if (kind == 1 || kind == 2) {   /* take-only output */
        if (!s->id) return 0;
        if (held.id == 0 || (held.id == s->id && held.n + s->n <= max_stack(s->id))) {
            if (held.id == 0) { held = *s; } else held.n += s->n;
            if (kind == 2) { s->id = 0; s->n = 0; }
            return 2;
        }
        return 0;
    }
    if (kind == 3 && held.id && !smelt_result(held.id) && !fuel_time(held.id)) return 0;   /* furnace input accepts smeltables and fuel */
    if (kind == 4 && held.id && !fuel_time(held.id)) return 0;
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
    int W = c->width, H = c->height, S = 34 * ui > 40 ? 40 : 34 * ui, P = S + 2;
    int pw = 9 * P + 20, ph = 330 * ui / 2 + 40;
    if (ph > H - 20) ph = H - 20;
    int x0 = (W - pw) / 2, y0 = (H - ph) / 2;
    bgx_blend(c, 0, 0, W, H, 0x000000, 140);
    bgx_fill(c, x0, y0, pw, ph, 0x2a303a);
    bgx_frame(c, x0, y0, pw, ph, 2, 0x8a94a4);
    text(c, x0 + 10, y0 + 6, craft_mode == 2 ? "Furnace" : craft_mode == 1 ? "Crafting table" : "Inventory", 0xffffff, 1);
    int gw = craft_mode == 1 ? 3 : 2;
    int top = y0 + 26;
    if (craft_mode == 2) {
        Furnace *f = cur_furnace >= 0 ? &furnaces[cur_furnace] : 0;
        if (f) {
            slot_click(c, (Slot *)&f->in_id, 0, 0, 0, 9, 0, 0);
        }
    }
    if (craft_mode == 2 && cur_furnace >= 0) {
        Furnace *f = &furnaces[cur_furnace];
        Slot in = {f->in_id, f->in_n, 0}, fuel = {f->fuel_id, f->fuel_n, 0}, out = {f->out_id, f->out_n, 0};
        int fx = x0 + pw / 2 - P * 2;
        int a = slot_click(c, &in, fx, top, S, 3, lclick, rclick);
        int b2 = slot_click(c, &fuel, fx, top + P * 2, S, 4, lclick, rclick);
        int o = slot_click(c, &out, fx + P * 3, top + P, S, 2, lclick, rclick);
        (void)a; (void)b2;
        f->in_id = in.id; f->in_n = in.n; f->fuel_id = fuel.id; f->fuel_n = fuel.n;
        if (o == 2) { f->out_id = out.id; f->out_n = out.n; if (held.id == f->out_id) f->out_n = 0, f->out_id = 0; }
        else { f->out_id = out.id; f->out_n = out.n; }
        bgx_fill(c, fx + P * 3 - 24, top + P + S / 2 - 3, 22, 6, 0x181c22);
        bgx_fill(c, fx + P * 3 - 24, top + P + S / 2 - 3, (int)(22 * f->cook / 10.0f), 6, 0xf0a030);
        if (f->burn > 0) bgx_fill(c, fx + S / 2 - 4, top + P + 2, 8, 14, 0xff8020);
    } else {
        int gx = x0 + 20;
        for (int y = 0; y < gw; y++) for (int x = 0; x < gw; x++) slot_click(c, &craft[y * gw + x], gx + x * P, top + y * P, S, 0, lclick, rclick);
        int out_n = 0, res = recipe_match(craft, gw, &out_n);
        Slot out = {res, out_n, res >= TOOL0 && res < TOOL0 + 12 ? tool_max_dur(res) : 0};
        int ox = gx + gw * P + 40;
        bgx_fill(c, gx + gw * P + 8, top + P * gw / 2 - 2, 20, 4, 0x8a94a4);
        int took = slot_click(c, &out, ox, top + (gw * P - S) / 2, S, 1, lclick, rclick);
        if (took == 2) craft_take(craft, gw);
    }
    int iy = top + 3 * P + 12;
    if (craft_mode == 1) iy = top + 3 * P + 12;
    text(c, x0 + 10, iy - 16, "Backpack", 0xc0c8d4, 1);
    for (int r = 0; r < 3; r++) for (int i = 0; i < 9; i++) slot_click(c, &inv[9 + r * 9 + i], x0 + 10 + i * P, iy + r * P, S, 0, lclick, rclick);
    for (int i = 0; i < 9; i++) slot_click(c, &inv[i], x0 + 10 + i * P, iy + 3 * P + 8, S, 0, lclick, rclick);
    if (held.id) { draw_slot_icon(c, &held, mouse_px - S / 2, mouse_py - S / 2, S); }
    else {   /* the name of the slot under the cursor */
    }
    bgx_cursor(c, mouse_px, mouse_py);
}

static void draw_hud(BgxCanvas *c, int fps)
{
    int W = c->width, H = c->height, S = 22 * ui, x0 = (W - 9 * S) / 2, y0 = H - S - 6;
    char t[96];
    bgx_blend(c, x0 - 3, y0 - 3, 9 * S + 6, S + 6, 0x000000, 140);
    for (int i = 0; i < 9; i++) {
        bgx_frame(c, x0 + i * S, y0, S, S, 1, i == sel ? 0xffffff : 0x606060);
        if (i == sel) bgx_frame(c, x0 + i * S - 1, y0 - 1, S + 2, S + 2, 1, 0xffffff);
        draw_slot_icon(c, &inv[i], x0 + i * S, y0, S);
    }
    draw_hearts(c, x0, y0 - 14 * ui);
    int cx = W / 2, cy = H / 2;
    bgx_fill(c, cx - 8, cy - 1, 16, 2, 0xffffff); bgx_fill(c, cx - 1, cy - 8, 2, 16, 0xffffff);
    bgx_blend(c, cx - 8, cy - 1, 16, 2, 0x000000, 80);
    if (mine_x >= 0 && mine_need > 0) { int w = (int)(60 * ui * clampf(mine_t / mine_need, 0, 1)); bgx_fill(c, cx - 30 * ui, cy + 20, 60 * ui, 4, 0x202020); bgx_fill(c, cx - 30 * ui, cy + 20, w, 4, 0xe0e0e0); }
    if (target) { int b = get_block(hit_b[0], hit_b[1], hit_b[2]); text(c, cx - bgx_text_width(block_names[b], 1) / 2, cy + 32, block_names[b], 0xffffff, 1); }
    if (inv[sel].id) { const char *n = id_name(inv[sel].id); text(c, W / 2 - bgx_text_width(n, 1) / 2, y0 - 32 * ui, n, 0xe0e0e0, 1); }
    if (notice_t > 0) text(c, W / 2 - bgx_text_width(notice, 1) / 2, H / 4, notice, 0xffe080, 1);
    if (hurt_flash) bgx_blend(c, 0, 0, W, H, 0xc00000, 80);
    float d = daylight();
    if (d < 0.9f) bgx_blend(c, 0, 0, W, H, 0x04061a, (int)((1 - d) * 120));
    if (show_fps) { msg(t, sizeof(t), "fps %d  %dx%d  x %d y %d z %d", fps, view_w, view_h, (int)px_, (int)py_, (int)pz_); text(c, 6, 6, t, 0xffff80, 1); }
    if (dead) {
        bgx_blend(c, 0, 0, W, H, 0x500000, 150);
        text_center(c, W / 2, H / 3, "YOU DIED", 0xff4040, 4 * ui);
        text_center(c, W / 2, H / 3 + 70 * ui, "Space or click: respawn", 0xe0e0e0, ui);
    }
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
    int W = c->width, H = c->height, bw = 260 * ui, bh = 30 * ui, x = (W - bw) / 2, y = H / 3;
    if (!in_game) {
        for (int j = 0; j < H; j += 4) bgx_fill(c, 0, j, W, 4, 0x20180c + (((j / 4) % 3) * 0x040302) + (j * 24 / H) * 0x010100);
        text_center(c, W / 2, y - 70 * ui, "BARNOCRAFT", 0xffe080, 5 * ui);
        text_center(c, W / 2, y - 24 * ui, "3D", 0x80c0ff, 2 * ui);
    } else { bgx_blend(c, 0, 0, W, H, 0x000000, 160); text_center(c, W / 2, y - 40 * ui, "Paused", 0xffffff, 3 * ui); }
    int r = 0;
    if (!in_game) {
        if (button(c, x, y, bw, bh, has_save ? "Continue" : "New world", lclick)) r = has_save ? 1 : 2;
        if (button(c, x, y + bh + 8, bw, bh, "New world", lclick)) r = 2;
        if (button(c, x, y + 2 * (bh + 8), bw, bh, "Quit", lclick)) r = 3;
    } else {
        if (button(c, x, y, bw, bh, "Back to game", lclick)) r = 1;
        char t[48];
        msg(t, sizeof(t), "View distance: %s", view_level == 0 ? "Near" : view_level == 1 ? "Normal" : "Far");
        if (button(c, x, y + bh + 8, bw, bh, t, lclick)) { view_level = (view_level + 1) % 3; for (int j = 0; j < NCH; j++) for (int i = 0; i < NCH; i++) chunks[j][i].built = 0; }
        msg(t, sizeof(t), "Field of view: %d", cfg_fov);
        if (button(c, x, y + 2 * (bh + 8), bw, bh, t, lclick)) cfg_fov = cfg_fov >= 100 ? 60 : cfg_fov + 10;
        msg(t, sizeof(t), "Sensitivity: %d", cfg_sens);
        if (button(c, x, y + 3 * (bh + 8), bw, bh, t, lclick)) cfg_sens = cfg_sens >= 10 ? 1 : cfg_sens + 1;
        if (button(c, x, y + 4 * (bh + 8), bw, bh, "Save and quit to title", lclick)) r = 4;
    }
    bgx_cursor(c, mouse_px, mouse_py);
    return r;
}

/* ---------------------------------------------------------------- the main loop */
static int bc_open(int target_w)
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
    if (!memory || bytes < buffers + (40U << 20)) return -1;
    unsigned int *color = (unsigned int *)memory;
    float *depth = (float *)(memory + (uint32_t)w * h * 4);
    if (bxgl_context(color, depth, w, h, memory + buffers, bytes - buffers)) return -1;
    return bgx_open(bxgl_canvas(), color, w, h);
}

int main(int argc, const char *const *argv)
{
    int target_w = 800, max_frames = 0, auto_play = 0;
    for (int i = 1; i < argc; i++) {
        if (same(argv[i], "low")) target_w = 560;
        else if (same(argv[i], "mid")) target_w = 800;
        else if (same(argv[i], "high")) target_w = 1024;
        else if (same(argv[i], "ultra")) target_w = 4096;
        else if (same(argv[i], "auto")) auto_play = 1;
        else if (starts(argv[i], "frames=")) max_frames = number(argv[i] + 7);
        else return fail("barnocraft3 [low|mid|high|ultra]");
    }
    if (bc_open(target_w)) return fail("barnocraft3: this display has no graphics mode or not enough memory");
    BgxCanvas *screen = bxgl_canvas();
    view_w = bxgl_width(); view_h = bxgl_height();
    ui = view_h >= 700 ? 2 : 1;
    world = bxgl_alloc((unsigned int)WX * WZ * WY);
    top_y = bxgl_alloc((unsigned int)WX * WZ);
    if (!world || !top_y) return fail("barnocraft3: not enough memory");
    atlas_init();
    snd_init();
    save_locate();
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_FOG); glFogi(GL_FOG_MODE, GL_LINEAR);
    glViewport(0, 0, view_w, view_h);
    mouse_px = view_w / 2; mouse_py = view_h / 2;
    int loaded = 0;
    {   /* is there a world on the disk? */
#ifndef BREACH_HOST
        has_save = barnix->size(save_path) > (int)(WX * WZ * WY);
#endif
    }
    (void)loaded;
    if (auto_play) { state = PLAY; new_world(); }
    unsigned int last = bgx_millis();
    int frame = 0, fps = 0, fps_frames = 0;
    unsigned int fps_start = last;
    for (;;) {
        unsigned int now = bgx_millis();
        float dt = (now - last) * 0.001f;
        last = now;
        if (dt > 0.25f) dt = 0.25f;
        if (dt < 0.0005f) dt = 0.0005f;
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
        if (key_hit[0x3d]) show_fps = !show_fps;
        if (notice_t > 0) notice_t -= dt;
        fps_frames++;
        if (now - fps_start >= 1000) { fps = fps_frames * 1000 / (int)(now - fps_start); fps_frames = 0; fps_start = now; }
        if (state == TITLE) {
            glClearColor(0.1f, 0.1f, 0.15f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glFinish();
            int r = menu_frame(screen, lclick, 0);
            if (key_hit[BGX_KEY_ENTER]) r = has_save ? 1 : 2;
            if (r == 1 || r == 2) {
                if (r == 1 && has_save && world_load()) { world_reset_entities(); for (int z = 0; z < WZ; z++) for (int x = 0; x < WX; x++) recompute_top(x, z); }
                else { seed_value = (int)(now & 0xffff) | 1; new_world(); }
                state = PLAY; paused_menu = 0; inv_open = 0;
            } else if (r == 3 || key_hit[BGX_KEY_ESC]) break;
        } else {
            /* ---- input ---- */
            if (key_hit[BGX_KEY_ESC]) { if (inv_open) { inv_open = 0; if (held.id) { add_item(held.id, held.n, held.dur); held.id = 0; } } else paused_menu = !paused_menu; }
            if (key_hit[0x12] && !paused_menu && !dead) { inv_open = !inv_open; craft_mode = 0; cur_furnace = -1; if (!inv_open && held.id) { add_item(held.id, held.n, held.dur); held.id = 0; } if (!inv_open) { for (int i = 0; i < 10; i++) if (craft[i].id) { add_item(craft[i].id, craft[i].n, craft[i].dur); craft[i].id = 0; } } }
            if (!inv_open && !paused_menu) {
                for (int i = 0; i < 9; i++) if (key_hit[BGX_KEY_1 + i]) sel = i;
                if (wheel_d) sel = (sel + 9 + (wheel_d > 0 ? 1 : -1)) % 9;
                yaw -= mouse_dx * 0.0022f * cfg_sens / 5.0f;
                pitch = clampf(pitch - mouse_dy * 0.0022f * cfg_sens / 5.0f, -1.55f, 1.55f);
            }
            if (!paused_menu) {
                tod += dt / 240.0f; if (tod >= 1) tod -= 1;
                { int steps = (int)(dt / 0.04f) + 1; for (int st = 0; st < steps; st++) { player_update(dt / steps); mobs_update(dt / steps); furnaces_update(dt / steps); } }
                hurt_flash = hurt_t > 0.4f;
                if (auto_play) { key_down[0x11] = 1; if ((frame / 90) % 2) key_down[0x39] = 1; yaw += dt * 0.3f; }
                /* targeting, mining, attacking, using */
                float dx = -sinf(yaw) * cosf(pitch), dy = sinf(pitch), dz = -cosf(yaw) * cosf(pitch);
                pick_block(cam_x, cam_y, cam_z, dx, dy, dz);
                if (!inv_open && !dead) {
                    float mob_t; int mi = mob_under_crosshair(&mob_t);
                    float block_t = target ? sqrtf((hit_b[0] + 0.5f - cam_x) * (hit_b[0] + 0.5f - cam_x) + (hit_b[1] + 0.5f - cam_y) * (hit_b[1] + 0.5f - cam_y) + (hit_b[2] + 0.5f - cam_z) * (hit_b[2] + 0.5f - cam_z)) : 99;
                    if (hit_cool > 0) hit_cool -= dt;
                    if (lmb && mi >= 0 && mob_t < block_t + 0.5f) {
                        mine_x = -1;
                        if (hit_cool <= 0) { mob_hit(mi); hit_cool = 0.45f; }
                    } else if (lmb && target) {
                        int b = get_block(hit_b[0], hit_b[1], hit_b[2]);
                        if (mine_x != hit_b[0] || mine_y != hit_b[1] || mine_z != hit_b[2]) { mine_x = hit_b[0]; mine_y = hit_b[1]; mine_z = hit_b[2]; mine_t = 0; int dr; mine_need = mine_time_for(b, &inv[sel], &dr); }
                        if (b != BEDROCK) {
                            mine_t += dt; static float dig_t; dig_t += dt; if (dig_t > 0.25f) { dig_t = 0; sfx(SD_STEP, 90); }
                            if (mine_t >= mine_need || creative) {
                                int drops; mine_time_for(b, &inv[sel], &drops);
                                break_block(hit_b[0], hit_b[1], hit_b[2], drops);
                                Slot *tool = &inv[sel];
                                if (tool_class_of(tool->id) && --tool->dur <= 0) { tool->id = 0; tool->n = 0; sfx(SD_BREAK, 140); }
                                mine_x = -1;
                            }
                        }
                    } else mine_x = -1;
                    if (rclick) use_item_or_block();
                }
            }
            /* ---- drawing ---- */
            float zen[3], hor[3];
            sky_colors(zen, hor);
            glClearColor(hor[0], hor[1], hor[2], 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            GLfloat fc[4] = {hor[0], hor[1], hor[2], 1};
            glFogfv(GL_FOG_COLOR, fc); glFogf(GL_FOG_START, view_dist_blocks[view_level] * 0.55f); glFogf(GL_FOG_END, view_dist_blocks[view_level]);
            set_camera3((float)cfg_fov);
            build_budget = frame < 3 ? 40 : 3;
            draw_world3();
            draw_mobs();
            draw_sky();   /* last: only the pixels the world left uncovered are shaded */
            glDisable(GL_TEXTURE_2D);
            draw_target_box();
            if (!dead) draw_hand();
            glFinish();
            if (inv_open) draw_inventory(screen, lclick, rclick);
            else draw_hud(screen, fps);
            if (paused_menu) {
                int r = menu_frame(screen, lclick, 1);
                if (r == 1) paused_menu = 0;
                else if (r == 4) { world_save(); state = TITLE; paused_menu = 0; has_save = 1; }
            }
            if (inv_open || paused_menu) { /* the cursor is drawn by the screens */ }
        }
        bxgl_swap();
        frame++;
        if (max_frames && frame >= max_frames) break;
        if (key_hit[0x3d]) { }
    }
    if (state == PLAY && !auto_play) world_save();
#ifdef BREACH_HOST
    {
        char t[160];
        msg(t, sizeof(t), "barnocraft3: x %d y %d z %d health %d mobs %d hotbar %d\n", (int)px_, (int)py_, (int)pz_, health, mob_count_of(PIG) + mob_count_of(SHEEP) + mob_count_of(ZOMBIE), inv[0].id);
        write(2, t, strlen(t));
    }
#else
    bxgl_close();
    barnix->clear();
    if (max_frames) { char t[96]; msg(t, sizeof(t), "barnocraft3: %d frames, %d fps at %dx%d", frame, fps, view_w, view_h); barnix->println(15, t); }
#endif
    return 0;
}
