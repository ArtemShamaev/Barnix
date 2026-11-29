/* libgd platform glue for the Barnix BDK: memory, files, input polling, boot and the main loop. */
#include <math.h>
#include <string.h>
#include <barnix_opengl.h>
#include "gd_eng.h"

static const char *self_path;
const char *const *eng_argv; int eng_argc;
static unsigned char *arena; static size_t arena_bytes;
static void *fatal_jmp[5]; static int fatal_set;
void *gd_plat_arena(size_t *n) { *n = arena_bytes; return arena; }
void gd_print(const char *s) { barnix->puts(s); }
static char fatal_msg[512];
static unsigned int granted_bytes;
void gd_plat_fatal(const char *msg)
{
    int n = 0; while (msg[n] && n < 500) { fatal_msg[n] = msg[n]; n++; } fatal_msg[n] = 0;
    if (fatal_set) __builtin_longjmp(fatal_jmp, 1);
    barnix->puts("\nlibgd fatal: "); barnix->puts(msg); barnix->puts("\n");
    for (;;) barnix->sleep_ms(1000);
}
unsigned int plat_millis(void) { return bgx_millis(); }
void plat_set_mouse_capture(int on) { (void)on; }

/* ---- files: res:// and user:// map to the current directory */
static void map_path(const char *in, char *out, int cap)
{
    if (!strncmp(in, "user://", 7)) gd_snprintf(out, (size_t)cap, "bgd_%s", in + 7);
    else if (!strncmp(in, "res://", 6)) gd_snprintf(out, (size_t)cap, "%s", in + 6);
    else gd_snprintf(out, (size_t)cap, "%s", in);
}
int plat_file_exists(const char *path) { char p[256]; map_path(path, p, sizeof p); return barnix->size(p) >= 0; }
int plat_file_size(const char *path, u32 *size) { char p[256]; map_path(path, p, sizeof p); int n = barnix->size(p); if (n < 0) return -1; *size = (u32)n; return 0; }
int plat_read_range(const char *path, u32 offset, void *out, u32 n)
{
    char p[256]; map_path(path, p, sizeof p);
    u32 done = 0;
    while (done < n) {
        u32 chunk = n - done > (1u << 20) ? (1u << 20) : n - done;
        int r = barnix->read(p, offset + done, (char *)out + done, chunk);
        if (r <= 0) break;
        done += (u32)r;
    }
    return (int)done;
}
int plat_read_file(const char *path, unsigned char **data, u32 *size)
{
    u32 n; if (plat_file_size(path, &n)) return -1;
    *data = gd_alloc(n + 1);
    if (plat_read_range(path, 0, *data, n) != (int)n) { gd_free(*data); return -1; }
    *size = n;
    return 0;
}
int plat_write_file(const char *path, const void *data, u32 size)
{
    char p[256]; map_path(path, p, sizeof p);
    if (strchr(p, '/')) { /* the directory part is created by the caller's environment */ }
    return barnix->write(p, data, (int)size);
}

