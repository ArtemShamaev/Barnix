/* Breachline for Barnix: bots and the per-frame game update. Included by breachline.c. */

static int field_dist(int f, float x, float z)
{
    int cx = (int)(x / CELL), cz = (int)(z / CELL);
    if (cx < 0 || cz < 0 || cx >= map_w || cz >= map_h) return UNREACH;
    return field[f][cz][cx];
}
/* Centre of the neighbouring cell that is closest to the goal. */
static int flow_step(int f, float x, float z, float *tx, float *tz)
{
    int cx = (int)(x / CELL), cz = (int)(z / CELL);
    if (cx < 0 || cz < 0 || cx >= map_w || cz >= map_h) return 0;
    int here = field[f][cz][cx], best = here, bx = cx, bz = cz;
    for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
        if (!dx && !dz) continue;
        int nx = cx + dx, nz = cz + dz;
        if (!passable_cell(nx, nz)) continue;
        if (dx && dz && (!passable_cell(cx + dx, cz) || !passable_cell(cx, cz + dz))) continue;
        int d = field[f][nz][nx];
        if (d < best) { best = d; bx = nx; bz = nz; }
    }
    if (best >= here) return 0;
    *tx = (bx + 0.5f) * CELL; *tz = (bz + 0.5f) * CELL;
    return 1;
}

static float angle_diff(float a, float b)
{
    float d = a - b;
    while (d > (float)M_PI) d -= 2 * (float)M_PI;
    while (d < -(float)M_PI) d += 2 * (float)M_PI;
    return d;
}

static void bot_pick_goal(Actor *a)
{
    a->goal_t = frange(4, 9);
    if (mode == MODE_BOMB && phase == PH_LIVE) {
        if (a->team == TEAM_T) {
            if (bomb_dropped && (a->role == 0 || a->role == 1)) {
                flow_build(4, (int)(bomb_x / CELL), (int)(bomb_z / CELL)); a->goal = 4; return;
            }
            a->goal = bomb_planted ? bomb_site : a->goal_site; return;
        }
        if (bomb_planted) { a->goal = bomb_site; return; }
        a->goal = a->role == 2 ? 5 + (int)(rnd() % (FIELDS - 5)) : (a->role == 0 ? 0 : 1);
        if (frand() < 0.25f) a->goal = 5 + (int)(rnd() % (FIELDS - 5));
        return;
    }
    a->goal = frand() < 0.55f ? 4 : 5 + (int)(rnd() % (FIELDS - 5));
}

