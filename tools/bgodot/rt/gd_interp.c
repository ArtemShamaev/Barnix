/* libgd interpreter: loads the s-expression trees written by gdc.py and runs them. */
#include <math.h>
#include <string.h>
#include "gd.h"

#define OPS(X) X(nil) X(true) X(false) X(int) X(float) X(str) X(local) X(name) X(self) X(get) X(index) X(call) X(callm) X(callv) \
    X(callsuper) X(binop) X(and) X(or) X(not) X(neg) X(bnot) X(ternary) X(is) X(as) X(array) X(dict) X(lambda) X(await) \
    X(getnode) X(block) X(var) X(assign) X(expr) X(if) X(while) X(for) X(match) X(case) X(return) X(break) X(continue) \
    X(pass) X(assert) X(pat_expr) X(pat_any) X(pat_bind) X(pat_arr) X(class) X(func) X(param) X(signal) X(enumdef) X(nodepath) X(pat_dict) \
    X(plus) X(scene) X(node) X(set)
enum {
#define X(n) OP_##n,
    OPS(X)
#undef X
    OP_COUNT
};
static const char *const op_names[] = {
#define X(n) #n,
    OPS(X)
#undef X
};
enum { B_ADD, B_SUB, B_MUL, B_DIV, B_MOD, B_POW, B_EQ, B_NE, B_LT, B_LE, B_GT, B_GE, B_BAND, B_BOR, B_BXOR, B_SHL, B_SHR, B_IN, B_NOTIN, B_COUNT };
enum { F_NORMAL, F_BREAK, F_CONTINUE, F_RETURN };
int gd_error_flag;

/* ---------------------------------------------------------------- s-expression loader */
typedef struct { const char *p, *end; const char *path; int line; } Rd;
static void rd_ws(Rd *r) { while (r->p < r->end && (*r->p == ' ' || *r->p == '\n' || *r->p == '\t' || *r->p == '\r')) { if (*r->p == '\n') r->line++; r->p++; } }
static Nd *rd_node(Rd *r)
{
    rd_ws(r);
    if (r->p >= r->end || *r->p != '(') gd_fatal("%s:%d: '(' expected", r->path, r->line);
    r->p++;
    const char *s = r->p;
    while (r->p < r->end && *r->p != ' ' && *r->p != '(' && *r->p != ')' && *r->p != '\n') r->p++;
    char nm[32]; u32 n = (u32)(r->p - s); if (n > 31) n = 31;
    memcpy(nm, s, n); nm[n] = 0;
    Nd *nd = gd_alloc(sizeof(Nd));
    int op = -1;
    for (int i = 0; i < OP_COUNT; i++) if (!strcmp(op_names[i], nm)) { op = i; break; }
    if (op < 0) gd_fatal("%s:%d: unknown op %s", r->path, r->line, nm);
    nd->op = (u16)op;
    nd->line = 0;
    int natoms = 0;
    Nd **tmp = gd_alloc(64 * sizeof(Nd *)); int nk = 0, ctmp = 64;
    for (;;) {
        rd_ws(r);
        if (r->p >= r->end) gd_fatal("%s: unexpected end", r->path);
        char c = *r->p;
        if (c == ')') { r->p++; break; }
        if (c == '(') { if (nk == ctmp) { Nd **nt = gd_alloc(ctmp * 2 * sizeof(Nd *)); memcpy(nt, tmp, nk * sizeof(Nd *)); gd_free(tmp); tmp = nt; ctmp *= 2; } tmp[nk++] = rd_node(r); continue; }
        if (c == '"') {
            r->p++;
            char buf[4096]; u32 bl = 0;
            while (r->p < r->end && *r->p != '"') {
                char ch = *r->p++;
                if (ch == '\\') { ch = *r->p++; if (ch == 'n') ch = '\n'; else if (ch == 't') ch = '\t'; else if (ch == 'r') ch = '\r'; else if (ch == 'x') { int v = 0; for (int k = 0; k < 2; k++) { char h = *r->p++; v = v * 16 + (h <= '9' ? h - '0' : (h | 32) - 'a' + 10); } ch = (char)v; } }
                if (bl < sizeof buf - 1) buf[bl++] = ch;
            }
            r->p++;
            if (op == OP_str || op == OP_nodepath) nd->cv = v_strn(buf, bl);
            else if (natoms == 0) nd->a = (int)intern_n(buf, bl);
            else nd->b = (int)intern_n(buf, bl);
            natoms++;
            continue;
        }
        /* number */
        const char *q = r->p; int isf = 0;
        while (r->p < r->end && *r->p != ' ' && *r->p != ')' && *r->p != '(' && *r->p != '\n') { if (*r->p == '.' || *r->p == 'e' || *r->p == 'n' || *r->p == 'i') isf = 1; r->p++; }
        char nb[64]; u32 l = (u32)(r->p - q); if (l > 63) l = 63; memcpy(nb, q, l); nb[l] = 0;
        if (op == OP_float) {
            double f = 0; int neg = 0; const char *z = nb; if (*z == '-') { neg = 1; z++; }
            if (!strncmp(z, "inf", 3)) f = HUGE_VAL;
            else if (!strncmp(z, "nan", 3)) f = NAN;
            else {
                double ip = 0; while (*z >= '0' && *z <= '9') ip = ip * 10 + *z++ - '0';
                double fp = 0, sc = 0.1; if (*z == '.') { z++; while (*z >= '0' && *z <= '9') { fp += (*z++ - '0') * sc; sc *= 0.1; } }
                f = ip + fp;
                if (*z == 'e') { z++; int es = 1; if (*z == '-') { es = -1; z++; } else if (*z == '+') z++; int ev = 0; while (*z >= '0' && *z <= '9') ev = ev * 10 + *z++ - '0'; f *= pow(10.0, es * ev); }
            }
            nd->cv = v_float(neg ? -f : f);
        } else {
            i64 v = 0; int neg = 0; const char *z = nb; if (*z == '-') { neg = 1; z++; }
            while (*z >= '0' && *z <= '9') v = v * 10 + *z++ - '0';
            (void)isf;
            if (op == OP_int) nd->cv = v_int(neg ? -v : v);
            else if (natoms == 0) nd->a = (int)(neg ? -v : v);
            else nd->b = (int)(neg ? -v : v);
            natoms++;
        }
    }
    if (op == OP_true) nd->cv = v_bool(1);
    else if (op == OP_false) nd->cv = v_bool(0);
    nd->nk = (u16)nk;
    if (nk) { nd->k = gd_alloc(nk * sizeof(Nd *)); memcpy(nd->k, tmp, nk * sizeof(Nd *)); }
    gd_free(tmp);
    return nd;
}

