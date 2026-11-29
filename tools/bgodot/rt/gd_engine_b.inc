/* second half of gd_engine.c: constants, properties, methods, singletons, frame loop */

/* ---------------------------------------------------------------- constants */
static const struct { const char *n; int v; } CONSTS[] = {
    {"OK", 0}, {"FAILED", 1}, {"ERR_FILE_NOT_FOUND", 7},
    {"KEY_SPACE", 32}, {"KEY_ESCAPE", 4194305}, {"KEY_TAB", 4194306}, {"KEY_BACKSPACE", 4194308}, {"KEY_ENTER", 4194309}, {"KEY_KP_ENTER", 4194310},
    {"KEY_INSERT", 4194311}, {"KEY_DELETE", 4194312}, {"KEY_HOME", 4194317}, {"KEY_END", 4194318}, {"KEY_LEFT", 4194319}, {"KEY_UP", 4194320},
    {"KEY_RIGHT", 4194321}, {"KEY_DOWN", 4194322}, {"KEY_PAGEUP", 4194323}, {"KEY_PAGEDOWN", 4194324}, {"KEY_SHIFT", 4194325}, {"KEY_CTRL", 4194326},
    {"KEY_ALT", 4194328}, {"KEY_F1", 4194332}, {"KEY_F2", 4194333}, {"KEY_F3", 4194334}, {"KEY_F4", 4194335}, {"KEY_F5", 4194336}, {"KEY_F6", 4194337},
    {"KEY_F7", 4194338}, {"KEY_F8", 4194339}, {"KEY_F9", 4194340}, {"KEY_F10", 4194341}, {"KEY_F11", 4194342}, {"KEY_F12", 4194343},
    {"KEY_KP_ADD", 4194436}, {"KEY_KP_SUBTRACT", 4194434}, {"KEY_MINUS", 45}, {"KEY_EQUAL", 61}, {"KEY_COMMA", 44}, {"KEY_PERIOD", 46}, {"KEY_SLASH", 47},
    {"MOUSE_BUTTON_LEFT", 1}, {"MOUSE_BUTTON_RIGHT", 2}, {"MOUSE_BUTTON_MIDDLE", 3}, {"MOUSE_BUTTON_WHEEL_UP", 4}, {"MOUSE_BUTTON_WHEEL_DOWN", 5},
    {"MOUSE_MODE_VISIBLE", 0}, {"MOUSE_MODE_HIDDEN", 1}, {"MOUSE_MODE_CAPTURED", 2}, {"MOUSE_MODE_CONFINED", 3},
    {"CULL_BACK", 0}, {"CULL_FRONT", 1}, {"CULL_DISABLED", 2}, {"SHADING_MODE_UNSHADED", 0}, {"SHADING_MODE_PER_PIXEL", 1}, {"SHADING_MODE_PER_VERTEX", 2},
    {"TRANSPARENCY_DISABLED", 0}, {"TRANSPARENCY_ALPHA", 1}, {"TRANSPARENCY_ALPHA_SCISSOR", 2}, {"TRANSPARENCY_ALPHA_DEPTH_PRE_PASS", 3},
    {"BLEND_MODE_MIX", 0}, {"BLEND_MODE_ADD", 1}, {"BLEND_MODE_SUB", 2}, {"BLEND_MODE_MUL", 3},
    {"PRIMITIVE_POINTS", 0}, {"PRIMITIVE_LINES", 1}, {"PRIMITIVE_LINE_STRIP", 2}, {"PRIMITIVE_TRIANGLES", 3}, {"PRIMITIVE_TRIANGLE_STRIP", 4},
    {"ARRAY_VERTEX", 0}, {"ARRAY_NORMAL", 1}, {"ARRAY_TANGENT", 2}, {"ARRAY_COLOR", 3}, {"ARRAY_TEX_UV", 4}, {"ARRAY_TEX_UV2", 5}, {"ARRAY_INDEX", 12}, {"ARRAY_MAX", 13},
    {"PRESET_TOP_LEFT", 0}, {"PRESET_TOP_RIGHT", 1}, {"PRESET_BOTTOM_LEFT", 2}, {"PRESET_BOTTOM_RIGHT", 3}, {"PRESET_CENTER_LEFT", 4}, {"PRESET_CENTER_TOP", 5},
    {"PRESET_CENTER_RIGHT", 6}, {"PRESET_CENTER_BOTTOM", 7}, {"PRESET_CENTER", 8}, {"PRESET_LEFT_WIDE", 9}, {"PRESET_TOP_WIDE", 10}, {"PRESET_RIGHT_WIDE", 11},
    {"PRESET_BOTTOM_WIDE", 12}, {"PRESET_VCENTER_WIDE", 13}, {"PRESET_HCENTER_WIDE", 14}, {"PRESET_FULL_RECT", 15},
    {"PRESET_MODE_MINSIZE", 0}, {"PRESET_MODE_KEEP_WIDTH", 1}, {"PRESET_MODE_KEEP_HEIGHT", 2}, {"PRESET_MODE_KEEP_SIZE", 3},
    {"SIZE_SHRINK_BEGIN", 0}, {"SIZE_FILL", 1}, {"SIZE_EXPAND", 2}, {"SIZE_EXPAND_FILL", 3}, {"SIZE_SHRINK_CENTER", 4}, {"SIZE_SHRINK_END", 8},
    {"HORIZONTAL_ALIGNMENT_LEFT", 0}, {"HORIZONTAL_ALIGNMENT_CENTER", 1}, {"HORIZONTAL_ALIGNMENT_RIGHT", 2}, {"HORIZONTAL_ALIGNMENT_FILL", 3},
    {"VERTICAL_ALIGNMENT_TOP", 0}, {"VERTICAL_ALIGNMENT_CENTER", 1}, {"VERTICAL_ALIGNMENT_BOTTOM", 2},
    {"ALIGNMENT_BEGIN", 0}, {"ALIGNMENT_CENTER", 1}, {"ALIGNMENT_END", 2},
    {"MOUSE_FILTER_STOP", 0}, {"MOUSE_FILTER_PASS", 1}, {"MOUSE_FILTER_IGNORE", 2},
    {"PROCESS_MODE_INHERIT", 0}, {"PROCESS_MODE_PAUSABLE", 1}, {"PROCESS_MODE_WHEN_PAUSED", 2}, {"PROCESS_MODE_ALWAYS", 3}, {"PROCESS_MODE_DISABLED", 4},
    {"LOOP_DISABLED", 0}, {"LOOP_FORWARD", 1}, {"LOOP_PINGPONG", 2}, {"LOOP_BACKWARD", 3}, {"FORMAT_8_BITS", 0}, {"FORMAT_16_BITS", 1},
    {"BG_CLEAR_COLOR", 0}, {"BG_COLOR", 1}, {"BG_SKY", 2}, {"BG_CANVAS", 3}, {"AMBIENT_SOURCE_BG", 0}, {"AMBIENT_SOURCE_DISABLED", 1}, {"AMBIENT_SOURCE_COLOR", 2}, {"AMBIENT_SOURCE_SKY", 3},
    {"TONE_MAPPER_LINEAR", 0}, {"TONE_MAPPER_REINHARDT", 1}, {"TONE_MAPPER_FILMIC", 2}, {"TONE_MAPPER_ACES", 3},
    {"TEXTURE_FILTER_LINEAR_WITH_MIPMAPS", 3}, {"TEXTURE_FILTER_NEAREST_WITH_MIPMAPS", 2}, {"TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC", 5}, {"TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC", 4},
    {"TONE_MAP_LINEAR", 0}, {"TONE_MAP_REINHARDT", 1}, {"TONE_MAP_FILMIC", 2}, {"TONE_MAP_ACES", 3},
    {"PROJECTION_PERSPECTIVE", 0}, {"PROJECTION_ORTHOGONAL", 1}, {"KEEP_WIDTH", 0}, {"KEEP_HEIGHT", 1},
    {"TRANS_LINEAR", 0}, {"TRANS_SINE", 1}, {"TRANS_QUINT", 2}, {"TRANS_QUART", 3}, {"TRANS_QUAD", 4}, {"TRANS_EXPO", 5}, {"TRANS_ELASTIC", 6}, {"TRANS_CUBIC", 7},
    {"TRANS_CIRC", 8}, {"TRANS_BOUNCE", 9}, {"TRANS_BACK", 10}, {"EASE_IN", 0}, {"EASE_OUT", 1}, {"EASE_IN_OUT", 2}, {"EASE_OUT_IN", 3},
    {"BILLBOARD_DISABLED", 0}, {"BILLBOARD_ENABLED", 1}, {"BILLBOARD_FIXED_Y", 2},
    {"SHADOW_CASTING_SETTING_OFF", 0}, {"SHADOW_CASTING_SETTING_ON", 1},
    {"WINDOW_MODE_WINDOWED", 0}, {"WINDOW_MODE_FULLSCREEN", 3}, {"WINDOW_MODE_EXCLUSIVE_FULLSCREEN", 4},
    {"TEXTURE_FILTER_NEAREST", 0}, {"TEXTURE_FILTER_LINEAR", 1}, {"FORMAT_RGBA8", 5}, {"FORMAT_RGB8", 4}, {"FORMAT_L8", 0},
    {"FOG_MODE_EXPONENTIAL", 0}, {"FOG_MODE_DEPTH", 1}, {"SCALING_3D_MODE_BILINEAR", 0},
    {"FOCUS_NONE", 0}, {"FOCUS_CLICK", 1}, {"FOCUS_ALL", 2}, {"CURSOR_ARROW", 0}, {"CURSOR_POINTING_HAND", 2}, {"CURSOR_CROSS", 3}, {"CURSOR_MOVE", 6}, {"CURSOR_HSIZE", 10}, {"CURSOR_VSIZE", 9},
    {"TRANSFORM_2D", 0}, {"TRANSFORM_3D", 1}, {"AUTOWRAP_OFF", 0}, {"AUTOWRAP_ARBITRARY", 1}, {"AUTOWRAP_WORD", 2}, {"AUTOWRAP_WORD_SMART", 3},
    {"GROW_DIRECTION_BEGIN", 0}, {"GROW_DIRECTION_END", 1}, {"GROW_DIRECTION_BOTH", 2}, {"BG_KEEP", 4}, {"OVERRUN_NO_TRIMMING", 0},
    {"NOTIFICATION_PROCESS", 17}, {"NOTIFICATION_READY", 13}, {"NOTIFICATION_WM_CLOSE_REQUEST", 1006}, {"NOTIFICATION_RESIZED", 40},
    {"CONNECT_ONE_SHOT", 4}, {"CONNECT_DEFERRED", 1}, {"CONNECT_PERSIST", 2},
    {"TYPE_NIL", 0}, {"BODY_MODE_STATIC", 0},
};
static int const_lookup(const char *n, int *v)
{
    for (u32 i = 0; i < sizeof CONSTS / sizeof CONSTS[0]; i++) if (!strcmp(CONSTS[i].n, n)) { *v = CONSTS[i].v; return 1; }
    if (n[0] == 'K' && n[1] == 'E' && n[2] == 'Y' && n[3] == '_' && n[4] && !n[5]) { if ((n[4] >= 'A' && n[4] <= 'Z') || (n[4] >= '0' && n[4] <= '9')) { *v = n[4]; return 1; } }
    if (!strncmp(n, "KEY_KP_", 7) && n[7] >= '0' && n[7] <= '9' && !n[8]) { *v = 4194438 + n[7] - '0'; return 1; }
    return 0;
}
int eng_const(u32 type, u32 name, Var *r)
{
    (void)type;
    int v;
    if (const_lookup(name_of(name), &v)) { *r = v_int(v); return 1; }
    if (type == N_Mesh || type == N_Material) return 0;
    return 0;
}

