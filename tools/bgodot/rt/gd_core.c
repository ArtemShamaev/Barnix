/* libgd core: allocator, names, strings, arrays, dictionaries, variant basics, printf. */
#include <stdarg.h>
#include <math.h>
#include <string.h>
#include "gd.h"

/* ---------------------------------------------------------------- allocator */
extern void *gd_plat_arena(size_t *bytes);
static unsigned char *arena, *arena_top, *arena_end;
static void *freelist[260];
static size_t used_bytes;
typedef struct { u32 cls, pad[3]; } Blk;
/* block sizes: powers of two up to 256 bytes, then four steps per power of two (at most 25 % waste) */
static size_t class_size(int c) { if (c < 100) return (size_t)1 << c; int k = (c - 100) / 4, i = (c - 100) % 4 + 1; size_t base = (size_t)1 << k; return base + (size_t)i * (base / 4); }
static int size_class(size_t n)
{
    if (n <= 256) { int c = 4; while (((size_t)1 << c) < n) c++; return c; }
    int k = 8; while (((size_t)1 << (k + 1)) < n) k++;      /* base = 2^k < n <= 2^(k+1) */
    size_t base = (size_t)1 << k, step = base / 4; int i = (int)((n - base + step - 1) / step);
    if (i == 0) i = 1;
    return 100 + k * 4 + (i - 1);
}
void gd_mem_init(void)
{
    size_t n = 0;
    arena = gd_plat_arena(&n);
    if (!arena) gd_fatal("no memory");
    arena = (unsigned char *)(((size_t)arena + 15) & ~(size_t)15);
    arena_top = arena;
    arena_end = arena + n - 64;
}
/* Big blocks (32 KiB and up) come from an address-ordered free list with splitting and merging, so temporary buffers
 * (pack entries, decoded textures) do not strand memory the way size classes do. */
#define BIG 0xFFFFu
#define BIG_MIN (32u << 10)
typedef struct BigFree { size_t size; struct BigFree *next; } BigFree;
static BigFree *big_free;
static void big_release(unsigned char *start, size_t size)     /* start: block start (header included) */
{
    BigFree **pp = &big_free;
    while (*pp && (unsigned char *)*pp < start) pp = &(*pp)->next;
    BigFree *f = (BigFree *)start; f->size = size; f->next = *pp; *pp = f;
    if (f->next && (unsigned char *)f + f->size == (unsigned char *)f->next) { f->size += f->next->size; f->next = f->next->next; }
    if (pp != &big_free) { BigFree *prev = (BigFree *)((char *)pp - offsetof(BigFree, next)); if ((unsigned char *)prev + prev->size == (unsigned char *)f) { prev->size += f->size; prev->next = f->next; f = prev; } }
    if ((unsigned char *)f + f->size == arena_top) {          /* the last block: give it back to the arena */
        BigFree **q = &big_free; while (*q != f) q = &(*q)->next; *q = f->next; arena_top = (unsigned char *)f;
    }
}
static void *big_alloc(size_t n)
{
    size_t sz = (n + sizeof(Blk) + 15) & ~(size_t)15;
    BigFree **best = NULL;
    for (BigFree **pp = &big_free; *pp; pp = &(*pp)->next) if ((*pp)->size >= sz && (!best || (*pp)->size < (*best)->size)) best = pp;
    unsigned char *base;
    if (best) {
        BigFree *f = *best; size_t have = f->size;
        if (have - sz >= 4096) { BigFree *rest = (BigFree *)((unsigned char *)f + sz); rest->size = have - sz; rest->next = f->next; *best = rest; }
        else { *best = f->next; sz = have; }
        base = (unsigned char *)f;
    } else {
        if (arena_top + sz > arena_end) gd_fatal("out of memory (%u KiB used)", (unsigned)(used_bytes >> 10));
        base = arena_top; arena_top += sz;
    }
    memset(base, 0, sz);
    Blk *b = (Blk *)base; b->cls = BIG; b->pad[0] = (u32)sz; b->pad[1] = (u32)(size_t)__builtin_return_address(1) ; { extern void gd_site_big(unsigned, int); gd_site_big(b->pad[1], 1); }
    used_bytes += sz;
    return b + 1;
}
extern unsigned gd_caller2;
long gd_live_cls[300]; unsigned gd_site_key[4096]; long gd_site_cnt[4096];
static void site_add(unsigned a, int d);
void gd_site_big(unsigned a, int d) { site_add(a, d); }
void gd_site_move(void *p, unsigned ra) { Blk *b = (Blk *)p - 1; if (b->cls < 140 || b->cls == BIG) return; site_add(b->pad[1], -1); b->pad[1] = ra; site_add(ra, 1); }
static void site_add(unsigned a, int d) { unsigned h = (a >> 2) & 4095; for (int i = 0; i < 4096; i++, h = (h + 1) & 4095) { if (gd_site_key[h] == a || !gd_site_key[h]) { gd_site_key[h] = a; gd_site_cnt[h] += d; return; } } }
void *gd_alloc(size_t n)
{
    if (n + sizeof(Blk) >= BIG_MIN) return big_alloc(n);
    int c = size_class(n + sizeof(Blk));
    Blk *b = freelist[c];
    size_t sz = (class_size(c) + 15) & ~(size_t)15;
    if (b) freelist[c] = *(void **)(b + 1);
    else {
        if (arena_top + sz > arena_end) gd_fatal("out of memory (%u KiB used)", (unsigned)(used_bytes >> 10));
        b = (Blk *)arena_top;
        arena_top += sz;
    }
    memset(b, 0, sz);
    b->cls = (u32)c; gd_live_cls[c]++; if (c >= 140) { b->pad[1] = gd_caller2 ? gd_caller2 : (u32)(size_t)__builtin_return_address(0); site_add(b->pad[1], 1); }
    used_bytes += sz;
    return b + 1;
}
void gd_free(void *p)
{
    if (!p) return;
    Blk *b = (Blk *)p - 1;
    if (b->cls == BIG) { extern void gd_site_big(unsigned, int); gd_site_big(b->pad[1], -1); size_t sz = b->pad[0]; used_bytes -= sz; big_release((unsigned char *)b, sz); return; }
    int c = (int)b->cls; gd_live_cls[c]--; if (c >= 140) site_add(b->pad[1], -1);
    used_bytes -= (class_size(c) + 15) & ~(size_t)15;
    *(void **)p = freelist[c];
    freelist[c] = b;
}
size_t gd_mem_top(void) { return (size_t)(arena_top - arena); }
size_t gd_mem_used(void) { return used_bytes; }
static void *gd_realloc(void *p, size_t oldn, size_t n)
{
    void *q = gd_alloc(n);
    if (p) { memcpy(q, p, oldn < n ? oldn : n); gd_free(p); }
    return q;
}

