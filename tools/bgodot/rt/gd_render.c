/* libgd render: draws the 3D scene with BDK OpenGL, then the UI over it; also the audio players. */
#include <math.h>
#include <string.h>
#include <barnix_opengl.h>
#include "gd_eng.h"

Obj *render_current_camera;
static float clear_rgb[3] = {0.3f, 0.3f, 0.3f};
static int tex_gen_count;

/* ---------------------------------------------------------------- textures */
int tex_for(Var texture)
{
    if (texture.t != T_OBJ) return 0;
    Obj *t = texture.u.p;
    Var *g = prop(t, N__gltex);
    if (g) return (int)g->u.i;
    u32 *rgba = t->nat; int w = (int)propi(t, N_width, 0), h = (int)propi(t, N_height, 0);
    if (!rgba || w <= 0 || h <= 0) return 0;
    GLuint id; glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id);
    unsigned char *buf = gd_alloc((size_t)w * h * 4 + 4);
    for (int i = 0; i < w * h; i++) { u32 c = rgba[i]; buf[i * 4] = (c >> 16) & 255; buf[i * 4 + 1] = (c >> 8) & 255; buf[i * 4 + 2] = c & 255; buf[i * 4 + 3] = c >> 24; }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    gd_free(buf);
    if (propb(t, N__from_pack, 0)) { gd_free(t->nat); t->nat = NULL; }   /* the pixels live in GL now */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    prop_set(t, N__gltex, v_int((i64)id));
    tex_gen_count++;
    return (int)id;
}

void tex_invalidate(Obj *t) { Var *g = prop(t, N__gltex); if (g) { GLuint id = (GLuint)g->u.i; glDeleteTextures(1, &id); if (t->meta) dict_erase(t->meta, v_int(N__gltex)); } }
/* ---------------------------------------------------------------- camera maths */
static float cam_fov(Obj *c) { return (float)propf(c, N_fov, 75); }
static int cam_ortho(Obj *c) { return propi(c, N_projection, 0) == 1; }
static void view_matrix(Obj *cam, float *view)   /* 4x4 column major of the inverse camera transform */
{
    float w[12]; nd_world(cam, w);
    float b[9] = { w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8] };
    /* remove scale: normalize columns */
    for (int c = 0; c < 3; c++) { float l = sqrtf(b[c] * b[c] + b[3 + c] * b[3 + c] + b[6 + c] * b[6 + c]); if (l > 0) { b[c] /= l; b[3 + c] /= l; b[6 + c] /= l; } }
    float t[3] = { w[9], w[10], w[11] };
    float v[16] = { b[0], b[1], b[2], 0, b[3], b[4], b[5], 0, b[6], b[7], b[8], 0, 0, 0, 0, 1 };   /* column major: R^T rows */
    /* R^T: view[col][row] = R[row][col]; R columns are the camera axes, R row-major b[r*3+c] */
    float m[16] = { b[0], b[1], b[2], 0, b[3], b[4], b[5], 0, b[6], b[7], b[8], 0, 0, 0, 0, 1 };
    (void)v;
    /* column-major view = [R^T | -R^T t]: element (row i, col j) = b[j*3+i]?? R row-major means b[r*3+c]=R[r][c]; R^T[i][j]=R[j][i]=b[j*3+i] */
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) m[j * 4 + i] = b[j * 3 + i];
    for (int i = 0; i < 3; i++) m[12 + i] = -(b[0 * 3 + i] * t[0] + b[1 * 3 + i] * t[1] + b[2 * 3 + i] * t[2]);
    memcpy(view, m, 64);
}
int render_project(Obj *cam, const float *world, float *sx, float *sy, float *depth)
{
    float view[16]; view_matrix(cam, view);
    float p[3] = { world[9], world[10], world[11] };
    float x = view[0] * p[0] + view[4] * p[1] + view[8] * p[2] + view[12], y = view[1] * p[0] + view[5] * p[1] + view[9] * p[2] + view[13], z = view[2] * p[0] + view[6] * p[1] + view[10] * p[2] + view[14];
    float aspect = (float)eng_vp_w / (float)eng_vp_h, f = 1.f / tanf(cam_fov(cam) * 0.00872664626f);
    float d = -z; *depth = d;
    if (d < 1e-5f) d = 1e-5f;
    *sx = (x * f / aspect / d * 0.5f + 0.5f) * eng_ui_w;
    *sy = (0.5f - y * f / d * 0.5f) * eng_ui_h;
    return 1;
}
void render_ray(Obj *cam, float sx, float sy, float *origin, float *dir)
{
    float w[12]; nd_world(cam, w);
    float aspect = (float)eng_vp_w / (float)eng_vp_h, t = tanf(cam_fov(cam) * 0.00872664626f);
    float nx = (sx / eng_ui_w * 2 - 1) * t * aspect, ny = (1 - sy / eng_ui_h * 2) * t;
    float d[3] = { nx, ny, -1 };
    float o[3] = { w[0] * d[0] + w[1] * d[1] + w[2] * d[2], w[3] * d[0] + w[4] * d[1] + w[5] * d[2], w[6] * d[0] + w[7] * d[1] + w[8] * d[2] };
    float l = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]); if (l > 0) { o[0] /= l; o[1] /= l; o[2] /= l; }
    origin[0] = w[9]; origin[1] = w[10]; origin[2] = w[11];
    dir[0] = o[0]; dir[1] = o[1]; dir[2] = o[2];
}

