/* libgd engine: classes, node tree, properties, signals, scene tree, input, main loop logic. */
#include <math.h>
#include <string.h>
#include "gd_eng.h"

/* ---------------------------------------------------------------- class table */
static const struct { const char *n, *p; } CLS[] = {
    {"Object", ""}, {"RefCounted", "Object"}, {"Resource", "RefCounted"}, {"Node", "Object"},
    {"SceneTree", "Object"}, {"Window", "Node"}, {"Viewport", "Node"}, {"CanvasItem", "Node"}, {"Node3D", "Node"}, {"CanvasLayer", "Node"},
    {"Timer", "Node"}, {"WorldEnvironment", "Node"}, {"Tween", "RefCounted"}, {"SceneTreeTimer", "RefCounted"},
    {"VisualInstance3D", "Node3D"}, {"GeometryInstance3D", "VisualInstance3D"}, {"MeshInstance3D", "GeometryInstance3D"},
    {"MultiMeshInstance3D", "GeometryInstance3D"}, {"Camera3D", "Node3D"}, {"Light3D", "VisualInstance3D"}, {"DirectionalLight3D", "Light3D"},
    {"OmniLight3D", "Light3D"}, {"SpotLight3D", "Light3D"}, {"Label3D", "GeometryInstance3D"}, {"Sprite3D", "GeometryInstance3D"},
    {"CollisionObject3D", "Node3D"}, {"StaticBody3D", "CollisionObject3D"}, {"RigidBody3D", "CollisionObject3D"}, {"CharacterBody3D", "CollisionObject3D"},
    {"Area3D", "CollisionObject3D"}, {"CollisionShape3D", "Node3D"}, {"AudioStreamPlayer", "Node"}, {"AudioStreamPlayer3D", "Node3D"},
    {"GPUParticles3D", "GeometryInstance3D"}, {"CPUParticles3D", "GeometryInstance3D"}, {"Path3D", "Node3D"}, {"AnimationPlayer", "Node"},
    {"Control", "CanvasItem"}, {"Panel", "Control"}, {"Label", "Control"}, {"Button", "Control"}, {"CheckButton", "Button"}, {"CheckBox", "Button"},
    {"OptionButton", "Button"}, {"ColorRect", "Control"}, {"TextureRect", "Control"}, {"ProgressBar", "Control"}, {"HSlider", "Control"},
    {"RichTextLabel", "Control"}, {"LineEdit", "Control"}, {"HSeparator", "Control"}, {"VSeparator", "Control"},
    {"Container", "Control"}, {"BoxContainer", "Container"}, {"VBoxContainer", "BoxContainer"}, {"HBoxContainer", "BoxContainer"},
    {"GridContainer", "Container"}, {"PanelContainer", "Container"}, {"MarginContainer", "Container"}, {"CenterContainer", "Container"},
    {"ScrollContainer", "Container"}, {"HFlowContainer", "Container"}, {"VFlowContainer", "Container"},
    {"Mesh", "Resource"}, {"PrimitiveMesh", "Mesh"}, {"ArrayMesh", "Mesh"}, {"BoxMesh", "PrimitiveMesh"}, {"PlaneMesh", "PrimitiveMesh"},
    {"QuadMesh", "PrimitiveMesh"}, {"CylinderMesh", "PrimitiveMesh"}, {"SphereMesh", "PrimitiveMesh"}, {"CapsuleMesh", "PrimitiveMesh"},
    {"TorusMesh", "PrimitiveMesh"}, {"PrismMesh", "PrimitiveMesh"}, {"ImmediateMesh", "Mesh"}, {"MultiMesh", "Resource"},
    {"Material", "Resource"}, {"BaseMaterial3D", "Material"}, {"StandardMaterial3D", "BaseMaterial3D"}, {"ShaderMaterial", "Material"},
    {"Shader", "Resource"}, {"Texture", "Resource"}, {"Texture2D", "Texture"}, {"ImageTexture", "Texture2D"}, {"GradientTexture2D", "Texture2D"},
    {"GradientTexture1D", "Texture2D"}, {"NoiseTexture2D", "Texture2D"}, {"Image", "Resource"}, {"Gradient", "Resource"},
    {"Environment", "Resource"}, {"Sky", "Resource"}, {"ProceduralSkyMaterial", "Material"}, {"AudioStream", "Resource"}, {"AudioStreamWAV", "AudioStream"},
    {"StyleBox", "Resource"}, {"StyleBoxFlat", "StyleBox"}, {"StyleBoxEmpty", "StyleBox"}, {"StyleBoxLine", "StyleBox"}, {"StyleBoxTexture", "StyleBox"}, {"Theme", "Resource"}, {"Font", "Resource"}, {"FontFile", "Font"},
    {"PackedScene", "Resource"}, {"Script", "Resource"}, {"Shape3D", "Resource"}, {"BoxShape3D", "Shape3D"}, {"ConcavePolygonShape3D", "Shape3D"},
    {"SphereShape3D", "Shape3D"}, {"SurfaceTool", "RefCounted"}, {"RandomNumberGenerator", "RefCounted"}, {"FastNoiseLite", "Resource"},
    {"ConfigFile", "RefCounted"}, {"FileAccess", "RefCounted"}, {"DirAccess", "RefCounted"}, {"JSON", "Resource"}, {"AStar2D", "RefCounted"},
    {"InputEvent", "Resource"}, {"InputEventKey", "InputEvent"}, {"InputEventMouse", "InputEvent"}, {"InputEventMouseButton", "InputEventMouse"},
    {"InputEventMouseMotion", "InputEventMouse"}, {"ParticleProcessMaterial", "Material"},
    {"Input", "Object"}, {"OS", "Object"}, {"Time", "Object"}, {"Engine", "Object"}, {"DisplayServer", "Object"}, {"RenderingServer", "Object"},
    {"ResourceLoader", "Object"}, {"ProjectSettings", "Object"}, {"Performance", "Object"}, {"TextServer", "Object"}, {"Marshalls", "Object"}, {"ResourceSaver", "Object"},
    {"PhysicsRayQueryParameters3D", "RefCounted"}, {"Sprite2D", "CanvasItem"}, {"Node2D", "CanvasItem"},
};
#define NCLS ((int)(sizeof CLS / sizeof CLS[0]))
static u32 cls_id[NCLS], cls_parent[NCLS];
static int cls_ready;
static void cls_init(void)
{
    if (cls_ready) return;
    cls_ready = 1;
    for (int i = 0; i < NCLS; i++) cls_id[i] = intern(CLS[i].n);
    for (int i = 0; i < NCLS; i++) cls_parent[i] = CLS[i].p[0] ? intern(CLS[i].p) : 0;
}
static u32 parent_of(u32 k) { cls_init(); for (int i = 0; i < NCLS; i++) if (cls_id[i] == k) return cls_parent[i]; return 0; }
int eng_class_known(u32 name) { cls_init(); for (int i = 0; i < NCLS; i++) if (cls_id[i] == name) return 1; return 0; }
int eng_kind_is(int ekind, u32 base) { for (u32 k = (u32)ekind; k; k = parent_of(k)) if (k == base) return 1; return 0; }
int eng_is_a(int ekind, u32 type) { return eng_kind_is(ekind, type); }
static u32 family_of(int ekind)
{
    u32 f = 0;
    for (u32 k = (u32)ekind; k; k = parent_of(k)) {
        switch (k) {
        case N_Node: f |= FAM_NODE; break;
        case N_Node3D: f |= FAM_3D; break;
        case N_Control: f |= FAM_CTL; break;
        case N_MeshInstance3D: f |= FAM_MESHI; break;
        case N_MultiMeshInstance3D: f |= FAM_MMESHI; break;
        case N_Camera3D: f |= FAM_CAM; break;
        case N_Light3D: f |= FAM_LIGHT; break;
        case N_AudioStreamPlayer: case N_AudioStreamPlayer3D: f |= FAM_AUDIO; break;
        case N_Timer: f |= FAM_TIMER; break;
        case N_Mesh: f |= FAM_MESH; break;
        case N_Material: f |= FAM_MATERIAL; break;
        case N_Button: f |= FAM_BUTTON; break;
        case N_Label: case N_RichTextLabel: f |= FAM_LABEL; break;
        case N_Container: f |= FAM_CONTAINER; break;
        case N_InputEvent: f |= FAM_EVENT; break;
        case N_Resource: f |= FAM_RES; break;
        case N_CanvasLayer: f |= FAM_CANVAS_LAYER; break;
        case N_Environment: f |= FAM_ENV; break;
        case N_Window: f |= FAM_WINDOW; break;
        case N_Label3D: f |= FAM_LABEL3D; break;
        case N_Tween: f |= FAM_TWEEN; break;
        case N_Sprite3D: f |= FAM_SPRITE3D; break;
        }
    }
    return f;
}

