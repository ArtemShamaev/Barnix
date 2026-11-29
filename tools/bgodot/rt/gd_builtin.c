/* libgd builtins: operators, math types, String/Array/Dictionary methods, global functions. */
#include <math.h>
#include <string.h>
#include "gd.h"

enum { B_ADD, B_SUB, B_MUL, B_DIV, B_MOD, B_POW, B_EQ, B_NE, B_LT, B_LE, B_GT, B_GE, B_BAND, B_BOR, B_BXOR, B_SHL, B_SHR, B_IN, B_NOTIN };
#define IS_NUM(v) ((v).t == T_INT || (v).t == T_FLOAT || (v).t == T_BOOL)
#define IS_VEC(t) ((t) == T_VEC2 || (t) == T_VEC3 || (t) == T_VEC4 || (t) == T_VEC2I || (t) == T_VEC3I || (t) == T_COLOR)
static int vdim(u32 t) { return (t == T_VEC2 || t == T_VEC2I) ? 2 : (t == T_VEC3 || t == T_VEC3I) ? 3 : 4; }
static int is_int_vec(u32 t) { return t == T_VEC2I || t == T_VEC3I; }
static Var vmake(u32 t, const float *c)
{
    Var v = {t, {0}};
    for (int i = 0; i < 4; i++) v.u.v[i] = c[i];
    if (is_int_vec(t)) for (int i = 0; i < 4; i++) v.u.v[i] = (float)(int)v.u.v[i];
    return v;
}
static float fa(Var v) { return (float)v_num(v); }

/* ---------------------------------------------------------------- random */
static u32 rng_s0 = 0x12345678, rng_s1 = 0x9e3779b9;
void gd_seed(u32 s) { rng_s0 = s * 2654435761u + 1; rng_s1 = s ^ 0x9e3779b9; for (int i = 0; i < 8; i++) gd_randi(); }
u32 gd_randi(void)
{
    u32 x = rng_s0, y = rng_s1;   /* xorshift64-ish */
    rng_s0 = y;
    x ^= x << 23; x ^= x >> 17; x ^= y ^ (y >> 26);
    rng_s1 = x;
    return x + y;
}
double gd_randf(void) { return (gd_randi() >> 8) / 16777216.0; }

/* ---------------------------------------------------------------- matrices (Basis row-major m[r*3+c], Transform3D = basis + origin) */
static void mat_mul(const float *a, const float *b, float *o)
{
    float t[9];
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) t[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
    memcpy(o, t, 36);
}
static void mat_vec(const float *m, const float *v, float *o) { float x = m[0] * v[0] + m[1] * v[1] + m[2] * v[2], y = m[3] * v[0] + m[4] * v[1] + m[5] * v[2], z = m[6] * v[0] + m[7] * v[1] + m[8] * v[2]; o[0] = x; o[1] = y; o[2] = z; }
static void mat_ident(float *m) { memset(m, 0, 36); m[0] = m[4] = m[8] = 1; }
static void mat_axis_angle(const float *ax, float ang, float *m)
{
    float l = sqrtf(ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]);
    if (l == 0) { mat_ident(m); return; }
    float x = ax[0] / l, y = ax[1] / l, z = ax[2] / l, c = cosf(ang), s = sinf(ang), t = 1 - c;
    m[0] = t * x * x + c; m[1] = t * x * y - s * z; m[2] = t * x * z + s * y;
    m[3] = t * x * y + s * z; m[4] = t * y * y + c; m[5] = t * y * z - s * x;
    m[6] = t * x * z - s * y; m[7] = t * y * z + s * x; m[8] = t * z * z + c;
}
static void mat_euler(const float *e, float *m)   /* YXZ order, as Basis.from_euler */
{
    float cx = cosf(e[0]), sx = sinf(e[0]), cy = cosf(e[1]), sy = sinf(e[1]), cz = cosf(e[2]), sz = sinf(e[2]);
    m[0] = cy * cz + sy * sx * sz; m[1] = -cy * sz + sy * sx * cz; m[2] = sy * cx;
    m[3] = cx * sz; m[4] = cx * cz; m[5] = -sx;
    m[6] = -sy * cz + cy * sx * sz; m[7] = sy * sz + cy * sx * cz; m[8] = cy * cx;
}
static void mat_get_euler(const float *m, float *e)
{
    float sx = -m[5];
    if (sx < -1) sx = -1; if (sx > 1) sx = 1;
    e[0] = asinf(sx);
    if (fabsf(sx) < 0.99999f) { e[1] = atan2f(m[2], m[8]); e[2] = atan2f(m[3], m[4]); }
    else { e[1] = atan2f(-m[6], m[0]); e[2] = 0; }
}
static float mat_det(const float *m) { return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]); }
static void mat_inv(const float *m, float *o)
{
    float d = mat_det(m); if (d == 0) d = 1e-20f; d = 1 / d;
    float t[9] = {
        (m[4] * m[8] - m[5] * m[7]) * d, (m[2] * m[7] - m[1] * m[8]) * d, (m[1] * m[5] - m[2] * m[4]) * d,
        (m[5] * m[6] - m[3] * m[8]) * d, (m[0] * m[8] - m[2] * m[6]) * d, (m[2] * m[3] - m[0] * m[5]) * d,
        (m[3] * m[7] - m[4] * m[6]) * d, (m[1] * m[6] - m[0] * m[7]) * d, (m[0] * m[4] - m[1] * m[3]) * d };
    memcpy(o, t, 36);
}
static void mat_transpose(const float *m, float *o) { float t[9] = { m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8] }; memcpy(o, t, 36); }
static void vnorm3(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; } }
static void vcross(const float *a, const float *b, float *o) { float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0]; o[0] = x; o[1] = y; o[2] = z; }
static void mat_looking_at(const float *dir, const float *up, float *m)
{
    float z[3] = { -dir[0], -dir[1], -dir[2] }; vnorm3(z);
    float x[3]; vcross(up, z, x); vnorm3(x);
    float y[3]; vcross(z, x, y);
    m[0] = x[0]; m[3] = x[1]; m[6] = x[2];
    m[1] = y[0]; m[4] = y[1]; m[7] = y[2];
    m[2] = z[0]; m[5] = z[1]; m[8] = z[2];
}
static Var xf_from(const float *b, const float *o) { float t[12]; memcpy(t, b, 36); memcpy(t + 9, o, 12); return v_xform(t); }
static const float *basis_of(Var v) { return ((Box *)v.u.p)->f; }

/* ---------------------------------------------------------------- arithmetic */
Var bi_binop(int op, Var a, Var b, int *ok)
{
    *ok = 1;
    if (a.t == T_INT && b.t == T_INT) {
        i64 x = a.u.i, y = b.u.i;
        switch (op) {
        case B_ADD: return v_int(x + y);
        case B_SUB: return v_int(x - y);
        case B_MUL: return v_int(x * y);
        case B_DIV: if (!y) { gd_print("Division by zero\n"); return v_int(0); } return v_int(x / y);
        case B_MOD: if (!y) { gd_print("Modulo by zero\n"); return v_int(0); } return v_int(x % y);
        case B_POW: { i64 r = 1; if (y < 0) return v_float(pow((double)x, (double)y)); while (y-- > 0) r *= x; return v_int(r); }
        case B_BAND: return v_int(x & y);
        case B_BOR: return v_int(x | y);
        case B_BXOR: return v_int(x ^ y);
        case B_SHL: return v_int(x << y);
        case B_SHR: return v_int(x >> y);
        }
    }
    if (IS_NUM(a) && IS_NUM(b)) {
        if (a.t == T_BOOL && b.t == T_BOOL && (op == B_BAND || op == B_BOR || op == B_BXOR)) return v_bool(op == B_BAND ? a.u.i & b.u.i : op == B_BOR ? a.u.i | b.u.i : a.u.i ^ b.u.i);
        double x = v_num(a), y = v_num(b);
        switch (op) {
        case B_ADD: return v_float(x + y);
        case B_SUB: return v_float(x - y);
        case B_MUL: return v_float(x * y);
        case B_DIV: return v_float(x / y);
        case B_MOD: return v_float(fmod(x, y));
        case B_POW: return v_float(pow(x, y));
        case B_BAND: return v_int((i64)x & (i64)y);
        case B_BOR: return v_int((i64)x | (i64)y);
        }
    }
    if (a.t == T_STR) {
        if (op == B_ADD && b.t == T_STR) return bi_str_cat(a, b);
        if (op == B_ADD) { Var s = v_tostr(b); Var r = bi_str_cat(a, s); v_drop(&s); return r; }
        if (op == B_MOD) return bi_format(a, b);
    }
    if (op == B_ADD && a.t == T_ARRAY && b.t == T_ARRAY) {
        Var r = v_array(); ((Arr *)r.u.p)->ptype = ((Arr *)a.u.p)->ptype;
        Arr *x = a.u.p, *y = b.u.p;
        for (u32 i = 0; i < x->n; i++) arr_push(r.u.p, x->a[i]);
        for (u32 i = 0; i < y->n; i++) arr_push(r.u.p, y->a[i]);
        return r;
    }
    if (IS_VEC(a.t)) {
        int n = vdim(a.t);
        float r[4] = {0, 0, 0, 0};
        if (b.t == a.t || (a.t == T_COLOR && b.t == T_COLOR)) {
            for (int i = 0; i < n; i++) {
                float x = a.u.v[i], y = b.u.v[i];
                switch (op) {
                case B_ADD: r[i] = x + y; break;
                case B_SUB: r[i] = x - y; break;
                case B_MUL: r[i] = x * y; break;
                case B_DIV: r[i] = is_int_vec(a.t) ? (y != 0 ? (float)((int)x / (int)y) : 0) : x / y; break;
                case B_MOD: r[i] = is_int_vec(a.t) ? (y != 0 ? (float)((int)x % (int)y) : 0) : fmodf(x, y); break;
                default: *ok = 0; return V_NIL;
                }
            }
            return vmake(a.t, r);
        }
        if (IS_NUM(b)) {
            float y = fa(b);
            for (int i = 0; i < n; i++) {
                float x = a.u.v[i];
                switch (op) {
                case B_MUL: r[i] = x * y; break;
                case B_DIV: r[i] = is_int_vec(a.t) ? (y != 0 ? (float)((int)x / (int)y) : 0) : x / y; break;
                case B_MOD: r[i] = is_int_vec(a.t) ? (y != 0 ? (float)((int)x % (int)y) : 0) : fmodf(x, y); break;
                case B_ADD: if (a.t == T_COLOR) { r[i] = x + y; break; } /* fallthrough */
                default: *ok = 0; return V_NIL;
                }
            }
            return vmake(a.t, r);
        }
        if ((a.t == T_VEC2 && b.t == T_VEC2I) || (a.t == T_VEC2I && b.t == T_VEC2) || (a.t == T_VEC3 && b.t == T_VEC3I) || (a.t == T_VEC3I && b.t == T_VEC3)) {
            Var aa = a, bb = b; u32 t = (a.t == T_VEC2 || a.t == T_VEC2I) ? T_VEC2 : T_VEC3; aa.t = t; bb.t = t; return bi_binop(op, aa, bb, ok);
        }
        if (a.t == T_VEC3 && (b.t == T_BASIS) && op == B_MUL) { *ok = 0; return V_NIL; }
    }
    if (IS_NUM(a) && IS_VEC(b.t) && op == B_MUL) return bi_binop(op, b, a, ok);
    if (a.t == T_BASIS) {
        const float *m = basis_of(a);
        if (b.t == T_VEC3 && op == B_MUL) { float v[3] = { b.u.v[0], b.u.v[1], b.u.v[2] }, o[3]; mat_vec(m, v, o); return v_vec3(o[0], o[1], o[2]); }
        if (b.t == T_BASIS && op == B_MUL) { float o[9]; mat_mul(m, basis_of(b), o); return v_basis(o); }
        if (IS_NUM(b) && op == B_MUL) { float o[9]; for (int i = 0; i < 9; i++) o[i] = m[i] * fa(b); return v_basis(o); }
    }
    if (a.t == T_XFORM) {
        const float *m = basis_of(a);
        if (b.t == T_VEC3 && op == B_MUL) { float v[3] = { b.u.v[0], b.u.v[1], b.u.v[2] }, o[3]; mat_vec(m, v, o); return v_vec3(o[0] + m[9], o[1] + m[10], o[2] + m[11]); }
        if (b.t == T_XFORM && op == B_MUL) {
            const float *n = basis_of(b); float o[9], t[3] = { n[9], n[10], n[11] }, p[3]; mat_mul(m, n, o); mat_vec(m, t, p);
            float org[3] = { p[0] + m[9], p[1] + m[10], p[2] + m[11] }; return xf_from(o, org);
        }
    }
    *ok = 0;
    return V_NIL;
}