/* ---------------------------------------------------------------- names */
static char **names; static u32 nnames, cnames; static u32 *ntab; static u32 ntab_cap;
static u32 hash_bytes(const char *s, u32 n)
{
    u32 h = 2166136261u;
    for (u32 i = 0; i < n; i++) h = (h ^ (u8)s[i]) * 16777619u;
    return h ? h : 1;
}
u32 intern_n(const char *s, u32 n)
{
    if (!ntab) {
        ntab_cap = 4096;
        ntab = gd_alloc(ntab_cap * 4);
        for (u32 i = 0; i < (u32)GD_NAME_COUNT; i++) intern(gd_name_table[i]);
    }
    u32 h = hash_bytes(s, n), i = h & (ntab_cap - 1);
    while (ntab[i]) {
        const char *e = names[ntab[i] - 1];
        if (!strncmp(e, s, n) && !e[n]) return ntab[i] - 1;
        i = (i + 1) & (ntab_cap - 1);
    }
    if (nnames == cnames) { names = gd_realloc(names, cnames * sizeof(char *), (cnames ? cnames * 2 : 1024) * sizeof(char *)); cnames = cnames ? cnames * 2 : 1024; }
    char *c = gd_alloc(n + 1);
    memcpy(c, s, n);
    names[nnames] = c;
    ntab[i] = ++nnames;
    if (nnames * 2 > ntab_cap) {   /* rehash */
        u32 *old = ntab, oc = ntab_cap;
        ntab_cap *= 2;
        ntab = gd_alloc(ntab_cap * 4);
        for (u32 k = 0; k < oc; k++) if (old[k]) {
            const char *e = names[old[k] - 1];
            u32 j = hash_bytes(e, (u32)strlen(e)) & (ntab_cap - 1);
            while (ntab[j]) j = (j + 1) & (ntab_cap - 1);
            ntab[j] = old[k];
        }
        gd_free(old);
    }
    return nnames - 1;
}
u32 intern(const char *s) { return intern_n(s, (u32)strlen(s)); }
const char *name_of(u32 id) { return id < nnames ? names[id] : "?"; }