/* ---------------------------------------------------------------- property bag */
Var *prop(Obj *o, u32 name) { return o->meta ? dict_find(o->meta, v_int(name)) : NULL; }
Var propv(Obj *o, u32 name) { Var *p = prop(o, name); return p ? *p : V_NIL; }
double propf(Obj *o, u32 name, double d) { Var *p = prop(o, name); return p && (p->t == T_FLOAT || p->t == T_INT || p->t == T_BOOL) ? v_num(*p) : d; }
i64 propi(Obj *o, u32 name, i64 d) { Var *p = prop(o, name); return p && (p->t == T_FLOAT || p->t == T_INT || p->t == T_BOOL) ? v_toint(*p) : d; }
int propb(Obj *o, u32 name, int d) { Var *p = prop(o, name); return p ? v_truthy(*p) : d; }
const char *props(Obj *o, u32 name, const char *d) { Var *p = prop(o, name); return p && p->t == T_STR ? ((Str *)p->u.p)->s : d; }
void prop_set(Obj *o, u32 name, Var v) { if (!o->meta) o->meta = dict_new(); dict_set(o->meta, v_int(name), v); }

static Var def_prop(Obj *o, u32 name, int *found)
{
    *found = 1;
    switch (name) {
    case N_albedo_color: case N_modulate: case N_self_modulate: case N_color: case N_font_color: return v_color(1, 1, 1, 1);
    case N_roughness: case N_energy: case N_light_energy: case N_pitch_scale: case N_scale_factor: case N_stretch_ratio: case N_speed_scale: case N_time_scale: case N_ambient_light_energy: return v_float(1);
    case N_metallic: case N_volume_db: case N_wait_time: case N_value: case N_min_value: case N_time_left: return v_float(name == N_wait_time ? 1.0 : 0.0);
    case N_max_value: return v_float(100);
    case N_text: case N_tooltip_text: case N_placeholder_text: return v_str("");
    case N_visible: return v_bool(1);
    case N_custom_minimum_size: case N_pivot_offset: return v_vec2(0, 0);
    case N_resource_name: case N_resource_path: return v_str("");
    case N_clip_contents: case N_normal_enabled: case N_uv1_triplanar: case N_vertex_color_use_as_albedo: case N_emission_enabled: return v_bool(0);
    case N_uv1_scale: return v_vec3(1, 1, 1);
    case N_uv1_offset: return v_vec3(0, 0, 0);
    case N_texture: case N_stream: case N_mesh: case N_environment: case N_material_override: case N_material: case N_theme: return V_NIL;
    case N_one_shot: case N_autostart: case N_playing: case N_paused: case N_disabled: case N_button_pressed: case N_flat: case N_toggle_mode: case N_unshaded: return v_bool(0);
    case N_current: return v_bool(0);
    case N_fov: return v_float(75);
    case N_near: return v_float(0.05);
    case N_far: return v_float(4000);
    case N_size_flags_horizontal: case N_size_flags_vertical: return v_int(1);
    case N_mouse_filter: return v_int(0);
    case N_alignment: case N_horizontal_alignment: return v_int(0);
    case N_columns: return v_int(1);
    case N_mouse_mode: return v_int(0);
    }
    *found = 0;
    return V_NIL;
}