/* ---- input */
static int godot_key_of(unsigned code, unsigned key)
{
    static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
    if (code >= 0x10 && code <= 0x19) return row1[code - 0x10];
    if (code >= 0x1e && code <= 0x26) return row2[code - 0x1e];
    if (code >= 0x2c && code <= 0x32) return row3[code - 0x2c];
    if (code >= 0x02 && code <= 0x0a) return '1' + (int)code - 2;
    switch (code) {
    case 0x0b: return '0'; case 0x01: return 4194305; case 0x0f: return 4194306; case 0x0e: return 4194308; case 0x1c: return 4194309; case 0x39: return 32;
    case 0x2a: case 0x36: return 4194325; case 0x1d: case 0x9d: return 4194326; case 0x38: case 0xb8: return 4194328;
    case 0xc8: return 4194320; case 0xd0: return 4194322; case 0xcb: return 4194319; case 0xcd: return 4194321;
    case 0xc7: return 4194317; case 0xcf: return 4194318; case 0xc9: return 4194323; case 0xd1: return 4194324; case 0xd3: return 4194312; case 0xd2: return 4194311;
    case 0x0c: return 45; case 0x0d: return 61; case 0x33: return 44; case 0x34: return 46; case 0x35: return 47; case 0x9c: return 4194310;
    case 0x4e: return 4194436; case 0x4a: return 4194434;
    }
    if (code >= 0x3b && code <= 0x44) return 4194332 + (int)code - 0x3b;
    if (code == 0x57) return 4194342; if (code == 0x58) return 4194343;
    (void)key;
    return 0;
}
static int last_buttons;
static void poll_input(void)
{
    BgxEvent e;
    while (bgx_poll(&e)) {
        int gk = godot_key_of(e.code, e.key);
        if (gk) eng_key_event(gk, e.key && e.key < 0x100 ? (int)e.key : 0, e.type == BGX_PRESS, e.repeat);
    }
    BgxMouse m; bgx_mouse(&m);
    int x = m.x * eng_ui_w / 640, y = m.y * eng_ui_h / 400;
    int dx = m.dx, dy = m.dy;
    if (dx || dy || x != eng_mouse_x || y != eng_mouse_y) eng_mouse_motion_event(x, y, dx, dy);
    for (int b = 0; b < 3; b++) {
        int bit = 1 << b, now = (m.buttons & bit) != 0, was = (last_buttons & bit) != 0;
        if (now != was) eng_mouse_button_event(b == 0 ? 1 : b == 1 ? 2 : 3, now, x, y);
    }
    last_buttons = (int)m.buttons;
    for (int i = 0; i < m.wheel; i++) { eng_mouse_button_event(4, 1, x, y); eng_mouse_button_event(4, 0, x, y); }
    for (int i = 0; i < -m.wheel; i++) { eng_mouse_button_event(5, 1, x, y); eng_mouse_button_event(5, 0, x, y); }
}

/* ---- manifest */
static char project_name[64] = "bgodot";
static int win_w = 1280, win_h = 720;
static char main_scene[200];
static float clear_default[3] = {0.3f, 0.3f, 0.3f};
static double num(const char **p)
{
    while (**p == ' ') (*p)++;
    int neg = 0; if (**p == '-') { neg = 1; (*p)++; }
    double v = 0; while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0';
    if (**p == '.') { (*p)++; double s = 0.1; while (**p >= '0' && **p <= '9') { v += (*(*p)++ - '0') * s; s *= 0.1; } }
    return neg ? -v : v;
}
static int starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
typedef struct { char name[64]; char path[200]; } Auto;
static Auto autos[16]; static int nauto;
static void parse_manifest(const char *m, u32 size)
{
    const char *end = m + size;
    while (m < end) {
        const char *e = m; while (e < end && *e != '\n') e++;
        char line[400]; u32 l = (u32)(e - m); if (l > 399) l = 399; memcpy(line, m, l); line[l] = 0;
        const char *p = line;
        if (starts(p, "name ")) gd_snprintf(project_name, sizeof project_name, "%s", p + 5);
        else if (starts(p, "size ")) { p += 5; win_w = (int)num(&p); win_h = (int)num(&p); }
        else if (starts(p, "main ")) gd_snprintf(main_scene, sizeof main_scene, "%s", p + 5);
        else if (starts(p, "clear ")) { p += 6; for (int i = 0; i < 3; i++) clear_default[i] = (float)num(&p); }
        else if (starts(p, "script ")) {
            const char *path = p + 7; u32 sz; const unsigned char *d = res_pack_find(path, &sz);
            if (d) { gd_load_script((const char *)d, sz, path); gd_free((void *)d); } else gd_printf("missing script %s\n", path);
        } else if (starts(p, "autoload ")) { p += 9; if (nauto < 16) { const char *sp = strchr(p, ' '); if (sp) { u32 nl = (u32)(sp - p); if (nl > 63) nl = 63; memcpy(autos[nauto].name, p, nl); autos[nauto].name[nl] = 0; gd_snprintf(autos[nauto].path, sizeof autos[nauto].path, "%s", sp + 1); nauto++; } } }
        else if (starts(p, "action ")) {   /* action NAME DEAD k87 k65 m1 */
            p += 7; const char *sp = strchr(p, ' '); char nm[64]; u32 nl = sp ? (u32)(sp - p) : 0; if (nl > 63) nl = 63; memcpy(nm, p, nl); nm[nl] = 0;
            p = sp ? sp + 1 : p; float dead = (float)num(&p); eng_define_action(nm, dead);
            while (*p) { while (*p == ' ') p++; if (*p == 'k') { p++; eng_action_key((int)num(&p), 0); } else if (*p == 'm') { p++; eng_action_key((int)num(&p), 1); } else break; }
        }
        m = e + 1;
    }
}