/* ---------------------------------------------------------------- printf */
static int put_str(char *out, size_t cap, size_t pos, const char *s, int n)
{
    for (int i = 0; i < n; i++) { if (pos + 1 < cap) out[pos] = s[i]; pos++; }
    return (int)pos;
}
static int fmt_u64(char *buf, unsigned long long v, int base, int upper)
{
    char t[24]; int n = 0;
    if (!v) t[n++] = '0';
    while (v) { int d = (int)(v % base); t[n++] = (char)(d < 10 ? '0' + d : (upper ? 'A' : 'a') + d - 10); v /= base; }
    for (int i = 0; i < n; i++) buf[i] = t[n - 1 - i];
    return n;
}
/* fixed notation with prec decimals */
static int fmt_fixed(char *buf, double x, int prec)
{
    int n = 0;
    if (x != x) { memcpy(buf, "nan", 3); return 3; }
    if (x < 0 || (x == 0 && 1 / x < 0)) { buf[n++] = '-'; x = -x; }
    if (x > 1e300) { memcpy(buf + n, "inf", 3); return n + 3; }
    double scale = 1; for (int i = 0; i < prec; i++) scale *= 10;
    double r = x * scale;
    if (r < 9.0e15) {
        unsigned long long v = (unsigned long long)(r + 0.5);
        unsigned long long ip = v / (unsigned long long)scale, fp = v % (unsigned long long)scale;
        n += fmt_u64(buf + n, ip, 10, 0);
        if (prec) {
            buf[n++] = '.';
            char t[24]; int fl = fmt_u64(t, fp, 10, 0);
            for (int i = fl; i < prec; i++) buf[n++] = '0';
            memcpy(buf + n, t, fl); n += fl;
        }
        return n;
    }
    n += fmt_u64(buf + n, (unsigned long long)x, 10, 0);
    return n;
}
/* shortest-ish representation, as GDScript's str(float): up to 14 significant digits */
int gd_fmt_double(char *buf, double x)
{
    int n = 0;
    if (x != x) { memcpy(buf, "nan", 3); return 3; }
    if (x < 0) { buf[n++] = '-'; x = -x; }
    if (x > 1e300) { memcpy(buf + n, "inf", 3); return n + 3; }
    if (x == 0) { memcpy(buf + n, "0.0", 3); return n + 3; }
    int e = (int)floor(log10(x));
    if (e < -5 || e >= 15) {   /* scientific */
        double m = x / pow(10.0, e);
        if (m >= 10) { m /= 10; e++; } else if (m < 1) { m *= 10; e--; }
        n += fmt_fixed(buf + n, m, 5);
        while (buf[n - 1] == '0') n--;
        if (buf[n - 1] == '.') n--;
        buf[n++] = 'e'; if (e < 0) { buf[n++] = '-'; e = -e; } else buf[n++] = '+';
        if (e < 10) buf[n++] = '0';
        n += fmt_u64(buf + n, (unsigned long long)e, 10, 0);
        return n;
    }
    int dec = 14 - 1 - e; if (dec < 1) dec = 1; if (dec > 15) dec = 15;
    int len = fmt_fixed(buf + n, x, dec);
    int has_dot = 0;
    for (int i = n; i < n + len; i++) if (buf[i] == '.') has_dot = 1;
    n += len;
    if (has_dot) { while (buf[n - 1] == '0') n--; if (buf[n - 1] == '.') { buf[n++] = '0'; } }
    else { buf[n++] = '.'; buf[n++] = '0'; }
    return n;
}
static int vsn(char *out, size_t cap, const char *f, va_list ap)
{
    size_t pos = 0;
    for (; *f; f++) {
        if (*f != '%') { pos = (size_t)put_str(out, cap, pos, f, 1); continue; }
        f++;
        int left = 0, zero = 0, plus = 0, width = 0, prec = -1, lng = 0;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else if (*f == '+') plus = 1; else if (*f == ' ' || *f == '#') {} else break; }
        if (*f == '*') { width = va_arg(ap, int); f++; } else while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
        if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = va_arg(ap, int); f++; } else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0'; }
        while (*f == 'l' || *f == 'z' || *f == 'h') { if (*f == 'l') lng++; f++; }
        char tmp[400]; int n = 0; const char *src = tmp;
        char c = *f;
        if (c == '%') { tmp[n++] = '%'; }
        else if (c == 'c') { tmp[n++] = (char)va_arg(ap, int); }
        else if (c == 's') { src = va_arg(ap, const char *); if (!src) src = "(null)"; n = (int)strlen(src); if (prec >= 0 && n > prec) n = prec; }
        else if (c == 'd' || c == 'i') {
            long long v = lng >= 2 ? va_arg(ap, long long) : va_arg(ap, int);
            if (v < 0) { tmp[n++] = '-'; v = -v; } else if (plus) tmp[n++] = '+';
            n += fmt_u64(tmp + n, (unsigned long long)v, 10, 0);
        } else if (c == 'u' || c == 'x' || c == 'X') {
            unsigned long long v = lng >= 2 ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned);
            n = fmt_u64(tmp, v, c == 'u' ? 10 : 16, c == 'X');
        } else if (c == 'f' || c == 'F') {
            double v = va_arg(ap, double); if (plus && v >= 0) tmp[n++] = '+';
            n += fmt_fixed(tmp + n, v, prec < 0 ? 6 : prec);
        } else if (c == 'g' || c == 'e') {
            double v = va_arg(ap, double); n = gd_fmt_double(tmp, v);
        } else { tmp[n++] = '%'; tmp[n++] = c; }
        int pad = width - n; if (pad < 0) pad = 0;
        if (!left && !zero) for (int i = 0; i < pad; i++) pos = (size_t)put_str(out, cap, pos, " ", 1);
        if (!left && zero && n && (src[0] == '-' || src[0] == '+') && c != 's') { pos = (size_t)put_str(out, cap, pos, src, 1); src++; n--; }
        if (!left && zero) for (int i = 0; i < pad; i++) pos = (size_t)put_str(out, cap, pos, "0", 1);
        pos = (size_t)put_str(out, cap, pos, src, n);
        if (left) for (int i = 0; i < pad; i++) pos = (size_t)put_str(out, cap, pos, " ", 1);
        if (!c) break;
    }
    if (cap) out[pos < cap ? pos : cap - 1] = 0;
    return (int)pos;
}
int gd_snprintf(char *out, size_t cap, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int r = vsn(out, cap, fmt, ap);
    va_end(ap);
    return r;
}
void gd_printf(const char *fmt, ...)
{
    char buf[1024];
    va_list ap; va_start(ap, fmt);
    vsn(buf, sizeof buf, fmt, ap);
    va_end(ap);
    gd_print(buf);
}
extern void gd_plat_fatal(const char *msg);
void gd_fatal(const char *fmt, ...)
{
    char buf[512];
    va_list ap; va_start(ap, fmt);
    vsn(buf, sizeof buf, fmt, ap);
    va_end(ap);
    gd_plat_fatal(buf);
}