/* ---------------------------------------------------------------- class registry */
static ClassDef **classes; static int nclasses, cclasses;
static ClassDef **by_path; static char **paths; static int npaths, cpaths;
static void reg_class(ClassDef *c)
{
    if (nclasses == cclasses) { int nc = cclasses ? cclasses * 2 : 64; ClassDef **n = gd_alloc(nc * sizeof(ClassDef *)); if (classes) { memcpy(n, classes, nclasses * sizeof(ClassDef *)); gd_free(classes); } classes = n; cclasses = nc; }
    classes[nclasses++] = c;
}
ClassDef *gd_class_by_name(u32 name)
{
    for (int i = 0; i < nclasses; i++) if (classes[i]->name == name) return classes[i];
    return NULL;
}
ClassDef *gd_class_by_path(const char *p)
{
    for (int i = 0; i < npaths; i++) if (!strcmp(paths[i], p)) return by_path[i];
    return NULL;
}
static Func *load_func(Nd *n, ClassDef *c)
{
    /* (func "name" nreq static ret_coerce nlocals (params...) body) ; atoms: name, nreq ... see gdc.py */
    Func *f = gd_alloc(sizeof(Func));
    f->name = (u32)n->a; f->cls = c;
    f->nreq = n->b;
    Nd *hdr = n->k[0];        /* (plus nparams nlocals) (plus static retfloat line) */
    f->nparams = hdr->a; f->nlocals = hdr->b;
    f->is_static = n->k[1]->a; f->ret_float = n->k[1]->b;
    f->line = 0;
    f->pslot = gd_alloc((f->nparams + 1) * sizeof(int));
    f->pcoerce = gd_alloc((f->nparams + 1) * sizeof(int));
    f->defaults = gd_alloc((f->nparams + 1) * sizeof(Nd *));
    for (int i = 0; i < f->nparams; i++) {
        Nd *p = n->k[2 + i];  /* (param slot "coerce" [default]) */
        f->pslot[i] = p->a; f->pcoerce[i] = p->b;
        f->defaults[i] = p->nk ? p->k[0] : NULL;
    }
    f->body = n->k[2 + f->nparams];
    return f;
}
static ClassDef *load_class(Nd *n, ClassDef *outer, const char *path)
{
    ClassDef *c = gd_alloc(sizeof(ClassDef));
    c->name = (u32)n->a; c->base_name = (u32)n->b; c->outer = outer;
    reg_class(c);
    int nv = 0, nf = 0, ns = 0, ni = 0;
    for (int i = 0; i < n->nk; i++) { int op = n->k[i]->op; if (op == OP_var) nv++; else if (op == OP_func) nf++; else if (op == OP_signal) ns++; else if (op == OP_class) ni++; }
    c->vars = gd_alloc((nv + 1) * sizeof(VarDef)); c->funcs = gd_alloc((nf + 1) * sizeof(Func *)); c->signals = gd_alloc((ns + 1) * 4); c->inner = gd_alloc((ni + 1) * sizeof(ClassDef *));
    for (int i = 0; i < n->nk; i++) {
        Nd *m = n->k[i];
        if (m->op == OP_var) {   /* (var "name" const static "type" init) : a=name b=const/static bits, kids: (plus coerce) init */
            VarDef *v = &c->vars[c->nvars++];
            v->name = (u32)m->a; v->is_const = m->b & 1; v->is_static = (m->b >> 1) & 1;
            v->coerce = (u32)m->k[0]->a;
            v->init = m->nk > 1 ? m->k[1] : NULL;
            if (m->nk > 2 && m->k[2]->op == OP_func) v->setter = load_func(m->k[2], c);
            if (m->nk > 3 && m->k[3]->op == OP_func) v->getter = load_func(m->k[3], c);
        } else if (m->op == OP_func) c->funcs[c->nfuncs++] = load_func(m, c);
        else if (m->op == OP_signal) c->signals[c->nsignals++] = (u32)m->a;
        else if (m->op == OP_class) c->inner[c->ninner++] = load_class(m, c, path);
    }
    return c;
}
int gd_load_script(const char *text, size_t len, const char *path)
{
    Rd r = { text, text + len, path, 1 };
    rd_ws(&r);
    Nd *n = rd_node(&r);     /* (class "Name" "Base") */
    ClassDef *c = load_class(n, NULL, path);
    if (npaths == cpaths) { int nc = cpaths ? cpaths * 2 : 64; ClassDef **a = gd_alloc(nc * sizeof(ClassDef *)); char **b = gd_alloc(nc * sizeof(char *)); if (by_path) { memcpy(a, by_path, npaths * sizeof(ClassDef *)); memcpy(b, paths, npaths * sizeof(char *)); gd_free(by_path); gd_free(paths); } by_path = a; paths = b; cpaths = nc; }
    by_path[npaths] = c; paths[npaths] = gd_alloc(strlen(path) + 1); memcpy(paths[npaths], path, strlen(path)); npaths++;
    return 0;
}
static void link_class(ClassDef *c)
{
    if (c->linked) return;
    c->linked = 1;
    c->base = NULL;
    if (c->base_name) { const char *bn = name_of(c->base_name); c->base = !strncmp(bn, "res://", 6) ? gd_class_by_path(bn) : gd_class_by_name(c->base_name); }
    if (c->base == c) c->base = NULL;
    int base_slots = 0;
    c->ekind = 0;
    if (c->base) { link_class(c->base); base_slots = c->base->nslots; c->ekind = c->base->ekind; }
    else if (c->base_name) c->ekind = (int)c->base_name;   /* engine class: its name id */
    int slot = base_slots;
    int ns = 0;
    for (int i = 0; i < c->nvars; i++) if (c->vars[i].is_const || c->vars[i].is_static) ns++;
    c->statics = gd_alloc((c->nvars + 1) * sizeof(Var));
    for (int i = 0; i < c->nvars; i++) c->vars[i].slot = (c->vars[i].is_const || c->vars[i].is_static) ? -1 : slot++;
    c->nslots = slot;
    for (int i = 0; i < c->ninner; i++) link_class(c->inner[i]);
}
void gd_link_all(void) { for (int i = 0; i < nclasses; i++) link_class(classes[i]); }
Func *gd_find_method(ClassDef *c, u32 name)
{
    for (; c; c = c->base) for (int i = 0; i < c->nfuncs; i++) if (c->funcs[i]->name == name) return c->funcs[i];
    return NULL;
}
static VarDef *find_var(ClassDef *c, u32 name, ClassDef **owner)
{
    for (ClassDef *k = c; k; k = k->base) for (int i = 0; i < k->nvars; i++) if (k->vars[i].name == name) { if (owner) *owner = k; return &k->vars[i]; }
    return NULL;
}

/* ---------------------------------------------------------------- frames */
typedef struct Frame { Var *loc; Var self; Func *fn; ClassDef *cls; Var ret; } Frame;
static Var *vstack; static size_t vsp, vcap;
static int call_depth;
static Var eval(Nd *n, Frame *f);
static int exec(Nd *n, Frame *f);

static Var default_for(u32 type)
{
    switch (type) {
    case N_int: return v_int(0);
    case N_float: return v_float(0);
    case N_bool: return v_bool(0);
    case N_String: case N_StringName: return v_str("");
    case N_Vector2: return v_vec2(0, 0);
    case N_Vector2i: return v_vec2i(0, 0);
    case N_Vector3: return v_vec3(0, 0, 0);
    case N_Vector3i: return v_vec3i(0, 0, 0);
    case N_Vector4: return v_vec4(0, 0, 0, 0);
    case N_Color: return v_color(0, 0, 0, 1);
    case N_Array: return v_array();
    case N_Dictionary: return v_dict();
    case N_Rect2: return v_rect2(0, 0, 0, 0);
    case N_PackedFloat32Array: case N_PackedFloat64Array: case N_PackedInt32Array: case N_PackedByteArray: case N_PackedVector3Array: case N_PackedVector2Array: case N_PackedColorArray: case N_PackedStringArray: case N_PackedInt64Array: {
        Var a; if (bi_construct(type, NULL, 0, &a)) return a; return V_NIL; }
    case N_Basis: { float m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; return v_basis(m); }
    case N_Transform3D: { float m[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}; return v_xform(m); }
    }
    return V_NIL;
}
static Var coerce(u32 type, Var v)   /* typed declaration: int to float */
{
    if (type == N_float && v.t == T_INT) return v_float((double)v.u.i);
    if (type == N_int && v.t == T_FLOAT) return v_int((i64)v.u.f);
    return v;
}
/* assignment keeps floats float: x = 2 on a float variable */
static inline Var keep_type(Var old, Var nv)
{
    if (old.t == T_FLOAT && nv.t == T_INT) return v_float((double)nv.u.i);
    return nv;
}

