/* Breachline for Barnix: two big procedural maps (Metropolis and Cargo Port), built at start. */
static char **grid_rows(int w, int h, char fill)
{
    char *cells = bxgl_alloc((unsigned int)(w * h + h));
    char **rows = bxgl_alloc((unsigned int)h * sizeof(char *));
    for (int z = 0; z < h; z++) { rows[z] = cells + z * w; for (int x = 0; x < w; x++) rows[z][x] = fill; }
    return rows;
}
static void rect(char **g, int w, int h, int x0, int z0, int rw, int rh, char c)
{
    for (int z = z0; z < z0 + rh; z++) for (int x = x0; x < x0 + rw; x++) if (x > 0 && z > 0 && x < w - 1 && z < h - 1) g[z][x] = c;
}
static unsigned int big_rnd(unsigned int *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }

static void gen_metropolis(BlMap *m)
{
    const int W2 = 104, H2 = 104;
    unsigned int seed = 7771;
    char **g = grid_rows(W2, H2, '.');
    for (int z = 0; z < H2; z++) for (int x = 0; x < W2; x++) if (!x || !z || x == W2 - 1 || z == H2 - 1) g[z][x] = '#';
    for (int bz = 0; bz < 4; bz++) for (int bx = 0; bx < 4; bx++) {
        int x0 = 7 + bx * 24, z0 = 7 + bz * 24;
        int plaza = (bx == 0 && bz == 1) || (bx == 3 && bz == 2);
        if (plaza) {
            for (int k = 0; k < 9; k++) {
                int px = x0 + 1 + (int)(big_rnd(&seed) % 14), pz = z0 + 1 + (int)(big_rnd(&seed) % 14);
                int t = (int)(big_rnd(&seed) % 4);
                if (t == 0) rect(g, W2, H2, px, pz, 4, 2, 'a' + (int)(big_rnd(&seed) % 4));
                else if (t == 1) rect(g, W2, H2, px, pz, 3, 1, 'l');
                else if (t == 2) rect(g, W2, H2, px, pz, 2, 2, 'K');
                else rect(g, W2, H2, px, pz, 1, 1, 'o');
            }
            continue;
        }
        rect(g, W2, H2, x0, z0, 18, 18, '#');
        rect(g, W2, H2, x0 + 3, z0 + 3, 12, 12, '.');                           /* courtyard */
        rect(g, W2, H2, x0 + 7, z0, 4, 4, '.'); rect(g, W2, H2, x0 + 7, z0 + 14, 4, 4, '.');      /* doors north and south */
        rect(g, W2, H2, x0, z0 + 7, 4, 4, '.'); rect(g, W2, H2, x0 + 14, z0 + 7, 4, 4, '.');      /* doors west and east */
        if (big_rnd(&seed) & 1) rect(g, W2, H2, x0 + 6, z0 + 6, 6, 1, '#');   /* an inner wall */
        for (int k = 0; k < 6; k++) {
            int px = x0 + 4 + (int)(big_rnd(&seed) % 10), pz = z0 + 4 + (int)(big_rnd(&seed) % 10);
            rect(g, W2, H2, px, pz, 1 + (int)(big_rnd(&seed) % 2), 1, "kKol"[big_rnd(&seed) % 4]);
        }
    }
    /* street furniture: wrecks, barrels, barricades with gaps */
    for (int k = 0; k < 260; k++) {
        int x = 1 + (int)(big_rnd(&seed) % (W2 - 2)), z = 1 + (int)(big_rnd(&seed) % (H2 - 2));
        if (g[z][x] != '.') continue;
        int nearwall = g[z][x + 1] == '#' || g[z][x - 1] == '#' || g[z + 1][x] == '#' || g[z - 1][x] == '#';
        if (nearwall) continue;
        g[z][x] = "kkoKl"[big_rnd(&seed) % 5];
    }
    for (int s = 0; s < 5; s++) {   /* barricades across a few streets */
        int z = 3 + (int)(big_rnd(&seed) % 4) * 24 + 2, x = 8 + (int)(big_rnd(&seed) % 80);
        if (g[z][x] == '.' ) rect(g, W2, H2, x, z, 5, 1, 'l');
    }
    m->name = "Metropolis"; m->theme = 1; m->w = W2; m->h = H2;
    m->a[0] = 7; m->a[1] = 31; m->a[2] = 18; m->a[3] = 18;
    m->b[0] = 79; m->b[1] = 55; m->b[2] = 18; m->b[3] = 18;
    m->ct[0] = 40; m->ct[1] = 1; m->ct[2] = 24; m->ct[3] = 5;
    m->t[0] = 40; m->t[1] = 97; m->t[2] = 24; m->t[3] = 5;
    m->rows = (const char *const *)g;
}