static void bot_think(Actor *a, int self, float dt)
{
    const Weapon *k = &weapons[a->cur];
    a->think_t -= dt;
    float eyex = a->x, eyez = a->z;
    /* look for enemies */
    if (a->think_t <= 0) {
        a->think_t = 0.12f + frand() * 0.1f;
        int best = -1;
        float bd = 1e9f;
        for (int i = 0; i < actor_count; i++) {
            Actor *b = &actors[i];
            if (i == self || !b->alive || b->team == a->team) continue;
            float dx = b->x - eyex, dz = b->z - eyez, d = sqrtf(dx * dx + dz * dz);
            if (d > 55 || d >= bd) continue;
            float diff = fabsf(angle_diff(atan2f(-dx, -dz), a->yaw));
            if (diff > 1.25f && a->hurt_t <= 0 && d > 6) continue;
            if (a->flash_t > 0.4f || !line_of_sight(a, b)) continue;
            bd = d; best = i;
        }
        if (best >= 0) { if (a->target != best) { a->see_t = 0; } a->target = best; a->react_t = 1.2f; }
        else if (a->react_t <= 0) a->target = -1;
    }
    if (a->react_t > 0) a->react_t -= dt;
    Actor *enemy = a->target >= 0 && actors[a->target].alive ? &actors[a->target] : 0;
    if (!enemy) a->target = -1;
    int visible = enemy && a->react_t > 0.7f;   /* seen within the last half second */
    if (visible) a->see_t += dt; else a->see_t = 0;

    /* aim */
    float want_yaw = a->yaw, want_pitch = 0;
    int moving_goal = 1;
    if (enemy) {
        float dx = enemy->x - a->x, dz = enemy->z - a->z, d = sqrtf(dx * dx + dz * dz);
        float aim_y = enemy->y + body_height(enemy) * (a->skill > 0.7f && frand() < 0.3f ? 0.93f : 0.72f);
        want_yaw = atan2f(-dx, -dz);
        want_pitch = atan2f(aim_y - (a->y + eye_height(a)), d);
        if (visible) {
            moving_goal = d > 20 || k->kind == GUN_SMG || a->role == 1;
            if (k->scope == 2 || k->kind == GUN_LMG) moving_goal = 0;
        }
    }
    float turn = (3.0f + a->skill * 9.0f) * dt;
    float dy = angle_diff(want_yaw, a->yaw);
    a->yaw += clampf(dy, -turn, turn);
    a->pitch += clampf(want_pitch - a->pitch, -turn, turn);

    /* shoot */
    a->fire_t -= dt; a->burst_t -= dt;
    if (a->flash_t > 0) a->flash_t -= dt;
    if (visible && a->flash_t <= 0 && a->see_t > 0.5f - a->skill * 0.3f && fabsf(dy) < 0.1f && a->switch_t <= 0 && a->reload_t <= 0 && phase == PH_LIVE) {
        float d = sqrtf((enemy->x - a->x) * (enemy->x - a->x) + (enemy->z - a->z) * (enemy->z - a->z));
        a->aim_err = (1.0f - a->skill) * 0.028f + d * 0.0006f;
        if (a->fire_t <= 0 && a->burst_t <= 0) {
            if (a->cur == W_KNIFE) { if (d < 1.8f) fire_weapon(a); }
            else fire_weapon(a);
            if (k->automatic && rnd() % (unsigned)(5 + (int)(a->skill * 6)) == 0) a->burst_t = frange(0.2f, 0.5f);
        }
        if (d > 7 && a->nades[W_HE] + a->nades[W_FLASH] > 0 && rnd() % 90 == 0) {
            int g = a->nades[W_FLASH] > 0 && frand() < 0.5f ? W_FLASH : W_HE;
            if (a->nades[g] > 0) { a->pitch += 0.4f; throw_grenade(a, g); a->pitch -= 0.4f; }
        }
    }
    if (a->mag[a->cur] <= 0 && a->res[a->cur] > 0 && a->reload_t <= 0 && a->cur != W_KNIFE) start_reload(a);
    else if (!visible && a->mag[a->cur] < k->mag / 2 && a->reload_t <= 0 && a->res[a->cur] > 0 && a->cur != W_KNIFE) start_reload(a);
    if (a->primary >= 0 && a->cur != a->primary && a->mag[a->primary] > 0 && a->switch_t <= 0 && !weapons[a->cur].mag) select_weapon(a, a->primary);
    if (a->mag[a->cur] + a->res[a->cur] <= 0 && a->cur != W_KNIFE && a->switch_t <= 0) {
        if (a->secondary >= 0 && a->cur != a->secondary && a->mag[a->secondary] + a->res[a->secondary] > 0) select_weapon(a, a->secondary);
        else select_weapon(a, W_KNIFE);
    }

    /* bomb work and movement */
    float speed = 6.4f * k->speed, mx = 0, mz = 0;
    int busy = 0;
    if (mode == MODE_BOMB && phase == PH_LIVE) {
        if (a->has_bomb && !bomb_planted) {
            int site = a->goal_site;
            const int *r = site ? map->b : map->a;
            if (a->x >= r[0] * CELL && a->x <= (r[0] + r[2]) * CELL && a->z >= r[1] * CELL && a->z <= (r[1] + r[3]) * CELL && !(enemy && visible)) {
                busy = 1; a->plant_t += dt;
                if (a->plant_t >= 3.2f) {
                    a->plant_t = 0; a->has_bomb = 0; bomb_planted = 1; bomb_site = site; bomb_x = a->x; bomb_z = a->z; bomb_t = 40;
                    give_money(a, 300); say("Bomb has been planted", 3); sfx(SND_BEEP, a->x, a->z);
                }
            } else a->plant_t = 0;
        }
        if (bomb_planted && a->team == TEAM_CT) {
            float dx = bomb_x - a->x, dz = bomb_z - a->z;
            if (dx * dx + dz * dz < 5.0f && !(enemy && visible)) {
                busy = 1; a->defuse_t += dt;
                if (a->defuse_t >= (a->kit ? 3.0f : 5.0f)) { a->defuse_t = 0; bomb_planted = 0; give_money(a, 300); win_round(TEAM_CT, "Bomb defused"); }
            } else a->defuse_t = 0;
        }
        if (bomb_dropped && a->team == TEAM_T) {
            float dx = bomb_x - a->x, dz = bomb_z - a->z;
            if (dx * dx + dz * dz < 2.0f) { bomb_dropped = 0; a->has_bomb = 1; bomb_carrier = self; }
        }
    }
    if (!busy && moving_goal) {
        a->goal_t -= dt;
        if (a->goal < 0 || a->goal_t <= 0) bot_pick_goal(a);
        float tx, tz;
        int d = field_dist(a->goal, a->x, a->z);
        if (d <= 1 && (mode != MODE_BOMB || !bomb_planted || a->team == TEAM_T)) {
            a->idle++; if (a->goal_t > 1.5f) a->goal_t = 1.5f;
        } else if (d > 0 && flow_step(a->goal, a->x, a->z, &tx, &tz)) {
            float dx = tx - a->x, dz = tz - a->z, l = sqrtf(dx * dx + dz * dz);
            if (l > 0.01f) { mx = dx / l; mz = dz / l; }
            if (!enemy) {   /* look where we go */
                float wy = atan2f(-mx, -mz);
                a->yaw += clampf(angle_diff(wy, a->yaw), -turn, turn);
                a->pitch += clampf(0 - a->pitch, -dt, dt);
            }
        } else a->goal_t = 0;
    } else if (enemy && visible && !busy && a->flash_t <= 0) {
        a->strafe_t -= dt;
        if (a->strafe_t <= 0) { a->strafe_t = frange(0.4f, 1.1f); a->strafe_dir = rnd() % 3 == 0 ? 0 : (rnd() & 1 ? 1.0f : -1.0f); }
        mx = cosf(a->yaw) * a->strafe_dir * 0.6f; mz = -sinf(a->yaw) * a->strafe_dir * 0.6f;
    }
    a->crouch = enemy && visible && a->skill > 0.5f && k->scope == 0 && (a->strafe_t < 0.3f) && a->strafe_dir == 0;
    if (a->crouch) speed *= 0.4f;
    if (busy) { mx = mz = 0; }
    a->vx = mx * speed; a->vz = mz * speed;
    /* get unstuck: jump when blocked */
    float moved = fabsf(a->x - a->last_x) + fabsf(a->z - a->last_z);
    a->last_x = a->x; a->last_z = a->z;
    if ((mx || mz) && moved < 0.2f * dt * speed) { a->stuck_t += dt; if (a->stuck_t > 0.4f && a->grounded) { a->vy = 7.0f; a->stuck_t = 0; } }
    else a->stuck_t = 0;
}