Obj *obj_new(int ekind, ClassDef *cls)
{
    Obj *o = gd_alloc(sizeof(Obj));
    o->h.rc = 0; o->h.kind = K_OBJ; o->cls = cls; o->ekind = ekind;
    if (cls && cls->nslots) o->slots = gd_alloc(cls->nslots * sizeof(Var));
    return o;
}
void obj_free_now(Obj *o)
{
    if (o->freed < 2) { eng_obj_destroy(o); }
    o->freed = 2;
    if (o->slots && o->cls) for (int i = 0; i < o->cls->nslots; i++) v_drop(&o->slots[i]);
    gd_free(o->slots);
    if (o->meta) { Var m = {T_DICT, {0}}; m.u.p = o->meta; v_drop(&m); }
    if (o->sigs) { Var m = {T_DICT, {0}}; m.u.p = o->sigs; v_drop(&m); }
    gd_free(o);
}

/* run the initialisers of a class chain on a fresh object */
static void init_slots(Obj *o, ClassDef *c, Frame *outer_unused)
{
    (void)outer_unused;
    if (c->base) init_slots(o, c->base, NULL);
    Frame fr = { NULL, V_NIL, NULL, c, V_NIL };
    fr.self = v_obj(o);
    o->h.rc--;   /* the frame's self must not own the object while it is built */
    for (int i = 0; i < c->nvars; i++) {
        VarDef *vd = &c->vars[i];
        if (vd->slot < 0) continue;
        Var v;
        if (vd->init) {
            Var tmp[64]; memset(tmp, 0, sizeof tmp); fr.loc = tmp;
            Func dummy = {0}; dummy.cls = c; fr.fn = &dummy;
            v = eval(vd->init, &fr);
            v = coerce(vd->coerce, v);
            for (int k = 0; k < 64; k++) v_drop(&tmp[k]);
        } else v = default_for(vd->coerce);
        v_drop(&o->slots[vd->slot]);
        o->slots[vd->slot] = v;
    }
    o->h.rc++;
}
static void init_statics(ClassDef *c)
{
    if (c->static_init) return;
    c->static_init = 1;
    if (c->base) init_statics(c->base);
    Frame fr = { NULL, V_NIL, NULL, c, V_NIL };
    Func dummy = {0}; dummy.cls = c; fr.fn = &dummy;
    for (int i = 0; i < c->nvars; i++) {
        VarDef *vd = &c->vars[i];
        if (vd->slot >= 0) continue;
        Var tmp[64]; memset(tmp, 0, sizeof tmp); fr.loc = tmp;
        Var v = vd->init ? eval(vd->init, &fr) : default_for(vd->coerce);
        c->statics[i] = coerce(vd->coerce, v);
        for (int k = 0; k < 64; k++) v_drop(&tmp[k]);
    }
    for (int i = 0; i < c->ninner; i++) init_statics(c->inner[i]);
}
Var gd_instantiate(ClassDef *c, Var *args, int argc)
{
    link_class(c);
    init_statics(c);
    Obj *o = obj_new(c->ekind, c);
    Var self = v_obj(o);
    eng_obj_init_hook(o);
    init_slots(o, c, NULL);
    /* constructors, base first */
    ClassDef *chain[16]; int n = 0;
    for (ClassDef *k = c; k && n < 16; k = k->base) chain[n++] = k;
    for (int i = n - 1; i >= 0; i--) {
        Func *init = NULL;
        for (int j = 0; j < chain[i]->nfuncs; j++) if (chain[i]->funcs[j]->name == N__init) init = chain[i]->funcs[j];
        if (!init) continue;
        if (i == 0) gd_call_func(init, self, args, argc);
        else if (init->nreq == 0) gd_call_func(init, self, NULL, 0);
    }
    return self;
}