/* ---------------------------------------------------------------- scene walk */
typedef struct { Obj *node; float world[12]; float dist; } DrawItem;
static DrawItem *items; static int nitems, citems;
static Obj *lights[8]; static float light_world[8][12]; static int nlights;
static Obj *env_obj; static Obj *cam_found;
static void gather(Obj *o)
{
    ND *n = NDOF(o);
    if (!n->visible) return;
    if (n->is3d) {
        if ((o->fam & FAM_CAM) && !cam_found) { if (!render_current_camera || o == render_current_camera) cam_found = o; }
        if ((o->fam & FAM_CAM) && propb(o, N_current, 0) && !render_current_camera) render_current_camera = o;
        if ((o->fam & FAM_LIGHT) && nlights < 8) { lights[nlights] = o; nd_world(o, light_world[nlights]); nlights++; }
        if (o->fam & (FAM_MESHI | FAM_MMESHI)) {
            if (nitems == citems) { int nc = citems ? citems * 2 : 256; DrawItem *d = gd_alloc(nc * sizeof(DrawItem)); if (items) { memcpy(d, items, nitems * sizeof(DrawItem)); gd_free(items); } items = d; citems = nc; }
            items[nitems].node = o; nd_world(o, items[nitems].world); nitems++;
        }
    }
    if (o->ekind == (int)N_WorldEnvironment) { Var e = propv(o, N_environment); if (e.t == T_OBJ) env_obj = e.u.p; }
    for (int i = 0; i < n->nkids; i++) gather(n->kids[i]);
}
static int sort_far_first(const void *a, const void *b) { float x = ((const DrawItem *)a)->dist, y = ((const DrawItem *)b)->dist; return x < y ? 1 : x > y ? -1 : 0; }

