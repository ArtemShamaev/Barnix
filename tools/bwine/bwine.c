/* bwine: runs a Barnix Executable (BE: ELF32 i386 at 0x01000000, see include/abi/app_abi.h)
 * on a Linux PC. The program calls the Barnix API table; here every entry is backed by the host:
 * an X11 window for present/keys/mouse, ALSA for sound, a directory for the Barnix disk.
 *
 *   bwine [-r ROOT] [-s SCALE] program.elf [arguments]
 *
 * ROOT (BWINE_ROOT, default ~/.local/share/bwine/root) is what absolute Barnix paths such as
 * /usr/share/spacegun/spacegun.bpk or /home/root/... mean. Relative paths use the current directory.
 * Ctrl+Alt releases the captured mouse (a click captures it again); Ctrl+Alt+F toggles full screen.
 * Build: make bwine (32-bit host program, needs lib32 X11 and ALSA). */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <alsa/asoundlib.h>
#include <dirent.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <signal.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include "app_abi.h"
#include "keyboard.h"

#define KEY_ESC_CODE KEY_ESCAPE

/* ---- paths ------------------------------------------------------------------------------ */
static char root_dir[512];
static const char *hostpath(const char *name, char *out, size_t cap)
{
    if (name[0] == '/') snprintf(out, cap, "%s%s", root_dir, name);
    else snprintf(out, cap, "%s", name);
    return out;
}
#define HP(name) char p_[1100]; hostpath(name, p_, sizeof p_)

static void ensure_parent(const char *path)
{
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%s", path);
    for (char *s = tmp + 1; *s; s++)
        if (*s == '/') { *s = 0; mkdir(tmp, 0755); *s = '/'; }
}

/* ---- files ------------------------------------------------------------------------------ */
static int f_size(const char *name) { HP(name); struct stat st; return stat(p_, &st) || !S_ISREG(st.st_mode) ? -1 : (int)st.st_size; }
static int f_read(const char *name, unsigned off, void *data, unsigned size)
{
    HP(name); int fd = open(p_, O_RDONLY); if (fd < 0) return -1;
    ssize_t n = pread(fd, data, size, off); close(fd); return (int)n;
}
static int f_put(const char *name, const char *data, int size, int flags)
{
    HP(name); ensure_parent(p_);
    int fd = open(p_, O_WRONLY | O_CREAT | flags, 0644); if (fd < 0) return -1;
    int ok = size <= 0 || write(fd, data, size) == size; close(fd); return ok ? 0 : -1;
}
static int f_write(const char *n, const char *d, int s) { return f_put(n, d, s, O_TRUNC); }
static int f_append(const char *n, const char *d, int s) { return f_put(n, d, s, O_APPEND); }
static int f_touch(const char *n) { return f_put(n, "", 0, 0); }
static int f_rm(const char *n) { HP(n); return unlink(p_) ? -1 : 0; }
static int f_mkdir(const char *n) { HP(n); return mkdir(p_, 0755) ? -1 : 0; }
static int f_rmdir(const char *n) { HP(n); return rmdir(p_) ? -1 : 0; }
static int f_cd(const char *n) { HP(n); return chdir(p_) ? -1 : 0; }
static int f_stat(const char *n) { HP(n); struct stat st; return stat(p_, &st) ? -1 : (S_ISDIR(st.st_mode) ? 4 : 8); }
static int f_mv(const char *a, const char *b) { char x[1100], y[1100]; hostpath(a, x, sizeof x); hostpath(b, y, sizeof y); ensure_parent(y); return rename(x, y) ? -1 : 0; }
static int f_cp(const char *a, const char *b)
{
    char x[1100], y[1100]; hostpath(a, x, sizeof x); hostpath(b, y, sizeof y); ensure_parent(y);
    int in = open(x, O_RDONLY), out = open(y, O_WRONLY | O_CREAT | O_TRUNC, 0644), r = in < 0 || out < 0 ? -1 : 0; char buf[65536]; ssize_t n;
    while (!r && (n = read(in, buf, sizeof buf)) > 0) if (write(out, buf, n) != n) r = -1;
    if (in >= 0) close(in);
    if (out >= 0) close(out);
    return r;
}
static int f_getcwd(char *out, unsigned cap)
{
    char cwd[1024]; if (!getcwd(cwd, sizeof cwd)) return -1;
    size_t rl = strlen(root_dir); const char *p = cwd;
    if (!strncmp(cwd, root_dir, rl) && (cwd[rl] == '/' || !cwd[rl])) p = cwd[rl] ? cwd + rl : "/";
    snprintf(out, cap, "%s", p); return 0;
}
static int f_directory(const char *path, unsigned *pos, BarnixDirEntry *e)
{
    HP(path); DIR *d = opendir(p_); if (!d) return -1;
    struct dirent *de; unsigned i = 0;
    while ((de = readdir(d)))
        if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..") && i++ == *pos) {
            snprintf(e->name, sizeof e->name, "%s", de->d_name);
            e->kind = de->d_type == DT_DIR ? 4 : de->d_type == DT_REG ? 8 : 0;
            (*pos)++; closedir(d); return 1;
        }
    closedir(d); return 0;
}
static int f_file_mode(const char *path, unsigned mode) { HP(path); return chmod(p_, mode) ? -1 : 0; }
static int f_disk_space(const char *path, unsigned *kib, unsigned *files)
{
    HP(path); struct statvfs v; if (statvfs(p_, &v)) return -1;
    *kib = (unsigned)((unsigned long long)v.f_bavail * v.f_frsize / 1024); *files = (unsigned)v.f_favail; return 0;
}