/* ---------------------------------------------------------------- calls */
#define MAXARGS 24
Var gd_call_func(Func *fn, Var self, Var *args, int argc)
{
    if (call_depth > 200) { gd_fatal("stack overflow in %s", name_of(fn->name)); }
    if (vsp + (size_t)fn->nlocals + 2 > vcap) gd_fatal("script stack exhausted");
    Frame fr; fr.fn = fn; fr.cls = fn->cls; fr.self = self; fr.ret = V_NIL;
    fr.loc = vstack + vsp;
    vsp += (size_t)fn->nlocals;
    memset(fr.loc, 0, (size_t)fn->nlocals * sizeof(Var));
    call_depth++;
    for (int i = 0; i < fn->nparams; i++) {
        Var v;
        if (i < argc) v = v_dup(args[i]);
        else if (fn->defaults[i]) v = eval(fn->defaults[i], &fr);
        else v = V_NIL;
        if (fn->pcoerce[i]) v = coerce((u32)fn->pcoerce[i], v);
        fr.loc[fn->pslot[i]] = v;
    }
    exec(fn->body, &fr);
    call_depth--;
    for (int i = 0; i < fn->nlocals; i++) v_drop(&fr.loc[i]);
    vsp -= (size_t)fn->nlocals;
    if (fn->ret_float && fr.ret.t == T_INT) fr.ret = v_float((double)fr.ret.u.i);
    return fr.ret;
}
static Var call_lambda(Callable *c, Var *args, int argc)
{
    Func *fn = c->fn;
    int nl = (int)c->ncap > fn->nlocals ? (int)c->ncap : fn->nlocals;
    if (vsp + (size_t)nl + 2 > vcap) gd_fatal("script stack exhausted");
    Frame fr; fr.fn = fn; fr.cls = fn->cls; fr.self = c->target; fr.ret = V_NIL;
    fr.loc = vstack + vsp; vsp += (size_t)nl;
    memset(fr.loc, 0, (size_t)nl * sizeof(Var));
    for (u32 i = 0; i < c->ncap; i++) fr.loc[i] = v_dup(c->cap[i]);
    call_depth++;
    int total = (int)c->nbound + argc;
    for (int i = 0; i < fn->nparams; i++) {
        Var v = V_NIL;
        if (i < (int)c->nbound) v = v_dup(c->bound[i]);
        else if (i - (int)c->nbound < argc) v = v_dup(args[i - (int)c->nbound]);
        else if (fn->defaults[i]) v = eval(fn->defaults[i], &fr);
        fr.loc[fn->pslot[i]] = v;
    }
    (void)total;
    exec(fn->body, &fr);
    call_depth--;
    for (int i = 0; i < nl; i++) v_drop(&fr.loc[i]);
    vsp -= (size_t)nl;
    return fr.ret;
}
Var gd_call_callable(Var cv, Var *args, int argc)
{
    if (cv.t != T_CALLABLE) { gd_printf("call on a non-callable (%s)\n", v_typename(cv)); return V_NIL; }
    Callable *c = cv.u.p;
    if (c->fn && !c->name && c->ncap) return call_lambda(c, args, argc);
    if (c->nbound) {
        Var all[MAXARGS]; int n = 0;
        for (u32 i = 0; i < c->nbound && n < MAXARGS; i++) all[n++] = c->bound[i];
        for (int i = 0; i < argc && n < MAXARGS; i++) all[n++] = args[i];
        if (c->fn && !c->name) { Callable tmp = *c; tmp.nbound = 0; tmp.ncap = tmp.ncap; return call_lambda(&tmp, all, n); }
        int found; return gd_call_method(c->target, c->name, all, n, &found);
    }
    if (c->fn && !c->name) return call_lambda(c, args, argc);
    if (c->fn) return gd_call_func(c->fn, c->target, args, argc);
    int found;
    return gd_call_method(c->target, c->name, args, argc, &found);
}
static Var make_callable(Var target, u32 name)
{
    Callable *c = gd_alloc(sizeof(Callable));
    c->h.rc = 1; c->h.kind = K_CALL; c->target = v_dup(target); c->name = name;
    Var v = {T_CALLABLE, {0}}; v.u.p = c;
    return v;
}
static Var make_signal(Var obj, u32 name)
{
    Signal *s = gd_alloc(sizeof(Signal));
    s->h.rc = 1; s->h.kind = K_SIG; s->obj = v_dup(obj); s->name = name;
    Var v = {T_SIGNAL, {0}}; v.u.p = s;
    return v;
}
Var gd_call_method(Var self, u32 name, Var *args, int argc, int *found)
{
    *found = 1;
    Var ret = V_NIL;
    if (self.t == T_OBJ) {
        Obj *o = self.u.p;
        if (!o) { gd_printf("Invalid call: %s on null\n", name_of(name)); *found = 0; return V_NIL; }
        if (o->cls) {
            Func *fn = gd_find_method(o->cls, name);
            if (fn) return gd_call_func(fn, self, args, argc);
        }
        if (eng_call_method(self, name, args, argc, &ret)) return ret;
        *found = 0;
        return V_NIL;
    }
    if (self.t == T_TYPE) {
        ClassDef *c = gd_class_by_name((u32)self.u.i);
        if (c) {
            link_class(c); init_statics(c);
            if (name == N_new) return gd_instantiate(c, args, argc);
            Func *fn = gd_find_method(c, name);
            if (fn) return gd_call_func(fn, V_NIL, args, argc);
        }
        if (name == N_new) { if (bi_construct((u32)self.u.i, args, argc, &ret)) return ret; if (eng_construct((u32)self.u.i, args, argc, &ret)) return ret; }
        if (eng_static((u32)self.u.i, name, args, argc, &ret)) return ret;
        if (bi_construct((u32)self.u.i, args, argc, &ret) && name == N_new) return ret;
        *found = 0;
        return V_NIL;
    }
    if (self.t == T_CALLABLE) {
        if (name == N_call) return gd_call_callable(self, args, argc);
        if (name == N_callv) { Arr *a = args[0].u.p; return gd_call_callable(self, a->a, (int)a->n); }
        if (name == N_bind) {
            Callable *c = self.u.p;
            Callable *n = gd_alloc(sizeof(Callable));
            *n = *c; n->h.rc = 1;
            n->target = v_dup(c->target);
            n->cap = gd_alloc((c->ncap + 1) * sizeof(Var)); for (u32 i = 0; i < c->ncap; i++) n->cap[i] = v_dup(c->cap[i]);
            n->bound = gd_alloc((c->nbound + (u32)argc + 1) * sizeof(Var));
            for (u32 i = 0; i < c->nbound; i++) n->bound[i] = v_dup(c->bound[i]);
            for (int i = 0; i < argc; i++) n->bound[c->nbound + (u32)i] = v_dup(args[i]);
            n->nbound = c->nbound + (u32)argc;
            Var v = {T_CALLABLE, {0}}; v.u.p = n; return v;
        }
        if (name == N_is_valid) return v_bool(1);
        if (name == N_call_deferred) { extern void gd_defer_callable(Var, Var *, int); gd_defer_callable(self, args, argc); return V_NIL; }
    }
    if (self.t == T_SIGNAL) {
        Signal *s = self.u.p;
        if (name == N_emit) { gd_emit(s->obj, s->name, args, argc); return V_NIL; }
        if (name == N_connect) { gd_connect(s->obj, s->name, args[0]); return V_NIL; }
        if (name == N_disconnect) {
            Obj *o = s->obj.u.p;
            if (o && o->sigs) { Var *l = dict_find(o->sigs, v_int(s->name)); if (l) { Arr *a = l->u.p; for (u32 i = 0; i < a->n; i++) if (v_equal(a->a[i], args[0])) { arr_remove(a, i); break; } } }
            return V_NIL;
        }
        if (name == N_is_connected) { Obj *o = s->obj.u.p; if (o && o->sigs) { Var *l = dict_find(o->sigs, v_int(s->name)); if (l) { Arr *a = l->u.p; for (u32 i = 0; i < a->n; i++) if (v_equal(a->a[i], args[0])) return v_bool(1); } } return v_bool(0); }
    }
    if (bi_call_method(self, name, args, argc, &ret)) return ret;
    *found = 0;
    return V_NIL;
}

/* signals */
void gd_connect(Var objv, u32 sig, Var callable)
{
    Obj *o = objv.u.p;
    if (!o) return;
    if (!o->sigs) o->sigs = dict_new();
    Var key = v_int(sig);
    Var *l = dict_find(o->sigs, key);
    if (!l) { Var a = v_array(); dict_set(o->sigs, key, a); v_drop(&a); l = dict_find(o->sigs, key); }
    Arr *a = l->u.p;
    for (u32 i = 0; i < a->n; i++) if (v_equal(a->a[i], callable)) return;
    arr_push(a, callable);
}
void gd_emit(Var objv, u32 sig, Var *args, int argc)
{
    Obj *o = objv.u.p;
    if (!o || !o->sigs) return;
    Var *l = dict_find(o->sigs, v_int(sig));
    if (!l) return;
    Arr *a = l->u.p;
    Var hold = v_dup(*l);
    for (u32 i = 0; i < a->n; i++) { Var c = v_dup(a->a[i]); Var r = gd_call_callable(c, args, argc); v_drop(&r); v_drop(&c); }
    v_drop(&hold);
}
int gd_is_instance(Var v, u32 type)
{
    if (v.t == T_OBJ) {
        Obj *o = v.u.p;
        if (!o) return 0;
        for (ClassDef *c = o->cls; c; c = c->base) if (c->name == type) return 1;
        return eng_is_a(o->ekind, type);
    }
    const char *tn = v_typename(v);
    if (!strcmp(name_of(type), tn)) return 1;
    if (v.t == T_ARRAY && ((Arr *)v.u.p)->ptype && !strncmp(name_of(type), "Packed", 6)) return 0;
    if (type == N_Variant) return 1;
    if (v.t == T_STR && type == N_StringName) return 1;
    return 0;
}