/* ---------------------------------------------------------------- properties */
static int is_signal_name(u32 n)
{
    switch (n) {
    case N_pressed: case N_toggled: case N_timeout: case N_finished: case N_value_changed: case N_text_changed: case N_text_submitted: case N_item_selected:
    case N_visibility_changed: case N_ready: case N_tree_entered: case N_tree_exiting: case N_tree_exited: case N_child_entered_tree: case N_gui_input: case N_mouse_entered:
    case N_mouse_exited: case N_body_entered: case N_body_exited: case N_area_entered: case N_resized: case N_focus_entered: case N_focus_exited: case N_process_frame:
    case N_physics_frame: case N_changed: case N_button_down: case N_button_up: case N_item_clicked: case N_meta_clicked: case N_confirmed: case N_size_changed: case N_animation_finished: case N_drag_ended:
        return 1;
    }
    return 0;
}
static Var vec3_of(const float *p) { return v_vec3(p[0], p[1], p[2]); }
static void set_euler_deg(Obj *o, Var v, double k)
{
    ND *n = NDOF(o); float e[3] = { (float)(v.u.v[0] * k), (float)(v.u.v[1] * k), (float)(v.u.v[2] * k)}, s[3];
    basis_scale(n->tf, s); euler_basis(e, s, n->tf); nd_dirty_world(o);
}
int eng_get(Var self, u32 name, Var *r)
{
    Obj *o = self.u.p;
    ND *n = o->is_node ? NDOF(o) : NULL;
    if (n) {
        switch (name) {
        case N_name: *r = v_str(name_of(n->name)); return 1;
        case N_visible: *r = v_bool(n->visible); return 1;
        case N_process_mode: *r = v_int(n->pmode); return 1;
        case N_owner: *r = V_NIL; return 1;
        }
        if (n->is3d) {
            switch (name) {
            case N_position: *r = vec3_of(n->tf + 9); return 1;
            case N_rotation: { float e[3]; basis_euler(n->tf, e); *r = vec3_of(e); return 1; }
            case N_rotation_degrees: { float e[3]; basis_euler(n->tf, e); *r = v_vec3(e[0] * 57.29578f, e[1] * 57.29578f, e[2] * 57.29578f); return 1; }
            case N_scale: { float s[3]; basis_scale(n->tf, s); *r = vec3_of(s); return 1; }
            case N_transform: *r = xf_var(n->tf); return 1;
            case N_basis: *r = v_basis(n->tf); return 1;
            case N_global_position: { float w[12]; nd_world(o, w); *r = vec3_of(w + 9); return 1; }
            case N_global_transform: { float w[12]; nd_world(o, w); *r = xf_var(w); return 1; }
            case N_global_basis: { float w[12]; nd_world(o, w); *r = v_basis(w); return 1; }
            case N_global_rotation: { float w[12], e[3]; nd_world(o, w); basis_euler(w, e); *r = vec3_of(e); return 1; }
            case N_top_level: *r = v_bool(n->top_level); return 1;
            }
        }
        if (n->isctl) {
            float rc[4];
            switch (name) {
            case N_position: ui_get_rect(o, rc); *r = v_vec2(rc[0], rc[1]); return 1;
            case N_size: ui_get_rect(o, rc); *r = v_vec2(rc[2], rc[3]); return 1;
            case N_global_position: ui_layout_all(); *r = v_vec2(n->grect[0], n->grect[1]); return 1;
            case N_anchor_left: *r = v_float(n->anch[0]); return 1;
            case N_anchor_top: *r = v_float(n->anch[1]); return 1;
            case N_anchor_right: *r = v_float(n->anch[2]); return 1;
            case N_anchor_bottom: *r = v_float(n->anch[3]); return 1;
            case N_offset_left: *r = v_float(n->off[0]); return 1;
            case N_offset_top: *r = v_float(n->off[1]); return 1;
            case N_offset_right: *r = v_float(n->off[2]); return 1;
            case N_offset_bottom: *r = v_float(n->off[3]); return 1;
            case N_size_flags_horizontal: *r = v_int(n->size_h); return 1;
            case N_size_flags_vertical: *r = v_int(n->size_v); return 1;
            case N_mouse_filter: *r = v_int(n->mouse_filter ? n->mouse_filter - 1 : 0); return 1;
            case N_layer: *r = v_int(n->layer); return 1;
            }
        }
        if (o->fam & FAM_CANVAS_LAYER && name == N_layer) { *r = v_int(n->layer); return 1; }
        if (o == tree_obj) {}
    }
    if (o == tree_obj) {
        switch (name) {
        case N_root: *r = v_obj(root_obj); return 1;
        case N_current_scene: *r = current_scene ? v_obj(current_scene) : V_NIL; return 1;
        case N_paused: *r = v_bool(propb(o, N_paused, 0)); return 1;
        }
    }
    if (o->fam & FAM_WINDOW) {
        switch (name) {
        case N_size: *r = v_vec2i(eng_ui_w, eng_ui_h); return 1;
        case N_content_scale_factor: *r = v_float(1); return 1;
        }
    }
    if (o->fam & FAM_EVENT) {
        if (name == N_physical_keycode || name == N_keycode) { Var *p = prop(o, name); *r = p ? *p : v_int(0); return 1; }
    }
    if (o->fam & FAM_TIMER && name == N_time_left) { *r = v_float(propf(o, N_time_left, 0)); return 1; }
    Var *p = prop(o, name);
    if (p) { *r = v_dup(*p); return 1; }
    int f; Var d = def_prop(o, name, &f);
    if (f && (o->is_node || o->is_res)) { *r = d; return 1; }
    if (is_signal_name(name)) { *r = gd_make_signal(self, name); return 1; }
    if (o->is_res || o->is_node) {
        Var rv; int h = 0;
        rv = res_call(self, name | 0x80000000u, NULL, 0, &h);   /* resource property getter hook */
        if (h) { *r = rv; return 1; }
    }
    return 0;
}
int eng_set(Var self, u32 name, Var v)
{
    Obj *o = self.u.p;
    ND *n = o->is_node ? NDOF(o) : NULL;
    if (n) {
        switch (name) {
        case N_name: { Var s = v_tostr(v); n->name = intern(v_cstr(&s)); v_drop(&s); if (n->parent) unique_name(n->parent, o); return 1; }
        case N_visible: n->visible = v_truthy(v); { Var ov = self; gd_emit(ov, N_visibility_changed, NULL, 0); } return 1;
        case N_process_mode: n->pmode = (int)v_toint(v); return 1;
        case N_owner: return 1;
        }
        if (n->is3d && v.t != T_NIL) {
            switch (name) {
            case N_position: if (v.t == T_VEC3) { n->tf[9] = v.u.v[0]; n->tf[10] = v.u.v[1]; n->tf[11] = v.u.v[2]; nd_dirty_world(o); } return 1;
            case N_rotation: if (v.t == T_VEC3) set_euler_deg(o, v, 1.0); return 1;
            case N_rotation_degrees: if (v.t == T_VEC3) set_euler_deg(o, v, 0.01745329252); return 1;
            case N_scale: if (v.t == T_VEC3) { float e[3], s[3]; basis_euler(n->tf, e); s[0] = v.u.v[0]; s[1] = v.u.v[1]; s[2] = v.u.v[2]; euler_basis(e, s, n->tf); nd_dirty_world(o); } return 1;
            case N_transform: if (v.t == T_XFORM) { memcpy(n->tf, ((Box *)v.u.p)->f, 48); nd_dirty_world(o); } return 1;
            case N_basis: if (v.t == T_BASIS) { memcpy(n->tf, ((Box *)v.u.p)->f, 36); nd_dirty_world(o); } return 1;
            case N_global_position: if (v.t == T_VEC3) { float w[12]; nd_world(o, w); w[9] = v.u.v[0]; w[10] = v.u.v[1]; w[11] = v.u.v[2]; set_world(o, w); } return 1;
            case N_global_transform: if (v.t == T_XFORM) set_world(o, ((Box *)v.u.p)->f); return 1;
            case N_global_basis: if (v.t == T_BASIS) { float w[12]; nd_world(o, w); memcpy(w, ((Box *)v.u.p)->f, 36); set_world(o, w); } return 1;
            case N_global_rotation: if (v.t == T_VEC3) { float w[12], s[3] = {1, 1, 1}; nd_world(o, w); basis_scale(w, s); euler_basis(v.u.v, s, w); set_world(o, w); } return 1;
            case N_top_level: n->top_level = v_truthy(v); nd_dirty_world(o); return 1;
            }
        }
        if (n->isctl) {
            switch (name) {
            case N_position: if (v.t == T_VEC2) ui_set_pos(o, v.u.v[0], v.u.v[1]); return 1;
            case N_size: if (v.t == T_VEC2) ui_set_size(o, v.u.v[0], v.u.v[1]); return 1;
            case N_global_position: if (v.t == T_VEC2) ui_set_pos(o, v.u.v[0], v.u.v[1]); return 1;
            case N_anchor_left: n->anch[0] = (float)v_num(v); return 1;
            case N_anchor_top: n->anch[1] = (float)v_num(v); return 1;
            case N_anchor_right: n->anch[2] = (float)v_num(v); return 1;
            case N_anchor_bottom: n->anch[3] = (float)v_num(v); return 1;
            case N_offset_left: n->off[0] = (float)v_num(v); return 1;
            case N_offset_top: n->off[1] = (float)v_num(v); return 1;
            case N_offset_right: n->off[2] = (float)v_num(v); return 1;
            case N_offset_bottom: n->off[3] = (float)v_num(v); return 1;
            case N_size_flags_horizontal: n->size_h = (int)v_toint(v); return 1;
            case N_size_flags_vertical: n->size_v = (int)v_toint(v); return 1;
            case N_mouse_filter: n->mouse_filter = (u8)(v_toint(v) + 1); return 1;
            case N_text: case N_clip_contents: break;
            case N_pivot_offset: case N_rotation: case N_scale: return 1;
            }
            if (name == N_clip_contents) { n->clip = (u8)v_truthy(v); return 1; }
        }
        if (o->fam & FAM_CANVAS_LAYER && name == N_layer) { n->layer = (int)v_toint(v); return 1; }
        if (o->fam & FAM_CAM && name == N_current && v_truthy(v)) { Var a[1]; int h; Var rr = res_call(self, N_make_current, a, 0, &h); v_drop(&rr); }
        if (o->fam & FAM_AUDIO && name == N_playing) { if (v_truthy(v)) eng_audio_play(o); else eng_audio_stop(o); return 1; }
        if (o->fam & FAM_TIMER && name == N_wait_time) { prop_set(o, name, v); return 1; }
    }
    if (o == tree_obj && name == N_paused) { prop_set(o, N_paused, v); return 1; }
    if (o->ekind == (int)N_AudioStreamWAV && name == N_data && v.t == T_ARRAY) { extern void audio_set_data(Obj *, Var); audio_set_data(o, v); return 1; }
    if (o->ekind == (int)N_MultiMesh && name == N_instance_count) { Var *xs = prop(o, N__xforms); if (!xs) { Var a = v_array(); prop_set(o, N__xforms, a); v_drop(&a); xs = prop(o, N__xforms); } arr_resize(xs->u.p, v_toint(v)); prop_set(o, name, v); return 1; }
    if (o->fam & FAM_WINDOW) return 1;
    if (o->is_node || o->is_res) { prop_set(o, name, v); return 1; }
    return 0;
}