unsigned char console_glyph_row(unsigned int code, unsigned int y);   /* drivers/video/font.c */

/* ---- console ---------------------------------------------------------------------------- */
static void c_puts(const char *t) { fputs(t, stdout); fflush(stdout); }
static void c_print(int color, const char *t) { (void)color; c_puts(t); }
static void c_println(int color, const char *t) { (void)color; c_puts(t); c_puts("\n"); }
static void c_clear(void) { c_puts("\033[2J\033[H"); }
static void c_panic(const char *t) { fprintf(stderr, "panic: %s\n", t); exit(1); }
static const char *c_translate(const char *t) { return t; }
static void c_goto(int x, int y) { printf("\033[%d;%dH", y + 1, x + 1); }
static const char *c_user(void) { return "root"; }

/* ---- window, keys, mouse ---------------------------------------------------------------- */
static Display *dpy; static Window win; static GC gc; static XImage *ximg;
static int win_w, win_h, scale = 0, disp_w = 1280, disp_h = 720, frame_w, frame_h;
static unsigned int *scaled;
static int center_x, center_y;
static int off_x, off_y, fit = 1, fullscreen;   /* the picture is fit x frame size, centred in the window */
static void relayout(int w, int h)
{
    int s = DefaultScreen(dpy);
    win_w = w; win_h = h; fit = w / frame_w < h / frame_h ? w / frame_w : h / frame_h; if (fit < 1) fit = 1;
    off_x = (w - frame_w * fit) / 2; off_y = (h - frame_h * fit) / 2;
    if (ximg) { ximg->data = 0; XDestroyImage(ximg); }
    free(scaled); scaled = calloc((size_t)w * h, 4);
    ximg = XCreateImage(dpy, DefaultVisual(dpy, s), DefaultDepth(dpy, s), ZPixmap, 0, (char *)scaled, w, h, 32, 0);
    center_x = w / 2; center_y = h / 2;
}
static void toggle_fullscreen(void)
{
    XEvent e = {0}; fullscreen = !fullscreen;
    e.xclient.type = ClientMessage; e.xclient.window = win; e.xclient.message_type = XInternAtom(dpy, "_NET_WM_STATE", False);
    e.xclient.format = 32; e.xclient.data.l[0] = fullscreen; e.xclient.data.l[1] = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XSendEvent(dpy, RootWindow(dpy, DefaultScreen(dpy)), False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
    XFlush(dpy);
}
static Cursor blank; static int grabbed, mouse_inited;
static int mx = 320, my = 200, wheel_total, hwheel_total; static unsigned buttons, mseq;
static int acc_dx, acc_dy;
static unsigned char held[512];
typedef struct { BarnixKeyEvent e; } Q;
static Q queue[256]; static int qh, qt;
static void qpush(BarnixKeyEvent e) { int n = (qt + 1) & 255; if (n != qh) { queue[qt].e = e; qt = n; } }

/* Linux evdev code (X keycode - 8) -> Barnix set-1 code (0x80 | code for E0 keys). */
static unsigned set1(unsigned ev)
{
    switch (ev) {
    case 96: return 0x9c; case 97: return 0x9d; case 98: return 0xb5; case 100: return 0xb8;
    case 102: return 0xc7; case 103: return 0xc8; case 104: return 0xc9; case 105: return 0xcb;
    case 106: return 0xcd; case 107: return 0xcf; case 108: return 0xd0; case 109: return 0xd1;
    case 110: return 0xd2; case 111: return 0xd3; case 125: return 0xdb; case 126: return 0xdc;
    }
    return ev < 0x80 ? ev : 0;
}
static unsigned key_value(KeySym ks, const char *text, int n)
{
    switch (ks) {
    case XK_Up: return KEY_UP; case XK_Down: return KEY_DOWN; case XK_Left: return KEY_LEFT; case XK_Right: return KEY_RIGHT;
    case XK_Home: return KEY_HOME; case XK_End: return KEY_END; case XK_Delete: return KEY_DELETE; case XK_Escape: return KEY_ESCAPE;
    case XK_BackSpace: return 8; case XK_Return: case XK_KP_Enter: return '\n'; case XK_Tab: return '\t';
    }
    return n == 1 && (unsigned char)text[0] >= 32 && (unsigned char)text[0] < 127 ? (unsigned char)text[0] : 0;
}
static void grab(int on)
{
    if (on == grabbed) return;
    grabbed = on;
    if (on) {
        XGrabPointer(dpy, win, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, win, blank, CurrentTime);
        XWarpPointer(dpy, None, win, 0, 0, 0, 0, center_x, center_y);
    } else XUngrabPointer(dpy, CurrentTime);
    XFlush(dpy);
}
static void pump(void)
{
    if (!dpy) return;
    while (XPending(dpy)) {
        XEvent ev; XNextEvent(dpy, &ev);
        switch (ev.type) {
        case KeyPress: case KeyRelease: {
            unsigned evc = ev.xkey.keycode - 8, code = set1(evc); if (!code) break;
            int pressed = ev.type == KeyPress;
            if (evc == 33 && held[0x1d] && held[0x38]) { if (pressed) toggle_fullscreen(); break; }
            char text[8] = {0}; KeySym ks = 0;
            int n = XLookupString(&ev.xkey, text, sizeof text, &ks, 0);
            BarnixKeyEvent k = { (unsigned short)code, (unsigned char)pressed, (unsigned char)(pressed && held[code]), pressed ? key_value(ks, text, n) : 0 };
            held[code] = pressed; qpush(k);
            if (held[0x1d] && held[0x38] && grabbed) grab(0);
            break; }
        case MotionNotify:
            if (!grabbed) { mx = (ev.xmotion.x - off_x) * BARNIX_MOUSE_WIDTH / (frame_w * fit); my = (ev.xmotion.y - off_y) * BARNIX_MOUSE_HEIGHT / (frame_h * fit); if (mx < 0) mx = 0; if (my < 0) my = 0; if (mx >= BARNIX_MOUSE_WIDTH) mx = BARNIX_MOUSE_WIDTH - 1; if (my >= BARNIX_MOUSE_HEIGHT) my = BARNIX_MOUSE_HEIGHT - 1; mseq++; break; }
            if (ev.xmotion.x == center_x && ev.xmotion.y == center_y) break;
            { int dx = ev.xmotion.x - center_x, dy = ev.xmotion.y - center_y;
              acc_dx += dx; acc_dy += dy;
              mx += dx; my += dy; if (mx < 0) mx = 0; if (my < 0) my = 0;
              if (mx >= BARNIX_MOUSE_WIDTH) mx = BARNIX_MOUSE_WIDTH - 1;
              if (my >= BARNIX_MOUSE_HEIGHT) my = BARNIX_MOUSE_HEIGHT - 1;
              mseq++;
              XWarpPointer(dpy, None, win, 0, 0, 0, 0, center_x, center_y); }
            break;
        case ButtonPress: case ButtonRelease: {
            int down = ev.type == ButtonPress, b = ev.xbutton.button;
            if (!grabbed && down) { grab(1); break; }
            if (b == 1) buttons = down ? buttons | 1 : buttons & ~1U;
            else if (b == 2) buttons = down ? buttons | 4 : buttons & ~4U;
            else if (b == 3) buttons = down ? buttons | 2 : buttons & ~2U;
            else if (b == 4 && down) wheel_total++;
            else if (b == 5 && down) wheel_total--;
            mseq++; break; }
        case ConfigureNotify: if (ev.xconfigure.width != win_w || ev.xconfigure.height != win_h) { relayout(ev.xconfigure.width, ev.xconfigure.height); if (grabbed) XWarpPointer(dpy, None, win, 0, 0, 0, 0, center_x, center_y); } break;
        case FocusOut: memset(held, 0, sizeof held); buttons = 0; break;
        case ClientMessage: exit(0);
        }
    }
}
static void open_window(int w, int h)
{
    const char *want = getenv("BWINE_DISPLAY");
    if (want) sscanf(want, "%dx%d", &disp_w, &disp_h);
    if (!scale) { scale = disp_w / w; if (disp_h / h < scale) scale = disp_h / h; if (scale < 1) scale = 1; }
    frame_w = w; frame_h = h;
    int s = DefaultScreen(dpy);
    win = XCreateSimpleWindow(dpy, RootWindow(dpy, s), 0, 0, w * scale, h * scale, 0, 0, BlackPixel(dpy, s));
    XStoreName(dpy, win, "bwine");
    XSelectInput(dpy, win, KeyPressMask | KeyReleaseMask | PointerMotionMask | ButtonPressMask | ButtonReleaseMask | FocusChangeMask | StructureNotifyMask);
    Atom del = XInternAtom(dpy, "WM_DELETE_WINDOW", False); XSetWMProtocols(dpy, win, &del, 1);
    XSizeHints *sh = XAllocSizeHints(); sh->flags = PMinSize; sh->min_width = w; sh->min_height = h;
    XSetWMNormalHints(dpy, win, sh); XFree(sh);
    gc = XCreateGC(dpy, win, 0, 0);
    relayout(w * scale, h * scale);
    XMapWindow(dpy, win);
    XkbSetDetectableAutoRepeat(dpy, True, 0);
    static char zero[8]; XColor c = {0}; Pixmap pm = XCreateBitmapFromData(dpy, win, zero, 1, 1);
    blank = XCreatePixmapCursor(dpy, pm, pm, &c, &c, 0, 0);
    XFlush(dpy);
}
/* BWINE_INPUT="60:down:17;400:up:17" presses/releases set-1 key codes at the given presented frame (tests). */
static void script_input(void)
{
    static int frame; const char *p = getenv("BWINE_INPUT"); frame++;
    while (p && *p) {
        int f = atoi(p); const char *c = strchr(p, ':'); if (!c) break;
        if (f == frame && !strncmp(c + 1, "click", 5)) {   /* N:click:X,Y in the 640x400 pointer space */
            const char *k = strchr(c + 1, ':'); if (k) { mx = atoi(k + 1); const char *y = strchr(k, ','); my = y ? atoi(y + 1) : 0; buttons |= 1; mseq++; }
        }
        if (f == frame - 3 && !strncmp(c + 1, "click", 5)) { buttons &= ~1U; mseq++; }
        if (f == frame && strncmp(c + 1, "click", 5)) {
            int down = !strncmp(c + 1, "down", 4); const char *k = strchr(c + 1, ':'); if (!k) break;
            unsigned code = (unsigned)atoi(k + 1);
            BarnixKeyEvent e = { (unsigned short)code, (unsigned char)down, 0, 0 }; held[code] = down; qpush(e);
        }
        p = strchr(p, ';'); if (p) p++;
    }
}
static void shot_frame(const unsigned int *px, unsigned w, unsigned h)
{
    static int n; const char *f = getenv("BWINE_SHOT");
    if (!f || (++n % 15)) return;
    FILE *o = fopen(f, "wb"); if (!o) return;
    fprintf(o, "P6\n%u %u\n255\n", w, h);
    for (unsigned i = 0; i < w * h; i++) { unsigned c = px[i]; fputc((c >> 16) & 255, o); fputc((c >> 8) & 255, o); fputc(c & 255, o); }
    fclose(o);
}
static int g_present(const unsigned int *px, unsigned w, unsigned h)
{
    if (px) { shot_frame(px, w, h); script_input(); }
    if (!dpy) { dpy = XOpenDisplay(0); if (!dpy) { fprintf(stderr, "bwine: no X display\n"); return -1; } }
    if (!px) { return 0; }
    if (!win) open_window(w, h);
    if ((int)w != frame_w || (int)h != frame_h) return -1;
    for (int y = 0; y < (int)h * fit; y++) {
        const unsigned int *src = px + (size_t)(y / fit) * w; unsigned int *dst = scaled + (size_t)(y + off_y) * win_w + off_x;
        if (fit == 1) memcpy(dst, src, w * 4); else for (unsigned x = 0; x < w; x++) for (int k = 0; k < fit; k++) dst[x * fit + k] = src[x];
    }
    XPutImage(dpy, win, gc, ximg, 0, 0, 0, 0, win_w, win_h); XFlush(dpy);
    pump();
    return 0;
}
static int g_display(unsigned *w, unsigned *h)
{
    const char *want = getenv("BWINE_DISPLAY"); if (want) sscanf(want, "%dx%d", &disp_w, &disp_h);
    *w = disp_w; *h = disp_h; return 0;
}
static int g_key_event(BarnixKeyEvent *e) { pump(); if (qh == qt) return 0; *e = queue[qh].e; qh = (qh + 1) & 255; return 1; }
static void g_motion(int *dx, int *dy) { pump(); *dx = acc_dx; *dy = acc_dy; acc_dx = acc_dy = 0; }
static void g_pointer(BarnixPointer *p) { pump(); memset(p, 0, sizeof *p); p->mouse.x = mx; p->mouse.y = my; p->mouse.buttons = buttons; p->mouse.sequence = mseq; p->mouse.available = 1; p->wheel = wheel_total; p->horizontal = hwheel_total; }
static void g_mouse(BarnixMouse *m) { BarnixPointer p; g_pointer(&p); *m = p.mouse; }
static unsigned g_poll_key(void) { BarnixKeyEvent e; while (g_key_event(&e)) if (e.pressed && e.key) return e.key; return 0; }
static unsigned g_getch(void) { unsigned k; while (!(k = g_poll_key())) { if (!dpy) { int c = getchar(); return c == EOF ? 0 : (unsigned)c; } usleep(5000); } return k; }
static void g_sleep(unsigned ms) { pump(); usleep(ms * 1000); }
static void g_nothing(void) { (void)mouse_inited; }

/* ---- memory, cores ---------------------------------------------------------------------- */
static void *g_memory(unsigned *bytes)
{
    static void *mem; static unsigned got;
    if (!mem) {
        unsigned want = *bytes ? *bytes : 1024U << 20;
        if (want > (1536U << 20)) want = 1536U << 20;
        { const char *cap = getenv("BWINE_MEMORY_MB"); if (cap && (unsigned)atoi(cap) << 20 < want) want = (unsigned)atoi(cap) << 20; }   /* test a small machine */
        mem = mmap(0, want, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        got = mem == MAP_FAILED ? 0 : want; if (!got) mem = 0;
    }
    if (*bytes > got) *bytes = got;
    return got ? mem : 0;
}
static unsigned g_cpus(void) { long n = sysconf(_SC_NPROCESSORS_ONLN); return n < 1 ? 1 : n > 16 ? 16 : (unsigned)n; }
typedef struct { void (*job)(void *, unsigned); void *arg; unsigned count, next; } Par;
static void *par_main(void *p_) { Par *p = p_; for (;;) { unsigned i = __atomic_fetch_add(&p->next, 1, __ATOMIC_RELAXED); if (i >= p->count) return 0; p->job(p->arg, i); } }
static void g_parallel(void (*job)(void *, unsigned), void *arg, unsigned count)
{
    Par p = { job, arg, count, 0 }; pthread_t t[15]; unsigned n = g_cpus() - 1; if (n > count) n = count ? count - 1 : 0;
    for (unsigned i = 0; i < n; i++) pthread_create(&t[i], 0, par_main, &p);
    par_main(&p);
    for (unsigned i = 0; i < n; i++) pthread_join(t[i], 0);
}
static void g_random(void *out, unsigned n) { while (n) { ssize_t r = getrandom(out, n, 0); if (r <= 0) return; out = (char *)out + r; n -= r; } }

/* ---- sound: up to 16 voices mixed at 48 kHz into ALSA ----------------------------------- */
typedef struct { BarnixSound s; unsigned long long pos; int active; } Voice;
static Voice voices[16]; static int master = 256, snd_started, snd_ok;
static pthread_mutex_t snd_lock = PTHREAD_MUTEX_INITIALIZER;
static void *snd_main(void *arg)
{
    (void)arg; snd_pcm_t *pcm;
    if (snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0) < 0 ||
        snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 48000, 1, 60000) < 0) return 0;
    snd_ok = 1; short buf[512 * 2];
    for (;;) {
        pthread_mutex_lock(&snd_lock);
        for (int i = 0; i < 512; i++) {
            int l = 0, r = 0;
            for (int v = 0; v < 16; v++) {
                Voice *c = &voices[v]; if (!c->active) continue;
                unsigned long long idx = c->pos * c->s.rate / 48000;
                if (idx >= c->s.frames) { if (c->s.loop && c->s.frames) { c->pos = 0; idx = 0; } else { c->active = 0; continue; } }
                int ch = c->s.channels, a, b;
                if (c->s.bits == 16) { const short *d = c->s.data; a = d[idx * ch]; b = d[idx * ch + (ch > 1)]; }
                else { const unsigned char *d = c->s.data; a = (d[idx * ch] - 128) << 8; b = (d[idx * ch + (ch > 1)] - 128) << 8; }
                int vol = c->s.volume, pan = c->s.pan;
                int gl = pan > 0 ? 256 - pan : 256, gr = pan < 0 ? 256 + pan : 256;
                l += a * vol / 256 * gl / 256; r += b * vol / 256 * gr / 256; c->pos++;
            }
            l = l * master / 256; r = r * master / 256;
            buf[i * 2] = l > 32767 ? 32767 : l < -32768 ? -32768 : l; buf[i * 2 + 1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
        }
        pthread_mutex_unlock(&snd_lock);
        snd_pcm_sframes_t n = snd_pcm_writei(pcm, buf, 512);
        if (n < 0) snd_pcm_recover(pcm, (int)n, 1);
    }
}
static int s_device(char *name, unsigned cap) { snprintf(name, cap, "bwine (ALSA)"); return BARNIX_SOUND_CARD; }
static int s_play(const BarnixSound *s)
{
    if (!snd_started) { snd_started = 1; pthread_t t; pthread_create(&t, 0, snd_main, 0); pthread_detach(t); }
    int id = -1; pthread_mutex_lock(&snd_lock);
    for (int i = 0; i < 16; i++) if (!voices[i].active) { voices[i].s = *s; voices[i].pos = 0; voices[i].active = 1; id = i; break; }
    pthread_mutex_unlock(&snd_lock); return id;
}
static void s_stop(int v) { pthread_mutex_lock(&snd_lock); for (int i = 0; i < 16; i++) if (v < 0 || v == i) voices[i].active = 0; pthread_mutex_unlock(&snd_lock); }
static int s_playing(int v) { return v >= 0 && v < 16 && voices[v].active; }
static void s_volume(int v) { master = v < 0 ? 0 : v > 256 ? 256 : v; }
static void s_speaker(unsigned hz) { (void)hz; }

/* ---- not available on the host ---------------------------------------------------------- */
static int unsupported(void) { return -1; }

/* ---- loader ----------------------------------------------------------------------------- */
static int load_be(const char *path, unsigned *entry)
{
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); return -1; }
    Elf32_Ehdr eh; Elf32_Phdr ph[16];
    if (fread(&eh, sizeof eh, 1, f) != 1 || memcmp(eh.e_ident, ELFMAG, 4) || eh.e_ident[EI_CLASS] != ELFCLASS32 || eh.e_machine != EM_386 || eh.e_type != ET_EXEC || eh.e_phnum > 16) {
        fprintf(stderr, "%s: not a Barnix executable (ELF32 i386, ET_EXEC)\n", path); fclose(f); return -1;
    }
    fseek(f, eh.e_phoff, SEEK_SET);
    if (fread(ph, sizeof ph[0], eh.e_phnum, f) != eh.e_phnum) { fclose(f); return -1; }
    void *arena = mmap((void *)APP_LOAD_MIN, APP_STACK_TOP - APP_LOAD_MIN, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (arena != (void *)APP_LOAD_MIN) { perror("bwine: cannot map 0x01000000 (vm.mmap_min_addr?)"); fclose(f); return -1; }
    for (int i = 0; i < eh.e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        if (ph[i].p_type == PT_TLS || ph[i].p_vaddr < APP_LOAD_MIN || ph[i].p_vaddr + ph[i].p_memsz > APP_LOAD_END) { fprintf(stderr, "%s: segment outside the load arena\n", path); fclose(f); return -1; }
        fseek(f, ph[i].p_offset, SEEK_SET);
        if (fread((void *)ph[i].p_vaddr, 1, ph[i].p_filesz, f) != ph[i].p_filesz) { fclose(f); return -1; }
    }
    fclose(f); *entry = eh.e_entry; return 0;
}