/* ---------------------------------------------------------------- variants */
Var v_bool(int b) { Var v = {T_BOOL, {0}}; v.u.i = b != 0; return v; }
Var v_int(i64 i) { Var v = {T_INT, {0}}; v.u.i = i; return v; }
Var v_float(double f) { Var v = {T_FLOAT, {0}}; v.u.f = f; return v; }
Var v_vec2(float x, float y) { Var v = {T_VEC2, {0}}; v.u.v[0] = x; v.u.v[1] = y; return v; }
Var v_vec2i(int x, int y) { Var v = {T_VEC2I, {0}}; v.u.v[0] = (float)x; v.u.v[1] = (float)y; return v; }
Var v_vec3(float x, float y, float z) { Var v = {T_VEC3, {0}}; v.u.v[0] = x; v.u.v[1] = y; v.u.v[2] = z; return v; }
Var v_vec3i(int x, int y, int z) { Var v = {T_VEC3I, {0}}; v.u.v[0] = (float)x; v.u.v[1] = (float)y; v.u.v[2] = (float)z; return v; }
Var v_vec4(float x, float y, float z, float w) { Var v = {T_VEC4, {0}}; v.u.v[0] = x; v.u.v[1] = y; v.u.v[2] = z; v.u.v[3] = w; return v; }
Var v_color(float r, float g, float b, float a) { Var v = {T_COLOR, {0}}; v.u.v[0] = r; v.u.v[1] = g; v.u.v[2] = b; v.u.v[3] = a; return v; }
Var v_rect2(float x, float y, float w, float h) { Var v = {T_RECT2, {0}}; v.u.v[0] = x; v.u.v[1] = y; v.u.v[2] = w; v.u.v[3] = h; return v; }
unsigned gd_caller2;
Var v_strn(const char *s, u32 n)
{
    gd_caller2 = (unsigned)(size_t)__builtin_return_address(0);
    Str *p = gd_alloc(sizeof(Str) + n); gd_caller2 = 0;
    p->h.rc = 1; p->h.kind = K_STR; p->len = n;
    memcpy(p->s, s, n);
    p->hash = hash_bytes(s, n);
    Var v = {T_STR, {0}}; v.u.p = p;
    return v;
}
Var v_str(const char *s) { unsigned ra = (unsigned)(size_t)__builtin_return_address(0); Var v = v_strn(s, (u32)strlen(s)); extern void gd_site_move(void *, unsigned); gd_site_move(v.u.p, ra); return v; }
Var v_obj(Obj *o)
{
    Var v = {T_OBJ, {0}};
    v.u.p = o;
    if (o) o->h.rc++;
    return v;
}
Var v_basis(const float m[9]) { Box *b = gd_alloc(sizeof(Box)); b->h.rc = 1; b->h.kind = K_BOX; memcpy(b->f, m, 36); Var v = {T_BASIS, {0}}; v.u.p = b; return v; }
Var v_xform(const float m[12]) { Box *b = gd_alloc(sizeof(Box)); b->h.rc = 1; b->h.kind = K_BOX; memcpy(b->f, m, 48); Var v = {T_XFORM, {0}}; v.u.p = b; return v; }
Var v_array(void) { Var v = {T_ARRAY, {0}}; v.u.p = arr_new(); return v; }
Var v_dict(void) { Var v = {T_DICT, {0}}; v.u.p = dict_new(); return v; }
Var v_dup(Var v) { if (V_IS_HEAP(v) && v.u.p) ((Hdr *)v.u.p)->rc++; return v; }
static void free_heap(Var *v);
void v_drop(Var *v)
{
    if (V_IS_HEAP(*v) && v->u.p) {
        Hdr *h = v->u.p;
        if (--h->rc == 0) free_heap(v);
    }
    v->t = T_NIL;
}
static void free_heap(Var *v)
{
    Hdr *h = v->u.p;
    switch (h->kind) {
    case K_ARR: { Arr *a = (Arr *)h; for (u32 i = 0; i < a->n; i++) v_drop(&a->a[i]); gd_free(a->a); gd_free(a); break; }
    case K_DICT: { Dict *d = (Dict *)h; for (u32 i = 0; i < d->used; i++) if (d->e[i].live) { v_drop(&d->e[i].k); v_drop(&d->e[i].v); } gd_free(d->e); gd_free(d->idx); gd_free(d); break; }
    case K_CALL: { Callable *c = (Callable *)h; v_drop(&c->target); for (u32 i = 0; i < c->ncap; i++) v_drop(&c->cap[i]); for (u32 i = 0; i < c->nbound; i++) v_drop(&c->bound[i]); gd_free(c->cap); gd_free(c->bound); gd_free(c); break; }
    case K_SIG: { Signal *s = (Signal *)h; v_drop(&s->obj); gd_free(s); break; }
    case K_OBJ: { Obj *o = (Obj *)h; obj_free_now(o); break; }
    default: gd_free(h);
    }
}