/* ---------------------------------------------------------------- materials and drawing */
typedef struct { float color[4]; int tex; int unshaded, cull, transparent, additive, vcol, nodepth; float emis[3]; float uvs[2], uvo[2]; float tri; int splat; float avg[4][3]; float splat_scale; } Mat;
static void mat_resolve(Var mv, Mat *m)
{
    m->color[0] = m->color[1] = m->color[2] = m->color[3] = 1; m->tex = 0; m->unshaded = 0; m->cull = 0; m->transparent = 0; m->additive = 0; m->vcol = 0; m->nodepth = 0;
    m->emis[0] = m->emis[1] = m->emis[2] = 0; m->uvs[0] = m->uvs[1] = 1; m->uvo[0] = m->uvo[1] = 0; m->tri = 0; m->splat = 0;
    if (mv.t != T_OBJ) return;
    Obj *o = mv.u.p;
    if (o->ekind == (int)N_ShaderMaterial) {
        /* A shader has no software equivalent: the few shaders of known projects are imitated by name. */
        Var sh = propv(o, N_shader); const char *sp = sh.t == T_OBJ ? props(sh.u.p, N__path, "") : "";
        #define SP(n) propv(o, intern("shader_parameter/" n))
        if (strstr(sp, "terrain_tex")) {
            m->vcol = 1; m->tex = tex_for(SP("albedo_tex")); m->tri = (float)v_num(SP("uv_scale").t == T_NIL ? v_float(0.6) : SP("uv_scale"));
            Var t = SP("tint"); if (t.t == T_VEC3) { m->color[0] = t.u.v[0]; m->color[1] = t.u.v[1]; m->color[2] = t.u.v[2]; }
        } else if (strstr(sp, "water")) {
            Var sh_ = SP("shallow"), dp = SP("deep"), sl = SP("silt"); float k = (float)v_num(SP("silt_amount").t == T_NIL ? v_float(0) : SP("silt_amount")), op = SP("opacity").t == T_NIL ? 1.f : (float)v_num(SP("opacity"));
            float c1[4] = {0.32f, 0.62f, 0.66f, 0.78f}, c2[4] = {0.12f, 0.33f, 0.47f, 0.92f}, c3[4] = {0.45f, 0.36f, 0.22f, 1};
            if (sh_.t == T_COLOR) memcpy(c1, sh_.u.v, 16); if (dp.t == T_COLOR) memcpy(c2, dp.u.v, 16); if (sl.t == T_COLOR) memcpy(c3, sl.u.v, 16);
            for (int i = 0; i < 4; i++) { float w = c1[i] * 0.55f + c2[i] * 0.45f; m->color[i] = w * (1 - k) + c3[i] * k; }
            m->color[3] *= op; m->transparent = 1; m->unshaded = 0;
            if (op <= 0.01f) m->color[3] = 0;
        } else if (strstr(sp, "fog")) { m->color[0] = 0.29f; m->color[1] = 0.23f; m->color[2] = 0.155f; m->unshaded = 1; }
        else if (strstr(sp, "battle_ground")) {
            m->splat = 1; m->tri = (float)v_num(SP("uv_scale").t == T_NIL ? v_float(0.085) : SP("uv_scale")); m->splat_scale = m->tri;
            static const char *names[4] = { "tex_a", "tex_b", "tex_c", "tex_d" };
            for (int i = 0; i < 4; i++) { char key[48]; gd_snprintf(key, sizeof key, "shader_parameter/%s", names[i]); Var tv = propv(o, intern(key)); m->avg[i][0] = m->avg[i][1] = m->avg[i][2] = 0.6f;
                if (tv.t == T_OBJ && tv.u.p && ((Obj *)tv.u.p)->nat) { Obj *to = tv.u.p; Var *av = prop(to, N__avg); if (!av) { u32 *px = to->nat; u32 n = (u32)propi(to, N_width, 0) * (u32)propi(to, N_height, 0); double r = 0, g = 0, b = 0; for (u32 q = 0; q < n; q += 7) { r += (px[q] >> 16) & 255; g += (px[q] >> 8) & 255; b += px[q] & 255; } u32 cnt = (n + 6) / 7; if (!cnt) cnt = 1; prop_set(to, N__avg, v_vec3((float)(r / cnt / 255), (float)(g / cnt / 255), (float)(b / cnt / 255))); av = prop(to, N__avg); } for (int k = 0; k < 3; k++) m->avg[i][k] = av->u.v[k]; } }
            m->vcol = 1;
        } else { m->color[0] = m->color[1] = m->color[2] = 1.f; m->vcol = 1; Var c = SP("albedo"); if (c.t == T_COLOR) memcpy(m->color, c.u.v, 16); }
        #undef SP
        return;
    }
    Var c = propv(o, N_albedo_color); if (c.t == T_COLOR) memcpy(m->color, c.u.v, 16);
    m->tex = tex_for(propv(o, N_albedo_texture));
    m->unshaded = propi(o, N_shading_mode, 1) == 0;
    m->cull = (int)propi(o, N_cull_mode, 0);
    m->transparent = propi(o, N_transparency, 0) != 0 || m->color[3] < 0.99f;
    m->additive = propi(o, N_blend_mode, 0) == 1;
    m->vcol = propb(o, N_vertex_color_use_as_albedo, 0);
    m->nodepth = propb(o, N_no_depth_test, 0);
    Var e = propv(o, N_emission); if (propb(o, N_emission_enabled, 0) && e.t == T_COLOR) { float k = (float)propf(o, N_emission_energy_multiplier, 1); m->emis[0] = e.u.v[0] * k; m->emis[1] = e.u.v[1] * k; m->emis[2] = e.u.v[2] * k; }
    Var us = propv(o, N_uv1_scale); if (us.t == T_VEC3) { m->uvs[0] = us.u.v[0]; m->uvs[1] = us.u.v[1]; }
    if (propb(o, N_uv1_triplanar, 0) && m->tex) m->tri = m->uvs[0];
    Var uo = propv(o, N_uv1_offset); if (uo.t == T_VEC3) { m->uvo[0] = uo.u.v[0]; m->uvo[1] = uo.u.v[1]; }
}
static void gen_uv(Surf *s, float scale)
{
    if (s->tuv && s->tscale == scale) return;
    if (!s->tuv) s->tuv = gd_alloc(s->nv * 8 + 8);
    s->tscale = scale;
    for (u32 v = 0; v < s->nv; v++) {
        const float *p = &s->pos[v * 3], *n = &s->nrm[v * 3];
        float u, w;
        if (fabsf(n[1]) > 0.5f) { u = p[0]; w = p[2]; } else if (fabsf(n[0]) > fabsf(n[2])) { u = p[2]; w = p[1]; } else { u = p[0]; w = p[1]; }
        s->tuv[v * 2] = u * scale; s->tuv[v * 2 + 1] = w * scale;
    }
}
static void gen_splat(Surf *s, const Mat *m)
{
    u32 key = (u32)(m->avg[0][0] * 255) * 31 + (u32)(m->avg[1][1] * 255) * 17 + (u32)(m->avg[2][2] * 255) * 7 + (u32)(m->avg[3][0] * 255) + 1;
    if (s->tcol && s->tcol_key == key) return;
    if (!s->tcol) s->tcol = gd_alloc(s->nv * 16 + 16);
    s->tcol_key = key;
    for (u32 v = 0; v < s->nv; v++) {
        const float *w = s->col ? &s->col[v * 4] : NULL; float cr = w ? w[0] : 0, cg = w ? w[1] : 0, cb = w ? w[2] : 1, ca = w ? w[3] : 0;
        for (int k = 0; k < 3; k++) { float c = m->avg[0][k] * (1 - cr) + m->avg[1][k] * cr; c = c * (1 - cg) + m->avg[2][k] * cg; c = c * (1 - ca) + m->avg[3][k] * ca; s->tcol[v * 4 + k] = c * (0.7f + 0.6f * cb) * 0.93f; }
        s->tcol[v * 4 + 3] = 1;
    }
}
static void draw_surface(Surf *s, const Mat *m)
{
    if (!s->nv) return;
    glColor4f(m->color[0], m->color[1], m->color[2], m->color[3]);
    if (m->unshaded) glDisable(GL_LIGHTING); else glEnable(GL_LIGHTING);
    if (m->tex) { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, (GLuint)m->tex); } else glDisable(GL_TEXTURE_2D);
    if (m->cull == 2) glDisable(GL_CULL_FACE); else { glEnable(GL_CULL_FACE); glCullFace(m->cull == 1 ? GL_FRONT : GL_BACK); }
    if (m->emis[0] || m->emis[1] || m->emis[2]) { float em[4] = { m->emis[0], m->emis[1], m->emis[2], 1 }; glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, em); }
    else { float em[4] = {0, 0, 0, 1}; glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, em); }
    glEnableClientState(GL_VERTEX_ARRAY); glVertexPointer(3, GL_FLOAT, 0, s->pos);
    glEnableClientState(GL_NORMAL_ARRAY); glNormalPointer(GL_FLOAT, 0, s->nrm);
    const float *uvp = s->uv; const float *colp = s->col && m->vcol ? s->col : NULL;
    if (m->splat) { gen_splat(s, m); colp = s->tcol; glDisable(GL_TEXTURE_2D); }
    else if (m->tri > 0 && m->tex) { gen_uv(s, m->tri); uvp = s->tuv; }
    if (uvp) { glEnableClientState(GL_TEXTURE_COORD_ARRAY); glTexCoordPointer(2, GL_FLOAT, 0, uvp); } else glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    if (colp) { glEnableClientState(GL_COLOR_ARRAY); glColorPointer(4, GL_FLOAT, 0, colp); } else glDisableClientState(GL_COLOR_ARRAY);
    GLenum mode = s->prim == 3 ? GL_TRIANGLES : s->prim == 1 ? GL_LINES : s->prim == 2 ? GL_LINE_STRIP : s->prim == 4 ? GL_TRIANGLE_STRIP : GL_POINTS;
    if (s->idx) glDrawElements(mode, (GLsizei)s->ni, GL_UNSIGNED_INT, s->idx); else glDrawArrays(mode, 0, (GLsizei)s->nv);
    glDisableClientState(GL_COLOR_ARRAY);
}
/* Is the mesh's bounding sphere inside the view? Every vertex of an invisible unit used to be transformed and lit before the clipper threw it away. */
static int mesh_visible(const MeshData *md)
{
    float M[16], P[16]; glGetFloatv(GL_MODELVIEW_MATRIX, M); glGetFloatv(GL_PROJECTION_MATRIX, P);
    if (P[11] != -1.0f || md->aabb[3] <= 0) return 1;
    float cx = md->aabb[0] + md->aabb[3] * 0.5f, cy = md->aabb[1] + md->aabb[4] * 0.5f, cz = md->aabb[2] + md->aabb[5] * 0.5f;
    float r = 0.5f * sqrtf(md->aabb[3] * md->aabb[3] + md->aabb[4] * md->aabb[4] + md->aabb[5] * md->aabb[5]);
    float ex = M[0] * cx + M[4] * cy + M[8] * cz + M[12], ey = M[1] * cx + M[5] * cy + M[9] * cz + M[13], ez = M[2] * cx + M[6] * cy + M[10] * cz + M[14];
    float sx = M[0] * M[0] + M[1] * M[1] + M[2] * M[2], sy = M[4] * M[4] + M[5] * M[5] + M[6] * M[6], sz = M[8] * M[8] + M[9] * M[9] + M[10] * M[10];
    float sc = sqrtf(fmaxf(sx, fmaxf(sy, sz))); r *= sc * 1.05f;
    if (ez - r > 0) return 0;                                           /* behind the camera */
    float qx = sqrtf(P[0] * P[0] + 1), qy = sqrtf(P[5] * P[5] + 1);
    if ((P[0] * ex + ez) / qx > r || (-P[0] * ex + ez) / qx > r) return 0;
    if ((P[5] * ey + ez) / qy > r || (-P[5] * ey + ez) / qy > r) return 0;
    return 1;
}
static void draw_mesh(Obj *mi, const float *world, int pass_transparent, const float *cam_pos)
{
    (void)cam_pos;
    Var mesh = propv(mi, N_mesh);
    MeshData *md = mesh.t == T_OBJ ? mesh_of(mesh.u.p) : NULL;
    if (!md) return;
    Var over = propv(mi, N_material_override);
    float mtx[16] = { world[0], world[3], world[6], 0, world[1], world[4], world[7], 0, world[2], world[5], world[8], 0, world[9], world[10], world[11], 1 };
    glPushMatrix(); glMultMatrixf(mtx);
    if (!mesh_visible(md)) { glPopMatrix(); return; }
    for (int i = 0; i < md->ns; i++) {
        Mat m; mat_resolve(over.t == T_OBJ ? over : md->s[i].mat, &m);
        if (m.transparent != pass_transparent) continue;
        if (pass_transparent) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, m.additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); }
        else { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
        if (m.nodepth) glDisable(GL_DEPTH_TEST); else glEnable(GL_DEPTH_TEST);
        draw_surface(&md->s[i], &m);
    }
    glPopMatrix();
}
static void draw_multimesh(Obj *mi, const float *world, int pass_transparent)
{
    Var mmv = propv(mi, N_multimesh);
    if (mmv.t != T_OBJ) return;
    Obj *mm = mmv.u.p;
    Var mesh = propv(mm, N_mesh);
    MeshData *md = mesh.t == T_OBJ ? mesh_of(mesh.u.p) : NULL;
    Var tr = propv(mm, N__xforms);
    if (!md || tr.t != T_ARRAY) return;
    Arr *xs = tr.u.p;
    int count = (int)propi(mm, N_visible_instance_count, -1); if (count < 0 || count > (int)xs->n) count = (int)xs->n;
    Var colors = propv(mm, N__colors);
    for (int k = 0; k < count; k++) {
        if (xs->a[k].t != T_XFORM) continue;
        float t[12]; memcpy(t, ((Box *)xs->a[k].u.p)->f, 48);
        float w2[12];
        for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) w2[r * 3 + c] = world[r * 3] * t[c] + world[r * 3 + 1] * t[3 + c] + world[r * 3 + 2] * t[6 + c]; w2[9 + r] = world[r * 3] * t[9] + world[r * 3 + 1] * t[10] + world[r * 3 + 2] * t[11] + world[9 + r]; }
        float mtx[16] = { w2[0], w2[3], w2[6], 0, w2[1], w2[4], w2[7], 0, w2[2], w2[5], w2[8], 0, w2[9], w2[10], w2[11], 1 };
        glPushMatrix(); glMultMatrixf(mtx);
        if (!mesh_visible(md)) { glPopMatrix(); continue; }
        Var over = propv(mi, N_material_override);
        for (int i = 0; i < md->ns; i++) {
            Mat m; mat_resolve(over.t == T_OBJ ? over : md->s[i].mat, &m);
            if (colors.t == T_ARRAY && (u32)k < ((Arr *)colors.u.p)->n && ((Arr *)colors.u.p)->a[k].t == T_COLOR) { Var c = ((Arr *)colors.u.p)->a[k]; for (int q = 0; q < 3; q++) m.color[q] *= c.u.v[q]; m.color[3] *= c.u.v[3]; if (c.u.v[3] < 0.99f) m.transparent = 1; }
            if (m.transparent != pass_transparent) continue;
            if (pass_transparent) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); } else { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
            draw_surface(&md->s[i], &m);
        }
        glPopMatrix();
    }
}

