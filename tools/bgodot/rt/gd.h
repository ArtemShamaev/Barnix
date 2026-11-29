/* libgd: the GDScript runtime of bgodot exports (docs/BGODOT.md). Freestanding C for the Barnix BDK:
 * values, reference counted strings/arrays/dictionaries, a tree-walking interpreter over the scripts
 * that tools/bgodot/gdc.py compiled, and the engine classes the games need. */
#ifndef GD_H
#define GD_H
#include <stddef.h>
#include <stdint.h>
typedef int64_t i64;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;

/* ---- memory (gd_core.c) */
void gd_mem_init(void);
void *gd_alloc(size_t n);            /* zeroed */
void gd_free(void *p);
size_t gd_mem_used(void);
void gd_fatal(const char *fmt, ...);
void gd_print(const char *s);        /* console / log */
void gd_printf(const char *fmt, ...);
int gd_snprintf(char *out, size_t cap, const char *fmt, ...);

/* ---- variants */
enum { T_NIL, T_BOOL, T_INT, T_FLOAT, T_STR, T_VEC2, T_VEC2I, T_VEC3, T_VEC3I, T_VEC4, T_COLOR, T_RECT2, T_BASIS,
       T_XFORM, T_ARRAY, T_DICT, T_OBJ, T_CALLABLE, T_SIGNAL, T_TYPE, T_RECT2I };
typedef struct Hdr { u32 rc, kind; } Hdr;
typedef struct Var {
    u32 t;
    union { i64 i; double f; void *p; float v[4]; } u;
} Var;
typedef struct Str { Hdr h; u32 len, hash; char s[1]; } Str;
typedef struct Arr { Hdr h; u32 n, cap; u32 ptype; Var *a; } Arr;
typedef struct DEnt { Var k, v; u32 hash; u32 live; } DEnt;
typedef struct Dict { Hdr h; u32 n, used, cap, icap; DEnt *e; int *idx; } Dict;
typedef struct Box { Hdr h; float f[12]; } Box;      /* Basis (9) and Transform3D (12) */
struct Obj;
struct Func;
typedef struct Callable {
    Hdr h;
    Var target;              /* object, or nil for a lambda / static function */
    u32 name;                /* method name id, 0 for a lambda */
    struct Func *fn;         /* lambda or static function */
    Var *cap;                /* lambda: copy of the enclosing frame's locals */
    u32 ncap;
    Var *bound; u32 nbound;
} Callable;
typedef struct Signal { Hdr h; Var obj; u32 name; } Signal;
enum { K_STR = 1, K_ARR, K_DICT, K_BOX, K_CALL, K_SIG, K_OBJ };

#define V_NIL ((Var){T_NIL, {0}})
Var v_bool(int b);
Var v_int(i64 i);
Var v_float(double f);
Var v_vec2(float x, float y);
Var v_vec2i(int x, int y);
Var v_vec3(float x, float y, float z);
Var v_vec3i(int x, int y, int z);
Var v_color(float r, float g, float b, float a);
Var v_rect2(float x, float y, float w, float h);
Var v_vec4(float x, float y, float z, float w);
Var v_str(const char *s);
Var v_strn(const char *s, u32 n);
Var v_obj(struct Obj *o);
Var v_basis(const float m[9]);
Var v_xform(const float m[12]);
Var v_array(void);
Var v_dict(void);
Var v_dup(Var v);        /* +1 reference */
void v_drop(Var *v);     /* -1 reference, makes v nil */
#define V_IS_HEAP(v) ((v).t == T_STR || ((v).t >= T_BASIS && (v).t <= T_SIGNAL))
static inline Var v_ref(Var v) { return v_dup(v); }

/* numbers and conversions */
int v_truthy(Var v);
double v_num(Var v);              /* int/float/bool as double */
i64 v_toint(Var v);
Var v_tostr(Var v);               /* str() */
const char *v_cstr(Var *v);       /* string payload (valid while v lives) */
int v_equal(Var a, Var b);
int v_compare(Var a, Var b, int *ok);
u32 v_hash(Var v);
const char *v_typename(Var v);

/* arrays and dictionaries */
Arr *arr_new(void);
void arr_push(Arr *a, Var v);     /* takes a reference of v */
Var arr_pop(Arr *a);
void arr_insert(Arr *a, i64 i, Var v);
void arr_remove(Arr *a, i64 i);
void arr_resize(Arr *a, i64 n);
Dict *dict_new(void);
Var *dict_find(Dict *d, Var k);
void dict_set(Dict *d, Var k, Var v);
int dict_erase(Dict *d, Var k);
void dict_clear(Dict *d);
Var dict_get(Dict *d, Var k, Var dflt);
int dict_next(Dict *d, int *it, Var **k, Var **v);   /* iteration: it starts at 0 */

/* ---- names */
u32 intern(const char *s);
u32 intern_n(const char *s, u32 n);
const char *name_of(u32 id);
#include "gd_names.h"

