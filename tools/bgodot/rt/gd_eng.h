/* libgd engine internals shared by gd_engine.c, gd_res.c, gd_ui.c and gd_render.c. */
#ifndef GD_ENG_H
#define GD_ENG_H
#include "gd.h"

/* Node data hung on Obj.nat for every Node-derived engine object. */
typedef struct ND {
    Obj *self, *parent;
    Obj **kids; int nkids, ckids;
    u32 name;
    u8 in_tree, queued, is3d, isctl, visible, ready, top_level, has_proc, has_phys, proc_checked, paused_mode, owner_dummy;
    int pmode;                       /* process mode: 0 inherit, 1 pausable, 2 when paused, 3 always, 4 disabled */
    float tf[12];                    /* Node3D local transform: basis (row major 3x3) then origin */
    float world[12]; u8 world_ok;
    /* Control */
    float anch[4], off[4];           /* anchors (l,t,r,b) and offsets */
    float rect[4];                   /* x, y, w, h in the parent's space */
    float grect[4];                  /* global rect */
    float minsz[2];                  /* computed minimum size */
    u8 layout_dirty, mouse_hover, mouse_filter, clip, focus;
    int size_h, size_v;              /* size flags */
    float stretch;
    int layer;                       /* CanvasLayer.layer */
    float scroll[2];
} ND;
#define NDOF(o) ((ND *)(o)->nat)

/* family bits of Obj.fam (set once from the class chain) */
enum { FAM_NODE = 1, FAM_3D = 2, FAM_CTL = 4, FAM_MESHI = 8, FAM_CAM = 16, FAM_LIGHT = 32, FAM_AUDIO = 64, FAM_TIMER = 128, FAM_MESH = 256,
       FAM_MATERIAL = 512, FAM_BUTTON = 1024, FAM_LABEL = 2048, FAM_CONTAINER = 4096, FAM_MMESHI = 8192, FAM_EVENT = 16384, FAM_RES = 32768,
       FAM_CANVAS_LAYER = 65536, FAM_ENV = 131072, FAM_WINDOW = 262144, FAM_LABEL3D = 524288, FAM_TWEEN = 1048576, FAM_SPRITE3D = 2097152 };
#define FAMILY(o, f) (((o)->fam & (f)) != 0)
/* engine classes */
int eng_kind_is(int ekind, u32 base);
static inline int eng_is_node(Obj *o) { return o && o->nat; }

/* property bag */
Var *prop(Obj *o, u32 name);
double propf(Obj *o, u32 name, double dflt);
i64 propi(Obj *o, u32 name, i64 dflt);
int propb(Obj *o, u32 name, int dflt);
Var propv(Obj *o, u32 name);                 /* borrowed value or nil */
void prop_set(Obj *o, u32 name, Var v);
const char *props(Obj *o, u32 name, const char *dflt);

/* tree */
Obj *nd_root(void);
Obj *nd_current_scene(void);
void nd_add_child(Obj *parent, Obj *child);
void nd_remove_child(Obj *parent, Obj *child);
void nd_queue_free(Obj *o);
void nd_world(Obj *o, float *out);          /* Node3D global transform (basis + origin) */
void nd_dirty_world(Obj *o);
Obj *nd_new(u32 kind);                       /* engine node by class name id */
Obj *nd_find(Obj *from, const char *path);

/* resources (gd_res.c) */
typedef struct Surf {
    int prim;                    /* 3 triangles, 1 lines, 0 points, 5/6 strips/fans, 2 line loop */
    float *pos, *nrm, *uv, *col; /* vertex arrays */
    u32 nv; u32 *idx; u32 ni;
    Var mat;
    int tex; u32 tex_w, tex_h;
    float *tuv; float tscale;     /* generated world-projected texture coordinates */
    float *tcol; u32 tcol_key;    /* generated per-vertex colours (texture splatting) */
} Surf;
typedef struct MeshData { Surf *s; int ns, cs; float aabb[6]; } MeshData;
MeshData *mesh_of(Obj *mesh);            /* NULL when not a mesh */
Obj *mesh_primitive(u32 kind);           /* BoxMesh... with default size, geometry built on demand */
void mesh_build_primitive(Obj *mesh);
Var res_load(const char *path);
Var res_load_scene(Obj *packed);          /* PackedScene.instantiate */
int res_pack_open(const char *exe);
const unsigned char *res_pack_find(const char *name, u32 *size);   /* a fresh buffer: free it with gd_free */
int res_pack_has(const char *path);
const char *res_manifest(u32 *size);
int tex_for(Var texture);                 /* GL texture name for a Texture2D object, 0 = none */
void mesh_surface_free(Surf *s);

/* input (gd_engine.c) */
void eng_input_begin_frame(void);
int eng_action_pressed(u32 action);
float eng_action_strength(u32 action);
int eng_key_down(int godot_key);
extern int eng_mouse_x, eng_mouse_y, eng_mouse_dx, eng_mouse_dy, eng_mouse_buttons, eng_mouse_wheel;
extern int eng_screen_w, eng_screen_h;
extern int eng_mouse_captured;
extern int eng_vp_w, eng_vp_h;
extern int eng_ui_w, eng_ui_h;   /* the design size scripts see (project window size); eng_vp_* is the render size */
extern int eng_quit;

/* ui (gd_ui.c) */
void ui_layout_all(void);
void ui_draw_all(void *canvas);
int ui_mouse(int x, int y, int button, int pressed);   /* returns 1 when a control took the event */
void ui_key(int key, int pressed, int unicode);
void ui_text_size(const char *text, float size, float *w, float *h);
void ui_draw_text(void *canvas, float x, float y, const char *text, float size, unsigned int rgb, int alpha);

/* render (gd_render.c) */
int render_init(int w, int h);
void render_frame(void);
void render_shutdown(void);

/* camera (gd_render.c) */
extern Obj *render_current_camera;
int plat_file_size(const char *path, u32 *size);
int plat_read_range(const char *path, u32 offset, void *out, u32 n);
int render_project(Obj *cam, const float *world, float *sx, float *sy, float *depth);
void render_ray(Obj *cam, float sx, float sy, float *origin, float *dir);
/* platform (gd_main.c) */
int plat_read_file(const char *path, unsigned char **data, u32 *size);
int plat_write_file(const char *path, const void *data, u32 size);
int plat_file_exists(const char *path);
unsigned int plat_millis(void);
void plat_set_mouse_capture(int on);
void eng_frame(double dt);
void eng_boot(void);
void eng_key_event(int godot_key, int unicode, int pressed, int echo);
void eng_mouse_button_event(int button, int pressed, int x, int y);
void eng_mouse_motion_event(int x, int y, int dx, int dy);
void eng_define_action(const char *name, float dead);
void eng_action_key(int key, int mouse);
Var res_call(Var self, u32 name, Var *args, int argc, int *handled);   /* resource methods (gd_res.c) */
Var res_new(u32 kind, int *handled);
void eng_audio_play(Obj *o);
void eng_audio_stop(Obj *o);
int eng_audio_is_playing(Obj *o);
void ui_set_pos(Obj *o, float x, float y);
void ui_set_size(Obj *o, float w, float h);
void ui_get_rect(Obj *o, float *r);
void ui_preset(Obj *o, int preset, int keep_offsets);
void ui_focus(Obj *o);
/* audio */
void audio_tick(void);
void audio_stop_all(void);

#endif