/* ---------------------------------------------------------------- frame */
int render_init(int w, int h) { eng_vp_w = w; eng_vp_h = h; return 0; }
void render_shutdown(void) {}
static void set_env(Obj *env, Obj *cam)
{
    float amb[4] = {0.3f, 0.3f, 0.3f, 1}; int fog = 0; float fogc[4] = {0.5f, 0.6f, 0.7f, 1}, fogd = 0.01f; float far = 4000;
    clear_rgb[0] = clear_rgb[1] = clear_rgb[2] = 0.3f;
    (void)cam;
    if (env) {
        i64 bg = propi(env, N_background_mode, 0);
        Var bc = propv(env, N_background_color);
        if (bg == 1 && bc.t == T_COLOR) memcpy(clear_rgb, bc.u.v, 12);
        else if (bg == 2) { Var sky = propv(env, N_sky); Var mat = sky.t == T_OBJ ? propv(sky.u.p, N_sky_material) : V_NIL; if (mat.t == T_OBJ) { Var tc = propv(mat.u.p, N_sky_top_color), hc = propv(mat.u.p, N_sky_horizon_color); Var c = hc.t == T_COLOR ? hc : tc; if (c.t == T_COLOR) memcpy(clear_rgb, c.u.v, 12); else { clear_rgb[0] = 0.55f; clear_rgb[1] = 0.7f; clear_rgb[2] = 0.9f; } } else { clear_rgb[0] = 0.55f; clear_rgb[1] = 0.7f; clear_rgb[2] = 0.9f; } }
        i64 asrc = propi(env, N_ambient_light_source, 0);
        Var ac = propv(env, N_ambient_light_color); float ae = (float)propf(env, N_ambient_light_energy, 1);
        if (asrc == 2 && ac.t == T_COLOR) { for (int i = 0; i < 3; i++) amb[i] = ac.u.v[i] * ae; }
        else if (asrc == 1) { amb[0] = amb[1] = amb[2] = 0; }
        else { for (int i = 0; i < 3; i++) amb[i] = clear_rgb[i] * ae * 0.9f; }
        fog = propb(env, N_fog_enabled, 0);
        Var fc = propv(env, N_fog_light_color); if (fc.t == T_COLOR) memcpy(fogc, fc.u.v, 12);
        fogd = (float)propf(env, N_fog_density, 0.01);
        Var af = propv(env, N_adjustment_brightness); (void)af;
    }
    glClearColor(clear_rgb[0], clear_rgb[1], clear_rgb[2], 1);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
    if (fog) { glEnable(GL_FOG); glFogi(GL_FOG_MODE, GL_EXP); glFogf(GL_FOG_DENSITY, fogd); glFogfv(GL_FOG_COLOR, fogc); } else glDisable(GL_FOG);
    (void)far;
}
void render_frame(void)
{
    nitems = 0; nlights = 0; env_obj = NULL; cam_found = NULL;
    if (render_current_camera && (render_current_camera->freed || !NDOF(render_current_camera)->in_tree)) render_current_camera = NULL;
    gather(nd_root());
    Obj *cam = render_current_camera ? render_current_camera : cam_found;
    glViewport(0, 0, eng_vp_w, eng_vp_h);
    set_env(env_obj, cam);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (cam) {
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        float aspect = (float)eng_vp_w / (float)eng_vp_h, near_ = (float)propf(cam, N_near, 0.05), far_ = (float)propf(cam, N_far, 4000);
        if (near_ < 0.05f) near_ = 0.05f;
        if (cam_ortho(cam)) { float sz = (float)propf(cam, N_size, 1) / 2; glOrtho(-sz * aspect, sz * aspect, -sz, sz, near_, far_); }
        else gluPerspective(cam_fov(cam), aspect, near_, far_);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        float view[16]; view_matrix(cam, view); glMultMatrixf(view);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glEnable(GL_NORMALIZE); glShadeModel(GL_SMOOTH);
        glEnable(GL_COLOR_MATERIAL); glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
        for (int i = 0; i < 8; i++) glDisable(GL_LIGHT0 + i);
        int li = 0;
        for (int i = 0; i < nlights && li < 8; i++) {
            Obj *l = lights[i]; float *w = light_world[i];
            Var lc = propv(l, N_light_color); float e = (float)propf(l, N_light_energy, 1);
            float col[4] = { lc.t == T_COLOR ? lc.u.v[0] * e : e, lc.t == T_COLOR ? lc.u.v[1] * e : e, lc.t == T_COLOR ? lc.u.v[2] * e : e, 1 };
            for (int k = 0; k < 3; k++) if (col[k] > 1.5f) col[k] = 1.5f;
            float pos[4];
            if (l->ekind == (int)N_DirectionalLight3D) { pos[0] = w[2]; pos[1] = w[5]; pos[2] = w[8]; pos[3] = 0; }   /* the light shines along -Z, so the "position" is +Z */
            else { pos[0] = w[9]; pos[1] = w[10]; pos[2] = w[11]; pos[3] = 1; }
            glEnable(GL_LIGHT0 + li);
            glLightfv(GL_LIGHT0 + li, GL_POSITION, pos);
            glLightfv(GL_LIGHT0 + li, GL_DIFFUSE, col); glLightfv(GL_LIGHT0 + li, GL_SPECULAR, col);
            float zero[4] = {0, 0, 0, 1}; glLightfv(GL_LIGHT0 + li, GL_AMBIENT, zero);
            if (pos[3]) { float range = (float)propf(l, N_omni_range, 5); glLightf(GL_LIGHT0 + li, GL_CONSTANT_ATTENUATION, 1.f); glLightf(GL_LIGHT0 + li, GL_QUADRATIC_ATTENUATION, 4.f / (range * range)); }
            li++;
        }
        float cw[12]; nd_world(cam, cw);
        for (int i = 0; i < nitems; i++) { float *w = items[i].world; float dx = w[9] - cw[9], dy = w[10] - cw[10], dz = w[11] - cw[11]; items[i].dist = dx * dx + dy * dy + dz * dz; }
        for (int pass = 0; pass < 2; pass++) {
            if (pass == 1) for (int a = 1; a < nitems; a++) { DrawItem t = items[a]; int b = a - 1; while (b >= 0 && items[b].dist < t.dist) { items[b + 1] = items[b]; b--; } items[b + 1] = t; }
            for (int i = 0; i < nitems; i++) {
                Obj *mi = items[i].node;
                if (mi->fam & FAM_MMESHI) draw_multimesh(mi, items[i].world, pass);
                else draw_mesh(mi, items[i].world, pass, cw);
            }
        }
        glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_TEXTURE_2D); glDisable(GL_FOG);
    }
    glFinish();
    ui_draw_all(bxgl_canvas());
    if (!eng_mouse_captured) { BgxCanvas *cv = bxgl_canvas(); bgx_cursor(cv, eng_mouse_x * cv->width / (eng_ui_w ? eng_ui_w : 640), eng_mouse_y * cv->height / (eng_ui_h ? eng_ui_h : 400)); }
    bxgl_swap();
}