/* ---------------------------------------------------------------- Node3D transform helpers */
static void id12(float *t) { memset(t, 0, 48); t[0] = t[4] = t[8] = 1; }
static void xf_mul(const float *a, const float *b, float *o)
{
    float t[12];
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) t[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
    for (int r = 0; r < 3; r++) t[9 + r] = a[r * 3] * b[9] + a[r * 3 + 1] * b[10] + a[r * 3 + 2] * b[11] + a[9 + r];
    memcpy(o, t, 48);
}
static void xf_inv(const float *m, float *o)
{
    float d = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (d == 0) d = 1e-20f;
    d = 1 / d;
    float b[9] = { (m[4] * m[8] - m[5] * m[7]) * d, (m[2] * m[7] - m[1] * m[8]) * d, (m[1] * m[5] - m[2] * m[4]) * d,
                   (m[5] * m[6] - m[3] * m[8]) * d, (m[0] * m[8] - m[2] * m[6]) * d, (m[2] * m[3] - m[0] * m[5]) * d,
                   (m[3] * m[7] - m[4] * m[6]) * d, (m[1] * m[6] - m[0] * m[7]) * d, (m[0] * m[4] - m[1] * m[3]) * d };
    for (int r = 0; r < 3; r++) o[9 + r] = -(b[r * 3] * m[9] + b[r * 3 + 1] * m[10] + b[r * 3 + 2] * m[11]);
    memcpy(o, b, 36);
}
void nd_dirty_world(Obj *o)
{
    ND *n = NDOF(o);
    if (!n || !n->world_ok) return;
    n->world_ok = 0;
    for (int i = 0; i < n->nkids; i++) nd_dirty_world(n->kids[i]);
}
void nd_world(Obj *o, float *out)
{
    ND *n = NDOF(o);
    if (!n->world_ok) {
        float p[12];
        id12(p);
        if (n->parent && NDOF(n->parent)->is3d && !n->top_level) nd_world(n->parent, p);
        xf_mul(p, n->tf, n->world);
        n->world_ok = 1;
    }
    memcpy(out, n->world, 48);
}
static Var xf_var(const float *t) { return v_xform(t); }
static void set_world(Obj *o, const float *w)
{
    ND *n = NDOF(o);
    if (n->parent && NDOF(n->parent)->is3d && !n->top_level) { float p[12], pi[12]; nd_world(n->parent, p); xf_inv(p, pi); xf_mul(pi, w, n->tf); }
    else memcpy(n->tf, w, 48);
    nd_dirty_world(o);
}
static void basis_euler(const float *m, float *e)
{
    float s[3] = { sqrtf(m[0] * m[0] + m[3] * m[3] + m[6] * m[6]), sqrtf(m[1] * m[1] + m[4] * m[4] + m[7] * m[7]), sqrtf(m[2] * m[2] + m[5] * m[5] + m[8] * m[8]) };
    float r[9];
    for (int i = 0; i < 9; i++) r[i] = m[i] / (s[i % 3] ? s[i % 3] : 1);
    float sx = -r[5]; if (sx < -1) sx = -1; if (sx > 1) sx = 1;
    e[0] = asinf(sx);
    if (fabsf(sx) < 0.99999f) { e[1] = atan2f(r[2], r[8]); e[2] = atan2f(r[3], r[4]); } else { e[1] = atan2f(-r[6], r[0]); e[2] = 0; }
}
static void euler_basis(const float *e, const float *s, float *m)
{
    float cx = cosf(e[0]), sx = sinf(e[0]), cy = cosf(e[1]), sy = sinf(e[1]), cz = cosf(e[2]), sz = sinf(e[2]);
    float r[9] = { cy * cz + sy * sx * sz, -cy * sz + sy * sx * cz, sy * cx, cx * sz, cx * cz, -sx, -sy * cz + cy * sx * sz, sy * sz + cy * sx * cz, cy * cx };
    for (int i = 0; i < 9; i++) m[i] = r[i] * s[i % 3];
}
static void basis_scale(const float *m, float *s) { s[0] = sqrtf(m[0] * m[0] + m[3] * m[3] + m[6] * m[6]); s[1] = sqrtf(m[1] * m[1] + m[4] * m[4] + m[7] * m[7]); s[2] = sqrtf(m[2] * m[2] + m[5] * m[5] + m[8] * m[8]); }
static void look_basis(const float *dir, const float *up0, float *m)
{
    float z[3] = { -dir[0], -dir[1], -dir[2] }, up[3] = { up0[0], up0[1], up0[2] };
    float l = sqrtf(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]); if (l < 1e-9f) return; z[0] /= l; z[1] /= l; z[2] /= l;
    float x[3] = { up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0] };
    l = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (l < 1e-9f) { x[0] = 1; x[1] = 0; x[2] = 0; l = 1; }
    x[0] /= l; x[1] /= l; x[2] /= l;
    float y[3] = { z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0] };
    m[0] = x[0]; m[3] = x[1]; m[6] = x[2]; m[1] = y[0]; m[4] = y[1]; m[7] = y[2]; m[2] = z[0]; m[5] = z[1]; m[8] = z[2];
}