/* ---------------------------------------------------------------- property access */
static Var get_member(Var objv, u32 name, int *ok)
{
    *ok = 1;
    Var r = V_NIL;
    if (objv.t == T_OBJ) {
        Obj *o = objv.u.p;
        if (!o) { gd_printf("Invalid access to '%s' on null\n", name_of(name)); *ok = 0; return V_NIL; }
        if (o->cls) {
            ClassDef *owner;
            VarDef *vd = find_var(o->cls, name, &owner);
            if (vd) {
                if (vd->slot >= 0) {
                    if (vd->getter) return gd_call_func(vd->getter, objv, NULL, 0);
                    return v_dup(o->slots[vd->slot]);
                }
                init_statics(owner);
                return v_dup(owner->statics[vd - owner->vars]);
            }
            for (ClassDef *k = o->cls; k; k = k->base) for (int i = 0; i < k->nsignals; i++) if (k->signals[i] == name) return make_signal(objv, name);
            Func *fn = gd_find_method(o->cls, name);
            if (fn) return make_callable(objv, name);
        }
        if (eng_get(objv, name, &r)) return r;
        if (o->meta) { Var *m = dict_find(o->meta, v_int(name)); if (m) return v_dup(*m); }
        if (name == N_queue_free || name == N_free || name == N_hide || name == N_show || name == N_play || name == N_stop || name == N_start || name == N_grab_focus || name == N_emit) return make_callable(objv, name);
        *ok = 0;
        return V_NIL;
    }
    if (objv.t == T_DICT) { Var ks = v_str(name_of(name)); Var *p = dict_find(objv.u.p, ks); Var res = p ? v_dup(*p) : V_NIL; v_drop(&ks); if (p) return res; }
    if (objv.t == T_TYPE) {
        u32 tn = (u32)objv.u.i;
        ClassDef *c = gd_class_by_name(tn);
        if (c) {
            link_class(c); init_statics(c);
            ClassDef *owner; VarDef *vd = find_var(c, name, &owner);
            if (vd && vd->slot < 0) { init_statics(owner); return v_dup(owner->statics[vd - owner->vars]); }
            for (int i = 0; i < c->ninner; i++) if (c->inner[i]->name == name) { Var t = {T_TYPE, {0}}; t.u.i = name; return t; }
            ClassDef *g = gd_class_by_name(name);
            if (g && g->outer == c) { Var t = {T_TYPE, {0}}; t.u.i = name; return t; }
            Func *fn = gd_find_method(c, name);
            if (fn) return make_callable(V_NIL, name);
        }
        if (bi_const(tn, name, &r)) return r;
        if (eng_const(tn, name, &r)) return r;
        *ok = 0;
        return V_NIL;
    }
    if (bi_get(objv, name, &r)) return r;
    *ok = 0;
    return V_NIL;
}
static int set_member(Var *objv, u32 name, Var val)
{
    if (objv->t == T_OBJ) {
        Obj *o = objv->u.p;
        if (!o) return 0;
        if (o->cls) {
            ClassDef *owner;
            VarDef *vd = find_var(o->cls, name, &owner);
            if (vd && !vd->is_const) {
                if (vd->slot >= 0) {
                    if (vd->setter) { Var a[1] = { val }; Var r = gd_call_func(vd->setter, *objv, a, 1); v_drop(&r); return 1; }
                    Var nv = keep_type(o->slots[vd->slot], coerce(vd->coerce, val));
                    Var old = o->slots[vd->slot]; o->slots[vd->slot] = v_dup(nv); v_drop(&old);
                } else {
                    init_statics(owner);
                    Var *s = &owner->statics[vd - owner->vars];
                    Var nv = keep_type(*s, coerce(vd->coerce, val)); Var old = *s; *s = v_dup(nv); v_drop(&old);
                }
                return 1;
            }
        }
        if (eng_set(*objv, name, val)) return 1;
        if (!o->meta) o->meta = dict_new();
        dict_set(o->meta, v_int(name), val);
        return 1;
    }
    if (objv->t == T_TYPE) {
        ClassDef *c = gd_class_by_name((u32)objv->u.i);
        if (c) {
            link_class(c); init_statics(c);
            ClassDef *owner; VarDef *vd = find_var(c, name, &owner);
            if (vd && vd->slot < 0) { Var *s = &owner->statics[vd - owner->vars]; Var nv = keep_type(*s, coerce(vd->coerce, val)); Var old = *s; *s = v_dup(nv); v_drop(&old); return 1; }
        }
        return 0;
    }
    return bi_set(objv, name, val);
}

/* ---------------------------------------------------------------- name resolution */
enum { R_NONE, R_SLOT, R_STATIC, R_CONST, R_PROP, R_METHOD, R_TYPE };
static Obj *autoloads[64]; static u32 autoload_names[64]; static int nautoload;
void gd_register_autoload(u32 name, Obj *o) { if (nautoload < 64) { autoloads[nautoload] = o; autoload_names[nautoload++] = name; o->h.rc++; } }
static Obj *find_autoload(u32 name) { for (int i = 0; i < nautoload; i++) if (autoload_names[i] == name) return autoloads[i]; return NULL; }

static Var type_var(u32 name) { Var t = {T_TYPE, {0}}; t.u.i = name; return t; }
static Var eval_name(Nd *n, Frame *f)
{
    u32 name = (u32)n->a;
    Var r = V_NIL;
    ClassDef *c = f->cls;
    if (f->self.t == T_OBJ && f->self.u.p && ((Obj *)f->self.u.p)->cls) c = ((Obj *)f->self.u.p)->cls;
    ClassDef *owner;
    VarDef *vd = c ? find_var(c, name, &owner) : NULL;
    if (!vd && f->cls) vd = find_var(f->cls, name, &owner);
    /* inner classes see the constants of the class they are in */
    for (ClassDef *k = f->cls; !vd && k; k = k->outer) vd = find_var(k, name, &owner);
    if (vd) {
        if (vd->slot >= 0 && f->self.t == T_OBJ && f->self.u.p) {
            Obj *o = f->self.u.p;
            if (vd->getter && f->fn && f->fn->name != vd->getter->name) return gd_call_func(vd->getter, f->self, NULL, 0);
            return v_dup(o->slots[vd->slot]);
        }
        if (vd->slot < 0) { init_statics(owner); return v_dup(owner->statics[vd - owner->vars]); }
    }
    if (c) {
        for (ClassDef *k = c; k; k = k->base) for (int i = 0; i < k->nsignals; i++) if (k->signals[i] == name) return make_signal(f->self, name);
        if (gd_find_method(c, name)) return make_callable(f->self, name);
    }
    Obj *al = find_autoload(name);
    if (al) return v_obj(al);
    if (bi_const(0, name, &r)) return r;
    if (eng_const(0, name, &r)) return r;
    int found;
    Var sg = eng_singleton(name, &found);
    if (found) return sg;
    if (gd_class_by_name(name) || eng_class_known(name)) return type_var(name);
    if (f->self.t == T_OBJ && f->self.u.p) {
        if (eng_get(f->self, name, &r)) return r;
        Obj *o = f->self.u.p;
        if (o->meta) { Var *m = dict_find(o->meta, v_int(name)); if (m) return v_dup(*m); }
    }
    if (bi_const(N_Variant, name, &r)) return r;
    return type_var(name);   /* builtin type names (Vector3 ...) */
}
static void assign_name(Nd *n, Frame *f, Var val)
{
    u32 name = (u32)n->a;
    ClassDef *owner;
    ClassDef *c = f->cls;
    if (f->self.t == T_OBJ && f->self.u.p && ((Obj *)f->self.u.p)->cls) c = ((Obj *)f->self.u.p)->cls;
    VarDef *vd = c ? find_var(c, name, &owner) : NULL;
    if (!vd) for (ClassDef *k = f->cls; !vd && k; k = k->outer) vd = find_var(k, name, &owner);
    if (vd && vd->slot >= 0 && f->self.t == T_OBJ && f->self.u.p) {
        Obj *o = f->self.u.p;
        if (vd->setter && f->fn && f->fn->name != vd->setter->name) { Var a[1] = { val }; Var r = gd_call_func(vd->setter, f->self, a, 1); v_drop(&r); return; }
        Var nv = keep_type(o->slots[vd->slot], coerce(vd->coerce, val));
        Var old = o->slots[vd->slot]; o->slots[vd->slot] = v_dup(nv); v_drop(&old);
        return;
    }
    if (vd && vd->slot < 0) { init_statics(owner); Var *s = &owner->statics[vd - owner->vars]; Var nv = keep_type(*s, coerce(vd->coerce, val)); Var old = *s; *s = v_dup(nv); v_drop(&old); return; }
    if (f->self.t == T_OBJ) { Var s = f->self; set_member(&s, name, val); return; }
    gd_printf("cannot assign to %s\n", name_of(name));
}