/* ---- script model (gd_interp.c) */
typedef struct Nd { u16 op, nk; int a; int b; int line; struct Nd **k; Var cv; void *cache; } Nd;
typedef struct Func {
    u32 name; int nparams, nlocals, nreq; int is_static; int line; int ret_float;
    struct Nd *body; struct Nd **defaults; int *pslot; int *pcoerce; struct ClassDef *cls; int is_lambda;
} Func;
typedef struct VarDef { u32 name; struct Nd *init; int is_const, is_static, slot; u32 coerce; struct Func *getter, *setter; u32 sigowner; } VarDef;
typedef struct ClassDef {
    u32 name, base_name; struct ClassDef *base; int ekind;   /* engine class id of the native root */
    VarDef *vars; int nvars, nslots;                          /* nslots includes the base's */
    Func **funcs; int nfuncs;
    u32 *signals; int nsignals;
    struct ClassDef *outer;
    struct ClassDef **inner; int ninner;
    Var *statics;                                             /* static vars and consts, parallel to vars */
    int linked, static_init;
    int path_id;
} ClassDef;
typedef struct Obj {
    Hdr h;
    ClassDef *cls;                   /* script class or NULL */
    int ekind;                       /* engine class id */
    Var *slots;
    void *nat;                       /* engine data (NodeData, ...) */
    Dict *meta;
    Dict *sigs;                      /* signal name -> Array of Callable */
    int freed;
    int is_node, is_res;
    u32 fam;                         /* family bits, see gd_eng.h */
} Obj;
Obj *obj_new(int ekind, ClassDef *cls);
void obj_free_now(Obj *o);

/* ---- interpreter */
int gd_load_script(const char *text, size_t len, const char *path);
void gd_link_all(void);
ClassDef *gd_class_by_name(u32 name);
ClassDef *gd_class_by_path(const char *path);
Var gd_instantiate(ClassDef *c, Var *args, int argc);
Var gd_call_method(Var self, u32 name, Var *args, int argc, int *found);
Var gd_call_callable(Var callable, Var *args, int argc);
Var gd_call_func(Func *f, Var self, Var *args, int argc);
Func *gd_find_method(ClassDef *c, u32 name);
int gd_is_instance(Var v, u32 type_name);
void gd_emit(Var obj, u32 sig, Var *args, int argc);
void gd_connect(Var obj, u32 sig, Var callable);
extern int gd_error_flag;
void eng_obj_init_hook(Obj *o);
void gd_register_autoload(u32 name, Obj *o);
void gd_interp_init(void);
void gd_interp_reset_stack(void);
int gd_fmt_double(char *buf, double x);
Var gd_get_prop(Var obj, u32 name, int *ok);
void gd_set_prop(Var obj, u32 name, Var v);
Var gd_make_signal(Var obj, u32 name);
Var gd_make_callable(Var target, u32 name);
void gd_run_autoloads(void);
Nd *gd_read_sexpr(const char *text, size_t len, const char *path);
Var gd_eval_const(Nd *n);

/* ---- builtins (gd_builtin.c) */
int bi_call_global(u32 name, Var *args, int argc, Var *ret);               /* print, str, clampf, ... */
int bi_call_method(Var self, u32 name, Var *args, int argc, Var *ret);     /* methods of builtin types */
int bi_get(Var self, u32 name, Var *ret);                                  /* v.x, c.r ... */
int bi_set(Var *self, u32 name, Var val);
int bi_construct(u32 type_name, Var *args, int argc, Var *ret);            /* Vector3(...), Color(...) */
int bi_const(u32 type_name, u32 name, Var *ret);                           /* Vector3.UP, Color.WHITE, PI ... */
Var bi_binop(int op, Var a, Var b, int *ok);
Var bi_index(Var obj, Var idx, int *ok);
int bi_set_index(Var *obj, Var idx, Var val);
Var bi_format(Var fmt, Var arg);                                           /* "..." % arg */
double gd_randf(void);
u32 gd_randi(void);
void gd_seed(u32 s);
Var bi_str_cat(Var a, Var b);

/* ---- engine (gd_engine.c, gd_ui.c, gd_render.c) */
int eng_call_method(Var self, u32 name, Var *args, int argc, Var *ret);
int eng_get(Var self, u32 name, Var *ret);
int eng_set(Var self, u32 name, Var val);
int eng_construct(u32 type_name, Var *args, int argc, Var *ret);
int eng_const(u32 type_name, u32 name, Var *ret);
int eng_static(u32 type_name, u32 name, Var *args, int argc, Var *ret);    /* Input.is_action_pressed ... */
int eng_class_known(u32 name);
int eng_is_a(int ekind, u32 type_name);
int eng_is_a_kind(int ekind, int base);
void eng_obj_destroy(Obj *o);
int eng_main(int argc, const char *const *argv);
Var eng_singleton(u32 name, int *found);
#endif