/* ---------------------------------------------------------------- object creation */
static u32 rng_next_id = 1;
void eng_obj_init_hook(Obj *o)
{
    if (!o->fam && o->ekind) o->fam = family_of(o->ekind);
    if (o->fam & FAM_NODE) {
        ND *n = gd_alloc(sizeof(ND));
        n->self = o; n->visible = 1; n->is3d = (o->fam & FAM_3D) != 0; n->isctl = (o->fam & FAM_CTL) != 0;
        id12(n->tf); id12(n->world);
        n->size_h = n->size_v = 1; n->stretch = 1; n->layout_dirty = 1;
        n->name = o->ekind ? (u32)intern(name_of((u32)o->ekind)) : 0;
        o->nat = n; o->is_node = 1;
        if (o->fam & FAM_WINDOW) n->in_tree = 1;
    }
    if (o->fam & FAM_RES) o->is_res = 1;
    (void)rng_next_id;
}
Obj *nd_new(u32 kind)
{
    Obj *o = obj_new((int)kind, NULL);
    eng_obj_init_hook(o);
    o->h.rc = 0;
    return o;
}
static Var new_obj_var(u32 kind) { Obj *o = nd_new(kind); return v_obj(o); }
static Var scene_tree_var; static Obj *tree_obj, *root_obj, *current_scene;
Obj *nd_root(void) { return root_obj; }
Obj *nd_current_scene(void) { return current_scene; }