/* ---------------------------------------------------------------- arrays */
Arr *arr_new(void) { Arr *a = gd_alloc(sizeof(Arr)); a->h.rc = 1; a->h.kind = K_ARR; return a; }
static void arr_grow(Arr *a, u32 need)
{
    if (need <= a->cap) return;
    u32 nc = a->cap ? a->cap * 2 : 4;
    while (nc < need) nc *= 2;
    a->a = gd_realloc(a->a, a->cap * sizeof(Var), nc * sizeof(Var));
    a->cap = nc;
}
void arr_push(Arr *a, Var v) { arr_grow(a, a->n + 1); a->a[a->n++] = v_dup(v); }
Var arr_pop(Arr *a) { if (!a->n) return V_NIL; Var v = a->a[--a->n]; a->a[a->n] = V_NIL; return v; }
void arr_insert(Arr *a, i64 i, Var v)
{
    if (i < 0) i += a->n;
    if (i < 0) i = 0;
    if (i > (i64)a->n) i = a->n;
    arr_grow(a, a->n + 1);
    memmove(&a->a[i + 1], &a->a[i], (a->n - (u32)i) * sizeof(Var));
    a->a[i] = v_dup(v);
    a->n++;
}
void arr_remove(Arr *a, i64 i)
{
    if (i < 0) i += a->n;
    if (i < 0 || i >= (i64)a->n) return;
    v_drop(&a->a[i]);
    memmove(&a->a[i], &a->a[i + 1], (a->n - (u32)i - 1) * sizeof(Var));
    a->n--;
    a->a[a->n] = V_NIL;
}
void arr_resize(Arr *a, i64 n)
{
    if (n < 0) n = 0;
    if ((u32)n < a->n) { for (u32 i = (u32)n; i < a->n; i++) v_drop(&a->a[i]); a->n = (u32)n; return; }
    arr_grow(a, (u32)n);
    for (u32 i = a->n; i < (u32)n; i++) {
        Var z = V_NIL;
        switch (a->ptype) {
        case 1: case 4: z = v_float(0); break;                 /* PackedFloat32/64 */
        case 2: case 3: z = v_int(0); break;                   /* PackedInt32/Byte */
        case 5: z = v_vec3(0, 0, 0); break;
        case 6: z = v_vec2(0, 0); break;
        case 7: z = v_color(0, 0, 0, 1); break;
        case 8: z = v_str(""); break;
        }
        a->a[i] = z;
    }
    a->n = (u32)n;
}