/* ---------------------------------------------------------------- evaluation */
static Var do_binop(int op, Var a, Var b)
{
    int ok = 1;
    if (op == B_EQ) return v_bool(v_equal(a, b));
    if (op == B_NE) return v_bool(!v_equal(a, b));
    if (op == B_LT || op == B_LE || op == B_GT || op == B_GE) {
        int c = v_compare(a, b, &ok);
        if (!ok) { gd_printf("invalid comparison %s %s\n", v_typename(a), v_typename(b)); return v_bool(0); }
        if (a.t == T_FLOAT && a.u.f != a.u.f) return v_bool(0);
        return v_bool(op == B_LT ? c < 0 : op == B_LE ? c <= 0 : op == B_GT ? c > 0 : c >= 0);
    }
    if (op == B_IN || op == B_NOTIN) {
        int r = 0;
        if (b.t == T_ARRAY) { Arr *x = b.u.p; for (u32 i = 0; i < x->n; i++) if (v_equal(x->a[i], a)) { r = 1; break; } }
        else if (b.t == T_DICT) r = dict_find(b.u.p, a) != NULL;
        else if (b.t == T_STR && a.t == T_STR) { Str *h = b.u.p, *nd = a.u.p; for (u32 i = 0; i + nd->len <= h->len; i++) if (!memcmp(h->s + i, nd->s, nd->len)) { r = 1; break; } }
        else if (b.t == T_OBJ) { Var rr; if (eng_call_method(b, N_has, &a, 1, &rr)) r = v_truthy(rr); }
        return v_bool(op == B_IN ? r : !r);
    }
    Var r = bi_binop(op, a, b, &ok);
    if (!ok) { gd_printf("invalid operands %s and %s for operator %d\n", v_typename(a), v_typename(b), op); gd_error_flag = 1; return V_NIL; }
    return r;
}
#define EVAL_ARGS(first) \
    Var argv[MAXARGS]; int argc = 0; \
    for (int i = (first); i < n->nk; i++) { if (argc >= MAXARGS) gd_fatal("too many arguments"); argv[argc++] = eval(n->k[i], f); }
#define DROP_ARGS() for (int i = 0; i < argc; i++) v_drop(&argv[i]);