/* Barnix programs run in ring 0 and the BDK start code sets up the FPU/SSE through the control
 * registers. Here "mov crN, reg" / "mov reg, crN" trap; they are emulated (reads give a plausible
 * value, writes are ignored: the host already has the FPU and SSE enabled). */
static void on_fault(int sig, siginfo_t *si, void *uc_)
{
    ucontext_t *uc = uc_; greg_t *g = uc->uc_mcontext.gregs;
    const unsigned char *ip = (const unsigned char *)(uintptr_t)g[REG_EIP];
    static const int regs[8] = { REG_EAX, REG_ECX, REG_EDX, REG_EBX, REG_ESP, REG_EBP, REG_ESI, REG_EDI };
    if ((uintptr_t)ip >= APP_LOAD_MIN && (uintptr_t)ip < APP_STACK_TOP && ip[0] == 0x0f && (ip[1] == 0x20 || ip[1] == 0x22) && (ip[2] & 0xc0) == 0xc0) {
        int cr = (ip[2] >> 3) & 7, r = regs[ip[2] & 7];
        if (ip[1] == 0x20) g[r] = cr == 0 ? 0x80010033 : cr == 4 ? 0x00000600 : 0;
        g[REG_EIP] += 3; (void)si; return;
    }
    fprintf(stderr, "bwine: the program faulted (signal %d) at 0x%08x, address 0x%08lx\n", sig, (unsigned)g[REG_EIP], (unsigned long)si->si_addr);
    _exit(139);
}