static void actor_separation(void)
{
    for (int i = 0; i < actor_count; i++) for (int j = i + 1; j < actor_count; j++) {
        Actor *a = &actors[i], *b = &actors[j];
        if (!a->alive || !b->alive || fabsf(a->y - b->y) > 1.2f) continue;
        float dx = b->x - a->x, dz = b->z - a->z, d2 = dx * dx + dz * dz;
        if (d2 >= 0.5f || d2 < 1e-6f) continue;
        float d = sqrtf(d2), push = (0.707f - d) * 0.5f;
        actor_move(a, -dx / d * push, -dz / d * push);
        actor_move(b, dx / d * push, dz / d * push);
    }
}

static void game_update(float dt)
{
    listener_x = P->x; listener_z = P->z; listener_yaw = P->yaw;
    if (banner_t > 0) banner_t -= dt;
    for (int i = 0; i < 5; i++) if (feed[i].life > 0) feed[i].life -= dt;
    if (hit_marker > 0) hit_marker -= dt;
    if (damage_flash > 0) damage_flash -= dt;
    if (shake > 0) shake -= dt;
    if (flash_screen > 0) flash_screen -= dt;
    if (phase == PH_OVER) return;

    int frozen = phase == PH_BUY || phase == PH_END;
    if (phase == PH_BUY) {
        phase_t -= dt;
        if (phase_t <= 0) begin_live();
    }
    if (phase == PH_END) {
        phase_t -= dt;
        if (phase_t <= 0) { if (over_winner >= 0) { phase = PH_OVER; return; } start_round(); frozen = 1; }
    }
    hunt_t -= dt;
    if (hunt_t <= 0) {
        hunt_t = 1.2f;
        if (!(bomb_dropped && mode == MODE_BOMB)) flow_build(4, (int)(P->x / CELL), (int)(P->z / CELL));
    }
    for (int i = 0; i < actor_count; i++) {
        Actor *a = &actors[i];
        if (a->hurt_t > 0) a->hurt_t -= dt;
        if (a->fire_anim > 0) a->fire_anim -= dt * 6;
        if (a->switch_t > 0) a->switch_t -= dt;
        if (!a->alive) {
            if ((mode == MODE_TDM || mode == MODE_ARMS) && phase == PH_LIVE) {
                a->respawn_t -= dt;
                if (a->respawn_t <= 0) {
                    int n = 0;
                    for (int j = 0; j < actor_count; j++) if (actors[j].team == a->team) n++;
                    spawn_actor(a, i + (int)(rnd() % 7), 0);
                    a->hp = 100;
                    if (mode == MODE_ARMS) arms_equip(a);
                    else if (a->is_bot) { a->money = a->money < 2500 ? 2500 : a->money; if (a->primary < 0) bot_buy(a); }
                    (void)n;
                }
            }
            continue;
        }
        if (a->is_bot) {
            if (frozen) { a->vx = a->vz = 0; a->fire_t -= dt; }
            else bot_think(a, i, dt);
        }
        update_reload(a, dt);
        if (a->fire_t > 0 && !a->is_bot) a->fire_t -= dt;
        actor_move(a, a->vx * dt, a->vz * dt);
        actor_physics(a, dt);
        if (a->grounded && (a->vx || a->vz)) a->walk += dt * sqrtf(a->vx * a->vx + a->vz * a->vz) * 1.7f;
    }
    actor_separation();
    update_projectiles(dt);
    parts_update(dt);

    if (phase != PH_LIVE) return;
    if (mode == MODE_BOMB || mode == MODE_ELIM) {
        round_t -= dt;
        int t = team_alive(TEAM_T), c = team_alive(TEAM_CT);
        if (bomb_planted) {
            bomb_t -= dt;
            if (bomb_t <= 0) {
                bomb_planted = 0;
                explode(bomb_x, 0.5f, bomb_z, 16.0f, 500, -1, W_HE);
                win_round(TEAM_T, "Bomb exploded");
                return;
            }
            if (c == 0) { win_round(TEAM_T, "Defenders eliminated"); return; }
        } else {
            if (c == 0) { win_round(TEAM_T, "Defenders eliminated"); return; }
            if (t == 0) { win_round(TEAM_CT, "Attackers eliminated"); return; }
            if (round_t <= 0) { win_round(TEAM_CT, "Time ran out"); return; }
        }
    }
}
