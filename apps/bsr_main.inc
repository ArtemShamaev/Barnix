/* BS Racing: race flow, menus, audio and the main loop. Included at the end of bsracing.c. */

static unsigned int pool_mark;
static const float range_road[3] = {230, 340, 520}, range_scen[3] = {170, 260, 420};

static void start_race(int m)
{
    mode = m; cfg_save();
    track_build(cfg.track); world_scenery();
    pit_pos = vadd(tp[14], vmul(tr[14], 4.2f));
    damage_on = cfg.damage;
    memset(puffs, 0, sizeof puffs); memset(skids, 0, sizeof skids); memset(debris, 0, sizeof debris);
    pool_used = pool_mark; preview_type = -1;
    ncars = m == 0 ? 6 : 1; int player_slot = ncars > 1 ? 3 : 0;
    laps_total = m == 2 ? 0 : cfg.laps;
    car_init(&cars[0], cfg.car, 0, "You"); player = &cars[0]; cars[0].grid_slot = player_slot;
    V3 gp; float gy; grid_slot(player_slot, &gp, &gy); car_place(&cars[0], gp, gy);
    int slot = 0;
    for (int i = 1; i < ncars; i++) {
        if (slot == player_slot) slot++;
        car_init(&cars[i], (i + cfg.car) % NCAR_TYPES, 1, driver_names[i - 1]);
        grid_slot(slot, &gp, &gy); car_place(&cars[i], gp, gy); cars[i].grid_slot = slot++;
        cars[i].skill = 0.86f + 0.026f * (ncars - i) + frand() * 0.02f; cars[i].lane = ((i % 3) - 1.0f) * 3.0f;
    }
    race_state = m == 0 ? 0 : 1; countdown = 3.4f; race_time = 0; finish_timer = 0; cam_mode = 0; paused = 0; shake = 0; repair_timer = 0; repair_line[0] = 0;
    V3 f = car_fwd(player); cam_pos[0] = player->pos.x - f.x * 9; cam_pos[1] = 3.5f; cam_pos[2] = player->pos.z - f.z * 9;
    toast_t = 0; screen_state = S_RACE;
}
static float score(const Car *c)
{
    float cont = c->lap * track_total + c->progress;
    if (c->lap == 0) cont = c->progress - track_total;
    if (c->finished) cont = 1e7f - c->finish_time;
    return cont;
}
static void update_positions(void)
{
    for (int i = 0; i < ncars; i++) { int pos = 1; for (int j = 0; j < ncars; j++) if (score(&cars[j]) > score(&cars[i])) pos++; cars[i].race_pos = pos; }
}
static void lap_logic(Car *c, float before)
{
    float total = track_total;
    if (c->progress > c->lap_max) c->lap_max = c->progress;
    if (before > total * 0.85f && c->progress < total * 0.15f) {
        if (c->lap == 0 || c->lap_max > total * 0.6f) {
            c->lap++; c->lap_max = 0;
            if (race_state == 1) {
                if (c->lap >= 2) {
                    float lt = race_time - c->lap_start; c->last_lap = lt;
                    if (lt < c->best_lap) {
                        c->best_lap = lt;
                        if (c == player) { char t[16], b[48]; time_text(lt, t); msg(b, sizeof b, "Best lap %s", t); say(b, 3); if (lt < cfg.best[track_id]) { cfg.best[track_id] = lt; cfg_save(); } }
                    }
                }
                c->lap_start = race_time;
                if (mode != 2 && c->lap > laps_total && !c->finished) {
                    c->finished = 1; c->finish_time = race_time;
                    if (c == player) { char t[16], b[48]; time_text(race_time, t); msg(b, sizeof b, "FINISH!  %s", t); say(b, 6); }
                }
            }
        }
    } else if (c->progress > total * 0.85f && before < total * 0.15f && c->lap >= 1) { c->lap--; c->lap_max = total; if (c == player) say("WRONG WAY", 2); }
}
static void pit_logic(float dt)
{
    repair_line[0] = 0;
    if (!damage_on) return;
    float dx = player->pos.x - pit_pos.x, dz = player->pos.z - pit_pos.z, d = sqrtf(dx * dx + dz * dz);
    if (d < 4.0f && car_speed(player) < 3.0f && car_health(player) < 99.0f) {
        repair_timer += dt; msg(repair_line, sizeof repair_line, "REPAIRING %d%%", (int)(clampf(repair_timer / 4.0f, 0, 1) * 100));
        if (repair_timer >= 4.0f) { repair_timer = 0; car_repair(player); say("Car repaired", 2.5f); repair_line[0] = 0; }
    } else {
        repair_timer = 0;
        if (car_health(player) < 60.0f && d > 4.0f) msg(repair_line, sizeof repair_line, "Damaged: stop on the green pad after the start line to repair");
    }
}
static void play_impact(float strength)
{
    shake = fmaxf(shake, clampf(strength * 0.028f, 0.05f, 0.5f));
    Snd *s = snd_get("s/impact.bsnd");
    if (s) { float v = clampf(1.0f - strength * 0.02f, 0.3f, 1.0f); bsnd_play(s->pcm, s->frames, s->rate, (int)(256 * cfg.volume / 100.0f * v), 0); }
}
static float impact_cool; static int autopilot;
#include "bsr_career.inc"
static void race_step(float dt)
{
    int open = race_state == 1;
    if (race_state == 0) { countdown -= dt; if (countdown <= 0) { race_state = 1; race_time = 0; for (int i = 0; i < ncars; i++) cars[i].lap_start = 0; } }
    else race_time += dt;
    float steer = ((key_down[0x20] || key_down[0xcd]) ? 1.f : 0.f) - ((key_down[0x1e] || key_down[0xcb]) ? 1.f : 0.f);
    player->throttle = (open && !player->finished && (key_down[0x11] || key_down[0xc8])) ? 1.f : 0.f;
    player->braking = (key_down[0x1f] || key_down[0xd0]) && open ? 1.f : (open ? 0.f : 0.f);
    player->handbrake = open && key_down[0x39];
    if (player->finished) { player->throttle = 0; player->braking = 0.4f; steer = 0; }
    if (autopilot && open && !player->finished) car_drive_ai(player, dt, 1); else car_step(player, dt, steer);
    if (!open) player->vel = v3(0, 0, 0);
    for (int i = 1; i < ncars; i++) {
        Car *c = &cars[i];
        if (c->finished) { c->throttle = 0.3f; c->braking = 0; car_step(c, dt, 0); } else car_drive_ai(c, dt, open);
    }
    for (int i = 0; i < ncars; i++) {
        float before = cars[i].progress, impact = car_collide_track(&cars[i], dt);
        if (impact > 6 && &cars[i] == player && impact_cool <= 0) { impact_cool = 0.45f; play_impact(impact); }
        lap_logic(&cars[i], before);
    }
    for (int i = 0; i < ncars; i++) for (int j = i + 1; j < ncars; j++) {
        float hit = car_bump(&cars[i], &cars[j]);
        if (hit > 5 && (&cars[i] == player || &cars[j] == player) && impact_cool <= 0) { impact_cool = 0.45f; play_impact(hit); }
    }
    if (impact_cool > 0) impact_cool -= dt;
    pit_logic(dt); update_positions(); fx_update(dt);
    if (toast_t > 0) toast_t -= dt;
    if (player->finished) { finish_timer += dt; if (finish_timer > 3.0f) screen_state = S_RESULTS; }
}
static void reset_player(void)
{
    TQ q = track_query(player->pos, player->hint);
    player->pos = tp[q.i]; player->yaw = atan2f(-tt[q.i].x, -tt[q.i].z); player->vel = v3(0, 0, 0); say("Car reset", 1.5f);
}