/* ---------------------------------------------------------------- tree */
static Obj **frees; static int nfrees, cfrees;
typedef struct { Var obj, name, args; } Deferred;
static Deferred *deferred; static int ndef, cdef;
static void call_if(Obj *o, u32 name, Var *a, int na)
{
    if (!o->cls) return;
    Func *f = gd_find_method(o->cls, name);
    if (!f) return;
    Var self = v_obj(o);
    Var r = gd_call_func(f, self, a, na);
    v_drop(&r); v_drop(&self);
}
static void unique_name(Obj *parent, Obj *child)
{
    ND *p = NDOF(parent), *c = NDOF(child);
    for (int tries = 0; tries < 1000; tries++) {
        int dup = 0;
        for (int i = 0; i < p->nkids; i++) if (p->kids[i] != child && NDOF(p->kids[i])->name == c->name) { dup = 1; break; }
        if (!dup) return;
        char b[96]; gd_snprintf(b, sizeof b, "%s@%d", name_of(c->name), tries + 2);
        if (tries == 0) { c->name = intern(b); continue; }
        c->name = intern(b);
    }
}
static void enter_tree(Obj *o)
{
    ND *n = NDOF(o);
    n->in_tree = 1;
    nd_dirty_world(o);
    call_if(o, N__enter_tree, NULL, 0);
    for (int i = 0; i < n->nkids; i++) enter_tree(n->kids[i]);
}
static void ready_pass(Obj *o)
{
    ND *n = NDOF(o);
    for (int i = 0; i < n->nkids; i++) ready_pass(n->kids[i]);
    if (!n->ready) {
        n->ready = 1;
        call_if(o, N__ready, NULL, 0);
        Var ov = v_obj(o); gd_emit(ov, N_ready, NULL, 0); v_drop(&ov);
    }
}
static void exit_tree(Obj *o)
{
    ND *n = NDOF(o);
    for (int i = n->nkids - 1; i >= 0; i--) exit_tree(n->kids[i]);
    if (n->in_tree) { call_if(o, N__exit_tree, NULL, 0); Var ov = v_obj(o); gd_emit(ov, N_tree_exiting, NULL, 0); v_drop(&ov); }
    n->in_tree = 0;
}
void nd_add_child(Obj *parent, Obj *child)
{
    ND *p = NDOF(parent), *c = NDOF(child);
    if (c->parent) { gd_printf("add_child: '%s' already has a parent\n", name_of(c->name)); return; }
    if (p->nkids == p->ckids) { int nc = p->ckids ? p->ckids * 2 : 4; Obj **k = gd_alloc(nc * sizeof(Obj *)); if (p->kids) { memcpy(k, p->kids, p->nkids * sizeof(Obj *)); gd_free(p->kids); } p->kids = k; p->ckids = nc; }
    p->kids[p->nkids++] = child;
    child->h.rc++;
    c->parent = parent;
    unique_name(parent, child);
    nd_dirty_world(child);
    c->layout_dirty = 1;
    if (p->in_tree) {
        enter_tree(child);
        Var pv = v_obj(parent), cv = v_obj(child); gd_emit(pv, N_child_entered_tree, &cv, 1); v_drop(&pv); v_drop(&cv);
        ready_pass(child);
    }
}
void nd_remove_child(Obj *parent, Obj *child)
{
    ND *p = NDOF(parent), *c = NDOF(child);
    for (int i = 0; i < p->nkids; i++) if (p->kids[i] == child) {
        memmove(&p->kids[i], &p->kids[i + 1], (p->nkids - i - 1) * sizeof(Obj *));
        p->nkids--;
        if (c->in_tree) exit_tree(child);
        c->parent = NULL;
        nd_dirty_world(child);
        Var cv = v_obj(child); child->h.rc--;   /* the parent's reference */
        v_drop(&cv);
        return;
    }
}
void nd_queue_free(Obj *o)
{
    ND *n = NDOF(o);
    if (n->queued) return;
    n->queued = 1;
    if (nfrees == cfrees) { int nc = cfrees ? cfrees * 2 : 64; Obj **f = gd_alloc(nc * sizeof(Obj *)); if (frees) { memcpy(f, frees, nfrees * sizeof(Obj *)); gd_free(frees); } frees = f; cfrees = nc; }
    o->h.rc++;
    frees[nfrees++] = o;
}
static void mark_freed(Obj *o)
{
    ND *n = NDOF(o);
    o->freed = 1;
    for (int i = 0; i < n->nkids; i++) mark_freed(n->kids[i]);
}
static void flush_frees(void)
{
    while (nfrees) {
        Obj *o = frees[--nfrees];
        ND *n = NDOF(o);
        if (n->parent) nd_remove_child(n->parent, o);
        else if (n->in_tree) exit_tree(o);
        mark_freed(o);
        Var v = v_obj(o); o->h.rc--; v_drop(&v);   /* the queue's reference */
    }
}
void eng_obj_destroy(Obj *o)
{
    if (o->is_node && o->nat) {
        ND *n = NDOF(o);
        for (int i = 0; i < n->nkids; i++) { NDOF(n->kids[i])->parent = NULL; Var kv = {T_OBJ, {0}}; kv.u.p = n->kids[i]; v_drop(&kv); }
        gd_free(n->kids);
        gd_free(n);
        o->nat = NULL;
    } else if (o->is_res && o->nat) {
        extern void res_free_native(Obj *o);
        res_free_native(o);
    }
}
Obj *nd_find(Obj *from, const char *path)
{
    Obj *cur = from;
    while (*path && cur) {
        const char *e = path; while (*e && *e != '/') e++;
        u32 len = (u32)(e - path);
        if (len == 0) { if (*path == '/') { cur = root_obj; } path = e + (*e ? 1 : 0); continue; }
        if (len == 1 && path[0] == '.') {}
        else if (len == 2 && path[0] == '.' && path[1] == '.') cur = NDOF(cur)->parent;
        else if (path[0] == '%') { Obj *found = NULL; u32 id = intern_n(path + 1, len - 1); Obj *st[256]; int sp = 0; st[sp++] = from; while (sp && !found) { Obj *x = st[--sp]; ND *xn = NDOF(x); for (int i = 0; i < xn->nkids && sp < 255; i++) { if (NDOF(xn->kids[i])->name == id) { found = xn->kids[i]; break; } st[sp++] = xn->kids[i]; } } cur = found; }
        else {
            u32 id = intern_n(path, len); ND *n = NDOF(cur); Obj *f = NULL;
            for (int i = 0; i < n->nkids; i++) if (NDOF(n->kids[i])->name == id) { f = n->kids[i]; break; }
            cur = f;
        }
        path = e + (*e ? 1 : 0);
    }
    return cur;
}
static Obj *find_child(Obj *from, u32 name)
{
    ND *n = NDOF(from);
    for (int i = 0; i < n->nkids; i++) if (NDOF(n->kids[i])->name == name) return n->kids[i];
    for (int i = 0; i < n->nkids; i++) { Obj *f = find_child(n->kids[i], name); if (f) return f; }
    return NULL;
}