/* ---------------------------------------------------------------- indexing */
Var bi_index(Var o, Var i, int *ok)
{
    *ok = 1;
    if (o.t == T_ARRAY && (i.t == T_INT || i.t == T_FLOAT)) {
        Arr *a = o.u.p; i64 k = v_toint(i);
        if (k < 0) k += a->n;
        if (k < 0 || k >= (i64)a->n) { gd_printf("Index %d out of bounds (size %d)\n", (int)v_toint(i), (int)a->n); return V_NIL; }
        return v_dup(a->a[k]);
    }
    if (o.t == T_DICT) {
        Var *p = dict_find(o.u.p, i);
        if (!p) { Var k = v_tostr(i); gd_printf("Invalid access to key '%s'\n", v_cstr(&k)); v_drop(&k); return V_NIL; }
        return v_dup(*p);
    }
    if (o.t == T_STR && i.t == T_INT) { Str *s = o.u.p; i64 k = i.u.i; if (k < 0) k += s->len; if (k < 0 || k >= (i64)s->len) return v_str(""); return v_strn(s->s + k, 1); }
    if (IS_VEC(o.t) && i.t == T_INT) { if (i.u.i < 0 || i.u.i >= vdim(o.t)) return V_NIL; return is_int_vec(o.t) ? v_int((i64)o.u.v[i.u.i]) : v_float(o.u.v[i.u.i]); }
    if (o.t == T_BASIS && i.t == T_INT) { const float *m = basis_of(o); int c = (int)i.u.i; return v_vec3(m[c], m[3 + c], m[6 + c]); }
    *ok = 0;
    return V_NIL;
}
int bi_set_index(Var *op, Var i, Var val)
{
    Var o = *op;
    if (o.t == T_ARRAY && (i.t == T_INT || i.t == T_FLOAT)) {
        Arr *a = o.u.p; i64 k = v_toint(i);
        if (k < 0) k += a->n;
        if (k < 0 || k >= (i64)a->n) { gd_printf("Index %d out of bounds (size %d)\n", (int)v_toint(i), (int)a->n); return 1; }
        Var nv = val;
        if (a->a[k].t == T_FLOAT && val.t == T_INT) nv = v_float((double)val.u.i);
        Var old = a->a[k]; a->a[k] = v_dup(nv); v_drop(&old);
        return 1;
    }
    if (o.t == T_DICT) { dict_set(o.u.p, i, val); return 1; }
    if (IS_VEC(o.t) && i.t == T_INT && i.u.i >= 0 && i.u.i < vdim(o.t)) { op->u.v[i.u.i] = fa(val); if (is_int_vec(op->t)) op->u.v[i.u.i] = (float)(int)op->u.v[i.u.i]; return 1; }
    return 0;
}