/* ---------------------------------------------------------------- rendering a frame */
static void render_race(float dt)
{
    V3 f = car_fwd(player);
    static const float dist[3] = {9.0f, 6.2f, 0.0f}, height[3] = {3.4f, 2.3f, 1.25f};
    float want[3] = {player->pos.x - f.x * dist[cam_mode], height[cam_mode], player->pos.z - f.z * dist[cam_mode]};
    if (cam_mode == 2) { want[0] = player->pos.x + f.x * 0.6f; want[2] = player->pos.z + f.z * 0.6f; }
    float k = 1.0f - expf(-dt * (cam_mode < 2 ? 7.0f : 30.0f));
    for (int i = 0; i < 3; i++) cam_pos[i] = lerpf(cam_pos[i], want[i], k);
    float e[3] = {cam_pos[0], cam_pos[1], cam_pos[2]};
    if (shake > 0) { e[0] += frange(-1, 1) * shake; e[1] += frange(-1, 1) * shake; e[2] += frange(-1, 1) * shake; shake = fmaxf(shake - dt * 1.6f, 0); }
    float la = cam_mode < 2 ? 7.0f : 14.0f, l[3] = {player->pos.x + f.x * la, 1.2f, player->pos.z + f.z * la};
    road_range = range_road[cfg.quality]; scen_range = range_scen[cfg.quality];
    glClearColor(fog_rgb[0], fog_rgb[1], fog_rgb[2], 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    set_camera(e, l, 70.0f + clampf(car_speed(player) / 70.0f, 0, 1) * 14.0f, road_range + 120);
    if (mode == 3) { bld_range = range_scen[cfg.quality] + 80; bld_near = 110; draw_city(v3(e[0], e[1], e[2])); } else draw_track(v3(e[0], e[1], e[2]));
    for (int i = 0; i < ncars; i++) {
        draw_shadow(&cars[i]);
        if (&cars[i] == player && cam_mode == 2) continue;
        float dx = cars[i].pos.x - e[0], dz = cars[i].pos.z - e[2]; if (dx * dx + dz * dz > (road_range + 60) * (road_range + 60)) continue;
        draw_car(&cars[i]);
    }
    draw_debris(); draw_fx();
}
static void render_preview(float dt)
{
    if (preview_type != cfg.car) { pool_used = pool_mark; car_init(&preview, cfg.car, 0, "preview"); preview_type = cfg.car; }
    preview_yaw += dt * 0.6f; preview.yaw = preview_yaw; preview.wheel_spin += dt * 2; preview.pos = v3(0, 0, 0);
    glClearColor(0.05f, 0.08f, 0.12f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    float e[3] = {3.6f, 1.7f, 7.2f}, l[3] = {0, 0.7f, 0};
    fog_rgb[0] = 0.05f; fog_rgb[1] = 0.08f; fog_rgb[2] = 0.12f;
    set_camera(e, l, 45, 400);
    glDisable(GL_CULL_FACE); glBegin(GL_TRIANGLE_FAN); col3(0.14f, 0.17f, 0.21f, 1); glVertex3f(0, -0.02f, 0);
    for (int i = 0; i <= 32; i++) glVertex3f(4.3f * cosf(i * 0.19635f), -0.02f, 4.3f * sinf(i * 0.19635f));
    glEnd(); glEnable(GL_CULL_FACE);
    draw_car(&preview);
    fog_rgb[0] = 0.52f; fog_rgb[1] = 0.70f; fog_rgb[2] = 0.90f;
}

/* ---------------------------------------------------------------- audio */
static void bsr_audio(void)
{
    if (!have_pack) return;
    float vol = cfg.volume / 100.0f;
    if (cfg.music && snd_music && screen_state != S_RACE ? 1 : (cfg.music && snd_music)) {
        if (voice_music < 0 || !barnix->sound_playing(voice_music)) {
            BarnixSound s; memset(&s, 0, sizeof s); s.data = snd_music->pcm; s.frames = snd_music->frames; s.rate = snd_music->rate; s.channels = 1; s.bits = 16; s.loop = 1; s.volume = (int)(vol * 70);
            voice_music = bsnd_play_clip(&s);
        }
    } else if (voice_music >= 0) { bsnd_stop(voice_music); voice_music = -1; }
    if (screen_state != S_RACE || !player || paused) { if (voice_engine >= 0) { bsnd_stop(voice_engine); voice_engine = -1; } if (voice_skid >= 0) { bsnd_stop(voice_skid); voice_skid = -1; } return; }
    if (snd_engine) {
        unsigned want = (unsigned)(snd_engine->rate * clampf(0.62f + player->rpm / 8200.0f, 0.7f, 1.7f));
        int playing = voice_engine >= 0 && barnix->sound_playing(voice_engine);
        if (!playing || want > engine_rate * 1.05f || want * 1.05f < engine_rate) {
            if (voice_engine >= 0) bsnd_stop(voice_engine);
            BarnixSound s; memset(&s, 0, sizeof s); s.data = snd_engine->pcm; s.frames = snd_engine->frames; s.rate = want; s.channels = 1; s.bits = 16; s.loop = 1;
            s.volume = (int)(vol * (150 + 60 * player->throttle)); voice_engine = bsnd_play_clip(&s); engine_rate = want;
        }
    }
    int slide = player->slip > 3.2f && car_speed(player) > 9;
    if (slide && snd_skid && (voice_skid < 0 || !barnix->sound_playing(voice_skid))) {
        BarnixSound s; memset(&s, 0, sizeof s); s.data = snd_skid->pcm; s.frames = snd_skid->frames; s.rate = snd_skid->rate; s.channels = 1; s.bits = 16; s.loop = 1; s.volume = (int)(vol * 140);
        voice_skid = bsnd_play_clip(&s);
    } else if (!slide && voice_skid >= 0) { bsnd_stop(voice_skid); voice_skid = -1; }
}

/* ---------------------------------------------------------------- menus */
static const char *const main_items[6] = {"Career: city courier", "Circuit race", "Time trial", "Race setup", "Settings", "Quit"};
static void bar(int x, int y, int w, int h, float v, unsigned col)
{
    bgx_fill(g_screen, x, y, w, h, 0x1a232c); bgx_fill(g_screen, x, y, (int)(w * clampf(v, 0, 1)), h, col);
}
static int draw_menu(int dir, int enter, int updown, int click)
{
    int u = ui, x = 40 * u;
    bgx_fill(g_screen, 0, 0, view_w, 4 * u, 0xe8b846);
    text(x, 24 * u, "BS RACING", 0xe8b846, 3);
    text(x + 4 * u, 78 * u, "Deliver orders across the city and the ring highway - earn money, repair, upgrade", 0xb0bccc, 1);
    menu_sel = (menu_sel + updown + 6) % 6;
    int act = -1;
    for (int i = 0; i < 6; i++) {
        int bx = x, by = (110 + i * 44) * u, bw = 220 * u, bh = 36 * u;
        if (mouse_x >= bx && mouse_x < bx + bw && mouse_y >= by && mouse_y < by + bh && (mouse_x != mouse_x + 0)) { if (click) { menu_sel = i; act = i; } }
        if (button(bx, by, bw, bh, main_items[i], menu_sel == i, 0) && click) act = i;
    }
    if (enter) act = menu_sel;
    panel(view_w - 270 * u, view_h - 150 * u, 250 * u, 130 * u, 0x07101a, 190, 0x4a5a6c);
    int cy = view_h - 144 * u; text(view_w - 262 * u, cy, "Controls", 0xe8b846, 1); cy += 20 * u;
    static const char *const help[5] = {"W/Up gas  S/Down brake", "A D / arrows steer", "Space handbrake", "C camera  R reset car", "P or Esc pause"};
    for (int i = 0; i < 5; i++) { text(view_w - 262 * u, cy, help[i], 0xd0dae4, 1); cy += 18 * u; }
    char b[48], t[16]; time_text(cfg.best[cfg.track], t); msg(b, sizeof b, "Best lap %s: %s", track_name[cfg.track], t); text(x, view_h - 30 * u, b, 0xa0d8a8, 1);
    (void)dir;
    return act;
}
static int garage_sel;
static void draw_garage(int dir, int updown, int enter, int click)
{
    int u = ui, x = 40 * u;
    bgx_fill(g_screen, 0, 0, view_w, 4 * u, 0xe8b846);
    text(x, 18 * u, "GARAGE", 0xe8b846, 2);
    garage_sel = (garage_sel + updown + 4) % 4;
    panel(x - 8 * u, 64 * u, 330 * u, 270 * u, 0x07101a, 205, 0x4a5a6c);
    int px = x, py = 74 * u;
    text(px, py, car_name[cfg.car], 0xffffff, 1); py += 24 * u;
    static const char *const lab[5] = {"Top speed", "Acceleration", "Grip", "Handling", "Brakes"};
    float v[5] = {C_TOP[cfg.car] / 70.0f, C_ACCEL[cfg.car] / 20.0f, C_GRIP[cfg.car] / 10.0f, C_STEER[cfg.car] / 2.4f, C_BRAKE[cfg.car] / 38.0f};
    for (int i = 0; i < 5; i++) { text(px, py, lab[i], 0xc0ccd8, 1); bar(px + 120 * u, py + 3 * u, 160 * u, 10 * u, v[i], 0xe8b846); py += 20 * u; }
    py += 6 * u;
    int d = dir;
    if (button(px, py, 120 * u, 30 * u, "< Car", garage_sel == 0, 0) && click) d = -1, garage_sel = 0;
    if (button(px + 130 * u, py, 120 * u, 30 * u, "Car >", garage_sel == 0, 0) && click) d = 1, garage_sel = 0;
    if (garage_sel == 0 && d) { cfg.car = (cfg.car + d + NCAR_TYPES) % NCAR_TYPES; d = 0; }
    py += 42 * u;
    text(px, py, track_name[cfg.track], 0xffffff, 1); py += 18 * u; text(px, py, track_hint[cfg.track], 0xa0b0c0, 1); py += 22 * u;
    if (button(px, py, 120 * u, 30 * u, "< Track", garage_sel == 1, 0) && click) d = -1, garage_sel = 1;
    if (button(px + 130 * u, py, 120 * u, 30 * u, "Track >", garage_sel == 1, 0) && click) d = 1, garage_sel = 1;
    if (garage_sel == 1 && d) { cfg.track = (cfg.track + d + 3) % 3; d = 0; }
    py += 42 * u;
    char b[32]; msg(b, sizeof b, "Laps: %d", cfg.laps); text(px, py + 6 * u, b, 0xffffff, 1);
    if (button(px + 100 * u, py, 40 * u, 28 * u, "-", garage_sel == 2, 0) && click) d = -1, garage_sel = 2;
    if (button(px + 150 * u, py, 40 * u, 28 * u, "+", garage_sel == 2, 0) && click) d = 1, garage_sel = 2;
    if (garage_sel == 2 && d) { cfg.laps = (int)clampf((float)(cfg.laps + d), 1, 10); d = 0; }
    py += 40 * u;
    if ((button(px, py, 250 * u, 32 * u, "Back", garage_sel == 3, 0) && click) || (enter && garage_sel == 3)) { cfg_save(); screen_state = S_MENU; preview_type = -1; }
}
static int settings_sel;
static void draw_settings(int dir, int updown, int enter, int click)
{
    int u = ui, x = 40 * u;
    bgx_fill(g_screen, 0, 0, view_w, 4 * u, 0xe8b846);
    text(x, 18 * u, "SETTINGS", 0xe8b846, 2);
    settings_sel = (settings_sel + updown + 6) % 6;
    panel(x - 8 * u, 64 * u, 360 * u, 250 * u, 0x07101a, 205, 0x4a5a6c);
    static const char *const qn[3] = {"Short", "Medium", "Long"};
    char lab[6][40];
    msg(lab[0], 40, "Volume: %d%%", cfg.volume); msg(lab[1], 40, "Music: %s", cfg.music ? "on" : "off"); msg(lab[2], 40, "Damage: %s", cfg.damage ? "on" : "off");
    msg(lab[3], 40, "View distance: %s", qn[cfg.quality]); msg(lab[4], 40, "Show FPS: %s", cfg.fps ? "on" : "off"); msg(lab[5], 40, "Back");
    for (int i = 0; i < 6; i++) {
        int by = (74 + i * 42) * u, hit = button(x, by, 330 * u, 34 * u, lab[i], settings_sel == i, 0) && click;
        int d = (settings_sel == i ? dir : 0) + (hit ? 1 : 0), go = hit || (enter && settings_sel == i);
        if (hit) settings_sel = i;
        if (i == 0 && d) cfg.volume = (int)clampf((float)(cfg.volume + (hit ? 10 : d * 10)), 0, 100);
        if (i == 1 && (d || go)) cfg.music = !cfg.music;
        if (i == 2 && (d || go)) cfg.damage = !cfg.damage;
        if (i == 3 && (d || go)) cfg.quality = (cfg.quality + 3 + (hit ? 1 : d)) % 3;
        if (i == 4 && (d || go)) cfg.fps = !cfg.fps;
        if (i == 5 && go) { cfg_save(); screen_state = S_MENU; }
    }
}
static void draw_results(int enter, int click)
{
    int u = ui, w = 460 * u, x = (view_w - w) / 2, y = 40 * u;
    bgx_blend(g_screen, 0, 0, view_w, view_h, 0, 130);
    panel(x, y, w, (90 + ncars * 24 + 90) * u, 0x07101a, 235, 0x4a5a6c);
    int win = player->race_pos == 1 && mode == 0;
    text(x + 14 * u, y + 10 * u, win ? "YOU WON!" : "RESULTS", 0xe8b846, 2);
    int ry = y + 50 * u;
    for (int pos = 1; pos <= ncars; pos++) for (int i = 0; i < ncars; i++) if (cars[i].race_pos == pos) {
        char b[64], t[16], bt[16]; time_text(cars[i].finish_time, t); time_text(cars[i].best_lap, bt);
        msg(b, sizeof b, "%d. %s", pos, cars[i].name); text(x + 14 * u, ry, b, &cars[i] == player ? 0xe8b846 : 0xffffff, 1);
        text(x + 170 * u, ry, cars[i].finished ? t : "DNF", &cars[i] == player ? 0xe8b846 : 0xffffff, 1);
        msg(b, sizeof b, "best %s", bt); text(x + 290 * u, ry, b, 0xa0d8a8, 1); ry += 24 * u;
    }
    if ((button(x + 14 * u, ry + 10 * u, 200 * u, 34 * u, "Race again", menu_sel == 0, 0) && click) || (enter && menu_sel == 0)) start_race(mode);
    if ((button(x + 230 * u, ry + 10 * u, 200 * u, 34 * u, "Main menu", menu_sel == 1, 0) && click) || (enter && menu_sel == 1)) { screen_state = S_MENU; preview_type = -1; }
}

/* ---------------------------------------------------------------- start up */
static int open_screen(int target_w)
{
    int w = target_w, h = target_w * 10 / 16;
    uint32_t bytes = 0;
#ifdef BREACH_HOST
    unsigned char *memory = plat_gl_memory(&bytes);
#else
    int dw = 640, dh = 400;
    if (!bgx_display(&dw, &dh)) { w = dw < target_w ? dw : target_w; h = (int)((long long)w * dh / dw) & ~1; }
    bytes = 1024U << 20;      /* everything up front */
    unsigned char *memory = barnix->memory(&bytes);
#endif
    uint32_t buffers = (uint32_t)w * h * 8;
    uint32_t pool_b = bytes >= (600U << 20) ? (96U << 20) : bytes >= (120U << 20) ? (48U << 20) : bytes >= (80U << 20) ? (24U << 20) : 0;
    if (!memory || bytes < buffers + pool_b + (12U << 20)) return -1;
    if (pool_b) { pool = memory + bytes - pool_b; pool_size = pool_b; bytes -= pool_b; }
    unsigned int *color = (unsigned int *)memory;
    float *depth = (float *)(memory + (uint32_t)w * h * 4);
    if (bxgl_context(color, depth, w, h, memory + buffers, bytes - buffers)) return -1;
    return bgx_open(bxgl_canvas(), color, w, h);
}

static float at_x, at_z; static int have_at;
int main(int argc, const char *const *argv)
{
    int target_w = 800, max_frames = 0, auto_race = 0, auto_drive = 0;
    for (int i = 1; i < argc; i++) {
        if (same(argv[i], "low")) target_w = 560;
        else if (same(argv[i], "mid")) target_w = 800;
        else if (same(argv[i], "high")) target_w = 1024;
        else if (same(argv[i], "ultra")) target_w = 4096;
        else if (same(argv[i], "race")) auto_race = 1;
        else if (same(argv[i], "career")) auto_race = 2;
        else if (same(argv[i], "auto")) auto_drive = 1;
        else if (same(argv[i], "fps")) cfg.fps = 1;
        else if (starts(argv[i], "at=")) { const char *q = argv[i] + 3; at_x = (float)number(q); while (*q && *q != ',') q++; if (*q) at_z = (float)number(q + 1); have_at = 1; }
        else if (starts(argv[i], "track=")) cfg.track = (int)number(argv[i] + 6) % 3;
        else if (starts(argv[i], "frames=")) max_frames = number(argv[i] + 7);
        else return fail("bsracing [low|mid|high|ultra] [race] [auto]");
    }
    if (open_screen(target_w)) return fail("bsracing: this display has no graphics mode or not enough memory");
    g_screen = bxgl_canvas(); view_w = bxgl_width(); view_h = bxgl_height(); ui = view_h >= 700 ? 2 : 1;
    part_out = bxgl_alloc(NVMAX * 24);
    if (!part_out) return fail("bsracing: not enough memory");
    glViewport(0, 0, view_w, view_h);
    cfg_locate(); cfg_load();
#ifdef BREACH_HOST
    have_pack = pak_open("build/bsracing.bpk") == 0;
#else
    have_pack = pak_open("/usr/share/bsracing/bsracing.bpk") == 0;
#endif
    if (!have_pack) { bgx_close(); return fail("bsracing: /usr/share/bsracing/bsracing.bpk is missing (make assets-bsracing)"); }
    load_assets();
    pool_mark = pool_used;
    for (int i = 0; i < NCAR_TYPES; i++) if (!car_mesh[i][0]) { bgx_close(); return fail("bsracing: the car models are missing from the data pack"); }
    autopilot = auto_drive;
    if (auto_race == 2) { start_career(); if (have_at) { player->pos = v3(at_x, 0, at_z); player->yaw = (fabsf(at_x) > 770 && fabsf(at_x) < 790) ? 0 : 3.14159f / 2; } } else if (auto_race) start_race(0);
    cfg.career = career;
    unsigned int last = bgx_millis(); int frame = 0; float acc = 0;
    int run = 1;
    while (run) {
        unsigned int now = bgx_millis(); float dt = (now - last) * 0.001f; last = now;
        if (dt > 0.1f) dt = 0.1f; if (dt < 0.0005f) dt = 0.0005f;
        memset(key_hit, 0, sizeof key_hit);
        BgxEvent e; while (bgx_poll(&e)) if (e.type == BGX_PRESS && !e.repeat) key_hit[e.code & 255] = 1;
        for (int i = 0; i < 256; i++) key_down[i] = (unsigned char)bgx_key_held(i);
        BgxMouse m; bgx_mouse(&m);
        mouse_x = m.x * view_w / 640; mouse_y = m.y * view_h / 400; mouse_click = (m.pressed & 1) != 0; mouse_down = (m.buttons & 1) != 0;
        int dir = (key_hit[0xcd] ? 1 : 0) - (key_hit[0xcb] ? 1 : 0), updown = (key_hit[0xd0] ? 1 : 0) - (key_hit[0xc8] ? 1 : 0), enter = key_hit[0x1c], esc = key_hit[0x01];
        game_time += dt;
        if (key_hit[0x44]) run = 0;       /* F10 quits from anywhere */
        if (key_hit[0x3d]) cfg.fps = !cfg.fps;
        if (screen_state == S_RACE || screen_state == S_RESULTS || screen_state == S_SHOP) {
            if (screen_state == S_SHOP) { if (esc) { cfg.career = career; cfg_save(); screen_state = S_RACE; } }
            else if (screen_state == S_RACE) {
                if (esc || key_hit[0x19]) paused = !paused;
                if (key_hit[0x2e]) cam_mode = (cam_mode + 1) % 3;
                if (key_hit[0x13] && !paused) { if (mode == 3) reset_career_car(); else reset_player(); }
                if (paused && key_hit[0x1c]) { if (mode == 3) { cfg.career = career; cfg_save(); } screen_state = S_MENU; preview_type = -1; paused = 0; }
                if (!paused) {
                    /* one step per frame, cut into pieces of at most 1/60 s: no fixed-step beat against the frame rate, so no judder */
                    int pieces = (int)ceilf(dt * 60.0f - 0.01f); if (pieces < 1) pieces = 1; if (pieces > 6) pieces = 6;
                    float h = dt / (float)pieces; (void)acc;
                    for (int k = 0; k < pieces && screen_state == S_RACE; k++) { if (mode == 3) career_step(h); else race_step(h); memset(key_hit, 0, sizeof key_hit); }
                }
            }
            if (screen_state == S_RACE || screen_state == S_RESULTS || screen_state == S_SHOP) { render_race(paused || screen_state == S_SHOP ? 0 : dt); }
        } else {
            render_preview(dt);
        }
        glFinish();
        BgxCanvas *c = g_screen; (void)c;
        if (screen_state == S_MENU) { if (esc) run = 0; int a = draw_menu(dir, enter, updown, mouse_click); if (a == 0) start_career(); else if (a == 1) start_race(0); else if (a == 2) start_race(1); else if (a == 3) { screen_state = S_GARAGE; garage_sel = 0; } else if (a == 4) { screen_state = S_SETTINGS; settings_sel = 0; } else if (a == 5) run = 0; }
        else if (screen_state == S_GARAGE) { if (esc) { cfg_save(); screen_state = S_MENU; preview_type = -1; } else draw_garage(dir, updown, enter, mouse_click); }
        else if (screen_state == S_SETTINGS) { if (esc) { cfg_save(); screen_state = S_MENU; } else draw_settings(dir, updown, enter, mouse_click); }
        else if (screen_state == S_SHOP) { career_hud(player); draw_shop(dir, updown, enter, mouse_click); }
        else if (screen_state == S_RACE) {
            if (mode == 3) career_hud(player); else hud(player);
            if (paused) {
                int u = ui; bgx_blend(g_screen, 0, 0, view_w, view_h, 0, 120);
                int bx = view_w / 2 - 130 * u, by = view_h / 2 - 90 * u;
                panel(bx, by, 260 * u, 190 * u, 0x07101a, 235, 0xe8b846);
                text(view_w / 2 - text_w("PAUSED", 2) / 2, by + 10 * u, "PAUSED", 0xe8b846, 2);
                if (button(bx + 20 * u, by + 50 * u, 220 * u, 34 * u, "Resume (P / Esc)", 0, 0) && mouse_click) paused = 0;
                if ((button(bx + 20 * u, by + 92 * u, 220 * u, 34 * u, "Main menu (Enter)", 0, 0) && mouse_click)) { if (mode == 3) { cfg.career = career; cfg_save(); } screen_state = S_MENU; preview_type = -1; paused = 0; }
                if ((button(bx + 20 * u, by + 134 * u, 220 * u, 34 * u, "Quit game (Q / F10)", 0, 0) && mouse_click) || key_hit[0x10]) run = 0;
                bgx_cursor(g_screen, mouse_x, mouse_y);
            }
        } else if (screen_state == S_RESULTS) { hud(player); draw_results(enter, mouse_click); if (esc) { screen_state = S_MENU; preview_type = -1; } }
        if (screen_state != S_RACE && screen_state != S_RESULTS) bgx_cursor(g_screen, mouse_x, mouse_y);
        bsr_audio();
        bxgl_swap();
        frame++;
        if (max_frames && frame >= max_frames) break;
    }
    if (mode == 3) { cfg.career = career; cfg_save(); }
    bsnd_stop(-1);
    bxgl_close();
    return 0;
}