/* ---------------------------------------------------------------- methods */
#define A0 (argc > 0 ? args[0] : V_NIL)
#define A1 (argc > 1 ? args[1] : V_NIL)
#define A2 (argc > 2 ? args[2] : V_NIL)
#define OBJ_ARG(v) ((v).t == T_OBJ ? (Obj *)(v).u.p : NULL)
static Var arr_of_objs(Obj **list, int n) { Var a = v_array(); for (int i = 0; i < n; i++) { Var ov = v_obj(list[i]); arr_push(a.u.p, ov); v_drop(&ov); } return a; }
static void collect_group(Obj *o, u32 g, Var arr)
{
    Arr *l = group_list(g, 0);
    (void)o;
    if (!l) return;
    for (u32 i = 0; i < l->n; i++) { Obj *m = l->a[i].u.p; if (m && !m->freed) arr_push(arr.u.p, l->a[i]); }
}
static void rotate_basis(float *tf, const float *axis, float ang, int local)
{
    float x = axis[0], y = axis[1], z = axis[2], l = sqrtf(x * x + y * y + z * z);
    if (l == 0) return;
    x /= l; y /= l; z /= l;
    float c = cosf(ang), s = sinf(ang), t = 1 - c;
    float m[9] = { t * x * x + c, t * x * y - s * z, t * x * z + s * y, t * x * y + s * z, t * y * y + c, t * y * z - s * x, t * x * z - s * y, t * y * z + s * x, t * z * z + c };
    float o[9];
    for (int r = 0; r < 3; r++) for (int cc = 0; cc < 3; cc++) {
        if (local) o[r * 3 + cc] = tf[r * 3] * m[cc] + tf[r * 3 + 1] * m[3 + cc] + tf[r * 3 + 2] * m[6 + cc];
        else o[r * 3 + cc] = m[r * 3] * tf[cc] + m[r * 3 + 1] * tf[3 + cc] + m[r * 3 + 2] * tf[6 + cc];
    }
    memcpy(tf, o, 36);
}
static void node_method_unknown(Var self, u32 name) { Obj *o = self.u.p; gd_printf("unsupported method %s on %s\n", name_of(name), name_of((u32)o->ekind)); }