/* ---- boot and loop */
static int render_w_for(const char *arg, int display_w)
{
    int w = 800;
    if (arg) { if (!strcmp(arg, "low")) w = 640; else if (!strcmp(arg, "mid")) w = 800; else if (!strcmp(arg, "high")) w = 1024; else if (!strcmp(arg, "max")) w = 1280; }
    if (w > display_w) w = display_w;
    return w;
}
static int stack_argc; static const char *const *stack_argv;
static int on_stack(int (*fn)(void), void *top)
{
    int r;
    __asm__ volatile("movl %%esp, %%esi\n\tmovl %%ecx, %%esp\n\tcall *%%ebx\n\tmovl %%esi, %%esp" : "=a"(r) : "b"(fn), "c"(top) : "esi", "edx", "memory", "cc");
    return r;
}
static int game_main(void);
int main(int argc, const char *const *argv)
{
    self_path = argc > 0 ? argv[0] : "app"; eng_argv = argv; eng_argc = argc;
    const char *quality = argc > 1 ? argv[1] : NULL;
    int dw = 640, dh = 400; bgx_display(&dw, &dh);
    int w = render_w_for(quality, dw), h = w * 9 / 16;
    unsigned int bytes = 2040u << 20;      /* ask for everything up front; the kernel grants what the machine has */
    unsigned char *memory = barnix->memory(&bytes);
    granted_bytes = bytes;
    unsigned int buffers = (unsigned)w * h * 8, glheap = bytes >= (900u << 20) ? 160u << 20 : bytes >= (200u << 20) ? 56u << 20 : 24u << 20;
    if (!memory || bytes < buffers + glheap + (24u << 20)) { barnix->puts("not enough memory\n"); return 1; }
    arena_bytes = bytes - buffers - glheap; arena = memory + buffers + glheap;
    unsigned int *color = (unsigned int *)memory; float *depth = (float *)(memory + (unsigned)w * h * 4);
    if (bxgl_context(color, depth, w, h, memory + buffers, glheap)) { barnix->puts("OpenGL failed\n"); return 1; }
    if (bgx_open(bxgl_canvas(), color, w, h)) return 1;
    eng_vp_w = w; eng_vp_h = h; eng_screen_w = w; eng_screen_h = h;
    /* The program's own stack is 64 KiB: the interpreter runs on a 6 MiB stack taken from the granted memory. */
    stack_argc = argc; stack_argv = argv;
    unsigned char *stk = arena; arena += 6u << 20; arena_bytes -= 6u << 20;
    return on_stack(game_main, stk + (6u << 20) - 64);
}