static void gen_port(BlMap *m)
{
    const int W2 = 124, H2 = 90;
    unsigned int seed = 4242;
    char **g = grid_rows(W2, H2, '.');
    for (int z = 0; z < H2; z++) for (int x = 0; x < W2; x++) if (!x || !z || x == W2 - 1 || z == H2 - 1) g[z][x] = '#';
    /* the warehouse along the north edge, with three gates and pillars */
    rect(g, W2, H2, 2, 2, W2 - 4, 12, '#');
    rect(g, W2, H2, 5, 4, W2 - 10, 7, '.');
    for (int x = 12; x < W2 - 10; x += 14) rect(g, W2, H2, x, 6, 2, 2, '#');
    static const int gates[3] = {18, 58, 98};
    for (int i = 0; i < 3; i++) rect(g, W2, H2, gates[i], 11, 6, 4, '.');
    /* container rows */
    for (int row = 0; row < 6; row++) {
        int z = 22 + row * 9;
        int x = 10 + (row & 1) * 6;
        while (x < W2 - 22) {
            int len = 8 + (int)(big_rnd(&seed) % 3);
            char c = (big_rnd(&seed) % 10 < 3) ? "efgh"[big_rnd(&seed) % 4] : "abcd"[big_rnd(&seed) % 4];
            int skip = (x > 40 && x < 82 && row >= 2 && row <= 3);   /* an open yard in the middle */
            if (!skip) { rect(g, W2, H2, x, z, len, 2, c); if (big_rnd(&seed) % 4 == 0) rect(g, W2, H2, x + 2, z + 2, len - 4, 1, 'l'); }
            x += len + 3 + (int)(big_rnd(&seed) % 4);
        }
    }
    /* quay props */
    for (int k = 0; k < 180; k++) {
        int x = 2 + (int)(big_rnd(&seed) % (W2 - 4)), z = 16 + (int)(big_rnd(&seed) % (H2 - 18));
        if (g[z][x] == '.' && g[z][x + 1] == '.' && g[z + 1][x] == '.') g[z][x] = "okKl"[big_rnd(&seed) % 4];
    }
    /* clear the sites and spawns */
    rect(g, W2, H2, 4, 40, 20, 22, '.'); rect(g, W2, H2, W2 - 24, 40, 20, 22, '.');
    for (int k = 0; k < 8; k++) { rect(g, W2, H2, 6 + (int)(big_rnd(&seed) % 14), 41 + (int)(big_rnd(&seed) % 18), 2, 2, 'K'); rect(g, W2, H2, W2 - 22 + (int)(big_rnd(&seed) % 14), 41 + (int)(big_rnd(&seed) % 18), 3, 1, 'l'); }
    rect(g, W2, H2, 46, 15, 32, 5, '.'); rect(g, W2, H2, 46, 78, 32, 10, '.');
    rect(g, W2, H2, 56, 52, 12, 1, '.'); rect(g, W2, H2, 55, 54, 14, 8, '.');
    rect(g, W2, H2, 58, 56, 8, 5, '#');   /* an office block in the open yard: its roof has stairs */
    m->name = "Cargo Port"; m->theme = 2; m->w = W2; m->h = H2;
    m->a[0] = 4; m->a[1] = 40; m->a[2] = 20; m->a[3] = 22;
    m->b[0] = W2 - 24; m->b[1] = 40; m->b[2] = 20; m->b[3] = 22;
    m->ct[0] = 46; m->ct[1] = 15; m->ct[2] = 32; m->ct[3] = 4;
    m->t[0] = 46; m->t[1] = 80; m->t[2] = 32; m->t[3] = 7;
    m->rows = (const char *const *)g;
}