/* groups */
static Dict *groups;
static Arr *group_list(u32 g, int create)
{
    if (!groups) groups = dict_new();
    Var *p = dict_find(groups, v_int(g));
    if (!p) { if (!create) return NULL; Var a = v_array(); dict_set(groups, v_int(g), a); v_drop(&a); p = dict_find(groups, v_int(g)); }
    return p->u.p;
}

/* ---------------------------------------------------------------- input */
typedef struct { u32 name; int nkeys, nmouse; int keys[8]; int mouse[4]; float dead; int now, prev; float strength; } Action;
static Action actions[96]; static int nactions;
static int down_keys[64]; static int ndown;
int eng_mouse_x, eng_mouse_y, eng_mouse_dx, eng_mouse_dy, eng_mouse_buttons, eng_mouse_wheel, eng_mouse_captured;
int eng_screen_w = 640, eng_screen_h = 400, eng_vp_w = 640, eng_vp_h = 400, eng_ui_w = 640, eng_ui_h = 400, eng_quit;
void eng_define_action(const char *name, float dead) { if (nactions < 96) { actions[nactions].name = intern(name); actions[nactions].dead = dead; nactions++; } }
void eng_action_key(int key, int mouse) { if (!nactions) return; Action *a = &actions[nactions - 1]; if (mouse) { if (a->nmouse < 4) a->mouse[a->nmouse++] = key; } else if (a->nkeys < 8) a->keys[a->nkeys++] = key; }
int eng_key_down(int k) { for (int i = 0; i < ndown; i++) if (down_keys[i] == k) return 1; return 0; }
static void action_eval(Action *a)
{
    int on = 0;
    for (int i = 0; i < a->nkeys; i++) if (eng_key_down(a->keys[i])) on = 1;
    for (int i = 0; i < a->nmouse; i++) if (eng_mouse_buttons & (1 << (a->mouse[i] - 1))) on = 1;
    a->now = on;
}
static Action *find_action(u32 n) { for (int i = 0; i < nactions; i++) if (actions[i].name == n) return &actions[i]; return NULL; }
int eng_action_pressed(u32 n) { Action *a = find_action(n); if (!a) return 0; action_eval(a); return a->now; }
float eng_action_strength(u32 n) { return eng_action_pressed(n) ? 1.f : 0.f; }
void eng_input_begin_frame(void)
{
    for (int i = 0; i < nactions; i++) { actions[i].prev = actions[i].now; action_eval(&actions[i]); }
}
static void key_set(int k, int down)
{
    for (int i = 0; i < ndown; i++) if (down_keys[i] == k) { if (!down) down_keys[i] = down_keys[--ndown]; return; }
    if (down && ndown < 64) down_keys[ndown++] = k;
}
static Var make_event(u32 kind)
{
    Var e = new_obj_var(kind);
    return e;
}
static void dispatch_input(Var ev, int unhandled);
static void walk_input(Obj *o, Var ev, u32 method, int *handled)
{
    ND *n = NDOF(o);
    if (*handled) return;
    for (int i = n->nkids - 1; i >= 0 && !*handled; i--) walk_input(n->kids[i], ev, method, handled);
    if (*handled) return;
    if (o->cls && gd_find_method(o->cls, method)) { call_if(o, method, &ev, 1); }
    if (propb(((Obj *)ev.u.p), N__handled, 0)) *handled = 1;
}
static void dispatch_input(Var ev, int unhandled)
{
    int handled = 0;
    walk_input(root_obj, ev, unhandled ? N__unhandled_input : N__input, &handled);
}
void eng_key_event(int godot_key, int unicode, int pressed, int echo)
{
    if (!echo) key_set(godot_key, pressed);
    Var e = make_event(N_InputEventKey);
    Obj *o = e.u.p;
    prop_set(o, N_keycode, v_int(godot_key)); prop_set(o, N_physical_keycode, v_int(godot_key));
    prop_set(o, N_pressed, v_bool(pressed)); prop_set(o, N_echo, v_bool(echo)); prop_set(o, N_unicode, v_int(unicode));
    dispatch_input(e, 0);
    if (!propb(o, N__handled, 0)) { ui_key(godot_key, pressed, unicode); dispatch_input(e, 1); }
    v_drop(&e);
}
void eng_mouse_button_event(int button, int pressed, int x, int y)
{
    if (pressed) eng_mouse_buttons |= 1 << (button - 1); else eng_mouse_buttons &= ~(1 << (button - 1));
    eng_mouse_x = x; eng_mouse_y = y;
    Var e = make_event(N_InputEventMouseButton);
    Obj *o = e.u.p;
    prop_set(o, N_button_index, v_int(button)); prop_set(o, N_pressed, v_bool(pressed)); prop_set(o, N_position, v_vec2((float)x, (float)y));
    prop_set(o, N_global_position, v_vec2((float)x, (float)y));
    dispatch_input(e, 0);
    if (!propb(o, N__handled, 0) && !ui_mouse(x, y, button, pressed)) dispatch_input(e, 1);
    v_drop(&e);
}
void eng_mouse_motion_event(int x, int y, int dx, int dy)
{
    eng_mouse_x = x; eng_mouse_y = y;
    Var e = make_event(N_InputEventMouseMotion);
    Obj *o = e.u.p;
    prop_set(o, N_position, v_vec2((float)x, (float)y)); prop_set(o, N_relative, v_vec2((float)dx, (float)dy)); prop_set(o, N_global_position, v_vec2((float)x, (float)y));
    prop_set(o, N_button_mask, v_int(eng_mouse_buttons));
    dispatch_input(e, 0);
    ui_mouse(x, y, 0, 0);
    if (!propb(o, N__handled, 0)) dispatch_input(e, 1);
    v_drop(&e);
}