static int match_pat(Nd *p, Var subj, Frame *f)
{
    switch (p->op) {
    case OP_pat_any: return 1;
    case OP_pat_bind: { Var old = f->loc[p->a]; f->loc[p->a] = v_dup(subj); v_drop(&old); return 1; }
    case OP_pat_arr: {
        if (subj.t != T_ARRAY) return 0;
        Arr *a = subj.u.p;
        int nk = p->nk, rest = 0;
        if (nk && p->k[nk - 1]->op == OP_pat_any && p->k[nk - 1]->a == 1) { rest = 1; nk--; }
        if (rest ? (int)a->n < nk : (int)a->n != nk) return 0;
        for (int i = 0; i < nk; i++) if (!match_pat(p->k[i], a->a[i], f)) return 0;
        return 1; }
    case OP_pat_expr: { Var v = eval(p->k[0], f); int r = v_equal(v, subj); v_drop(&v); return r; }
    }
    return 0;
}
static Var eval(Nd *n, Frame *f)
{
    switch (n->op) {
    case OP_nil: return V_NIL;
    case OP_true: case OP_false: case OP_int: case OP_float: return n->cv;
    case OP_str: case OP_nodepath: return v_dup(n->cv);
    case OP_local: return v_dup(f->loc[n->a]);
    case OP_self: return v_dup(f->self);
    case OP_name: return eval_name(n, f);
    case OP_plus: return eval(n->k[0], f);
    case OP_get: {
        Var o = eval(n->k[0], f);
        int ok;
        Var r = get_member(o, (u32)n->a, &ok);
        if (!ok) gd_printf("line %d: no member '%s' on %s\n", n->line, name_of((u32)n->a), v_typename(o));
        v_drop(&o);
        return r;
    }
    case OP_index: {
        Var o = eval(n->k[0], f), i = eval(n->k[1], f);
        int ok;
        Var r = bi_index(o, i, &ok);
        if (!ok) { Var rr; if (o.t == T_OBJ && eng_call_method(o, N_get, &i, 1, &rr)) r = rr; else gd_printf("invalid index %s[%s]\n", v_typename(o), v_typename(i)); }
        v_drop(&o); v_drop(&i);
        return r;
    }
    case OP_binop: {
        Var a = eval(n->k[0], f), b = eval(n->k[1], f);
        Var r = do_binop(n->a, a, b);
        v_drop(&a); v_drop(&b);
        return r;
    }
    case OP_and: { Var a = eval(n->k[0], f); if (!v_truthy(a)) { v_drop(&a); return v_bool(0); } v_drop(&a); Var b = eval(n->k[1], f); int t = v_truthy(b); v_drop(&b); return v_bool(t); }
    case OP_or: { Var a = eval(n->k[0], f); if (v_truthy(a)) { v_drop(&a); return v_bool(1); } v_drop(&a); Var b = eval(n->k[1], f); int t = v_truthy(b); v_drop(&b); return v_bool(t); }
    case OP_not: { Var a = eval(n->k[0], f); int t = v_truthy(a); v_drop(&a); return v_bool(!t); }
    case OP_neg: {
        Var a = eval(n->k[0], f);
        if (a.t == T_INT) return v_int(-a.u.i);
        if (a.t == T_FLOAT) return v_float(-a.u.f);
        if (a.t == T_VEC2 || a.t == T_VEC3 || a.t == T_VEC4 || a.t == T_VEC2I || a.t == T_VEC3I || a.t == T_COLOR) { for (int i = 0; i < 4; i++) a.u.v[i] = -a.u.v[i]; return a; }
        Var z = v_int(0); int ok; Var r = bi_binop(B_SUB, z, a, &ok); v_drop(&a); return r;
    }
    case OP_bnot: { Var a = eval(n->k[0], f); Var r = v_int(~v_toint(a)); v_drop(&a); return r; }
    case OP_ternary: { Var c = eval(n->k[0], f); int t = v_truthy(c); v_drop(&c); return eval(n->k[t ? 1 : 2], f); }
    case OP_is: { Var v = eval(n->k[0], f); int r = gd_is_instance(v, (u32)n->a); v_drop(&v); return v_bool(r); }
    case OP_as: {
        Var v = eval(n->k[0], f);
        u32 t = (u32)n->a;
        if (t == N_int) { Var r = v_int(v_toint(v)); v_drop(&v); return r; }
        if (t == N_float) { Var r = v_float(v_num(v)); v_drop(&v); return r; }
        if (t == N_String) { Var r = v_tostr(v); v_drop(&v); return r; }
        if (v.t == T_OBJ && !gd_is_instance(v, t)) { v_drop(&v); return V_NIL; }
        return v;
    }
    case OP_array: {
        Var a = v_array();
        for (int i = 0; i < n->nk; i++) { Var e = eval(n->k[i], f); arr_push(a.u.p, e); v_drop(&e); }
        return a;
    }
    case OP_dict: {
        Var d = v_dict();
        for (int i = 0; i + 1 < n->nk; i += 2) { Var k = eval(n->k[i], f), v = eval(n->k[i + 1], f); dict_set(d.u.p, k, v); v_drop(&k); v_drop(&v); }
        return d;
    }
    case OP_lambda: {
        Func *fn = n->cache;
        if (!fn) {   /* (lambda (plus nparams nlocals) (param ...)... body) */
            fn = gd_alloc(sizeof(Func));
            fn->name = 0; fn->is_lambda = 1; fn->cls = f->cls;
            Nd *hdr = n->k[0];
            fn->nparams = hdr->a; fn->nlocals = hdr->b;
            fn->pslot = gd_alloc((fn->nparams + 1) * sizeof(int)); fn->pcoerce = gd_alloc((fn->nparams + 1) * sizeof(int)); fn->defaults = gd_alloc((fn->nparams + 1) * sizeof(Nd *));
            for (int i = 0; i < fn->nparams; i++) { Nd *p = n->k[1 + i]; fn->pslot[i] = p->a; fn->pcoerce[i] = p->b; fn->defaults[i] = p->nk ? p->k[0] : NULL; }
            fn->body = n->k[1 + fn->nparams];
            n->cache = fn;
        }
        Callable *c = gd_alloc(sizeof(Callable));
        c->h.rc = 1; c->h.kind = K_CALL; c->fn = fn; c->target = v_dup(f->self);
        int nl = f->fn ? f->fn->nlocals : 0;
        if (fn->nlocals > nl) nl = fn->nlocals;
        c->cap = gd_alloc((nl + 1) * sizeof(Var)); c->ncap = (u32)nl;
        for (int i = 0; i < nl; i++) c->cap[i] = v_dup(f->loc[i]);
        Var v = {T_CALLABLE, {0}}; v.u.p = c;
        return v;
    }
    case OP_getnode: { Var p = v_str(name_of((u32)n->a)); Var r; if (!eng_call_method(f->self, N_get_node, &p, 1, &r)) r = V_NIL; v_drop(&p); return r; }
    case OP_await: { Var v = eval(n->k[0], f); return v; }
    case OP_call: {   /* (call "name" args...) unqualified */
        u32 name = (u32)n->a;
        EVAL_ARGS(0)
        Var ret = V_NIL;
        ClassDef *c = f->cls;
        if (f->self.t == T_OBJ && f->self.u.p && ((Obj *)f->self.u.p)->cls) c = ((Obj *)f->self.u.p)->cls;
        Func *fn = c ? gd_find_method(c, name) : NULL;
        if (!fn && f->cls) { for (ClassDef *k = f->cls; k && !fn; k = k->outer) fn = gd_find_method(k, name); }
        if (fn) { ret = gd_call_func(fn, fn->is_static ? V_NIL : f->self, argv, argc); DROP_ARGS() return ret; }
        if (name == N_load || name == N_preload) { Var r; if (eng_static(N_ResourceLoader, N_load, argv, argc, &r)) { DROP_ARGS() return r; } }
        if (bi_call_global(name, argv, argc, &ret)) { DROP_ARGS() return ret; }
        if (f->self.t == T_OBJ && eng_call_method(f->self, name, argv, argc, &ret)) { DROP_ARGS() return ret; }
        { /* a class constructor written like a function: Vector3(...) */
            if (bi_construct(name, argv, argc, &ret)) { DROP_ARGS() return ret; }
        }
        gd_printf("line %d: unknown function '%s'\n", n->line, name_of(name));
        gd_error_flag = 1;
        DROP_ARGS()
        return V_NIL;
    }
    case OP_callm: {   /* (callm "name" obj args...) */
        Var o = eval(n->k[0], f);
        u32 name = (u32)n->a;
        EVAL_ARGS(1)
        int found;
        Var r = gd_call_method(o, name, argv, argc, &found);
        if (!found) { gd_printf("line %d: no method '%s' on %s\n", n->line, name_of(name), o.t == T_TYPE ? name_of((u32)o.u.i) : o.t == T_OBJ ? (((Obj *)o.u.p) && ((Obj *)o.u.p)->cls ? name_of(((Obj *)o.u.p)->cls->name) : "Object") : v_typename(o)); gd_error_flag = 1; }
        DROP_ARGS()
        v_drop(&o);
        return r;
    }
    case OP_callv: {   /* (callv fn args...) */
        Var c = eval(n->k[0], f);
        EVAL_ARGS(1)
        Var r = gd_call_callable(c, argv, argc);
        DROP_ARGS()
        v_drop(&c);
        return r;
    }
    case OP_callsuper: {   /* (callsuper "name" args...) */
        EVAL_ARGS(0)
        u32 name = (u32)n->a;
        Var ret = V_NIL;
        ClassDef *b = f->cls ? f->cls->base : NULL;
        Func *fn = b ? gd_find_method(b, name) : NULL;
        if (fn) ret = gd_call_func(fn, f->self, argv, argc);
        else if (name == N__init || name == N__ready || name == N__process || name == N__physics_process || name == N__input || name == N__unhandled_input || name == N__notification || name == N__enter_tree || name == N__exit_tree || name == N__draw) {}
        else if (f->self.t == T_OBJ) eng_call_method(f->self, name, argv, argc, &ret);
        DROP_ARGS()
        return ret;
    }
    }
    gd_fatal("cannot evaluate op %d", n->op);
    return V_NIL;
}

static void assign_to(Nd *t, Frame *f, Var val, int op)
{
    /* op: -1 plain, else binop code */
    switch (t->op) {
    case OP_local: {
        Var *slot = &f->loc[t->a];
        Var nv = val;
        if (op >= 0) { nv = do_binop(op, *slot, val); }
        nv = keep_type(*slot, nv);
        Var old = *slot; *slot = (op >= 0) ? nv : v_dup(nv); v_drop(&old);
        if (op >= 0) {}
        return;
    }
    case OP_name: {
        Var nv = val;
        if (op >= 0) { Var cur = eval_name(t, f); nv = do_binop(op, cur, val); v_drop(&cur); assign_name(t, f, nv); v_drop(&nv); return; }
        assign_name(t, f, nv);
        return;
    }
    case OP_get: {
        Var o = eval(t->k[0], f);
        Var nv = val;
        int ok;
        if (o.t == T_NIL) { gd_printf("line %d: assignment to '%s' on null\n", t->line, name_of((u32)t->a)); return; }
        if (op >= 0) { Var cur = get_member(o, (u32)t->a, &ok); nv = do_binop(op, cur, val); v_drop(&cur); }
        if (o.t == T_OBJ || o.t == T_TYPE) set_member(&o, (u32)t->a, nv);
        else {   /* value types: v.x = 1 writes back into the holder */
            if (!set_member(&o, (u32)t->a, nv)) gd_printf("cannot set %s\n", name_of((u32)t->a));
            assign_to(t->k[0], f, o, -1);
        }
        if (op >= 0) v_drop(&nv);
        v_drop(&o);
        return;
    }
    case OP_index: {
        Var o = eval(t->k[0], f), i = eval(t->k[1], f);
        Var nv = val;
        int ok;
        if (op >= 0) { Var cur = bi_index(o, i, &ok); nv = do_binop(op, cur, val); v_drop(&cur); }
        if (!bi_set_index(&o, i, nv)) { Var args[2] = { i, nv }; Var rr; if (!(o.t == T_OBJ && eng_call_method(o, N_set, args, 2, &rr))) gd_printf("cannot assign index of %s\n", v_typename(o)); }
        if (o.t != T_ARRAY && o.t != T_DICT && o.t != T_OBJ) assign_to(t->k[0], f, o, -1);   /* value types are copies */
        if (op >= 0) v_drop(&nv);
        v_drop(&o); v_drop(&i);
        return;
    }
    }
    gd_fatal("bad assignment target %d", t->op);
}