/* ---------------------------------------------------------------- dictionaries */
Dict *dict_new(void) { Dict *d = gd_alloc(sizeof(Dict)); d->h.rc = 1; d->h.kind = K_DICT; return d; }
u32 v_hash(Var v)
{
    switch (v.t) {
    case T_STR: return ((Str *)v.u.p)->hash;
    case T_BOOL: case T_INT: return (u32)(v.u.i * 2654435761u) | 1;
    case T_FLOAT: { i64 i = (i64)v.u.f; return (i == v.u.f) ? (u32)(i * 2654435761u) | 1 : hash_bytes((const char *)&v.u.f, 8); }
    case T_VEC2: case T_VEC2I: { float t[2] = { v.u.v[0] + 0.f, v.u.v[1] + 0.f }; return hash_bytes((const char *)t, 8) ^ v.t; }
    case T_VEC3: case T_VEC3I: { float t[3] = { v.u.v[0] + 0.f, v.u.v[1] + 0.f, v.u.v[2] + 0.f }; return hash_bytes((const char *)t, 12) ^ v.t; }
    case T_VEC4: case T_COLOR: case T_RECT2: case T_RECT2I: return hash_bytes((const char *)v.u.v, 16) ^ v.t;
    case T_OBJ: case T_ARRAY: case T_DICT: case T_CALLABLE: return (u32)(size_t)v.u.p * 2654435761u | 1;
    }
    return 1;
}
static void dict_rehash(Dict *d, u32 icap)
{
    gd_free(d->idx);
    d->idx = gd_alloc(icap * sizeof(int));
    d->icap = icap;
    for (u32 i = 0; i < icap; i++) d->idx[i] = -1;
    for (u32 i = 0; i < d->used; i++) if (d->e[i].live) {
        u32 j = d->e[i].hash & (icap - 1);
        while (d->idx[j] >= 0) j = (j + 1) & (icap - 1);
        d->idx[j] = (int)i;
    }
}
static void dict_compact(Dict *d)
{
    u32 w = 0;
    for (u32 i = 0; i < d->used; i++) if (d->e[i].live) { if (w != i) d->e[w] = d->e[i]; w++; }
    for (u32 i = w; i < d->used; i++) memset(&d->e[i], 0, sizeof(DEnt));
    d->used = w;
}
static int dict_slot(Dict *d, Var k, u32 h)
{
    if (!d->icap) return -1;
    u32 j = h & (d->icap - 1);
    while (d->idx[j] != -1) {
        int e = d->idx[j];
        if (e >= 0 && d->e[e].live && d->e[e].hash == h && v_equal(d->e[e].k, k)) return (int)j;
        j = (j + 1) & (d->icap - 1);
    }
    return -1;
}
Var *dict_find(Dict *d, Var k)
{
    int s = dict_slot(d, k, v_hash(k));
    return s < 0 ? NULL : &d->e[d->idx[s]].v;
}
void dict_set(Dict *d, Var k, Var v)
{
    u32 h = v_hash(k);
    int s = dict_slot(d, k, h);
    if (s >= 0) { Var *p = &d->e[d->idx[s]].v; Var old = *p; *p = v_dup(v); v_drop(&old); return; }
    if (d->used == d->cap) {
        if (d->n < d->used / 2 + 1 && d->used) dict_compact(d);
        else {
            u32 nc = d->cap ? d->cap * 2 : 4;
            d->e = gd_realloc(d->e, d->cap * sizeof(DEnt), nc * sizeof(DEnt));
            d->cap = nc;
        }
        dict_rehash(d, d->cap * 2);
    }
    DEnt *e = &d->e[d->used];
    e->k = v_dup(k); e->v = v_dup(v); e->hash = h; e->live = 1;
    u32 j = h & (d->icap - 1);
    while (d->idx[j] >= 0) j = (j + 1) & (d->icap - 1);
    d->idx[j] = (int)d->used++;
    d->n++;
}
int dict_erase(Dict *d, Var k)
{
    int s = dict_slot(d, k, v_hash(k));
    if (s < 0) return 0;
    DEnt *e = &d->e[d->idx[s]];
    v_drop(&e->k); v_drop(&e->v);
    e->live = 0;
    d->idx[s] = -2;   /* tombstone */
    d->n--;
    return 1;
}
void dict_clear(Dict *d)
{
    for (u32 i = 0; i < d->used; i++) if (d->e[i].live) { v_drop(&d->e[i].k); v_drop(&d->e[i].v); }
    memset(d->e, 0, d->cap * sizeof(DEnt));
    d->used = d->n = 0;
    if (d->icap) for (u32 i = 0; i < d->icap; i++) d->idx[i] = -1;
}
Var dict_get(Dict *d, Var k, Var dflt) { Var *p = dict_find(d, k); return p ? *p : dflt; }
int dict_next(Dict *d, int *it, Var **k, Var **v)
{
    while ((u32)*it < d->used) {
        DEnt *e = &d->e[(*it)++];
        if (e->live) { *k = &e->k; *v = &e->v; return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- conversions */
int v_truthy(Var v)
{
    switch (v.t) {
    case T_NIL: return 0;
    case T_BOOL: case T_INT: return v.u.i != 0;
    case T_FLOAT: return v.u.f != 0;
    case T_STR: return ((Str *)v.u.p)->len != 0;
    case T_ARRAY: return ((Arr *)v.u.p)->n != 0;
    case T_DICT: return ((Dict *)v.u.p)->n != 0;
    case T_OBJ: return v.u.p != NULL && !((Obj *)v.u.p)->freed;
    }
    return 1;
}
double v_num(Var v) { return v.t == T_FLOAT ? v.u.f : (double)v.u.i; }
i64 v_toint(Var v)
{
    if (v.t == T_FLOAT) return (i64)v.u.f;
    if (v.t == T_INT || v.t == T_BOOL) return v.u.i;
    if (v.t == T_STR) { const char *s = ((Str *)v.u.p)->s; i64 r = 0; int neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') r = r * 10 + *s++ - '0'; return neg ? -r : r; }
    return 0;
}
const char *v_cstr(Var *v) { return v->t == T_STR ? ((Str *)v->u.p)->s : ""; }
const char *v_typename(Var v)
{
    static const char *const n[] = {"Nil", "bool", "int", "float", "String", "Vector2", "Vector2i", "Vector3", "Vector3i", "Vector4", "Color", "Rect2", "Basis", "Transform3D", "Array", "Dictionary", "Object", "Callable", "Signal", "Type", "Rect2i"};
    return n[v.t];
}
static void sb_add(Arr *dummy, char **buf, u32 *len, u32 *cap, const char *s, u32 n)
{
    (void)dummy;
    if (*len + n + 1 > *cap) { u32 nc = *cap ? *cap * 2 : 64; while (nc < *len + n + 1) nc *= 2; *buf = gd_realloc(*buf, *cap, nc); *cap = nc; }
    memcpy(*buf + *len, s, n); *len += n; (*buf)[*len] = 0;
}
static void tostr_into(Var v, char **buf, u32 *len, u32 *cap, int quote)
{
    char t[96];
    switch (v.t) {
    case T_NIL: sb_add(0, buf, len, cap, "<null>", 6); return;
    case T_BOOL: sb_add(0, buf, len, cap, v.u.i ? "true" : "false", v.u.i ? 4 : 5); return;
    case T_INT: sb_add(0, buf, len, cap, t, (u32)gd_snprintf(t, sizeof t, "%lld", (long long)v.u.i)); return;
    case T_FLOAT: sb_add(0, buf, len, cap, t, (u32)gd_fmt_double(t, v.u.f)); t[0] = 0; return;
    case T_STR: { Str *s = v.u.p; if (quote) sb_add(0, buf, len, cap, "\"", 1); sb_add(0, buf, len, cap, s->s, s->len); if (quote) sb_add(0, buf, len, cap, "\"", 1); return; }
    case T_VEC2: case T_VEC2I: case T_VEC3: case T_VEC3I: case T_VEC4: case T_COLOR: case T_RECT2: {
        int n = (v.t == T_VEC2 || v.t == T_VEC2I) ? 2 : (v.t == T_VEC3 || v.t == T_VEC3I) ? 3 : 4;
        sb_add(0, buf, len, cap, "(", 1);
        for (int i = 0; i < n; i++) {
            if (i) sb_add(0, buf, len, cap, ", ", 2);
            char b2[48]; int k;
            if (v.t == T_VEC2I || v.t == T_VEC3I) k = gd_snprintf(b2, sizeof b2, "%d", (int)v.u.v[i]); else k = gd_fmt_double(b2, v.u.v[i]);
            sb_add(0, buf, len, cap, b2, (u32)k);
        }
        sb_add(0, buf, len, cap, ")", 1);
        return; }
    case T_ARRAY: { Arr *a = v.u.p; sb_add(0, buf, len, cap, "[", 1); for (u32 i = 0; i < a->n; i++) { if (i) sb_add(0, buf, len, cap, ", ", 2); tostr_into(a->a[i], buf, len, cap, 1); } sb_add(0, buf, len, cap, "]", 1); return; }
    case T_DICT: { Dict *d = v.u.p; int it = 0; Var *k, *x; int first = 1; sb_add(0, buf, len, cap, "{", 1);
        while (dict_next(d, &it, &k, &x)) { if (!first) sb_add(0, buf, len, cap, ", ", 2); first = 0; tostr_into(*k, buf, len, cap, 1); sb_add(0, buf, len, cap, ": ", 2); tostr_into(*x, buf, len, cap, 1); }
        sb_add(0, buf, len, cap, "}", 1); return; }
    case T_OBJ: { Obj *o = v.u.p; if (!o) { sb_add(0, buf, len, cap, "<null>", 6); return; } int n = gd_snprintf(t, sizeof t, "<%s#%d>", o->cls ? name_of(o->cls->name) : "Object", (int)((size_t)o >> 4 & 0xffff)); sb_add(0, buf, len, cap, t, (u32)n); return; }
    default: sb_add(0, buf, len, cap, v_typename(v), (u32)strlen(v_typename(v)));
    }
}
Var v_tostr(Var v)
{
    if (v.t == T_STR) return v_dup(v);
    char *buf = NULL; u32 len = 0, cap = 0;
    tostr_into(v, &buf, &len, &cap, 0);
    Var r = v_strn(buf ? buf : "", len);
    gd_free(buf);
    return r;
}
Var bi_str_cat(Var a, Var b)
{
    Str *x = a.u.p, *y = b.u.p;
    Str *p = gd_alloc(sizeof(Str) + x->len + y->len);
    p->h.rc = 1; p->h.kind = K_STR; p->len = x->len + y->len;
    memcpy(p->s, x->s, x->len); memcpy(p->s + x->len, y->s, y->len);
    p->hash = hash_bytes(p->s, p->len);
    Var v = {T_STR, {0}}; v.u.p = p;
    return v;
}
int v_equal(Var a, Var b)
{
    if (a.t != b.t) {
        if ((a.t == T_INT || a.t == T_FLOAT || a.t == T_BOOL) && (b.t == T_INT || b.t == T_FLOAT || b.t == T_BOOL)) return v_num(a) == v_num(b);
        return 0;
    }
    switch (a.t) {
    case T_NIL: return 1;
    case T_BOOL: case T_INT: return a.u.i == b.u.i;
    case T_FLOAT: return a.u.f == b.u.f;
    case T_STR: { Str *x = a.u.p, *y = b.u.p; return x == y || (x->len == y->len && !memcmp(x->s, y->s, x->len)); }
    case T_VEC2: case T_VEC2I: return a.u.v[0] == b.u.v[0] && a.u.v[1] == b.u.v[1];
    case T_VEC3: case T_VEC3I: return a.u.v[0] == b.u.v[0] && a.u.v[1] == b.u.v[1] && a.u.v[2] == b.u.v[2];
    case T_VEC4: case T_COLOR: case T_RECT2: case T_RECT2I: return !memcmp(a.u.v, b.u.v, 16);
    case T_BASIS: return !memcmp(((Box *)a.u.p)->f, ((Box *)b.u.p)->f, 36);
    case T_XFORM: return !memcmp(((Box *)a.u.p)->f, ((Box *)b.u.p)->f, 48);
    case T_ARRAY: { Arr *x = a.u.p, *y = b.u.p; if (x == y) return 1; if (x->n != y->n) return 0; for (u32 i = 0; i < x->n; i++) if (!v_equal(x->a[i], y->a[i])) return 0; return 1; }
    case T_DICT: { Dict *x = a.u.p, *y = b.u.p; if (x == y) return 1; if (x->n != y->n) return 0; int it = 0; Var *k, *v; while (dict_next(x, &it, &k, &v)) { Var *o = dict_find(y, *k); if (!o || !v_equal(*v, *o)) return 0; } return 1; }
    case T_CALLABLE: { Callable *x = a.u.p, *y = b.u.p; return x == y || (x->name && x->name == y->name && v_equal(x->target, y->target)); }
    default: return a.u.p == b.u.p;
    }
}
int v_compare(Var a, Var b, int *ok)
{
    *ok = 1;
    if ((a.t == T_INT || a.t == T_FLOAT || a.t == T_BOOL) && (b.t == T_INT || b.t == T_FLOAT || b.t == T_BOOL)) {
        if (a.t != T_FLOAT && b.t != T_FLOAT) return a.u.i < b.u.i ? -1 : a.u.i > b.u.i;
        double x = v_num(a), y = v_num(b);
        return x < y ? -1 : x > y;
    }
    if (a.t == T_STR && b.t == T_STR) { Str *x = a.u.p, *y = b.u.p; u32 n = x->len < y->len ? x->len : y->len; int c = memcmp(x->s, y->s, n); if (c) return c < 0 ? -1 : 1; return x->len < y->len ? -1 : x->len > y->len; }
    if (a.t == b.t && (a.t == T_VEC2 || a.t == T_VEC2I || a.t == T_VEC3 || a.t == T_VEC3I)) {
        int n = (a.t == T_VEC2 || a.t == T_VEC2I) ? 2 : 3;
        for (int i = 0; i < n; i++) { if (a.u.v[i] < b.u.v[i]) return -1; if (a.u.v[i] > b.u.v[i]) return 1; }
        return 0;
    }
    if (a.t == T_ARRAY && b.t == T_ARRAY) {
        Arr *x = a.u.p, *y = b.u.p;
        for (u32 i = 0; i < x->n && i < y->n; i++) { int c = v_compare(x->a[i], y->a[i], ok); if (c) return c; }
        return x->n < y->n ? -1 : x->n > y->n;
    }
    *ok = 0;
    return 0;
}