/* ---------------------------------------------------------------- engine singletons */
static Var singleton_var[24]; static u32 singleton_name[24]; static int nsingle;
Var eng_singleton(u32 name, int *found)
{
    *found = 1;
    for (int i = 0; i < nsingle; i++) if (singleton_name[i] == name) return singleton_var[i];
    switch (name) {
    case N_Input: case N_OS: case N_Time: case N_Engine: case N_DisplayServer: case N_RenderingServer: case N_ResourceLoader: case N_ProjectSettings: case N_Performance: case N_TextServer: case N_Marshalls: case N_ResourceSaver: case N_JSON: case N_FileAccess: case N_DirAccess: {
        Var v = {T_TYPE, {0}}; v.u.i = name; *found = 0; (void)v; return V_NIL; }
    }
    *found = 0;
    return V_NIL;
}

/* ---------------------------------------------------------------- tweens, timers, deferred calls */
typedef struct TweenItem { Var obj; u32 prop; int comp; Var from, to; double dur, delay; int trans, ease; Var cb; int kind; double t; int started; int par; } TweenItem;
typedef struct TweenData { TweenItem *it; int n, cap, cur; int parallel; int killed, done; double wait; double time_in_step; int trans, ease; int next_par; } TweenData;
static Obj **tweens; static int ntweens, ctweens;
static Obj **stimers; static int nstimers, cstimers;