/* ---------------------------------------------------------------- audio players */
#include <barnix_api.h>
static void stream_pcm(Obj *stream, const short **pcm, u32 *frames, u32 *rate, int *stereo)
{
    *pcm = NULL; *frames = 0; *rate = 22050; *stereo = 0;
    if (!stream) return;
    Var *p = prop(stream, N__pcm);
    if (p) { *pcm = (const short *)(size_t)p->u.i; *frames = (u32)propi(stream, N__frames, 0); *rate = (u32)propi(stream, N_mix_rate, 22050); return; }
    Var d = propv(stream, N_data);
    if (d.t == T_ARRAY) {   /* generated PCM: bytes of 16-bit samples, little endian */
        Arr *a = d.u.p; i64 fmt = propi(stream, N_format, 0); int st = propb(stream, N_stereo, 0);
        u32 n = fmt == 1 ? a->n / 2 : a->n;
        short *buf = gd_alloc(n * 2 + 4);
        for (u32 i = 0; i < n; i++) { if (fmt == 1) buf[i] = (short)((int)(v_toint(a->a[i * 2]) & 255) | ((int)(v_toint(a->a[i * 2 + 1]) & 255) << 8)); else buf[i] = (short)((((int)v_toint(a->a[i]) & 255) - 128) << 8); }
        prop_set(stream, N__pcm, v_int((i64)(size_t)buf)); prop_set(stream, N__frames, v_int(st ? n / 2 : n));
        *pcm = buf; *frames = st ? n / 2 : n; *rate = (u32)propi(stream, N_mix_rate, 44100); *stereo = st; return;
    }
}
/* AudioStreamWAV.data: the byte array (24 bytes per byte as a Variant array) is turned into compact PCM at once. */
void audio_set_data(Obj *stream, Var d)
{
    Arr *a = d.u.p; i64 fmt = propi(stream, N_format, 0); int st = propb(stream, N_stereo, 0);
    u32 n = fmt == 1 ? a->n / 2 : a->n;
    short *buf = gd_alloc(n * 2 + 4);
    for (u32 i = 0; i < n; i++) { if (fmt == 1) buf[i] = (short)((int)(v_toint(a->a[i * 2]) & 255) | ((int)(v_toint(a->a[i * 2 + 1]) & 255) << 8)); else buf[i] = (short)((((int)v_toint(a->a[i]) & 255) - 128) << 8); }
    Var *old = prop(stream, N__pcm); if (old) gd_free((void *)(size_t)old->u.i);
    prop_set(stream, N__pcm, v_int((i64)(size_t)buf)); prop_set(stream, N__frames, v_int(st ? n / 2 : n));
}
void eng_audio_play(Obj *o)
{
    Var sv = propv(o, N_stream);
    if (sv.t != T_OBJ) return;
    const short *pcm; u32 frames, rate; int st;
    stream_pcm(sv.u.p, &pcm, &frames, &rate, &st);
    if (!pcm || !frames) return;
    i64 vid = propi(o, N__voice, -1);
    if (vid >= 0 && barnix->sound_playing((int)vid)) barnix->sound_stop((int)vid);
    BarnixSound s; memset(&s, 0, sizeof s);
    float pitch = (float)propf(o, N_pitch_scale, 1); if (pitch < 0.1f) pitch = 0.1f;
    u32 r = (u32)(rate * pitch); if (r < 4000) r = 4000; if (r > 96000) r = 96000;
    s.data = pcm; s.frames = frames; s.rate = r; s.channels = (u8)(st ? 2 : 1); s.bits = 16;
    s.loop = (u8)(propi(sv.u.p, N_loop_mode, 0) == 1);
    s.volume = 256; s.pan = 0;
    { float db = (float)propf(o, N_volume_db, 0); float vol = powf(10.f, db / 20.f); s.volume = (int)(vol * 256); if (s.volume > 256) s.volume = 256; if (s.volume < 0) s.volume = 0;
      if (o->fam & FAM_3D && render_current_camera) { float w[12], c[12]; nd_world(o, w); nd_world(render_current_camera, c); float dx = w[9] - c[9], dy = w[10] - c[10], dz = w[11] - c[11], d = sqrtf(dx * dx + dy * dy + dz * dz); float unit = (float)propf(o, N_unit_size, 10); float att = 1.f / (1.f + d / unit); s.volume = (int)(s.volume * att); float rx = dx * c[0] + dy * c[3] + dz * c[6]; s.pan = d > 0.1f ? (int)(rx / d * 200) : 0; } }
    int id = barnix->sound_play(&s);
    prop_set(o, N__voice, v_int(id)); prop_set(o, N__voice_rate, v_int(r)); prop_set(o, N_playing, v_bool(1));
}
void eng_audio_stop(Obj *o) { i64 vid = propi(o, N__voice, -1); if (vid >= 0) barnix->sound_stop((int)vid); prop_set(o, N__voice, v_int(-1)); prop_set(o, N_playing, v_bool(0)); }
int eng_audio_is_playing(Obj *o) { i64 vid = propi(o, N__voice, -1); return vid >= 0 && barnix->sound_playing((int)vid); }
static void audio_walk(Obj *o)
{
    ND *n = NDOF(o);
    if (o->fam & FAM_AUDIO) {
        i64 vid = propi(o, N__voice, -1);
        if (propb(o, N_autoplay, 0) && !propb(o, N__started, 0)) { prop_set(o, N__started, v_bool(1)); eng_audio_play(o); vid = propi(o, N__voice, -1); }
        if (vid >= 0) {
            if (!barnix->sound_playing((int)vid)) { if (propb(o, N_playing, 0)) { prop_set(o, N_playing, v_bool(0)); Var ov = v_obj(o); gd_emit(ov, N_finished, NULL, 0); v_drop(&ov); } prop_set(o, N__voice, v_int(-1)); }
            else {
                float pitch = (float)propf(o, N_pitch_scale, 1);
                Var sv = propv(o, N_stream);
                u32 want = sv.t == T_OBJ ? (u32)(propi(sv.u.p, N_mix_rate, 22050) * pitch) : 22050, have = (u32)propi(o, N__voice_rate, 0);
                if (have && (want > have * 1.04f || want * 1.04f < have)) eng_audio_play(o);
            }
        }
    }
    for (int i = 0; i < n->nkids; i++) audio_walk(n->kids[i]);
}
void audio_tick(void) { audio_walk(nd_root()); }
void audio_stop_all(void) { barnix->sound_stop(-1); }