/* call_be(entry, api, argc, argv): runs the BE's _start on the stack at the top of its arena, as in Barnix. */
int call_be(unsigned entry, const void *api, int argc, const char **argv);
__asm__(".text\n.globl call_be\ncall_be:\n"
        "pushl %ebp\nmovl %esp, %ebp\npushl %ebx\npushl %esi\npushl %edi\n"
        "movl 8(%ebp), %eax\nmovl 12(%ebp), %ecx\nmovl 16(%ebp), %edx\nmovl 20(%ebp), %ebx\n"
        "movl %esp, %esi\nmovl $0x013ffff0, %esp\n"
        "pushl %ebx\npushl %edx\npushl %ecx\ncall *%eax\n"
        "movl %esi, %esp\npopl %edi\npopl %esi\npopl %ebx\npopl %ebp\nret\n");

int main(int argc, char **argv)
{
    const char *root = getenv("BWINE_ROOT"); int a = 1;
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-r") && a + 1 < argc) root = argv[++a];
        else if (!strcmp(argv[a], "-s") && a + 1 < argc) scale = atoi(argv[++a]);
        else { fprintf(stderr, "bwine: unknown option %s\n", argv[a]); return 2; }
    }
    if (a >= argc) { fprintf(stderr, "usage: bwine [-r ROOT] [-s SCALE] program.elf [arguments]\n"); return 2; }
    if (root) snprintf(root_dir, sizeof root_dir, "%s", root);
    else snprintf(root_dir, sizeof root_dir, "%s/.local/share/bwine/root", getenv("HOME") ? getenv("HOME") : ".");
    mkdir(root_dir, 0755);
    char self[1024]; if (!realpath(argv[a], self)) { perror(argv[a]); return 1; }
    struct sigaction sa = {0}; sa.sa_sigaction = on_fault; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, 0); sigaction(SIGILL, &sa, 0); sigaction(SIGBUS, &sa, 0); sigaction(SIGFPE, &sa, 0);
    unsigned entry; if (load_be(self, &entry)) return 1;

    static BarnixAPI api;
    void **slots = (void **)&api; for (unsigned i = 0; i < sizeof api / sizeof(void *); i++) slots[i] = (void *)unsupported;
    api.version = BARNIX_APP_ABI;
    api.puts = c_puts; api.size = f_size; api.read = f_read; api.write = f_write; api.append = f_append;
    api.print = c_print; api.println = c_println; api.clear = c_clear; api.panic = c_panic;
    api.ls = g_nothing; api.pwd = g_nothing; api.df = g_nothing; api.disk_info = g_nothing; api.devices = g_nothing; api.mount_info = g_nothing; api.lsblk = g_nothing;
    api.touch = f_touch; api.rm = f_rm; api.mkdir = f_mkdir; api.cd = f_cd; api.rmdir = f_rmdir; api.stat = f_stat; api.cp = f_cp; api.mv = f_mv;
    api.translate = c_translate; api.getch = g_getch; api.goto_xy = c_goto; api.poll_key = g_poll_key; api.sleep_ms = g_sleep;
    api.current_user = c_user; api.mouse = g_mouse; api.pointer = g_pointer;
    api.getcwd = f_getcwd; api.directory = f_directory; api.present = g_present; api.display = g_display;
    api.key_event = g_key_event; api.motion = g_motion; api.memory = g_memory; api.cpus = g_cpus; api.parallel = g_parallel;
    api.sound_device = s_device; api.speaker = s_speaker; api.sound_play = s_play; api.sound_stop = s_stop; api.sound_playing = s_playing; api.sound_volume = s_volume;
    api.glyph = (unsigned char (*)(unsigned, unsigned))console_glyph_row; api.random = g_random; api.file_mode = f_file_mode; api.disk_space = f_disk_space;

    int pc = argc - a; const char **pv = calloc(pc + 1, sizeof *pv);
    /* The program sees itself as /bin/NAME inside ROOT (a program may read its own file, as a game with an appended pack does). */
    char inroot[1100], linkp[1100], arg0[300];
    const char *base = strrchr(self, '/'); base = base ? base + 1 : self;
    snprintf(inroot, sizeof inroot, "%s/bin", root_dir); mkdir(inroot, 0755);
    snprintf(linkp, sizeof linkp, "%s/bin/%s", root_dir, base);
    unlink(linkp); if (symlink(self, linkp)) {}
    snprintf(arg0, sizeof arg0, "/bin/%s", base);
    pv[0] = arg0; for (int i = 1; i < pc; i++) pv[i] = argv[a + i];
    int status = call_be(entry, &api, pc, pv);
    if (dpy) { XCloseDisplay(dpy); }
    return status;
}