int eng_call_method(Var self, u32 name, Var *args, int argc, Var *r)
{
    Obj *o = self.u.p;
    ND *n = o->is_node ? NDOF(o) : NULL;
    *r = V_NIL;
    /* ---- Object */
    switch (name) {
    case N_get: { Var rv; if (A0.t == T_STR) { int ok; Var k = A0; Var got = gd_get_prop(self, intern(v_cstr(&k)), &ok); *r = got; return 1; } (void)rv; break; }
    case N_set: if (A0.t == T_STR) { Var k = A0; gd_set_prop(self, intern(v_cstr(&k)), A1); return 1; } break;
    case N_get_class: *r = v_str(name_of((u32)o->ekind)); return 1;
    case N_is_class: *r = v_bool(eng_kind_is(o->ekind, intern(v_cstr(&args[0])))); return 1;
    case N_connect: { u32 sig = intern(v_cstr(&args[0])); gd_connect(self, sig, A1); return 1; }
    case N_disconnect: { Var s = gd_make_signal(self, intern(v_cstr(&args[0]))); int found; Var a1[1] = { A1 }; Var rr = gd_call_method(s, N_disconnect, a1, 1, &found); v_drop(&rr); v_drop(&s); return 1; }
    case N_emit_signal: { gd_emit(self, intern(v_cstr(&args[0])), args + 1, argc - 1); return 1; }
    case N_has_signal: *r = v_bool(1); return 1;
    case N_is_connected: { Var s = gd_make_signal(self, intern(v_cstr(&args[0]))); int found; Var a1[1] = { A1 }; *r = gd_call_method(s, N_is_connected, a1, 1, &found); v_drop(&s); return 1; }
    case N_set_meta: { if (!o->meta) o->meta = dict_new(); dict_set(o->meta, A0, A1); return 1; }
    case N_get_meta: { Var *p = o->meta ? dict_find(o->meta, A0) : NULL; *r = p ? v_dup(*p) : v_dup(A1); return 1; }
    case N_has_meta: *r = v_bool(o->meta && dict_find(o->meta, A0)); return 1;
    case N_remove_meta: if (o->meta) dict_erase(o->meta, A0); return 1;
    case N_is_queued_for_deletion: *r = v_bool(n ? n->queued : 0); return 1;
    case N_get_instance_id: *r = v_int((i64)(size_t)o >> 4); return 1;
    case N_call: { if (argc && A0.t == T_STR) { int found; Var a = A0; *r = gd_call_method(self, intern(v_cstr(&a)), args + 1, argc - 1, &found); return 1; } break; }
    case N_has_method: *r = v_bool(o->cls && gd_find_method(o->cls, intern(v_cstr(&args[0])))); return 1;
    case N_to_string: *r = v_tostr(self); return 1;
    case N_notification: return 1;
    case N_free: if (n) nd_queue_free(o); else o->freed = 1; return 1;
    case N_call_deferred: { Var nm = A0; defer(self, nm, args + 1, argc - 1); return 1; }
    case N_set_deferred: { Var nm = A0; Var cb = gd_make_callable(self, N_set); Var a2[2] = { nm, A1 }; defer(cb, v_str("call"), a2, 2); v_drop(&cb); gd_set_prop(self, intern(v_cstr(&nm)), A1); return 1; }
    }
    if (n) {
        /* ---- Node */
        switch (name) {
        case N_add_child: { Obj *c = OBJ_ARG(A0); if (c && c->is_node) nd_add_child(o, c); return 1; }
        case N_add_sibling: { Obj *c = OBJ_ARG(A0); if (c && n->parent) nd_add_child(n->parent, c); return 1; }
        case N_remove_child: { Obj *c = OBJ_ARG(A0); if (c && c->is_node) nd_remove_child(o, c); return 1; }
        case N_get_child: { i64 i = v_toint(A0); if (i < 0) i += n->nkids; *r = (i >= 0 && i < n->nkids) ? v_obj(n->kids[i]) : V_NIL; return 1; }
        case N_get_child_count: *r = v_int(n->nkids); return 1;
        case N_get_children: *r = arr_of_objs(n->kids, n->nkids); return 1;
        case N_get_parent: *r = n->parent ? v_obj(n->parent) : V_NIL; return 1;
        case N_get_node: case N_get_node_or_null: { Obj *f = nd_find(o, v_cstr(&args[0])); if (!f && name == N_get_node) gd_printf("get_node: '%s' not found\n", v_cstr(&args[0])); *r = f ? v_obj(f) : V_NIL; return 1; }
        case N_has_node: *r = v_bool(nd_find(o, v_cstr(&args[0])) != NULL); return 1;
        case N_find_child: { Obj *f = find_child(o, intern(v_cstr(&args[0]))); *r = f ? v_obj(f) : V_NIL; return 1; }
        case N_queue_free: nd_queue_free(o); return 1;
        case N_is_inside_tree: *r = v_bool(n->in_tree); return 1;
        case N_get_tree: *r = n->in_tree || 1 ? v_obj(tree_obj) : V_NIL; return 1;
        case N_create_tween: { Var a[1]; return eng_call_method(v_obj(tree_obj), N_create_tween, a, 0, r); }
        case N_get_viewport: case N_get_window: *r = v_obj(root_obj); return 1;
        case N_get_index: { int idx = -1; if (n->parent) for (int i = 0; i < NDOF(n->parent)->nkids; i++) if (NDOF(n->parent)->kids[i] == o) idx = i; *r = v_int(idx); return 1; }
        case N_move_child: { Obj *c = OBJ_ARG(A0); if (c && NDOF(c)->parent == o) { int from = -1; for (int i = 0; i < n->nkids; i++) if (n->kids[i] == c) from = i; int to = (int)v_toint(A1); if (to < 0) to += n->nkids; if (to >= n->nkids) to = n->nkids - 1; if (from >= 0 && to >= 0) { Obj *t = n->kids[from]; if (from < to) memmove(&n->kids[from], &n->kids[from + 1], (to - from) * sizeof(Obj *)); else memmove(&n->kids[to + 1], &n->kids[to], (from - to) * sizeof(Obj *)); n->kids[to] = t; } } return 1; }
        case N_reparent: { Obj *np = OBJ_ARG(A0); Var keep = v_obj(o); if (n->parent) nd_remove_child(n->parent, o); if (np) nd_add_child(np, o); v_drop(&keep); return 1; }
        case N_add_to_group: { u32 g = intern(v_cstr(&args[0])); Arr *l = group_list(g, 1); for (u32 i = 0; i < l->n; i++) if (l->a[i].u.p == o) return 1; Var ov = v_obj(o); arr_push(l, ov); v_drop(&ov); return 1; }
        case N_remove_from_group: { Arr *l = group_list(intern(v_cstr(&args[0])), 0); if (l) for (u32 i = 0; i < l->n; i++) if (l->a[i].u.p == o) { arr_remove(l, i); break; } return 1; }
        case N_is_in_group: { Arr *l = group_list(intern(v_cstr(&args[0])), 0); if (l) for (u32 i = 0; i < l->n; i++) if (l->a[i].u.p == o) { *r = v_bool(1); return 1; } *r = v_bool(0); return 1; }
        case N_set_process: prop_set(o, N_proc_off, v_bool(!v_truthy(A0))); return 1;
        case N_set_physics_process: prop_set(o, N_phys_off, v_bool(!v_truthy(A0))); return 1;
        case N_set_process_input: case N_set_process_unhandled_input: case N_set_notify_transform: case N_set_process_mode: case N_set_physics_process_internal: case N_set_process_internal: return 1;
        case N_is_processing: *r = v_bool(!propb(o, N_proc_off, 0)); return 1;
        case N_get_path: *r = v_str(name_of(n->name)); return 1;
        case N_duplicate: { extern Var res_duplicate_node(Obj *); *r = res_duplicate_node(o); return 1; }
        case N_print_tree: case N_print_tree_pretty: return 1;
        case N_get_name: *r = v_str(name_of(n->name)); return 1;
        case N_set_name: { n->name = intern(v_cstr(&args[0])); return 1; }
        case N_propagate_call: return 1;
        case N_is_visible_in_tree: { int vis = 1; for (Obj *p = o; p; p = NDOF(p)->parent) if (!NDOF(p)->visible) vis = 0; *r = v_bool(vis); return 1; }
        case N_show: n->visible = 1; return 1;
        case N_hide: n->visible = 0; return 1;
        case N_is_visible: *r = v_bool(n->visible); return 1;
        }
        /* ---- Node3D */
        if (n->is3d) {
            float w[12];
            switch (name) {
            case N_look_at: { nd_world(o, w); float tgt[3] = { A0.u.v[0], A0.u.v[1], A0.u.v[2] }, up[3] = {0, 1, 0}; if (argc > 1 && args[1].t == T_VEC3) { up[0] = args[1].u.v[0]; up[1] = args[1].u.v[1]; up[2] = args[1].u.v[2]; } float d[3] = { tgt[0] - w[9], tgt[1] - w[10], tgt[2] - w[11] }, s[3], b[9]; basis_scale(w, s); look_basis(d, up, b); for (int i = 0; i < 9; i++) w[i] = b[i] * s[i % 3]; set_world(o, w); return 1; }
            case N_look_at_from_position: { float pos[3] = { A0.u.v[0], A0.u.v[1], A0.u.v[2] }, tgt[3] = { A1.u.v[0], A1.u.v[1], A1.u.v[2] }, up[3] = {0, 1, 0}; if (argc > 2 && args[2].t == T_VEC3) { up[0] = args[2].u.v[0]; up[1] = args[2].u.v[1]; up[2] = args[2].u.v[2]; } float d[3] = { tgt[0] - pos[0], tgt[1] - pos[1], tgt[2] - pos[2] }; look_basis(d, up, w); w[9] = pos[0]; w[10] = pos[1]; w[11] = pos[2]; set_world(o, w); return 1; }
            case N_rotate: rotate_basis(n->tf, A0.u.v, (float)v_num(A1), 0); nd_dirty_world(o); return 1;
            case N_rotate_object_local: rotate_basis(n->tf, A0.u.v, (float)v_num(A1), 1); nd_dirty_world(o); return 1;
            case N_rotate_x: { float ax[3] = {1, 0, 0}; rotate_basis(n->tf, ax, (float)v_num(A0), 0); nd_dirty_world(o); return 1; }
            case N_rotate_y: { float ax[3] = {0, 1, 0}; rotate_basis(n->tf, ax, (float)v_num(A0), 0); nd_dirty_world(o); return 1; }
            case N_rotate_z: { float ax[3] = {0, 0, 1}; rotate_basis(n->tf, ax, (float)v_num(A0), 0); nd_dirty_world(o); return 1; }
            case N_translate: case N_translate_object_local: { float d[3] = { A0.u.v[0], A0.u.v[1], A0.u.v[2] }; for (int i = 0; i < 3; i++) n->tf[9 + i] += n->tf[i * 3] * d[0] + n->tf[i * 3 + 1] * d[1] + n->tf[i * 3 + 2] * d[2]; nd_dirty_world(o); return 1; }
            case N_global_translate: { n->tf[9] += A0.u.v[0]; n->tf[10] += A0.u.v[1]; n->tf[11] += A0.u.v[2]; nd_dirty_world(o); return 1; }
            case N_to_global: { nd_world(o, w); float p[3] = { A0.u.v[0], A0.u.v[1], A0.u.v[2] }; *r = v_vec3(w[0] * p[0] + w[1] * p[1] + w[2] * p[2] + w[9], w[3] * p[0] + w[4] * p[1] + w[5] * p[2] + w[10], w[6] * p[0] + w[7] * p[1] + w[8] * p[2] + w[11]); return 1; }
            case N_to_local: { nd_world(o, w); float iw[12]; xf_inv(w, iw); float p[3] = { A0.u.v[0], A0.u.v[1], A0.u.v[2] }; *r = v_vec3(iw[0] * p[0] + iw[1] * p[1] + iw[2] * p[2] + iw[9], iw[3] * p[0] + iw[4] * p[1] + iw[5] * p[2] + iw[10], iw[6] * p[0] + iw[7] * p[1] + iw[8] * p[2] + iw[11]); return 1; }
            case N_get_global_transform: nd_world(o, w); *r = xf_var(w); return 1;
            case N_orthonormalize: return 1;
            case N_scale_object_local: { for (int c = 0; c < 3; c++) for (int rr = 0; rr < 3; rr++) n->tf[rr * 3 + c] *= A0.u.v[c]; nd_dirty_world(o); return 1; }
            case N_global_rotate: rotate_basis(n->tf, A0.u.v, (float)v_num(A1), 0); nd_dirty_world(o); return 1;
            }
        }
    }
    /* ---- SceneTree */
    if (o == tree_obj) {
        switch (name) {
        case N_quit: eng_quit = 1; return 1;
        case N_create_timer: { Obj *t = nd_new(N_SceneTreeTimer); t->nat = NULL; t->is_node = 0; t->is_res = 1; Var tv = v_obj(t); prop_set(t, N_time_left, A0); if (nstimers == cstimers) { int nc = cstimers ? cstimers * 2 : 16; Obj **a = gd_alloc(nc * sizeof(Obj *)); if (stimers) { memcpy(a, stimers, nstimers * sizeof(Obj *)); gd_free(stimers); } stimers = a; cstimers = nc; } stimers[nstimers++] = t; t->h.rc++; *r = tv; return 1; }
        case N_create_tween: { Obj *t = nd_new(N_Tween); t->is_res = 1; TweenData *td = gd_alloc(sizeof(TweenData)); t->nat = td; Var tv = v_obj(t); if (ntweens == ctweens) { int nc = ctweens ? ctweens * 2 : 16; Obj **a = gd_alloc(nc * sizeof(Obj *)); if (tweens) { memcpy(a, tweens, ntweens * sizeof(Obj *)); gd_free(tweens); } tweens = a; ctweens = nc; } tweens[ntweens++] = t; t->h.rc++; *r = tv; return 1; }
        case N_get_nodes_in_group: { Var a = v_array(); collect_group(o, intern(v_cstr(&args[0])), a); *r = a; return 1; }
        case N_get_first_node_in_group: { Var a = v_array(); collect_group(o, intern(v_cstr(&args[0])), a); *r = ((Arr *)a.u.p)->n ? v_dup(((Arr *)a.u.p)->a[0]) : V_NIL; v_drop(&a); return 1; }
        case N_call_group: { Var a = v_array(); collect_group(o, intern(v_cstr(&args[0])), a); Arr *l = a.u.p; for (u32 i = 0; i < l->n; i++) { int found; Var rr = gd_call_method(l->a[i], intern(v_cstr(&args[1])), args + 2, argc - 2, &found); v_drop(&rr); } v_drop(&a); return 1; }
        case N_change_scene_to_packed: case N_change_scene_to_file: {
            Var res = name == N_change_scene_to_file ? res_load(v_cstr(&args[0])) : v_dup(A0);
            if (res.t == T_OBJ) { Var inst = res_load_scene(res.u.p); if (inst.t == T_OBJ) { if (current_scene) nd_queue_free(current_scene); current_scene = inst.u.p; nd_add_child(root_obj, current_scene); } v_drop(&inst); }
            v_drop(&res); return 1; }
        case N_reload_current_scene: return 1;
        case N_get_frame: *r = v_int(0); return 1;
        case N_set_auto_accept_quit: case N_set_group: return 1;
        }
    }
    if (o->fam & FAM_WINDOW) {
        switch (name) {
        case N_get_visible_rect: *r = v_rect2(0, 0, (float)eng_ui_w, (float)eng_ui_h); return 1;
        case N_get_mouse_position: *r = v_vec2((float)eng_mouse_x, (float)eng_mouse_y); return 1;
        case N_set_input_as_handled: return 1;
        case N_get_camera_3d: { Var rr; int h; rr = res_call(self, N_get_camera_3d, NULL, 0, &h); *r = rr; return 1; }
        case N_get_texture: return 1;
        case N_gui_get_focus_owner: *r = V_NIL; return 1;
        case N_gui_release_focus: return 1;
        case N_warp_mouse: return 1;
        }
    }
    if (o->fam & FAM_EVENT) {
        switch (name) {
        case N_is_action_pressed: { u32 a = intern(v_cstr(&args[0])); Action *ac = find_action(a); int hit = 0; i64 key = propi(o, N_keycode, -1); if (ac && propb(o, N_pressed, 0) == 1) { for (int i = 0; i < ac->nkeys; i++) if (ac->keys[i] == key) hit = 1; if (o->ekind == (int)N_InputEventMouseButton) { i64 b = propi(o, N_button_index, 0); for (int i = 0; i < ac->nmouse; i++) if (ac->mouse[i] == b) hit = 1; } } if (hit && argc > 1 && !v_truthy(A1) && propb(o, N_echo, 0)) hit = 0; if (hit && propb(o, N_echo, 0) && argc < 2) hit = 0; *r = v_bool(hit); return 1; }
        case N_is_action_released: { u32 a = intern(v_cstr(&args[0])); Action *ac = find_action(a); int hit = 0; i64 key = propi(o, N_keycode, -1); if (ac && !propb(o, N_pressed, 0)) for (int i = 0; i < ac->nkeys; i++) if (ac->keys[i] == key) hit = 1; *r = v_bool(hit); return 1; }
        case N_is_action: { u32 a = intern(v_cstr(&args[0])); Action *ac = find_action(a); int hit = 0; i64 key = propi(o, N_keycode, -1); if (ac) for (int i = 0; i < ac->nkeys; i++) if (ac->keys[i] == key) hit = 1; if (ac && o->ekind == (int)N_InputEventMouseButton) { i64 b = propi(o, N_button_index, 0); for (int i = 0; i < ac->nmouse; i++) if (ac->mouse[i] == b) hit = 1; } *r = v_bool(hit); return 1; }
        case N_is_pressed: *r = v_bool(propb(o, N_pressed, 0)); return 1;
        case N_is_echo: *r = v_bool(propb(o, N_echo, 0)); return 1;
        case N_as_text: *r = v_str("key"); return 1;
        }
    }
    if (o->fam & FAM_AUDIO) {
        switch (name) {
        case N_play: eng_audio_play(o); return 1;
        case N_stop: eng_audio_stop(o); return 1;
        case N_is_playing: *r = v_bool(eng_audio_is_playing(o)); return 1;
        case N_seek: return 1;
        case N_get_playback_position: *r = v_float(0); return 1;
        }
    }
    if (o->fam & FAM_TIMER) {
        switch (name) {
        case N_start: prop_set(o, N_time_left, v_float(argc ? v_num(A0) : propf(o, N_wait_time, 1.0))); prop_set(o, N_running, v_bool(1)); return 1;
        case N_stop: prop_set(o, N_running, v_bool(0)); return 1;
        case N_is_stopped: *r = v_bool(!propb(o, N_running, 0)); return 1;
        }
    }
    if (o->fam & FAM_CTL) {
        switch (name) {
        case N_add_theme_font_size_override: case N_add_theme_color_override: case N_add_theme_constant_override: case N_add_theme_stylebox_override: case N_add_theme_font_override: case N_add_theme_icon_override: {
            Var key = A0; char b[96]; gd_snprintf(b, sizeof b, "theme_%s_%s", name == N_add_theme_font_size_override ? "fs" : name == N_add_theme_color_override ? "c" : name == N_add_theme_constant_override ? "k" : name == N_add_theme_stylebox_override ? "sb" : "o", v_cstr(&key));
            prop_set(o, intern(b), A1); return 1; }
        case N_set_anchors_preset: ui_preset(o, (int)v_toint(A0), 0); return 1;
        case N_set_anchors_and_offsets_preset: ui_preset(o, (int)v_toint(A0), 1); return 1;
        case N_set_offsets_preset: ui_preset(o, (int)v_toint(A0), 2); return 1;
        case N_set_position: if (A0.t == T_VEC2) ui_set_pos(o, A0.u.v[0], A0.u.v[1]); return 1;
        case N_set_size: if (A0.t == T_VEC2) ui_set_size(o, A0.u.v[0], A0.u.v[1]); return 1;
        case N_set_anchor: { int s = (int)v_toint(A0); if (s >= 0 && s < 4) n->anch[s] = (float)v_num(A1); return 1; }
        case N_set_offset: { int s = (int)v_toint(A0); if (s >= 0 && s < 4) n->off[s] = (float)v_num(A1); return 1; }
        case N_grab_focus: ui_focus(o); return 1;
        case N_release_focus: return 1;
        case N_has_focus: *r = v_bool(n->focus); return 1;
        case N_get_rect: { float rc[4]; ui_get_rect(o, rc); *r = v_rect2(rc[0], rc[1], rc[2], rc[3]); return 1; }
        case N_get_global_rect: ui_layout_all(); *r = v_rect2(n->grect[0], n->grect[1], n->grect[2], n->grect[3]); return 1;
        case N_get_minimum_size: case N_get_combined_minimum_size: ui_layout_all(); *r = v_vec2(n->minsz[0], n->minsz[1]); return 1;
        case N_queue_redraw: case N_update_minimum_size: case N_move_to_front: case N_set_focus_mode: case N_set_default_cursor_shape: return 1;
        case N_get_global_mouse_position: case N_get_local_mouse_position: *r = v_vec2((float)eng_mouse_x, (float)eng_mouse_y); return 1;
        case N_add_item: { Arr *items = prop(o, N_items) ? prop(o, N_items)->u.p : NULL; if (!items) { Var a = v_array(); prop_set(o, N_items, a); v_drop(&a); items = prop(o, N_items)->u.p; } arr_push(items, A0); if (items->n == 1) { prop_set(o, N_selected, v_int(0)); prop_set(o, N_text, A0); } return 1; }
        case N_select: { Arr *items = prop(o, N_items) ? prop(o, N_items)->u.p : NULL; i64 i = v_toint(A0); prop_set(o, N_selected, v_int(i)); if (items && i >= 0 && i < (i64)items->n) prop_set(o, N_text, items->a[i]); return 1; }
        case N_get_selected: *r = v_int(propi(o, N_selected, -1)); return 1;
        case N_get_item_count: { Arr *items = prop(o, N_items) ? prop(o, N_items)->u.p : NULL; *r = v_int(items ? items->n : 0); return 1; }
        case N_clear: if (prop(o, N_items)) { Var a = v_array(); prop_set(o, N_items, a); v_drop(&a); } prop_set(o, N_text, v_str("")); return 1;
        case N_set_pressed_no_signal: prop_set(o, N_button_pressed, A0); return 1;
        case N_append_text: { Var cur = v_str(props(o, N_text, "")), add = v_tostr(A0); Var s = bi_str_cat(cur, add); prop_set(o, N_text, s); v_drop(&s); v_drop(&cur); v_drop(&add); return 1; }
        case N_add_text: { Var cur = v_str(props(o, N_text, "")), add = v_tostr(A0); Var s = bi_str_cat(cur, add); prop_set(o, N_text, s); v_drop(&s); v_drop(&cur); v_drop(&add); return 1; }
        case N_get_theme_default_font_size: *r = v_int(16); return 1;
        case N_set_value_no_signal: prop_set(o, N_value, A0); return 1;
        case N_get_line_count: *r = v_int(1); return 1;
        }
    }
    if ((o->fam & FAM_TWEEN) && tween_method(o, name, args, argc, r)) return 1;
    /* ---- resources, meshes, cameras ... */
    {
        int h = 0;
        Var rv = res_call(self, name, args, argc, &h);
        if (h) { *r = rv; return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- construction */
int eng_construct(u32 type, Var *args, int argc, Var *r)
{
    (void)args; (void)argc;
    if (!eng_class_known(type)) return 0;
    int h = 0;
    Var v = res_new(type, &h);
    if (h) { *r = v; return 1; }
    Obj *o = nd_new(type);
    o->is_res = (o->fam & FAM_RES) || eng_kind_is((int)type, N_RefCounted) ? 1 : 0;
    *r = v_obj(o);
    return 1;
}

/* ---------------------------------------------------------------- statics and singletons */
static Obj *cfg_dummy;
int eng_static(u32 type, u32 name, Var *args, int argc, Var *r)
{
    *r = V_NIL;
    switch (type) {
    case N_Input:
        switch (name) {
        case N_is_action_pressed: *r = v_bool(eng_action_pressed(intern(v_cstr(&args[0])))); return 1;
        case N_is_action_just_pressed: { Action *a = find_action(intern(v_cstr(&args[0]))); *r = v_bool(a && a->now && !a->prev); return 1; }
        case N_is_action_just_released: { Action *a = find_action(intern(v_cstr(&args[0]))); *r = v_bool(a && !a->now && a->prev); return 1; }
        case N_get_action_strength: case N_get_action_raw_strength: *r = v_float(eng_action_strength(intern(v_cstr(&args[0])))); return 1;
        case N_get_axis: *r = v_float(eng_action_strength(intern(v_cstr(&args[1]))) - eng_action_strength(intern(v_cstr(&args[0])))); return 1;
        case N_get_vector: { float x = eng_action_strength(intern(v_cstr(&args[1]))) - eng_action_strength(intern(v_cstr(&args[0]))), y = eng_action_strength(intern(v_cstr(&args[3]))) - eng_action_strength(intern(v_cstr(&args[2]))); float l = sqrtf(x * x + y * y); if (l > 1) { x /= l; y /= l; } *r = v_vec2(x, y); return 1; }
        case N_is_key_pressed: case N_is_physical_key_pressed: *r = v_bool(eng_key_down((int)v_toint(args[0]))); return 1;
        case N_is_mouse_button_pressed: *r = v_bool((eng_mouse_buttons >> (v_toint(args[0]) - 1)) & 1); return 1;
        case N_get_mouse_position: *r = v_vec2((float)eng_mouse_x, (float)eng_mouse_y); return 1;
        case N_set_mouse_mode: eng_mouse_captured = v_toint(args[0]) == 2; plat_set_mouse_capture(eng_mouse_captured); return 1;
        case N_get_mouse_mode: *r = v_int(eng_mouse_captured ? 2 : 0); return 1;
        case N_action_press: { Action *a = find_action(intern(v_cstr(&args[0]))); if (a && a->nkeys) key_set(a->keys[0], 1); return 1; }
        case N_action_release: { Action *a = find_action(intern(v_cstr(&args[0]))); if (a && a->nkeys) key_set(a->keys[0], 0); return 1; }
        case N_get_last_mouse_velocity: *r = v_vec2(0, 0); return 1;
        case N_warp_mouse: case N_set_custom_mouse_cursor: case N_parse_input_event: case N_flush_buffered_events: return 1;
        case N_get_connected_joypads: *r = v_array(); return 1;
        case N_is_joy_button_pressed: *r = v_bool(0); return 1;
        case N_get_joy_axis: *r = v_float(0); return 1;
        case N_is_anything_pressed: *r = v_bool(ndown > 0); return 1;
        }
        break;
    case N_Time:
        switch (name) {
        case N_get_ticks_msec: *r = v_int(plat_millis()); return 1;
        case N_get_ticks_usec: *r = v_int((i64)plat_millis() * 1000); return 1;
        case N_get_unix_time_from_system: *r = v_float(1.7e9 + plat_millis() / 1000.0); return 1;
        case N_get_time_dict_from_system: case N_get_datetime_dict_from_system: { Var d = v_dict(); Var k; k = v_str("hour"); Var vv = v_int(12); dict_set(d.u.p, k, vv); v_drop(&k); k = v_str("minute"); vv = v_int(0); dict_set(d.u.p, k, vv); v_drop(&k); k = v_str("second"); vv = v_int((plat_millis() / 1000) % 60); dict_set(d.u.p, k, vv); v_drop(&k); k = v_str("year"); vv = v_int(2026); dict_set(d.u.p, k, vv); v_drop(&k); *r = d; return 1; }
        case N_get_datetime_string_from_system: *r = v_str("2026-01-01T12:00:00"); return 1;
        }
        break;
    case N_OS:
        switch (name) {
        case N_get_ticks_msec: *r = v_int(plat_millis()); return 1;
        case N_has_feature: *r = v_bool(0); return 1;
        case N_get_name: *r = v_str("Barnix"); return 1;
        case N_is_debug_build: *r = v_bool(0); return 1;
        case N_get_user_data_dir: *r = v_str("."); return 1;
        case N_get_executable_path: *r = v_str("barnix"); return 1;
        case N_get_cmdline_args: case N_get_cmdline_user_args: { extern const char *const *eng_argv; extern int eng_argc; Var a = v_array(); for (int i = 1; i < eng_argc; i++) { Var sv = v_str(eng_argv[i]); arr_push(a.u.p, sv); v_drop(&sv); } *r = a; return 1; }
        case N_delay_msec: case N_set_low_processor_usage_mode: return 1;
        case N_get_processor_count: *r = v_int(1); return 1;
        case N_get_unique_id: *r = v_str("barnix"); return 1;
        case N_get_locale: *r = v_str("ru"); return 1;
        case N_get_environment: *r = v_str(""); return 1;
        case N_shell_open: return 1;
        case N_get_static_memory_usage: *r = v_int((i64)gd_mem_used()); return 1;
        case N_get_video_adapter_driver_info: *r = v_array(); return 1;
        }
        break;
    case N_Engine:
        switch (name) {
        case N_get_frames_per_second: { extern int bxgl_fps(void); *r = v_int(bxgl_fps()); return 1; }
        case N_is_editor_hint: *r = v_bool(0); return 1;
        case N_get_version_info: { Var d = v_dict(); Var k = v_str("major"), vv = v_int(4); dict_set(d.u.p, k, vv); v_drop(&k); *r = d; return 1; }
        case N_get_main_loop: *r = v_obj(tree_obj); return 1;
        case N_has_singleton: *r = v_bool(0); return 1;
        }
        break;
    case N_DisplayServer:
        switch (name) {
        case N_screen_get_size: case N_window_get_size: *r = v_vec2i(eng_screen_w, eng_screen_h); return 1;
        case N_window_is_focused: *r = v_bool(1); return 1;
        case N_window_set_mode: case N_window_set_size: case N_window_set_title: case N_window_set_vsync_mode: case N_cursor_set_shape: case N_mouse_set_mode: case N_window_set_min_size: case N_window_move_to_foreground: return 1;
        case N_window_get_mode: *r = v_int(0); return 1;
        case N_get_name: *r = v_str("Barnix"); return 1;
        case N_screen_get_scale: *r = v_float(1); return 1;
        }
        break;
    case N_RenderingServer:
        switch (name) {
        case N_set_default_clear_color: return 1;
        case N_get_rendering_info: *r = v_int(0); return 1;
        }
        return 1;
    case N_TextServer: return 1;
    case N_Performance:
        switch (name) { case N_get_monitor: *r = v_float(0); return 1; }
        return 1;
    case N_ProjectSettings:
        switch (name) { case N_get_setting: *r = A1.t != T_NIL ? v_dup(A1) : V_NIL; return 1; case N_set_setting: return 1; }
        return 1;
    case N_Marshalls:
        return 1;
    case N_ResourceLoader:
        switch (name) {
        case N_load: *r = res_load(v_cstr(&args[0])); return 1;
        case N_exists: *r = v_bool(res_pack_has(v_cstr(&args[0]))); return 1;
        }
        break;
    case N_FileAccess: case N_DirAccess: case N_JSON: case N_ImageTexture: case N_Image: case N_ResourceSaver: case N_AudioStreamWAV: case N_Gradient: case N_Mesh: case N_PackedScene: {
        int h = 0; Var tt = {T_TYPE, {0}}; tt.u.i = type; Var rr = res_call(tt, name, args, argc, &h); if (h) { *r = rr; return 1; }
        break; }
    }
    (void)cfg_dummy;
    return 0;
}

/* ---------------------------------------------------------------- the frame */
static double phys_acc, total_time;
static void call_process(Obj *o, u32 method, double dt, int paused)
{
    ND *n = NDOF(o);
    if (!o->cls || n->queued) return;
    if (n->pmode == 4) return;
    int mode = n->pmode;
    if (mode == 0) for (Obj *p = n->parent; p; p = NDOF(p)->parent) { if (NDOF(p)->pmode) { mode = NDOF(p)->pmode; break; } }
    if (paused && mode != 3 && mode != 2) return;
    if (!paused && mode == 2) return;
    Func *f = gd_find_method(o->cls, method);
    if (!f) return;
    if (propb(o, method == N__process ? N_proc_off : N_phys_off, 0)) return;
    Var a[1] = { v_float(dt) };
    Var self = v_obj(o);
    Var rr = gd_call_func(f, self, a, f->nparams ? 1 : 0);
    v_drop(&rr); v_drop(&self);
}
static void process_tree(Obj *o, u32 method, double dt, int paused)
{
    ND *n = NDOF(o);
    if (n->queued) return;
    call_process(o, method, dt, paused);
    for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (k->freed) continue; k->h.rc++; process_tree(k, method, dt, paused); Var kv = {T_OBJ, {0}}; kv.u.p = k; v_drop(&kv); if (i >= n->nkids) break; }
}
void eng_frame(double dt)
{
    int paused = propb(tree_obj, N_paused, 0);
    total_time += dt;
    eng_input_begin_frame();
    { Var tv = v_obj(tree_obj); gd_emit(tv, N_process_frame, NULL, 0); v_drop(&tv); }
    phys_acc += dt;
    int steps = 0;
    while (phys_acc >= 1.0 / 60.0 && steps < 4) {
        phys_acc -= 1.0 / 60.0; steps++;
        Var tv = v_obj(tree_obj); gd_emit(tv, N_physics_frame, NULL, 0); v_drop(&tv);
        process_tree(root_obj, N__physics_process, 1.0 / 60.0, paused);
    }
    if (steps == 4) phys_acc = 0;
    process_tree(root_obj, N__process, dt, paused);
    if (!paused) { tweens_step(dt); stimers_step(dt); }
    { extern void res_timers_step(double dt, int paused); res_timers_step(dt, paused); }
    run_deferred();
    flush_frees();
    ui_layout_all();
    render_frame();
    audio_tick();
}
void eng_boot(void)
{
    cls_init();
    root_obj = nd_new(N_Window);
    NDOF(root_obj)->name = intern("root");
    root_obj->h.rc = 1;
    tree_obj = nd_new(N_SceneTree);
    tree_obj->h.rc = 1;
    tree_obj->is_node = 0; tree_obj->is_res = 0;
}
void eng_set_current_scene(Obj *s) { current_scene = s; }