/* ---------------------------------------------------------------- properties of value types */
int bi_get(Var s, u32 name, Var *r)
{
    if (s.t == T_RECT2I) {
        if (name == N_position) { *r = v_vec2i((int)s.u.v[0], (int)s.u.v[1]); return 1; }
        if (name == N_size) { *r = v_vec2i((int)s.u.v[2], (int)s.u.v[3]); return 1; }
        if (name == N_end) { *r = v_vec2i((int)(s.u.v[0] + s.u.v[2]), (int)(s.u.v[1] + s.u.v[3])); return 1; }
        return 0;
    }
    if (IS_VEC(s.t) || s.t == T_RECT2) {
        int n = vdim(s.t); int idx = -1;
        if (s.t == T_COLOR) { idx = name == N_r ? 0 : name == N_g ? 1 : name == N_b ? 2 : name == N_a ? 3 : -1; }
        if (idx < 0) idx = name == N_x ? 0 : name == N_y ? 1 : name == N_z ? 2 : name == N_w ? 3 : -1;
        if (s.t == T_RECT2) {
            if (name == N_position) { *r = v_vec2(s.u.v[0], s.u.v[1]); return 1; }
            if (name == N_size) { *r = v_vec2(s.u.v[2], s.u.v[3]); return 1; }
            if (name == N_end) { *r = v_vec2(s.u.v[0] + s.u.v[2], s.u.v[1] + s.u.v[3]); return 1; }
            return 0;
        }
        if (idx >= 0 && idx < n) { *r = is_int_vec(s.t) ? v_int((i64)s.u.v[idx]) : v_float(s.u.v[idx]); return 1; }
        if (s.t == T_COLOR) {
            float mx = fmaxf(s.u.v[0], fmaxf(s.u.v[1], s.u.v[2])), mn = fminf(s.u.v[0], fminf(s.u.v[1], s.u.v[2])), d = mx - mn, h = 0;
            if (d > 0) { if (mx == s.u.v[0]) h = fmodf((s.u.v[1] - s.u.v[2]) / d + 6, 6); else if (mx == s.u.v[1]) h = (s.u.v[2] - s.u.v[0]) / d + 2; else h = (s.u.v[0] - s.u.v[1]) / d + 4; h /= 6; }
            if (name == N_h) { *r = v_float(h); return 1; }
            if (name == N_s) { *r = v_float(mx > 0 ? d / mx : 0); return 1; }
            if (name == N_v) { *r = v_float(mx); return 1; }
            if (name == N_r8) { *r = v_int((i64)(s.u.v[0] * 255 + 0.5f)); return 1; }
            if (name == N_g8) { *r = v_int((i64)(s.u.v[1] * 255 + 0.5f)); return 1; }
            if (name == N_b8) { *r = v_int((i64)(s.u.v[2] * 255 + 0.5f)); return 1; }
        }
        return 0;
    }
    if (s.t == T_BASIS) {
        const float *m = basis_of(s);
        int c = name == N_x ? 0 : name == N_y ? 1 : name == N_z ? 2 : -1;
        if (c >= 0) { *r = v_vec3(m[c], m[3 + c], m[6 + c]); return 1; }
        return 0;
    }
    if (s.t == T_XFORM) {
        const float *m = basis_of(s);
        if (name == N_basis) { *r = v_basis(m); return 1; }
        if (name == N_origin) { *r = v_vec3(m[9], m[10], m[11]); return 1; }
        return 0;
    }
    if (s.t == T_ARRAY || s.t == T_DICT || s.t == T_STR) return 0;
    return 0;
}
int bi_set(Var *s, u32 name, Var val)
{
    if (s->t == T_DICT) { Var k = v_str(name_of(name)); dict_set(s->u.p, k, val); v_drop(&k); return 1; }
    if (IS_VEC(s->t)) {
        int idx = -1;
        if (s->t == T_COLOR) idx = name == N_r ? 0 : name == N_g ? 1 : name == N_b ? 2 : name == N_a ? 3 : -1;
        if (idx < 0) idx = name == N_x ? 0 : name == N_y ? 1 : name == N_z ? 2 : name == N_w ? 3 : -1;
        if (idx >= 0 && idx < vdim(s->t)) { s->u.v[idx] = fa(val); if (is_int_vec(s->t)) s->u.v[idx] = (float)(int)s->u.v[idx]; return 1; }
        return 0;
    }
    if (s->t == T_RECT2 || s->t == T_RECT2I) {
        if (name == N_position && val.t == T_VEC2) { s->u.v[0] = val.u.v[0]; s->u.v[1] = val.u.v[1]; return 1; }
        if (name == N_size && val.t == T_VEC2) { s->u.v[2] = val.u.v[0]; s->u.v[3] = val.u.v[1]; return 1; }
        return 0;
    }
    if (s->t == T_XFORM || s->t == T_BASIS) {
        Box *b = s->u.p;
        if (b->h.rc > 1) { Box *n = gd_alloc(sizeof(Box)); n->h.rc = 1; n->h.kind = K_BOX; memcpy(n->f, b->f, sizeof n->f); b->h.rc--; s->u.p = n; b = n; }
        if (s->t == T_XFORM && name == N_origin && val.t == T_VEC3) { b->f[9] = val.u.v[0]; b->f[10] = val.u.v[1]; b->f[11] = val.u.v[2]; return 1; }
        if (s->t == T_XFORM && name == N_basis && val.t == T_BASIS) { memcpy(b->f, basis_of(val), 36); return 1; }
        int c = name == N_x ? 0 : name == N_y ? 1 : name == N_z ? 2 : -1;
        if (s->t == T_BASIS && c >= 0 && val.t == T_VEC3) { b->f[c] = val.u.v[0]; b->f[3 + c] = val.u.v[1]; b->f[6 + c] = val.u.v[2]; return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- colours */
static const struct { const char *n; u32 rgb; } named[] = {
    {"WHITE", 0xffffff}, {"BLACK", 0x000000}, {"RED", 0xff0000}, {"GREEN", 0x00ff00}, {"BLUE", 0x0000ff}, {"YELLOW", 0xffff00},
    {"CYAN", 0x00ffff}, {"MAGENTA", 0xff00ff}, {"ORANGE", 0xffa500}, {"GRAY", 0xbebebe}, {"DARK_GRAY", 0xa9a9a9}, {"LIGHT_GRAY", 0xd3d3d3},
    {"BROWN", 0xa52a2a}, {"PINK", 0xffc0cb}, {"PURPLE", 0xa020f0}, {"GOLD", 0xffd700}, {"DARK_GREEN", 0x006400}, {"DARK_RED", 0x8b0000},
    {"DARK_BLUE", 0x00008b}, {"LIGHT_BLUE", 0xadd8e6}, {"LIGHT_GREEN", 0x90ee90}, {"SKY_BLUE", 0x87ceeb}, {"CORAL", 0xff7f50}, {"CRIMSON", 0xdc143c},
    {"FOREST_GREEN", 0x228b22}, {"NAVY_BLUE", 0x000080}, {"SADDLE_BROWN", 0x8b4513}, {"SILVER", 0xc0c0c0}, {"TAN", 0xd2b48c}, {"TEAL", 0x008080},
    {"TOMATO", 0xff6347}, {"VIOLET", 0xee82ee}, {"WHEAT", 0xf5deb3}, {"LIME", 0x00ff00}, {"OLIVE", 0x808000}, {"MAROON", 0xb03060},
    {"DARK_ORANGE", 0xff8c00}, {"DIM_GRAY", 0x696969}, {"KHAKI", 0xf0e68c}, {"BEIGE", 0xf5f5dc}, {"IVORY", 0xfffff0}, {"SALMON", 0xfa8072},
    {"DARK_SLATE_GRAY", 0x2f4f4f}, {"SLATE_GRAY", 0x708090}, {"STEEL_BLUE", 0x4682b4}, {"ROYAL_BLUE", 0x4169e1}, {"DODGER_BLUE", 0x1e90ff},
    {"GOLDENROD", 0xdaa520}, {"FIREBRICK", 0xb22222}, {"SEA_GREEN", 0x2e8b57}, {"LAWN_GREEN", 0x7cfc00}, {"SANDY_BROWN", 0xf4a460}, {"CHOCOLATE", 0xd2691e},
    {"INDIAN_RED", 0xcd5c5c}, {"HOT_PINK", 0xff69b4}, {"AQUA", 0x00ffff}, {"DARK_KHAKI", 0xbdb76b}, {"DARK_CYAN", 0x008b8b}, {"DARK_MAGENTA", 0x8b008b},
    {"LIGHT_YELLOW", 0xffffe0}, {"LIGHT_CORAL", 0xf08080}, {"LIGHT_PINK", 0xffb6c1}, {"LIGHT_SKY_BLUE", 0x87cefa}, {"LIGHT_GOLDENROD", 0xfafad2}, {"MEDIUM_PURPLE", 0x9370db},
    {"PALE_GREEN", 0x98fb98}, {"PERU", 0xcd853f}, {"SIENNA", 0xa0522d}, {"ROSY_BROWN", 0xbc8f8f}, {"DARK_SALMON", 0xe9967a}, {"TRANSPARENT", 0xffffff},
};
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static Var color_from_html(const char *s)
{
    if (*s == '#') s++;
    u32 len = (u32)strlen(s);
    int v[8] = {0}; u32 n = 0;
    for (; n < 8 && s[n] && hexv(s[n]) >= 0; n++) v[n] = hexv(s[n]);
    if (n == 3 || n == 4) return v_color((v[0] * 17) / 255.f, (v[1] * 17) / 255.f, (v[2] * 17) / 255.f, n == 4 ? (v[3] * 17) / 255.f : 1);
    if (n == 6 || n == 8) return v_color((v[0] * 16 + v[1]) / 255.f, (v[2] * 16 + v[3]) / 255.f, (v[4] * 16 + v[5]) / 255.f, n == 8 ? (v[6] * 16 + v[7]) / 255.f : 1);
    (void)len;
    for (u32 i = 0; i < sizeof named / sizeof named[0]; i++) {
        const char *a = named[i].n, *b = s; int ok = 1;
        while (*a && *b) { char x = *b == ' ' ? '_' : *b; if ((x | 32) != (*a | 32)) { ok = 0; break; } a++; b++; }
        if (ok && !*a && !*b) { u32 c = named[i].rgb; return v_color(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, i == sizeof named / sizeof named[0] - 1 ? 0.f : 1.f); }
    }
    return v_color(0, 0, 0, 1);
}
static Var color_hsv(float h, float s, float v, float a)
{
    h = h - floorf(h); float c = v * s, x = c * (1 - fabsf(fmodf(h * 6, 2) - 1)), m = v - c, r = 0, g = 0, b = 0;
    int k = (int)(h * 6);
    switch (k) { case 0: r = c; g = x; break; case 1: r = x; g = c; break; case 2: g = c; b = x; break; case 3: g = x; b = c; break; case 4: r = x; b = c; break; default: r = c; b = x; }
    return v_color(r + m, g + m, b + m, a);
}

/* ---------------------------------------------------------------- constants */
int bi_const(u32 type, u32 name, Var *r)
{
    if (!type || type == N_Variant) {
        switch (name) {
        case N_PI: *r = v_float(M_PI); return 1;
        case N_TAU: *r = v_float(2 * M_PI); return 1;
        case N_INF: *r = v_float(HUGE_VAL); return 1;
        case N_NAN: *r = v_float(NAN); return 1;
        case N_TYPE_NIL: *r = v_int(T_NIL); return 1;
        case N_TYPE_BOOL: *r = v_int(T_BOOL); return 1;
        case N_TYPE_INT: *r = v_int(T_INT); return 1;
        case N_TYPE_FLOAT: *r = v_int(T_FLOAT); return 1;
        case N_TYPE_STRING: *r = v_int(T_STR); return 1;
        case N_TYPE_VECTOR2: *r = v_int(T_VEC2); return 1;
        case N_TYPE_VECTOR3: *r = v_int(T_VEC3); return 1;
        case N_TYPE_ARRAY: *r = v_int(T_ARRAY); return 1;
        case N_TYPE_DICTIONARY: *r = v_int(T_DICT); return 1;
        case N_TYPE_OBJECT: *r = v_int(T_OBJ); return 1;
        }
        return 0;
    }
    if (type == N_Vector3 || type == N_Vector3i) {
        float z[4] = {0, 0, 0, 0};
        switch (name) {
        case N_ZERO: break;
        case N_ONE: z[0] = z[1] = z[2] = 1; break;
        case N_UP: z[1] = 1; break;
        case N_DOWN: z[1] = -1; break;
        case N_LEFT: z[0] = -1; break;
        case N_RIGHT: z[0] = 1; break;
        case N_FORWARD: z[2] = -1; break;
        case N_BACK: z[2] = 1; break;
        case N_INF: z[0] = z[1] = z[2] = HUGE_VALF; break;
        case N_AXIS_X: *r = v_int(0); return 1;
        case N_AXIS_Y: *r = v_int(1); return 1;
        case N_AXIS_Z: *r = v_int(2); return 1;
        default: return 0;
        }
        *r = vmake(type == N_Vector3 ? T_VEC3 : T_VEC3I, z);
        return 1;
    }
    if (type == N_Vector2 || type == N_Vector2i) {
        float z[4] = {0, 0, 0, 0};
        switch (name) {
        case N_ZERO: break;
        case N_ONE: z[0] = z[1] = 1; break;
        case N_UP: z[1] = -1; break;
        case N_DOWN: z[1] = 1; break;
        case N_LEFT: z[0] = -1; break;
        case N_RIGHT: z[0] = 1; break;
        case N_INF: z[0] = z[1] = HUGE_VALF; break;
        case N_AXIS_X: *r = v_int(0); return 1;
        case N_AXIS_Y: *r = v_int(1); return 1;
        default: return 0;
        }
        *r = vmake(type == N_Vector2 ? T_VEC2 : T_VEC2I, z);
        return 1;
    }
    if (type == N_Color) {
        const char *nm = name_of(name);
        for (u32 i = 0; i < sizeof named / sizeof named[0]; i++) {
            const char *a = named[i].n, *b = nm; int ok = 1;
            while (*a && *b) { if ((*a | 32) != (*b | 32)) { ok = 0; break; } a++; b++; }
            if (ok && !*a && !*b) { u32 c = named[i].rgb; *r = v_color(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, i == sizeof named / sizeof named[0] - 1 ? 0.f : 1.f); return 1; }
        }
        return 0;
    }
    if (type == N_Basis && name == N_IDENTITY) { float m[9]; mat_ident(m); *r = v_basis(m); return 1; }
    if (type == N_Transform3D && name == N_IDENTITY) { float m[9], o[3] = {0, 0, 0}; mat_ident(m); *r = xf_from(m, o); return 1; }
    if (type == N_Rect2 && name == N_ZERO) { *r = v_rect2(0, 0, 0, 0); return 1; }
    if (type == N_Variant) return 0;
    if (type == N_float || type == N_int) {
        if (name == N_INF) { *r = v_float(HUGE_VAL); return 1; }
        if (name == N_MAX) { *r = v_int(0x7fffffffffffffffLL); return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- constructors */
static Var packed(u32 pt, Var *args, int argc)
{
    Var a = v_array(); ((Arr *)a.u.p)->ptype = pt;
    if (argc && args[0].t == T_ARRAY) { Arr *s = args[0].u.p; for (u32 i = 0; i < s->n; i++) arr_push(a.u.p, s->a[i]); }
    return a;
}
int bi_construct(u32 type, Var *a, int argc, Var *r)
{
    switch (type) {
    case N_Vector2: if (argc == 0) *r = v_vec2(0, 0); else if (argc == 1 && a[0].t == T_VEC2I) *r = v_vec2(a[0].u.v[0], a[0].u.v[1]); else *r = v_vec2(fa(a[0]), fa(a[1])); return 1;
    case N_Vector2i: if (argc == 0) *r = v_vec2i(0, 0); else if (argc == 1) *r = v_vec2i((int)a[0].u.v[0], (int)a[0].u.v[1]); else *r = v_vec2i((int)v_num(a[0]), (int)v_num(a[1])); return 1;
    case N_Vector3: if (argc == 0) *r = v_vec3(0, 0, 0); else if (argc == 1) *r = v_vec3(a[0].u.v[0], a[0].u.v[1], a[0].u.v[2]); else *r = v_vec3(fa(a[0]), fa(a[1]), fa(a[2])); return 1;
    case N_Vector3i: if (argc == 0) *r = v_vec3i(0, 0, 0); else if (argc == 1) *r = v_vec3i((int)a[0].u.v[0], (int)a[0].u.v[1], (int)a[0].u.v[2]); else *r = v_vec3i((int)v_num(a[0]), (int)v_num(a[1]), (int)v_num(a[2])); return 1;
    case N_Vector4: if (argc == 0) *r = v_vec4(0, 0, 0, 0); else *r = v_vec4(fa(a[0]), fa(a[1]), fa(a[2]), fa(a[3])); return 1;
    case N_Color:
        if (argc == 0) *r = v_color(0, 0, 0, 1);
        else if (argc == 1 && a[0].t == T_STR) *r = color_from_html(v_cstr(&a[0]));
        else if (argc == 1 && a[0].t == T_COLOR) *r = a[0];
        else if (argc == 2 && a[0].t == T_COLOR) *r = v_color(a[0].u.v[0], a[0].u.v[1], a[0].u.v[2], fa(a[1]));
        else if (argc == 2 && a[0].t == T_STR) { *r = color_from_html(v_cstr(&a[0])); r->u.v[3] = fa(a[1]); }
        else *r = v_color(fa(a[0]), fa(a[1]), fa(a[2]), argc > 3 ? fa(a[3]) : 1);
        return 1;
    case N_Rect2i: { Var q; if (argc == 0) q = v_rect2(0, 0, 0, 0); else if (argc == 2) q = v_rect2(a[0].u.v[0], a[0].u.v[1], a[1].u.v[0], a[1].u.v[1]); else q = v_rect2((float)(int)v_num(a[0]), (float)(int)v_num(a[1]), (float)(int)v_num(a[2]), (float)(int)v_num(a[3])); q.t = T_RECT2I; *r = q; return 1; }
    case N_Rect2: if (argc == 0) *r = v_rect2(0, 0, 0, 0); else if (argc == 2) *r = v_rect2(a[0].u.v[0], a[0].u.v[1], a[1].u.v[0], a[1].u.v[1]); else *r = v_rect2(fa(a[0]), fa(a[1]), fa(a[2]), fa(a[3])); return 1;
    case N_Array: if (argc && a[0].t == T_ARRAY) { *r = packed(0, a, 1); return 1; } *r = v_array(); return 1;
    case N_Dictionary: *r = v_dict(); return 1;
    case N_PackedFloat32Array: case N_PackedFloat64Array: *r = packed(1, a, argc); return 1;
    case N_PackedInt32Array: case N_PackedInt64Array: *r = packed(2, a, argc); return 1;
    case N_PackedByteArray: *r = packed(3, a, argc); return 1;
    case N_PackedVector3Array: *r = packed(5, a, argc); return 1;
    case N_PackedVector2Array: *r = packed(6, a, argc); return 1;
    case N_PackedColorArray: *r = packed(7, a, argc); return 1;
    case N_PackedStringArray: *r = packed(8, a, argc); return 1;
    case N_String: case N_StringName: case N_NodePath: if (argc == 0) *r = v_str(""); else *r = v_tostr(a[0]); return 1;
    case N_int: if (argc == 0) *r = v_int(0); else if (a[0].t == T_FLOAT) *r = v_int((i64)a[0].u.f); else *r = v_int(v_toint(a[0])); return 1;
    case N_float: if (argc == 0) *r = v_float(0); else if (a[0].t == T_STR) { double f = 0, sc = 0.1; const char *s = v_cstr(&a[0]); int neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') f = f * 10 + *s++ - '0'; if (*s == '.') { s++; while (*s >= '0' && *s <= '9') { f += (*s++ - '0') * sc; sc *= 0.1; } } *r = v_float(neg ? -f : f); } else *r = v_float(v_num(a[0])); return 1;
    case N_bool: *r = v_bool(argc ? v_truthy(a[0]) : 0); return 1;
    case N_Basis:
        if (argc == 0) { float m[9]; mat_ident(m); *r = v_basis(m); }
        else if (argc == 2 && a[0].t == T_VEC3) { float m[9], ax[3] = { a[0].u.v[0], a[0].u.v[1], a[0].u.v[2] }; mat_axis_angle(ax, fa(a[1]), m); *r = v_basis(m); }
        else if (argc == 3) { float m[9] = { a[0].u.v[0], a[1].u.v[0], a[2].u.v[0], a[0].u.v[1], a[1].u.v[1], a[2].u.v[1], a[0].u.v[2], a[1].u.v[2], a[2].u.v[2] }; *r = v_basis(m); }
        else { float m[9]; mat_ident(m); *r = v_basis(m); }
        return 1;
    case N_Transform3D:
        if (argc == 0) { float m[9], o[3] = {0, 0, 0}; mat_ident(m); *r = xf_from(m, o); }
        else if (argc == 2 && a[0].t == T_BASIS) { float o[3] = { a[1].u.v[0], a[1].u.v[1], a[1].u.v[2] }; *r = xf_from(basis_of(a[0]), o); }
        else { float m[9], o[3] = {0, 0, 0}; mat_ident(m); *r = xf_from(m, o); }
        return 1;
    case N_Callable: if (argc == 1 && a[0].t == T_CALLABLE) { *r = v_dup(a[0]); return 1; } if (argc == 2) { Var c; Callable *k = gd_alloc(sizeof(Callable)); k->h.rc = 1; k->h.kind = K_CALL; k->target = v_dup(a[0]); k->name = intern(v_cstr(&a[1])); c.t = T_CALLABLE; c.u.p = k; *r = c; return 1; } return 0;
    }
    return 0;
}

/* ---------------------------------------------------------------- strings */
static Var str_substr(Str *s, i64 from, i64 len)
{
    if (from < 0) from = 0;
    if (from > (i64)s->len) from = s->len;
    if (len < 0 || from + len > (i64)s->len) len = s->len - from;
    return v_strn(s->s + from, (u32)len);
}
static i64 str_find(Str *h, Str *n, i64 from)
{
    if (from < 0) from = 0;
    for (i64 i = from; i + n->len <= h->len; i++) if (!memcmp(h->s + i, n->s, n->len)) return i;
    return -1;
}
Var bi_format(Var fmt, Var arg)
{
    Str *f = fmt.u.p;
    char out[4096]; u32 n = 0;
    Arr *args = arg.t == T_ARRAY ? arg.u.p : NULL; u32 ai = 0;
    for (u32 i = 0; i < f->len && n < sizeof out - 64; i++) {
        char c = f->s[i];
        if (c != '%') { out[n++] = c; continue; }
        i++;
        if (i >= f->len) break;
        if (f->s[i] == '%') { out[n++] = '%'; continue; }
        char spec[16]; u32 sl = 0; spec[sl++] = '%';
        while (i < f->len && (f->s[i] == '-' || f->s[i] == '+' || f->s[i] == '0' || f->s[i] == ' ' || f->s[i] == '.' || (f->s[i] >= '1' && f->s[i] <= '9')) && sl < 12) spec[sl++] = f->s[i++];
        char conv = f->s[i];
        Var v = args ? (ai < args->n ? args->a[ai++] : V_NIL) : (ai++ == 0 ? arg : V_NIL);
        spec[sl++] = conv; spec[sl] = 0;
        char tmp[300];
        switch (conv) {
        case 'd': case 'i': n += (u32)gd_snprintf(out + n, sizeof out - n, strcat(strcpy(tmp, spec), ""), (int)v_toint(v)); break;
        case 'x': case 'X': case 'c': n += (u32)gd_snprintf(out + n, sizeof out - n, spec, (int)v_toint(v)); break;
        case 'f': n += (u32)gd_snprintf(out + n, sizeof out - n, spec, v_num(v)); break;
        case 's': { Var s = v_tostr(v); spec[sl - 1] = 's'; n += (u32)gd_snprintf(out + n, sizeof out - n, spec, v_cstr(&s)); v_drop(&s); break; }
        default: break;
        }
        while (n && out[n] != 0 && n < sizeof out) n++;
        n = (u32)strlen(out);
    }
    return v_strn(out, n);
}

/* ---------------------------------------------------------------- sorting */
typedef struct { Var cmp; } SortCtx;
static int sort_less(SortCtx *c, Var a, Var b)
{
    if (c->cmp.t == T_CALLABLE) { Var args[2] = { a, b }; Var r = gd_call_callable(c->cmp, args, 2); int t = v_truthy(r); v_drop(&r); return t; }
    int ok; return v_compare(a, b, &ok) < 0;
}
static void msort(Var *a, Var *tmp, int n, SortCtx *c)
{
    if (n < 2) return;
    int m = n / 2;
    msort(a, tmp, m, c); msort(a + m, tmp, n - m, c);
    int i = 0, j = m, k = 0;
    while (i < m && j < n) { if (sort_less(c, a[j], a[i])) tmp[k++] = a[j++]; else tmp[k++] = a[i++]; }
    while (i < m) tmp[k++] = a[i++];
    while (j < n) tmp[k++] = a[j++];
    memcpy(a, tmp, (size_t)n * sizeof(Var));
}
static void arr_sort(Arr *a, Var cmp)
{
    if (a->n < 2) return;
    Var *tmp = gd_alloc(a->n * sizeof(Var));
    SortCtx c = { cmp };
    msort(a->a, tmp, (int)a->n, &c);
    gd_free(tmp);
}

/* ---------------------------------------------------------------- methods */
#define A0 (argc > 0 ? args[0] : V_NIL)
#define A1 (argc > 1 ? args[1] : V_NIL)
static Var arr_dup(Arr *a, int deep)
{
    Var r = v_array(); ((Arr *)r.u.p)->ptype = a->ptype;
    for (u32 i = 0; i < a->n; i++) {
        if (deep && a->a[i].t == T_ARRAY) { Var d = arr_dup(a->a[i].u.p, 1); arr_push(r.u.p, d); v_drop(&d); }
        else arr_push(r.u.p, a->a[i]);
    }
    return r;
}
static int vec_method(Var s, u32 name, Var *args, int argc, Var *r)
{
    int n = vdim(s.t), isi = is_int_vec(s.t);
    float *v = s.u.v;
    const float *o = argc > 0 && IS_VEC(args[0].t) ? args[0].u.v : NULL;
    float t[4] = {0, 0, 0, 0};
    switch (name) {
    case N_length: { float q = 0; for (int i = 0; i < n; i++) q += v[i] * v[i]; *r = v_float(sqrtf(q)); return 1; }
    case N_length_squared: { float q = 0; for (int i = 0; i < n; i++) q += v[i] * v[i]; *r = v_float(q); return 1; }
    case N_normalized: { float q = 0; for (int i = 0; i < n; i++) q += v[i] * v[i]; q = sqrtf(q); for (int i = 0; i < n; i++) t[i] = q > 0 ? v[i] / q : 0; *r = vmake(s.t, t); return 1; }
    case N_is_normalized: { float q = 0; for (int i = 0; i < n; i++) q += v[i] * v[i]; *r = v_bool(fabsf(q - 1) < 1e-4f); return 1; }
    case N_dot: { float q = 0; for (int i = 0; i < n; i++) q += v[i] * o[i]; *r = v_float(q); return 1; }
    case N_cross: if (n == 3) { vcross(v, o, t); *r = vmake(s.t, t); return 1; } if (n == 2) { *r = v_float(v[0] * o[1] - v[1] * o[0]); return 1; } return 0;
    case N_distance_to: case N_distance_squared_to: { float q = 0; for (int i = 0; i < n; i++) q += (v[i] - o[i]) * (v[i] - o[i]); *r = v_float(name == N_distance_to ? sqrtf(q) : q); return 1; }
    case N_direction_to: { float q = 0; for (int i = 0; i < n; i++) { t[i] = o[i] - v[i]; q += t[i] * t[i]; } q = sqrtf(q); for (int i = 0; i < n; i++) t[i] = q > 0 ? t[i] / q : 0; *r = vmake(s.t, t); return 1; }
    case N_lerp: { float w = fa(args[1]); for (int i = 0; i < n; i++) t[i] = v[i] + (o[i] - v[i]) * w; *r = vmake(s.t == T_COLOR ? T_COLOR : s.t, t); return 1; }
    case N_abs: for (int i = 0; i < n; i++) t[i] = fabsf(v[i]); *r = vmake(s.t, t); return 1;
    case N_sign: for (int i = 0; i < n; i++) t[i] = v[i] > 0 ? 1.f : v[i] < 0 ? -1.f : 0.f; *r = vmake(s.t, t); return 1;
    case N_floor: for (int i = 0; i < n; i++) t[i] = floorf(v[i]); *r = vmake(s.t, t); return 1;
    case N_ceil: for (int i = 0; i < n; i++) t[i] = ceilf(v[i]); *r = vmake(s.t, t); return 1;
    case N_round: for (int i = 0; i < n; i++) t[i] = roundf(v[i]); *r = vmake(s.t, t); return 1;
    case N_snapped: for (int i = 0; i < n; i++) { float st = IS_VEC(args[0].t) ? args[0].u.v[i] : fa(args[0]); t[i] = st != 0 ? floorf(v[i] / st + 0.5f) * st : v[i]; } *r = vmake(s.t, t); return 1;
    case N_clamp: if (o && argc > 1) { for (int i = 0; i < n; i++) t[i] = fminf(fmaxf(v[i], o[i]), args[1].u.v[i]); *r = vmake(s.t, t); return 1; } return 0;
    case N_clampf: for (int i = 0; i < n; i++) t[i] = fminf(fmaxf(v[i], fa(args[0])), fa(args[1])); *r = vmake(s.t, t); return 1;
    case N_minf: for (int i = 0; i < n; i++) t[i] = fminf(v[i], fa(args[0])); *r = vmake(s.t, t); return 1;
    case N_maxf: for (int i = 0; i < n; i++) t[i] = fmaxf(v[i], fa(args[0])); *r = vmake(s.t, t); return 1;
    case N_min: if (o) { for (int i = 0; i < n; i++) t[i] = fminf(v[i], o[i]); *r = vmake(s.t, t); return 1; } return 0;
    case N_max: if (o) { for (int i = 0; i < n; i++) t[i] = fmaxf(v[i], o[i]); *r = vmake(s.t, t); return 1; } return 0;
    case N_limit_length: { float lim = argc ? fa(args[0]) : 1, q = 0; for (int i = 0; i < n; i++) q += v[i] * v[i]; q = sqrtf(q); float k = q > lim && q > 0 ? lim / q : 1; for (int i = 0; i < n; i++) t[i] = v[i] * k; *r = vmake(s.t, t); return 1; }
    case N_move_toward: { float d = 0; for (int i = 0; i < n; i++) { t[i] = o[i] - v[i]; d += t[i] * t[i]; } d = sqrtf(d); float st = fa(args[1]); if (d <= st || d == 0) { *r = vmake(s.t, o); return 1; } for (int i = 0; i < n; i++) t[i] = v[i] + t[i] / d * st; *r = vmake(s.t, t); return 1; }
    case N_is_zero_approx: { int z = 1; for (int i = 0; i < n; i++) if (fabsf(v[i]) > 1e-5f) z = 0; *r = v_bool(z); return 1; }
    case N_is_equal_approx: { int z = 1; for (int i = 0; i < n; i++) if (fabsf(v[i] - o[i]) > 1e-5f * fmaxf(1, fabsf(v[i]))) z = 0; *r = v_bool(z); return 1; }
    case N_project: { float d = 0, q = 0; for (int i = 0; i < n; i++) { d += v[i] * o[i]; q += o[i] * o[i]; } for (int i = 0; i < n; i++) t[i] = q > 0 ? o[i] * d / q : 0; *r = vmake(s.t, t); return 1; }
    case N_reflect: { float d = 0; for (int i = 0; i < n; i++) d += v[i] * o[i]; for (int i = 0; i < n; i++) t[i] = 2 * o[i] * d - v[i]; *r = vmake(s.t, t); return 1; }
    case N_slide: { float d = 0; for (int i = 0; i < n; i++) d += v[i] * o[i]; for (int i = 0; i < n; i++) t[i] = v[i] - o[i] * d; *r = vmake(s.t, t); return 1; }
    case N_bounce: { float d = 0; for (int i = 0; i < n; i++) d += v[i] * o[i]; for (int i = 0; i < n; i++) t[i] = -(v[i] - o[i] * 2 * d); *r = vmake(s.t, t); return 1; }
    case N_angle: if (n == 2) { *r = v_float(atan2f(v[1], v[0])); return 1; } return 0;
    case N_angle_to: { if (n == 2) { *r = v_float(atan2f(v[0] * o[1] - v[1] * o[0], v[0] * o[0] + v[1] * o[1])); return 1; } float c[3]; vcross(v, o, c); float d = v[0] * o[0] + v[1] * o[1] + v[2] * o[2]; *r = v_float(atan2f(sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]), d)); return 1; }
    case N_angle_to_point: if (n == 2) { *r = v_float(atan2f(o[1] - v[1], o[0] - v[0])); return 1; } return 0;
    case N_rotated: if (n == 2) { float c = cosf(fa(args[0])), sn = sinf(fa(args[0])); t[0] = v[0] * c - v[1] * sn; t[1] = v[0] * sn + v[1] * c; *r = vmake(s.t, t); return 1; }
        if (n == 3) { float m[9]; mat_axis_angle(args[0].u.v, fa(args[1]), m); float o3[3]; mat_vec(m, v, o3); t[0] = o3[0]; t[1] = o3[1]; t[2] = o3[2]; *r = vmake(s.t, t); return 1; } return 0;
    case N_orthogonal: if (n == 2) { t[0] = v[1]; t[1] = -v[0]; *r = vmake(s.t, t); return 1; } return 0;
    case N_aspect: if (n == 2) { *r = v_float(v[0] / v[1]); return 1; } return 0;
    case N_posmod: for (int i = 0; i < n; i++) { float m = fa(args[0]); t[i] = v[i] - m * floorf(v[i] / m); } *r = vmake(s.t, t); return 1;
    case N_get_longest_axis_index: { int k = 0; for (int i = 1; i < n; i++) if (fabsf(v[i]) > fabsf(v[k])) k = i; *r = v_int(k); return 1; }
    case N_min_axis_index: { int k = 0; for (int i = 1; i < n; i++) if (v[i] < v[k]) k = i; *r = v_int(k); return 1; }
    case N_max_axis_index: { int k = 0; for (int i = 1; i < n; i++) if (v[i] > v[k]) k = i; *r = v_int(k); return 1; }
    case N_to_vector2: *r = v_vec2(v[0], v[1]); return 1;
    case N_distance_to_point: return 0;
    }
    if (s.t == T_COLOR) {
        switch (name) {
        case N_darkened: { float k = 1 - fa(args[0]); *r = v_color(v[0] * k, v[1] * k, v[2] * k, v[3]); return 1; }
        case N_lightened: { float k = fa(args[0]); *r = v_color(v[0] + (1 - v[0]) * k, v[1] + (1 - v[1]) * k, v[2] + (1 - v[2]) * k, v[3]); return 1; }
        case N_inverted: *r = v_color(1 - v[0], 1 - v[1], 1 - v[2], v[3]); return 1;
        case N_get_luminance: *r = v_float(0.2126f * v[0] + 0.7152f * v[1] + 0.0722f * v[2]); return 1;
        case N_with_alpha: *r = v_color(v[0], v[1], v[2], fa(args[0])); return 1;
        case N_blend: { float a = args[0].u.v[3]; *r = v_color(v[0] * (1 - a) + args[0].u.v[0] * a, v[1] * (1 - a) + args[0].u.v[1] * a, v[2] * (1 - a) + args[0].u.v[2] * a, v[3] + a * (1 - v[3])); return 1; }
        case N_to_html: { char b[16]; gd_snprintf(b, sizeof b, "%02x%02x%02x", (int)(v[0] * 255 + 0.5f), (int)(v[1] * 255 + 0.5f), (int)(v[2] * 255 + 0.5f)); *r = v_str(b); return 1; }
        case N_to_rgba32: *r = v_int(((i64)(v[0] * 255 + 0.5f) << 24) | ((i64)(v[1] * 255 + 0.5f) << 16) | ((i64)(v[2] * 255 + 0.5f) << 8) | (i64)(v[3] * 255 + 0.5f)); return 1;
        }
    }
    (void)isi;
    return 0;
}
static int basis_method(Var s, u32 name, Var *args, int argc, Var *r)
{
    int xf = s.t == T_XFORM;
    const float *m = basis_of(s);
    float org[3] = { xf ? m[9] : 0, xf ? m[10] : 0, xf ? m[11] : 0 };
    float b[9];
    #define RET(basis, origin) do { if (xf) *r = xf_from(basis, origin); else *r = v_basis(basis); return 1; } while (0)
    switch (name) {
    case N_inverse: case N_affine_inverse: { float inv[9], o[3]; mat_inv(m, inv); mat_vec(inv, org, o); o[0] = -o[0]; o[1] = -o[1]; o[2] = -o[2]; RET(inv, o); }
    case N_orthonormalized: { float x[3] = { m[0], m[3], m[6] }, y[3] = { m[1], m[4], m[7] }, z[3] = { m[2], m[5], m[8] }; vnorm3(x); float d = x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; for (int i = 0; i < 3; i++) y[i] -= x[i] * d; vnorm3(y); vcross(x, y, z); b[0] = x[0]; b[3] = x[1]; b[6] = x[2]; b[1] = y[0]; b[4] = y[1]; b[7] = y[2]; b[2] = z[0]; b[5] = z[1]; b[8] = z[2]; RET(b, org); }
    case N_transposed: mat_transpose(m, b); RET(b, org);
    case N_determinant: *r = v_float(mat_det(m)); return 1;
    case N_get_euler: { float e[3]; mat_get_euler(m, e); *r = v_vec3(e[0], e[1], e[2]); return 1; }
    case N_rotated: { float ax[3] = { args[0].u.v[0], args[0].u.v[1], args[0].u.v[2] }, rm[9]; mat_axis_angle(ax, fa(args[1]), rm); mat_mul(rm, m, b); if (xf) { float o[3]; mat_vec(rm, org, o); RET(b, o); } RET(b, org); }
    case N_scaled: { float sc[3] = { args[0].u.v[0], args[0].u.v[1], args[0].u.v[2] }; for (int i = 0; i < 9; i++) b[i] = m[i] * sc[i / 3]; if (xf) { float o[3] = { org[0] * sc[0], org[1] * sc[1], org[2] * sc[2] }; RET(b, o); } RET(b, org); }
    case N_translated: { float o[3] = { org[0] + args[0].u.v[0], org[1] + args[0].u.v[1], org[2] + args[0].u.v[2] }; RET(m, o); }
    case N_looking_at: { float d[3] = { args[0].u.v[0] - org[0], args[0].u.v[1] - org[1], args[0].u.v[2] - org[2] }, up[3] = {0, 1, 0}; if (argc > 1) { up[0] = args[1].u.v[0]; up[1] = args[1].u.v[1]; up[2] = args[1].u.v[2]; } mat_looking_at(d, up, b); RET(b, org); }
    case N_get_scale: *r = v_vec3(sqrtf(m[0] * m[0] + m[3] * m[3] + m[6] * m[6]), sqrtf(m[1] * m[1] + m[4] * m[4] + m[7] * m[7]), sqrtf(m[2] * m[2] + m[5] * m[5] + m[8] * m[8])); return 1;
    case N_get_rotation: case N_get_rotation_quaternion: { float e[3]; mat_get_euler(m, e); *r = v_vec3(e[0], e[1], e[2]); return 1; }
    case N_tdotx: *r = v_float(m[0] * args[0].u.v[0] + m[3] * args[0].u.v[1] + m[6] * args[0].u.v[2]); return 1;
    }
    #undef RET
    return 0;
}
static int str_method(Var self, u32 name, Var *args, int argc, Var *r)
{
    Str *s = self.u.p;
    switch (name) {
    case N_length: *r = v_int(s->len); return 1;
    case N_is_empty: *r = v_bool(!s->len); return 1;
    case N_substr: *r = str_substr(s, v_toint(A0), argc > 1 ? v_toint(args[1]) : -1); return 1;
    case N_left: *r = str_substr(s, 0, v_toint(A0)); return 1;
    case N_right: { i64 n = v_toint(A0); *r = str_substr(s, (i64)s->len - n, n); return 1; }
    case N_find: *r = v_int(str_find(s, args[0].u.p, argc > 1 ? v_toint(args[1]) : 0)); return 1;
    case N_rfind: { Str *n = args[0].u.p; for (i64 i = (i64)s->len - n->len; i >= 0; i--) if (!memcmp(s->s + i, n->s, n->len)) { *r = v_int(i); return 1; } *r = v_int(-1); return 1; }
    case N_contains: case N_has: *r = v_bool(str_find(s, args[0].u.p, 0) >= 0); return 1;
    case N_begins_with: { Str *p = args[0].u.p; *r = v_bool(p->len <= s->len && !memcmp(s->s, p->s, p->len)); return 1; }
    case N_ends_with: { Str *p = args[0].u.p; *r = v_bool(p->len <= s->len && !memcmp(s->s + s->len - p->len, p->s, p->len)); return 1; }
    case N_to_upper: case N_to_lower: { char *b = gd_alloc(s->len + 1); for (u32 i = 0; i < s->len; i++) { char c = s->s[i]; b[i] = name == N_to_upper ? (c >= 'a' && c <= 'z' ? c - 32 : c) : (c >= 'A' && c <= 'Z' ? c + 32 : c); } *r = v_strn(b, s->len); gd_free(b); return 1; }
    case N_capitalize: { char *b = gd_alloc(s->len + 1); for (u32 i = 0; i < s->len; i++) { char c = s->s[i]; b[i] = c == '_' ? ' ' : c; } if (s->len && b[0] >= 'a' && b[0] <= 'z') b[0] -= 32; *r = v_strn(b, s->len); gd_free(b); return 1; }
    case N_strip_edges: case N_lstrip: case N_rstrip: { u32 a = 0, b = s->len; if (name != N_rstrip) while (a < b && (s->s[a] == ' ' || s->s[a] == '\t' || s->s[a] == '\n' || s->s[a] == '\r')) a++; if (name != N_lstrip) while (b > a && (s->s[b - 1] == ' ' || s->s[b - 1] == '\t' || s->s[b - 1] == '\n' || s->s[b - 1] == '\r')) b--; *r = v_strn(s->s + a, b - a); return 1; }
    case N_replace: case N_replacen: {
        Str *from = args[0].u.p, *to = args[1].u.p;
        if (!from->len) { *r = v_dup(self); return 1; }
        char *b = gd_alloc(s->len * (to->len > from->len ? (to->len / from->len + 1) : 1) + 1); u32 n = 0;
        for (u32 i = 0; i < s->len;) { if (i + from->len <= s->len && !memcmp(s->s + i, from->s, from->len)) { memcpy(b + n, to->s, to->len); n += to->len; i += from->len; } else b[n++] = s->s[i++]; }
        *r = v_strn(b, n); gd_free(b); return 1; }
    case N_split: {
        Var out = v_array(); ((Arr *)out.u.p)->ptype = 8;
        Str *d = argc ? args[0].u.p : NULL; int allow_empty = argc > 1 ? v_truthy(args[1]) : 1;
        if (!d || !d->len) { for (u32 i = 0; i < s->len; i++) { Var c = v_strn(s->s + i, 1); arr_push(out.u.p, c); v_drop(&c); } *r = out; return 1; }
        u32 st = 0;
        for (u32 i = 0; i <= s->len; i++) {
            if (i == s->len || (i + d->len <= s->len && !memcmp(s->s + i, d->s, d->len))) {
                if (i > st || allow_empty) { Var c = v_strn(s->s + st, i - st); arr_push(out.u.p, c); v_drop(&c); }
                st = i + d->len; i += d->len ? d->len - 1 : 0;
            }
        }
        *r = out; return 1; }
    case N_split_floats: return 0;
    case N_to_int: *r = v_int(v_toint(self)); return 1;
    case N_to_float: { Var a[1] = { self }; return bi_construct(N_float, a, 1, r); }
    case N_is_valid_int: { u32 i = 0; if (i < s->len && (s->s[i] == '-' || s->s[i] == '+')) i++; int ok = i < s->len; for (; i < s->len; i++) if (s->s[i] < '0' || s->s[i] > '9') ok = 0; *r = v_bool(ok); return 1; }
    case N_is_valid_float: { u32 i = 0; int dot = 0, dig = 0; if (i < s->len && (s->s[i] == '-' || s->s[i] == '+')) i++; for (; i < s->len; i++) { if (s->s[i] == '.' && !dot) dot = 1; else if (s->s[i] >= '0' && s->s[i] <= '9') dig = 1; else { dig = 0; break; } } *r = v_bool(dig); return 1; }
    case N_repeat: { i64 k = v_toint(A0); char *b = gd_alloc((size_t)(s->len * (k > 0 ? k : 0)) + 1); u32 n = 0; for (i64 i = 0; i < k; i++) { memcpy(b + n, s->s, s->len); n += s->len; } *r = v_strn(b, n); gd_free(b); return 1; }
    case N_pad_zeros: { i64 w = v_toint(A0); char *b = gd_alloc(s->len + (size_t)(w > 0 ? w : 0) + 1); u32 n = 0; for (i64 i = (i64)s->len; i < w; i++) b[n++] = '0'; memcpy(b + n, s->s, s->len); n += s->len; *r = v_strn(b, n); gd_free(b); return 1; }
    case N_trim_prefix: { Str *p = args[0].u.p; if (p->len <= s->len && !memcmp(s->s, p->s, p->len)) *r = v_strn(s->s + p->len, s->len - p->len); else *r = v_dup(self); return 1; }
    case N_trim_suffix: { Str *p = args[0].u.p; if (p->len <= s->len && !memcmp(s->s + s->len - p->len, p->s, p->len)) *r = v_strn(s->s, s->len - p->len); else *r = v_dup(self); return 1; }
    case N_count: { Str *p = args[0].u.p; i64 c = 0; for (u32 i = 0; p->len && i + p->len <= s->len; i++) if (!memcmp(s->s + i, p->s, p->len)) { c++; i += p->len - 1; } *r = v_int(c); return 1; }
    case N_join: { Arr *a = args[0].u.p; char *b = NULL; u32 n = 0, cap = 0; for (u32 i = 0; i < a->n; i++) { Var e = v_tostr(a->a[i]); Str *es = e.u.p; u32 need = n + s->len + es->len + 1; if (need > cap) { cap = need * 2; char *nb = gd_alloc(cap); if (b) { memcpy(nb, b, n); gd_free(b); } b = nb; } if (i) { memcpy(b + n, s->s, s->len); n += s->len; } memcpy(b + n, es->s, es->len); n += es->len; v_drop(&e); } *r = v_strn(b ? b : "", n); gd_free(b); return 1; }
    case N_format: { Var d = args[0]; Var cur = v_dup(self); if (d.t == T_DICT) { int it = 0; Var *k, *v; while (dict_next(d.u.p, &it, &k, &v)) { char key[128]; Var ks = v_tostr(*k); gd_snprintf(key, sizeof key, "{%s}", v_cstr(&ks)); Var kv = v_str(key), vs = v_tostr(*v); Var a2[2] = { kv, vs }; Var nx; str_method(cur, N_replace, a2, 2, &nx); v_drop(&cur); cur = nx; v_drop(&kv); v_drop(&vs); v_drop(&ks); } } *r = cur; return 1; }
    case N_unicode_at: case N_ord: *r = v_int(s->len ? (u8)s->s[(i64)A0.u.i < (i64)s->len ? (argc ? A0.u.i : 0) : 0] : 0); return 1;
    case N_get_slice: return 0;
    case N_hash: *r = v_int(s->hash); return 1;
    case N_sha256_text: return 0;
    case N_to_utf8_buffer: return 0;
    case N_is_numeric: return 0;
    case N_casecmp_to: { int ok; Var a = self; *r = v_int(v_compare(a, args[0], &ok)); return 1; }
    case N_nocasecmp_to: { int ok; Var x = v_dup(self), y = v_dup(args[0]); Var xl, yl; str_method(x, N_to_lower, NULL, 0, &xl); str_method(y, N_to_lower, NULL, 0, &yl); *r = v_int(v_compare(xl, yl, &ok)); v_drop(&x); v_drop(&y); v_drop(&xl); v_drop(&yl); return 1; }
    case N_to_snake_case: return 0;
    }
    return 0;
}
static void byte_put(Arr *a, i64 pos, i64 val, int n)
{
    if (pos + n > (i64)a->n) arr_resize(a, pos + n);
    for (int i = 0; i < n; i++) { Var old = a->a[pos + i]; a->a[pos + i] = v_int((val >> (8 * i)) & 255); v_drop(&old); }
}
static i64 byte_get(Arr *a, i64 pos, int n, int sign)
{
    i64 v = 0;
    for (int i = 0; i < n && pos + i < (i64)a->n; i++) v |= (v_toint(a->a[pos + i]) & 255) << (8 * i);
    if (sign && (v >> (8 * n - 1)) & 1) v -= (i64)1 << (8 * n);
    return v;
}
static int arr_method(Var self, u32 name, Var *args, int argc, Var *r)
{
    Arr *a = self.u.p;
    if (a->ptype == 3) {
        switch (name) {
        case N_encode_u8: case N_encode_s8: byte_put(a, v_toint(A0), v_toint(A1), 1); *r = V_NIL; return 1;
        case N_encode_u16: case N_encode_s16: byte_put(a, v_toint(A0), v_toint(A1), 2); *r = V_NIL; return 1;
        case N_encode_u32: case N_encode_s32: byte_put(a, v_toint(A0), v_toint(A1), 4); *r = V_NIL; return 1;
        case N_encode_float: { float f = (float)v_num(A1); u32 bits; memcpy(&bits, &f, 4); byte_put(a, v_toint(A0), bits, 4); *r = V_NIL; return 1; }
        case N_decode_u8: *r = v_int(byte_get(a, v_toint(A0), 1, 0)); return 1;
        case N_decode_s8: *r = v_int(byte_get(a, v_toint(A0), 1, 1)); return 1;
        case N_decode_u16: *r = v_int(byte_get(a, v_toint(A0), 2, 0)); return 1;
        case N_decode_s16: *r = v_int(byte_get(a, v_toint(A0), 2, 1)); return 1;
        case N_decode_u32: *r = v_int(byte_get(a, v_toint(A0), 4, 0)); return 1;
        case N_decode_s32: *r = v_int(byte_get(a, v_toint(A0), 4, 1)); return 1;
        case N_decode_float: { u32 bits = (u32)byte_get(a, v_toint(A0), 4, 0); float f; memcpy(&f, &bits, 4); *r = v_float(f); return 1; }
        case N_get_string_from_utf8: case N_get_string_from_ascii: { char *b = gd_alloc(a->n + 1); for (u32 i = 0; i < a->n; i++) b[i] = (char)v_toint(a->a[i]); *r = v_strn(b, a->n); gd_free(b); return 1; }
        }
    }
    switch (name) {
    case N_size: *r = v_int(a->n); return 1;
    case N_is_empty: *r = v_bool(!a->n); return 1;
    case N_append: case N_push_back: { Var v = A0; if (a->ptype == 1 && v.t == T_INT) v = v_float((double)v.u.i); arr_push(a, v); *r = V_NIL; return 1; }
    case N_push_front: arr_insert(a, 0, A0); *r = V_NIL; return 1;
    case N_pop_back: *r = arr_pop(a); return 1;
    case N_pop_front: if (!a->n) { *r = V_NIL; return 1; } *r = a->a[0]; a->a[0] = V_NIL; arr_remove(a, 0); return 1;
    case N_pop_at: { i64 i = v_toint(A0); if (i < 0) i += a->n; if (i < 0 || i >= (i64)a->n) { *r = V_NIL; return 1; } *r = a->a[i]; a->a[i] = V_NIL; arr_remove(a, i); return 1; }
    case N_insert: arr_insert(a, v_toint(A0), A1); *r = v_int(0); return 1;
    case N_remove_at: arr_remove(a, v_toint(A0)); *r = V_NIL; return 1;
    case N_erase: for (u32 i = 0; i < a->n; i++) if (v_equal(a->a[i], A0)) { arr_remove(a, i); break; } *r = V_NIL; return 1;
    case N_clear: arr_resize(a, 0); *r = V_NIL; return 1;
    case N_has: for (u32 i = 0; i < a->n; i++) if (v_equal(a->a[i], A0)) { *r = v_bool(1); return 1; } *r = v_bool(0); return 1;
    case N_find: { i64 from = argc > 1 ? v_toint(args[1]) : 0; for (u32 i = (u32)from; i < a->n; i++) if (v_equal(a->a[i], A0)) { *r = v_int(i); return 1; } *r = v_int(-1); return 1; }
    case N_rfind: for (i64 i = (i64)a->n - 1; i >= 0; i--) if (v_equal(a->a[i], A0)) { *r = v_int(i); return 1; } *r = v_int(-1); return 1;
    case N_count: { i64 c = 0; for (u32 i = 0; i < a->n; i++) if (v_equal(a->a[i], A0)) c++; *r = v_int(c); return 1; }
    case N_resize: arr_resize(a, v_toint(A0)); *r = v_int(0); return 1;
    case N_fill: for (u32 i = 0; i < a->n; i++) { Var o = a->a[i]; a->a[i] = v_dup(A0); v_drop(&o); } *r = V_NIL; return 1;
    case N_front: *r = a->n ? v_dup(a->a[0]) : V_NIL; return 1;
    case N_back: *r = a->n ? v_dup(a->a[a->n - 1]) : V_NIL; return 1;
    case N_get: { i64 i = v_toint(A0); *r = (i >= 0 && i < (i64)a->n) ? v_dup(a->a[i]) : V_NIL; return 1; }
    case N_set: bi_set_index(&self, A0, A1); *r = V_NIL; return 1;
    case N_duplicate: *r = arr_dup(a, argc && v_truthy(args[0])); return 1;
    case N_slice: { i64 b = v_toint(A0), e = argc > 1 ? v_toint(args[1]) : a->n; if (b < 0) b += a->n; if (e < 0) e += a->n; if (e > (i64)a->n) e = a->n; Var o = v_array(); ((Arr *)o.u.p)->ptype = a->ptype; for (i64 i = b; i < e; i++) arr_push(o.u.p, a->a[i]); *r = o; return 1; }
    case N_reverse: for (u32 i = 0; i < a->n / 2; i++) { Var t = a->a[i]; a->a[i] = a->a[a->n - 1 - i]; a->a[a->n - 1 - i] = t; } *r = V_NIL; return 1;
    case N_sort: arr_sort(a, V_NIL); *r = V_NIL; return 1;
    case N_sort_custom: arr_sort(a, A0); *r = V_NIL; return 1;
    case N_append_array: { Arr *o = A0.u.p; u32 n = o->n; for (u32 i = 0; i < n; i++) arr_push(a, o->a[i]); *r = V_NIL; return 1; }
    case N_assign: { Arr *o = A0.u.p; if (o == a) { *r = V_NIL; return 1; } arr_resize(a, 0); for (u32 i = 0; i < o->n; i++) arr_push(a, o->a[i]); *r = V_NIL; return 1; }
    case N_map: { Var o = v_array(); for (u32 i = 0; i < a->n; i++) { Var x = v_dup(a->a[i]); Var y = gd_call_callable(A0, &x, 1); arr_push(o.u.p, y); v_drop(&y); v_drop(&x); } *r = o; return 1; }
    case N_filter: { Var o = v_array(); ((Arr *)o.u.p)->ptype = a->ptype; for (u32 i = 0; i < a->n; i++) { Var x = v_dup(a->a[i]); Var y = gd_call_callable(A0, &x, 1); if (v_truthy(y)) arr_push(o.u.p, x); v_drop(&y); v_drop(&x); } *r = o; return 1; }
    case N_reduce: { Var acc = argc > 1 ? v_dup(A1) : (a->n ? v_dup(a->a[0]) : V_NIL); for (u32 i = argc > 1 ? 0 : 1; i < a->n; i++) { Var x[2] = { acc, a->a[i] }; Var y = gd_call_callable(A0, x, 2); v_drop(&acc); acc = y; } *r = acc; return 1; }
    case N_any: for (u32 i = 0; i < a->n; i++) { Var x = v_dup(a->a[i]); Var y = gd_call_callable(A0, &x, 1); int t = v_truthy(y); v_drop(&y); v_drop(&x); if (t) { *r = v_bool(1); return 1; } } *r = v_bool(0); return 1;
    case N_all: for (u32 i = 0; i < a->n; i++) { Var x = v_dup(a->a[i]); Var y = gd_call_callable(A0, &x, 1); int t = v_truthy(y); v_drop(&y); v_drop(&x); if (!t) { *r = v_bool(0); return 1; } } *r = v_bool(1); return 1;
    case N_min: case N_max: { if (!a->n) { *r = V_NIL; return 1; } Var b = a->a[0]; for (u32 i = 1; i < a->n; i++) { int ok; int c = v_compare(a->a[i], b, &ok); if (name == N_min ? c < 0 : c > 0) b = a->a[i]; } *r = v_dup(b); return 1; }
    case N_pick_random: *r = a->n ? v_dup(a->a[gd_randi() % a->n]) : V_NIL; return 1;
    case N_shuffle: for (u32 i = a->n; i > 1; i--) { u32 j = gd_randi() % i; Var t = a->a[i - 1]; a->a[i - 1] = a->a[j]; a->a[j] = t; } *r = V_NIL; return 1;
    case N_bsearch: { i64 lo = 0, hi = a->n; while (lo < hi) { i64 m = (lo + hi) / 2; int ok; if (v_compare(a->a[m], A0, &ok) < 0) lo = m + 1; else hi = m; } *r = v_int(lo); return 1; }
    case N_hash: *r = v_int(a->n); return 1;
    case N_join: { Var sep = v_str(a->ptype == 8 ? "" : ""); (void)sep; return 0; }
    case N_sum: { double t = 0; for (u32 i = 0; i < a->n; i++) t += v_num(a->a[i]); *r = v_float(t); return 1; }
    case N_to_byte_array: return 0;
    case N_make_read_only: *r = V_NIL; return 1;
    case N_is_read_only: *r = v_bool(0); return 1;
    case N_typed_hint: return 0;
    }
    return 0;
}
static int dict_method(Var self, u32 name, Var *args, int argc, Var *r)
{
    Dict *d = self.u.p;
    switch (name) {
    case N_size: *r = v_int(d->n); return 1;
    case N_is_empty: *r = v_bool(!d->n); return 1;
    case N_has: *r = v_bool(dict_find(d, A0) != NULL); return 1;
    case N_has_all: { Arr *k = A0.u.p; for (u32 i = 0; i < k->n; i++) if (!dict_find(d, k->a[i])) { *r = v_bool(0); return 1; } *r = v_bool(1); return 1; }
    case N_get: { Var *p = dict_find(d, A0); *r = p ? v_dup(*p) : v_dup(A1); return 1; }
    case N_get_or_add: { Var *p = dict_find(d, A0); if (!p) { dict_set(d, A0, A1); p = dict_find(d, A0); } *r = v_dup(*p); return 1; }
    case N_set: dict_set(d, A0, A1); *r = V_NIL; return 1;
    case N_keys: case N_values: { Var o = v_array(); int it = 0; Var *k, *v; while (dict_next(d, &it, &k, &v)) arr_push(o.u.p, name == N_keys ? *k : *v); *r = o; return 1; }
    case N_erase: *r = v_bool(dict_erase(d, A0)); return 1;
    case N_clear: dict_clear(d); *r = V_NIL; return 1;
    case N_merge: { Dict *o = A0.u.p; int over = argc > 1 && v_truthy(A1); int it = 0; Var *k, *v; while (dict_next(o, &it, &k, &v)) if (over || !dict_find(d, *k)) dict_set(d, *k, *v); *r = V_NIL; return 1; }
    case N_duplicate: { Var o = v_dict(); int deep = argc && v_truthy(A0); int it = 0; Var *k, *v; while (dict_next(d, &it, &k, &v)) { if (deep && v->t == T_ARRAY) { Var c = arr_dup(v->u.p, 1); dict_set(o.u.p, *k, c); v_drop(&c); } else if (deep && v->t == T_DICT) { Var c; dict_method(*v, N_duplicate, args, argc, &c); dict_set(o.u.p, *k, c); v_drop(&c); } else dict_set(o.u.p, *k, *v); } *r = o; return 1; }
    case N_find_key: { int it = 0; Var *k, *v; while (dict_next(d, &it, &k, &v)) if (v_equal(*v, A0)) { *r = v_dup(*k); return 1; } *r = V_NIL; return 1; }
    case N_hash: *r = v_int(d->n); return 1;
    case N_assign: { Dict *o = A0.u.p; dict_clear(d); int it = 0; Var *k, *v; while (dict_next(o, &it, &k, &v)) dict_set(d, *k, *v); *r = V_NIL; return 1; }
    case N_make_read_only: *r = V_NIL; return 1;
    }
    return 0;
}
int bi_call_method(Var self, u32 name, Var *args, int argc, Var *r)
{
    if (self.t == T_STR) return str_method(self, name, args, argc, r);
    if (self.t == T_ARRAY) {
        if (name == N_join && ((Arr *)self.u.p)->ptype == 8) { Var sep = argc ? args[0] : v_str(""); Var a[1] = { self }; int ok = str_method(sep, N_join, a, 1, r); return ok; }
        return arr_method(self, name, args, argc, r);
    }
    if (self.t == T_DICT) return dict_method(self, name, args, argc, r);
    if (IS_VEC(self.t)) return vec_method(self, name, args, argc, r);
    if (self.t == T_BASIS || self.t == T_XFORM) return basis_method(self, name, args, argc, r);
    if (self.t == T_RECT2 || self.t == T_RECT2I) {
        float *v = self.u.v;
        if (self.t == T_RECT2I) {
            switch (name) {
            case N_has_point: { int px = (int)args[0].u.v[0], py = (int)args[0].u.v[1]; *r = v_bool(px >= v[0] && py >= v[1] && px < v[0] + v[2] && py < v[1] + v[3]); return 1; }
            case N_intersects: { float *o = args[0].u.v; *r = v_bool(v[0] < o[0] + o[2] && v[0] + v[2] > o[0] && v[1] < o[1] + o[3] && v[1] + v[3] > o[1]); return 1; }
            case N_intersection: { float *o = args[0].u.v; float x0 = fmaxf(v[0], o[0]), y0 = fmaxf(v[1], o[1]), x1 = fminf(v[0] + v[2], o[0] + o[2]), y1 = fminf(v[1] + v[3], o[1] + o[3]); Var q = v_rect2(x0, y0, x1 > x0 ? x1 - x0 : 0, y1 > y0 ? y1 - y0 : 0); q.t = T_RECT2I; *r = q; return 1; }
            case N_get_area: *r = v_int((i64)(v[2] * v[3])); return 1;
            case N_get_center: *r = v_vec2i((int)(v[0] + v[2] / 2), (int)(v[1] + v[3] / 2)); return 1;
            case N_grow: { int g = (int)v_num(args[0]); Var q = v_rect2(v[0] - g, v[1] - g, v[2] + 2 * g, v[3] + 2 * g); q.t = T_RECT2I; *r = q; return 1; }
            }
        }
        switch (name) {
        case N_has_point: { float px = args[0].u.v[0], py = args[0].u.v[1]; *r = v_bool(px >= v[0] && py >= v[1] && px < v[0] + v[2] && py < v[1] + v[3]); return 1; }
        case N_get_center: *r = v_vec2(v[0] + v[2] / 2, v[1] + v[3] / 2); return 1;
        case N_intersects: { float *o = args[0].u.v; *r = v_bool(v[0] < o[0] + o[2] && v[0] + v[2] > o[0] && v[1] < o[1] + o[3] && v[1] + v[3] > o[1]); return 1; }
        case N_get_area: *r = v_float(v[2] * v[3]); return 1;
        case N_grow: { float g = fa(args[0]); *r = v_rect2(v[0] - g, v[1] - g, v[2] + 2 * g, v[3] + 2 * g); return 1; }
        }
        return 0;
    }
    if (self.t == T_FLOAT || self.t == T_INT) {
        if (name == N_is_nan) { *r = v_bool(self.u.f != self.u.f); return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- global functions */
static double wrapd(double v, double lo, double hi) { double r = hi - lo; return r == 0 ? lo : v - r * floor((v - lo) / r); }
int bi_call_global(u32 name, Var *a, int argc, Var *r)
{
    #define N1(f) { *r = v_float(f(v_num(a[0]))); return 1; }
    switch (name) {
    case N_print: case N_prints: case N_printt: case N_print_rich: case N_push_error: case N_push_warning: case N_printerr: {
        char buf[2048]; u32 n = 0;
        for (int i = 0; i < argc; i++) { Var s = v_tostr(a[i]); Str *p = s.u.p; if (i && name != N_print && n < sizeof buf - 1) buf[n++] = name == N_printt ? '\t' : ' '; for (u32 k = 0; k < p->len && n < sizeof buf - 2; k++) buf[n++] = p->s[k]; v_drop(&s); }
        buf[n++] = '\n'; buf[n] = 0; gd_print(buf); *r = V_NIL; return 1; }
    case N_str: { Var cur = v_str(""); for (int i = 0; i < argc; i++) { Var s = v_tostr(a[i]); Var nx = bi_str_cat(cur, s); v_drop(&cur); v_drop(&s); cur = nx; } *r = cur; return 1; }
    case N_range: { Var o = v_array(); i64 from = 0, to = 0, step = 1; if (argc == 1) to = v_toint(a[0]); else { from = v_toint(a[0]); to = v_toint(a[1]); if (argc > 2) step = v_toint(a[2]); } if (step) for (i64 i = from; step > 0 ? i < to : i > to; i += step) { Var v = v_int(i); arr_push(o.u.p, v); } *r = o; return 1; }
    case N_len: *r = v_int(a[0].t == T_STR ? ((Str *)a[0].u.p)->len : a[0].t == T_ARRAY ? ((Arr *)a[0].u.p)->n : a[0].t == T_DICT ? ((Dict *)a[0].u.p)->n : 0); return 1;
    case N_abs: if (a[0].t == T_INT) *r = v_int(a[0].u.i < 0 ? -a[0].u.i : a[0].u.i); else *r = v_float(fabs(v_num(a[0]))); return 1;
    case N_absf: *r = v_float(fabs(v_num(a[0]))); return 1;
    case N_absi: *r = v_int(a[0].u.i < 0 ? -a[0].u.i : a[0].u.i); return 1;
    case N_sign: if (a[0].t == T_INT) *r = v_int(a[0].u.i > 0 ? 1 : a[0].u.i < 0 ? -1 : 0); else *r = v_float(v_num(a[0]) > 0 ? 1 : v_num(a[0]) < 0 ? -1 : 0); return 1;
    case N_signf: *r = v_float(v_num(a[0]) > 0 ? 1 : v_num(a[0]) < 0 ? -1 : 0); return 1;
    case N_signi: *r = v_int(v_num(a[0]) > 0 ? 1 : v_num(a[0]) < 0 ? -1 : 0); return 1;
    case N_floor: if (IS_VEC(a[0].t)) return vec_method(a[0], N_floor, a, 0, r); *r = v_float(floor(v_num(a[0]))); return 1;
    case N_floorf: N1(floor)
    case N_floori: *r = v_int((i64)floor(v_num(a[0]))); return 1;
    case N_ceil: *r = v_float(ceil(v_num(a[0]))); return 1;
    case N_ceilf: N1(ceil)
    case N_ceili: *r = v_int((i64)ceil(v_num(a[0]))); return 1;
    case N_round: *r = v_float(round(v_num(a[0]))); return 1;
    case N_roundf: N1(round)
    case N_roundi: *r = v_int((i64)round(v_num(a[0]))); return 1;
    case N_sqrt: N1(sqrt)
    case N_sin: N1(sin) case N_cos: N1(cos) case N_tan: N1(tan) case N_asin: N1(asin) case N_acos: N1(acos) case N_atan: N1(atan)
    case N_sinh: N1(sinh) case N_cosh: N1(cosh) case N_exp: N1(exp) case N_log: N1(log)
    case N_tanh: { double e = exp(2 * v_num(a[0])); *r = v_float((e - 1) / (e + 1)); return 1; }
    case N_atan2: *r = v_float(atan2(v_num(a[0]), v_num(a[1]))); return 1;
    case N_pow: *r = v_float(pow(v_num(a[0]), v_num(a[1]))); return 1;
    case N_fmod: *r = v_float(fmod(v_num(a[0]), v_num(a[1]))); return 1;
    case N_fposmod: { double m = v_num(a[1]); *r = v_float(v_num(a[0]) - m * floor(v_num(a[0]) / m)); return 1; }
    case N_posmod: { i64 m = v_toint(a[1]), v = v_toint(a[0]); if (!m) { *r = v_int(0); return 1; } i64 x = v % m; if (x < 0) x += m; *r = v_int(x); return 1; }
    case N_min: case N_max: { Var b = a[0]; for (int i = 1; i < argc; i++) { int ok; int c = v_compare(a[i], b, &ok); if (name == N_min ? c < 0 : c > 0) b = a[i]; } *r = b; return 1; }
    case N_minf: *r = v_float(fmin(v_num(a[0]), v_num(a[1]))); return 1;
    case N_maxf: *r = v_float(fmax(v_num(a[0]), v_num(a[1]))); return 1;
    case N_mini: *r = v_int(v_toint(a[0]) < v_toint(a[1]) ? v_toint(a[0]) : v_toint(a[1])); return 1;
    case N_maxi: *r = v_int(v_toint(a[0]) > v_toint(a[1]) ? v_toint(a[0]) : v_toint(a[1])); return 1;
    case N_clamp: { int ok; if (v_compare(a[0], a[1], &ok) < 0) *r = a[1]; else if (v_compare(a[0], a[2], &ok) > 0) *r = a[2]; else *r = a[0]; return 1; }
    case N_clampf: *r = v_float(fmin(fmax(v_num(a[0]), v_num(a[1])), v_num(a[2]))); return 1;
    case N_clampi: { i64 v = v_toint(a[0]), lo = v_toint(a[1]), hi = v_toint(a[2]); *r = v_int(v < lo ? lo : v > hi ? hi : v); return 1; }
    case N_lerp: case N_lerpf: if (IS_VEC(a[0].t)) return vec_method(a[0], N_lerp, a, 2, r); *r = v_float(v_num(a[0]) + (v_num(a[1]) - v_num(a[0])) * v_num(a[2])); return 1;
    case N_lerp_angle: { double d = fmod(v_num(a[1]) - v_num(a[0]), 2 * M_PI); if (d > M_PI) d -= 2 * M_PI; if (d < -M_PI) d += 2 * M_PI; *r = v_float(v_num(a[0]) + d * v_num(a[2])); return 1; }
    case N_inverse_lerp: *r = v_float((v_num(a[2]) - v_num(a[0])) / (v_num(a[1]) - v_num(a[0]))); return 1;
    case N_remap: { double t = (v_num(a[0]) - v_num(a[1])) / (v_num(a[2]) - v_num(a[1])); *r = v_float(v_num(a[3]) + (v_num(a[4]) - v_num(a[3])) * t); return 1; }
    case N_smoothstep: { double t = (v_num(a[2]) - v_num(a[0])) / (v_num(a[1]) - v_num(a[0])); t = t < 0 ? 0 : t > 1 ? 1 : t; *r = v_float(t * t * (3 - 2 * t)); return 1; }
    case N_move_toward: { double f = v_num(a[0]), t = v_num(a[1]), d = v_num(a[2]); *r = v_float(fabs(t - f) <= d ? t : f + (t > f ? d : -d)); return 1; }
    case N_deg_to_rad: *r = v_float(v_num(a[0]) * M_PI / 180); return 1;
    case N_rad_to_deg: *r = v_float(v_num(a[0]) * 180 / M_PI); return 1;
    case N_wrapf: *r = v_float(wrapd(v_num(a[0]), v_num(a[1]), v_num(a[2]))); return 1;
    case N_wrapi: { i64 lo = v_toint(a[1]), hi = v_toint(a[2]), v = v_toint(a[0]), rg = hi - lo; *r = v_int(rg ? lo + ((v - lo) % rg + rg) % rg : lo); return 1; }
    case N_snappedf: case N_snapped: { double s = v_num(a[1]); if (a[0].t != T_FLOAT && a[0].t != T_INT) return 0; *r = v_float(s ? floor(v_num(a[0]) / s + 0.5) * s : v_num(a[0])); if (name == N_snapped && a[0].t == T_INT && a[1].t == T_INT) *r = v_int((i64)r->u.f); return 1; }
    case N_snappedi: { i64 s = v_toint(a[1]); *r = v_int(s ? (i64)floor(v_num(a[0]) / s + 0.5) * s : v_toint(a[0])); return 1; }
    case N_randf: *r = v_float(gd_randf()); return 1;
    case N_randi: *r = v_int(gd_randi()); return 1;
    case N_randf_range: *r = v_float(v_num(a[0]) + (v_num(a[1]) - v_num(a[0])) * gd_randf()); return 1;
    case N_randi_range: { i64 lo = v_toint(a[0]), hi = v_toint(a[1]); *r = v_int(lo + (i64)(gd_randi() % (u32)(hi - lo + 1))); return 1; }
    case N_randomize: gd_seed(0xa5a5u ^ (u32)gd_mem_used()); *r = V_NIL; return 1;
    case N_seed: gd_seed((u32)v_toint(a[0])); *r = V_NIL; return 1;
    case N_is_equal_approx: *r = v_bool(fabs(v_num(a[0]) - v_num(a[1])) <= 1e-5 * fmax(1, fabs(v_num(a[0])))); return 1;
    case N_is_zero_approx: *r = v_bool(fabs(v_num(a[0])) < 1e-5); return 1;
    case N_is_nan: *r = v_bool(v_num(a[0]) != v_num(a[0])); return 1;
    case N_is_inf: *r = v_bool(isinf(v_num(a[0]))); return 1;
    case N_is_finite: *r = v_bool(isfinite(v_num(a[0]))); return 1;
    case N_typeof: *r = v_int(a[0].t); return 1;
    case N_is_instance_valid: *r = v_bool(a[0].t == T_OBJ && a[0].u.p && !((Obj *)a[0].u.p)->freed); return 1;
    case N_hash: *r = v_int(v_hash(a[0])); return 1;
    case N_type_string: { *r = v_str("Variant"); return 1; }
    case N_linear_to_db: *r = v_float(20 * log10(fmax(v_num(a[0]), 1e-9))); return 1;
    case N_db_to_linear: *r = v_float(pow(10.0, v_num(a[0]) / 20)); return 1;
    case N_cubic_interpolate: return 0;
    case N_bezier_interpolate: { double t = v_num(a[4]), u = 1 - t; *r = v_float(u * u * u * v_num(a[0]) + 3 * u * u * t * v_num(a[1]) + 3 * u * t * t * v_num(a[2]) + t * t * t * v_num(a[3])); return 1; }
    case N_ease: return 0;
    case N_Color8: *r = v_color(fa(a[0]) / 255, fa(a[1]) / 255, fa(a[2]) / 255, argc > 3 ? fa(a[3]) / 255 : 1); return 1;
    case N_var_to_str: *r = v_tostr(a[0]); return 1;
    case N_weakref: *r = v_dup(a[0]); return 1;
    case N_error_string: *r = v_str("error"); return 1;
    case N_bool: case N_int: case N_float: case N_Vector2: case N_Vector3: case N_Color: return bi_construct(name, a, argc, r);
    }
    return 0;
}