static int exec_block(Nd *n, Frame *f)
{
    for (int i = 0; i < n->nk; i++) {
        int r = exec(n->k[i], f);
        if (r != F_NORMAL) return r;
    }
    return F_NORMAL;
}
static int iterate(Nd *n, Frame *f)
{
    /* (for slot iter body) ; a = slot */
    Nd *itn = n->k[0], *body = n->k[1];
    Var *slot = &f->loc[n->a];
    if (itn->op == OP_call && itn->a == (int)N_range) {
        Var args[3]; int na = itn->nk;
        for (int i = 0; i < na; i++) args[i] = eval(itn->k[i], f);
        i64 from = 0, to = 0, step = 1;
        if (na == 1) to = v_toint(args[0]); else if (na >= 2) { from = v_toint(args[0]); to = v_toint(args[1]); if (na == 3) step = v_toint(args[2]); }
        for (int i = 0; i < na; i++) v_drop(&args[i]);
        if (step == 0) return F_NORMAL;
        for (i64 i = from; step > 0 ? i < to : i > to; i += step) {
            Var old = *slot; *slot = v_int(i); v_drop(&old);
            int r = exec(body, f);
            if (r == F_BREAK) break;
            if (r == F_RETURN) return r;
        }
        return F_NORMAL;
    }
    Var it = eval(itn, f);
    int result = F_NORMAL;
    if (it.t == T_ARRAY) {
        Arr *a = it.u.p;
        for (u32 i = 0; i < a->n; i++) {
            Var old = *slot; *slot = v_dup(a->a[i]); v_drop(&old);
            int r = exec(body, f);
            if (r == F_BREAK) break;
            if (r == F_RETURN) { result = r; break; }
        }
    } else if (it.t == T_DICT) {
        Dict *d = it.u.p; int idx = 0; Var *k, *v;
        while (dict_next(d, &idx, &k, &v)) {
            Var old = *slot; *slot = v_dup(*k); v_drop(&old);
            int r = exec(body, f);
            if (r == F_BREAK) break;
            if (r == F_RETURN) { result = r; break; }
        }
    } else if (it.t == T_INT) {
        for (i64 i = 0; i < it.u.i; i++) {
            Var old = *slot; *slot = v_int(i); v_drop(&old);
            int r = exec(body, f);
            if (r == F_BREAK) break;
            if (r == F_RETURN) { result = r; break; }
        }
    } else if (it.t == T_STR) {
        Str *s = it.u.p;
        for (u32 i = 0; i < s->len; i++) {
            Var old = *slot; *slot = v_strn(s->s + i, 1); v_drop(&old);
            int r = exec(body, f);
            if (r == F_BREAK) break;
            if (r == F_RETURN) { result = r; break; }
        }
    } else if (it.t == T_VEC2I || it.t == T_VEC2) {
        for (int i = (int)it.u.v[0]; i < (int)it.u.v[1]; i++) { Var old = *slot; *slot = v_int(i); v_drop(&old); int r = exec(body, f); if (r == F_BREAK) break; if (r == F_RETURN) { result = r; break; } }
    } else gd_printf("line %d: cannot iterate %s\n", n->line, v_typename(it));
    v_drop(&it);
    return result;
}
static int exec(Nd *n, Frame *f)
{
    switch (n->op) {
    case OP_block: return exec_block(n, f);
    case OP_pass: return F_NORMAL;
    case OP_var: {   /* (var slot "coerce" [init]) : a = slot, b = coerce type, kids: init */
        Var v = n->nk ? eval(n->k[0], f) : default_for((u32)n->b);
        if (n->b) v = coerce((u32)n->b, v);
        Var old = f->loc[n->a]; f->loc[n->a] = v; v_drop(&old);
        return F_NORMAL;
    }
    case OP_expr: { Var v = eval(n->k[0], f); v_drop(&v); return F_NORMAL; }
    case OP_assign: {   /* (assign op target value) ; a = binop or -1 */
        Var v = eval(n->k[1], f);
        assign_to(n->k[0], f, v, n->a);
        v_drop(&v);
        return F_NORMAL;
    }
    case OP_if: {
        Var c = eval(n->k[0], f); int t = v_truthy(c); v_drop(&c);
        if (t) return exec(n->k[1], f);
        if (n->nk > 2) return exec(n->k[2], f);
        return F_NORMAL;
    }
    case OP_while: {
        for (;;) {
            Var c = eval(n->k[0], f); int t = v_truthy(c); v_drop(&c);
            if (!t) break;
            int r = exec(n->k[1], f);
            if (r == F_BREAK) break;
            if (r == F_RETURN) return r;
        }
        return F_NORMAL;
    }
    case OP_for: return iterate(n, f);
    case OP_match: {
        Var subj = eval(n->k[0], f);
        int result = F_NORMAL;
        for (int i = 1; i < n->nk; i++) {
            Nd *cs = n->k[i];   /* (case pats... guard? body) */
            int hit = 0;
            for (int j = 0; j < cs->nk - 1 && !hit; j++) hit = match_pat(cs->k[j], subj, f);
            if (hit) {
                Nd *body = cs->k[cs->nk - 1];
                result = exec(body, f);
                break;
            }
        }
        v_drop(&subj);
        return result;
    }
    case OP_return: {
        if (n->nk) { Var v = eval(n->k[0], f); v_drop(&f->ret); f->ret = v; }
        return F_RETURN;
    }
    case OP_break: return F_BREAK;
    case OP_continue: return F_CONTINUE;
    case OP_assert: {
        Var c = eval(n->k[0], f); int t = v_truthy(c); v_drop(&c);
        if (!t) gd_printf("assertion failed at line %d\n", n->line);
        return F_NORMAL;
    }
    }
    gd_fatal("cannot execute op %d", n->op);
    return F_NORMAL;
}

void gd_interp_init(void)
{
    vcap = 1 << 16;
    vstack = gd_alloc(vcap * sizeof(Var));
}
void gd_interp_reset_stack(void) { vsp = 0; call_depth = 0; }
void eng_obj_init_hook(Obj *o);

Var gd_get_prop(Var obj, u32 name, int *ok) { return get_member(obj, name, ok); }
void gd_set_prop(Var obj, u32 name, Var v) { Var o = obj; set_member(&o, name, v); }
Var gd_make_signal(Var obj, u32 name) { return make_signal(obj, name); }
Var gd_make_callable(Var target, u32 name) { return make_callable(target, name); }

Nd *gd_read_sexpr(const char *text, size_t len, const char *path) { Rd r = { text, text + len, path, 1 }; return rd_node(&r); }
Var gd_eval_const(Nd *n)
{
    Var tmp[16]; memset(tmp, 0, sizeof tmp);
    Func dummy; memset(&dummy, 0, sizeof dummy);
    Frame fr = { tmp, V_NIL, &dummy, NULL, V_NIL };
    return eval(n, &fr);
}