static double ease_val(double t, int trans, int ease)
{
    /* trans: 0 linear, 1 sine, 2 quint, 3 quart, 4 quad, 5 expo, 6 elastic, 7 cubic, 8 circ, 9 bounce, 10 back, 11 spring */
    double x = t < 0 ? 0 : t > 1 ? 1 : t;
    double (*f)(double) = NULL;
    (void)f;
    #define EASE_IN(expr) (expr)
    double in, out;
    switch (trans) {
    case 1: in = 1 - cos(x * M_PI / 2); out = sin(x * M_PI / 2); break;
    case 2: in = pow(x, 5); out = 1 - pow(1 - x, 5); break;
    case 3: in = pow(x, 4); out = 1 - pow(1 - x, 4); break;
    case 4: in = x * x; out = 1 - (1 - x) * (1 - x); break;
    case 5: in = x == 0 ? 0 : pow(2, 10 * x - 10); out = x == 1 ? 1 : 1 - pow(2, -10 * x); break;
    case 7: in = x * x * x; out = 1 - pow(1 - x, 3); break;
    case 8: in = 1 - sqrt(1 - x * x); out = sqrt(1 - (x - 1) * (x - 1)); break;
    default: return x;
    }
    (void)ease;
    if (ease == 0) return in;                // EASE_IN
    if (ease == 1) return out;               // EASE_OUT
    return x < 0.5 ? (trans == 1 ? (1 - cos(x * 2 * M_PI / 2)) / 2 : in) : out;   // EASE_IN_OUT approximation
}
static Var lerp_var(Var a, Var b, double t)
{
    if ((a.t == T_FLOAT || a.t == T_INT) && (b.t == T_FLOAT || b.t == T_INT)) return v_float(v_num(a) + (v_num(b) - v_num(a)) * t);
    if (a.t == b.t && (a.t == T_VEC2 || a.t == T_VEC3 || a.t == T_COLOR || a.t == T_VEC4)) { Var r = a; for (int i = 0; i < 4; i++) r.u.v[i] = (float)(a.u.v[i] + (b.u.v[i] - a.u.v[i]) * t); return r; }
    return t >= 1 ? v_dup(b) : v_dup(a);
}
static void tweens_step(double dt)
{
    for (int i = 0; i < ntweens; i++) {
        Obj *to = tweens[i];
        TweenData *td = to->nat;
        if (!td || td->killed || td->done) continue;
        double left = dt;
        int safety = 0;
        while (left > 0 && td->cur < td->n && safety++ < 64) {
            /* run the current group: all items from cur while parallel, else one */
            int end = td->cur + 1;
            if (td->it[td->cur].kind == 9) {}
            int j = td->cur;
            while (end < td->n && td->it[end].par) end++;
            double maxd = 0;
            for (int k = j; k < end; k++) {
                TweenItem *it = &td->it[k];
                if (it->kind == 2) { if (it->t == 0) { Var r = gd_call_callable(it->cb, NULL, 0); v_drop(&r); } it->t = 1; continue; }
                if (it->kind == 3) { if (it->dur > maxd) maxd = it->dur; continue; }
                if (!it->started && it->kind == 1) { it->started = 1; if (it->from.t == T_NIL) { Var o = it->obj; Var cur; int ok = 0; cur = gd_get_prop(o, it->prop, &ok); if (it->comp >= 0 && cur.t >= T_VEC2 && cur.t <= T_COLOR) { Var f = v_float(cur.u.v[it->comp]); v_drop(&cur); cur = f; } it->from = cur; } }
                double d = it->dur + it->delay; if (d > maxd) maxd = d;
            }
            double step = left < (maxd - td->time_in_step) ? left : (maxd - td->time_in_step);
            if (step < 0) step = 0;
            td->time_in_step += step;
            for (int k = j; k < end; k++) {
                TweenItem *it = &td->it[k];
                if (it->kind != 1) continue;
                double lt = td->time_in_step - it->delay;
                double p = it->dur > 0 ? lt / it->dur : 1;
                if (lt < 0) continue;
                Var v = lerp_var(it->from, it->to, ease_val(p, it->trans, it->ease));
                if (it->comp >= 0) { int ok; Var base = gd_get_prop(it->obj, it->prop, &ok); base.u.v[it->comp] = (float)v_num(v); v_drop(&v); v = base; }
                gd_set_prop(it->obj, it->prop, v); v_drop(&v);
            }
            left -= step;
            if (td->time_in_step >= maxd) { td->cur = end; td->time_in_step = 0; }
            else break;
        }
        if (td->cur >= td->n) { td->done = 1; Var tv = v_obj(to); gd_emit(tv, N_finished, NULL, 0); v_drop(&tv); }
    }
    int w = 0;
    for (int i = 0; i < ntweens; i++) { TweenData *td = tweens[i]->nat; if (td && (td->done || td->killed)) { Var v = {T_OBJ, {0}}; v.u.p = tweens[i]; v_drop(&v); } else tweens[w++] = tweens[i]; }
    ntweens = w;
}
static void stimers_step(double dt)
{
    int w = 0;
    for (int i = 0; i < nstimers; i++) {
        Obj *o = stimers[i];
        double left = propf(o, N_time_left, 0) - dt;
        if (left <= 0) { Var ov = v_obj(o); gd_emit(ov, N_timeout, NULL, 0); v_drop(&ov); Var d = {T_OBJ, {0}}; d.u.p = o; v_drop(&d); }
        else { prop_set(o, N_time_left, v_float(left)); stimers[w++] = o; }
    }
    nstimers = w;
}
static void run_deferred(void)
{
    while (ndef) {
        Deferred d = deferred[0];
        memmove(&deferred[0], &deferred[1], (ndef - 1) * sizeof(Deferred)); ndef--;
        int found;
        Arr *a = d.args.u.p;
        if (d.obj.t == T_CALLABLE) { Var r = gd_call_callable(d.obj, a->a, (int)a->n); v_drop(&r); }
        else { Var r = gd_call_method(d.obj, intern(v_cstr(&d.name)), a->a, (int)a->n, &found); v_drop(&r); }
        v_drop(&d.obj); v_drop(&d.name); v_drop(&d.args);
    }
}
static void defer(Var obj, Var name, Var *args, int argc)
{
    if (ndef == cdef) { int nc = cdef ? cdef * 2 : 32; Deferred *d = gd_alloc(nc * sizeof(Deferred)); if (deferred) { memcpy(d, deferred, ndef * sizeof(Deferred)); gd_free(deferred); } deferred = d; cdef = nc; }
    Deferred *d = &deferred[ndef++];
    d->obj = v_dup(obj); d->name = v_dup(name); d->args = v_array();
    for (int i = 0; i < argc; i++) arr_push(d->args.u.p, args[i]);
}

#include "gd_tween.inc"
#include "gd_engine_b.inc"

void gd_defer_callable(Var c, Var *args, int argc) { Var nm = v_str("call"); defer(c, nm, args, argc); v_drop(&nm); }