static int game_main(void)
{
    int argc = stack_argc; const char *const *argv = stack_argv;
    int rc = 0;
    if (__builtin_setjmp(fatal_jmp)) {   /* the text is shown after leaving graphics mode, and waits for a key */
        bgx_close(); char b[64]; gd_snprintf(b, sizeof b, "\nlibgd stopped (granted memory %u MiB): ", granted_bytes >> 20);
        barnix->puts(b); barnix->puts(fatal_msg); barnix->puts("\nPress a key.\n"); barnix->getch(); rc = 2; goto out;
    }
    fatal_set = 1;
    gd_mem_init(); gd_interp_init(); gd_seed(plat_millis());
    eng_boot();
    char exe[256]; const char *base = strrchr(self_path, '/') ? strrchr(self_path, '/') + 1 : self_path;
    /* the data: /usr/share/NAME/NAME.bpk (world readable), else appended to the program itself */
    gd_snprintf(exe, sizeof exe, "/usr/share/%s/%s.bpk", base, base);
    if (res_pack_open(exe) && (gd_snprintf(exe, sizeof exe, "%s", self_path), res_pack_open(exe)) && (gd_snprintf(exe, sizeof exe, "/usr/bin/%s", base), res_pack_open(exe)) && (gd_snprintf(exe, sizeof exe, "/bin/%s", base), res_pack_open(exe))) { bgx_close(); barnix->puts("game data not found: /usr/share/NAME/NAME.bpk\n"); return 3; }
    u32 msz; const char *man = res_manifest(&msz);
    if (!man) { bgx_close(); barnix->puts("manifest missing\n"); return 3; }
    parse_manifest(man, msz); gd_free((void *)man);
    eng_ui_w = win_w; eng_ui_h = win_h;
    gd_link_all();
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "memstat")) gd_printf("after scripts: %u KiB\n", (unsigned)(gd_mem_used() >> 10));
    for (int i = 0; i < nauto; i++) {
        ClassDef *c = gd_class_by_path(autos[i].path);
        if (!c) continue;
        Var v = gd_instantiate(c, NULL, 0);
        Obj *o = v.u.p;
        if (o->is_node) { NDOF(o)->name = intern(autos[i].name); }
        gd_register_autoload(intern(autos[i].name), o);
        if (o->is_node) nd_add_child(nd_root(), o);
        v_drop(&v);
    }
    if (main_scene[0]) {
        Var ps = res_load(main_scene);
        if (ps.t == T_OBJ) { Var inst = res_load_scene(ps.u.p); if (inst.t == T_OBJ) { extern void eng_set_current_scene(Obj *); eng_set_current_scene(inst.u.p); ((Obj *)inst.u.p)->h.rc++; nd_add_child(nd_root(), inst.u.p); } v_drop(&inst); }
        v_drop(&ps);
    }
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "memstat")) gd_printf("after main scene: %u KiB\n", (unsigned)(gd_mem_used() >> 10));
    int memstat = 0; for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "memstat")) memstat = 1;
    unsigned last = bgx_millis(); int frames_left = -1;
    for (int i = 1; i < argc; i++) if (starts(argv[i], "frames=")) { const char *q = argv[i] + 7; frames_left = (int)num(&q); }
    while (!eng_quit && frames_left != 0) {
        unsigned now = bgx_millis(); double dt = (now - last) / 1000.0; last = now; if (dt > 0.25) dt = 0.25;
        poll_input();
        eng_frame(dt);
        gd_interp_reset_stack();
        if (frames_left > 0) frames_left--;
        if (memstat && frames_left % 90 == 0) { extern long gd_live_cls[]; for (int c = 0; c < 300; c++) if (gd_live_cls[c] > 60 && c > 100) gd_printf("[cls %d: %d] ", c, (int)gd_live_cls[c]); gd_printf("\n"); extern unsigned gd_site_key[]; extern long gd_site_cnt[]; for (int i = 0; i < 4096; i++) if (gd_site_cnt[i] > 1500) gd_printf("site %x: %d\n", gd_site_key[i], (int)gd_site_cnt[i]); }
        if (memstat && (frames_left % 30) == 0) { gd_printf("dt %d ms  ", (int)(dt * 1000)); extern size_t gd_mem_top(void); gd_printf("mem %u KiB (arena taken %u KiB)\n", (unsigned)(gd_mem_used() >> 10), (unsigned)(gd_mem_top() >> 10)); };
    }
    bgx_close();
out:
    return rc;
}
