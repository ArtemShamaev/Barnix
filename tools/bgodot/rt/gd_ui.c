/* libgd UI: Control layout (anchors, containers), drawing on the BGX canvas, mouse and keyboard. */
#include <math.h>
#include <string.h>
#include <barnix_gfx.h>
#include "gd_eng.h"
#include "text.h"

/* ---------------------------------------------------------------- clip and pixels */
static int cx0, cy0, cx1, cy1;
static float S = 1.f;   /* design pixels -> render pixels */
static BgxCanvas *cv;
static void clip_set(int x0, int y0, int x1, int y1) { cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1; }
static void fill(float fx, float fy, float fw, float fh, unsigned rgb, int alpha)
{
    int x0 = (int)floorf(fx * S + 0.5f), y0 = (int)floorf(fy * S + 0.5f), x1 = (int)floorf((fx + fw) * S + 0.5f), y1 = (int)floorf((fy + fh) * S + 0.5f);
    if (x0 < cx0) x0 = cx0; if (y0 < cy0) y0 = cy0; if (x1 > cx1) x1 = cx1; if (y1 > cy1) y1 = cy1;
    if (x1 <= x0 || y1 <= y0 || alpha <= 0) return;
    if (alpha >= 255) bgx_fill(cv, x0, y0, x1 - x0, y1 - y0, rgb);
    else bgx_blend(cv, x0, y0, x1 - x0, y1 - y0, rgb, alpha);
}
static unsigned char glyph_rows[256][16]; static unsigned char glyph_ready[256];
static const unsigned char *glyph_of(unsigned gi)
{
    gi &= 255;
    if (!glyph_ready[gi]) { for (int r = 0; r < 16; r++) glyph_rows[gi][r] = barnix->glyph(gi, r); glyph_ready[gi] = 1; }
    return glyph_rows[gi];
}
/* The bitmap font is 8x16: sizes snap to multiples of 4 px and glyphs are resampled with a sharpened edge. */
static float font_px(float size) { int k = (int)(size / 4.f + 0.5f); if (k < 3) k = 3; return 4.f * k; }
void ui_text_size(const char *text, float size, float *w, float *h)
{
    size = font_px(size * S) / S;
    float sc = size / 16.f; Utf8Decoder d = {0, 0, 0}; int n = 0, maxn = 0, lines = 1;
    for (const char *p = text; *p; p++) {
        if (*p == '\n') { if (n > maxn) maxn = n; n = 0; lines++; continue; }
        unsigned out[2]; n += utf8_feed(&d, (unsigned char)*p, out);
    }
    if (n > maxn) maxn = n;
    *w = maxn * 8 * sc; *h = lines * 16 * sc;
}
static float text_w(const char *text, float size) { float w, h; ui_text_size(text, size, &w, &h); return w; }
void ui_draw_text(void *canvas, float x, float y, const char *text, float size, unsigned rgb, int alpha)
{
    (void)canvas;
    x *= S; y *= S; size = font_px(size * S);
    float sc = size / 16.f; Utf8Decoder d = {0, 0, 0}; float px = x;
    int a = alpha < 0 ? 0 : alpha > 255 ? 255 : alpha;
    for (const char *p = text; *p; p++) {
        if (*p == '\n') { px = x; y += 16 * sc; continue; }
        unsigned out[2]; int n = utf8_feed(&d, (unsigned char)*p, out);
        for (int k = 0; k < n; k++, px += 8 * sc) {
            if (px + 8 * sc < cx0 || px >= cx1 || y + 16 * sc < cy0 || y >= cy1) continue;
            const unsigned char *rows = glyph_of(text_glyph(out[k]));
            int dw = (int)(8 * sc + 0.5f), dh = (int)(16 * sc + 0.5f); if (dw < 1) dw = 1; if (dh < 1) dh = 1;
            int bx = (int)floorf(px + 0.5f), by = (int)floorf(y + 0.5f);
            int smooth = (int)(size) != 16 && (int)(size) != 32 && (int)(size) != 48;      /* a shrunk 8x16 glyph loses pixels with nearest sampling: average the covered cells instead */
            for (int j = 0; j < dh; j++) {
                int yy = by + j; if (yy < cy0 || yy >= cy1) continue;
                unsigned *line = cv->pixels + yy * cv->width;
                float sy0 = j * 16.f / dh, sy1 = (j + 1) * 16.f / dh;
                for (int i = 0; i < dw; i++) {
                    int xx = bx + i; if (xx < cx0 || xx >= cx1) continue;
                    int cov;     /* 0..255 */
                    if (!smooth) cov = (rows[j * 16 / dh] & (128u >> (i * 8 / dw))) ? 255 : 0;
                    else {
                        float sx0 = i * 8.f / dw, sx1 = (i + 1) * 8.f / dw, sum = 0;
                        for (int r = (int)sy0; r < 16 && r < sy1; r++) {
                            float hy = fminf(sy1, r + 1) - fmaxf(sy0, (float)r); if (hy <= 0 || !rows[r]) continue;
                            for (int cc = (int)sx0; cc < 8 && cc < sx1; cc++) {
                                float hx = fminf(sx1, cc + 1) - fmaxf(sx0, (float)cc);
                                if (hx > 0 && (rows[r] & (128u >> cc))) sum += hx * hy;
                            }
                        }
                        float f = sum / ((sx1 - sx0) * (sy1 - sy0)); f = (f - 0.28f) * 2.4f; if (f < 0) f = 0; if (f > 1) f = 1; cov = (int)(f * 255 + 0.5f);
                    }
                    int aa = a * cov / 255; if (aa <= 0) continue;
                    if (aa >= 255) line[xx] = rgb;
                    else { unsigned u = line[xx], rb = (((rgb & 0xff00ff) * aa + (u & 0xff00ff) * (255 - aa)) >> 8) & 0xff00ff, g = (((rgb & 0x00ff00) * aa + (u & 0x00ff00) * (255 - aa)) >> 8) & 0x00ff00; line[xx] = rb | g; }
                }
            }
        }
    }
}

/* ---------------------------------------------------------------- style helpers */
static unsigned rgb_of(Var c) { return ((unsigned)(c.u.v[0] * 255 + 0.5f) << 16) | ((unsigned)(c.u.v[1] * 255 + 0.5f) << 8) | (unsigned)(c.u.v[2] * 255 + 0.5f); }
static int alpha_of(Var c, float mod) { return (int)(c.u.v[3] * mod * 255 + 0.5f); }
static Var theme_c(Obj *o, const char *name, Var dflt) { char b[96]; gd_snprintf(b, sizeof b, "theme_c_%s", name); Var *p = prop(o, intern(b)); return p && p->t == T_COLOR ? *p : dflt; }
static float theme_fs(Obj *o) { Var *p = prop(o, intern("theme_fs_font_size")); return p ? (float)v_num(*p) : 16.f; }
static int theme_k(Obj *o, const char *name, int dflt) { char b[96]; gd_snprintf(b, sizeof b, "theme_k_%s", name); Var *p = prop(o, intern(b)); return p ? (int)v_toint(*p) : dflt; }
static Obj *theme_sb(Obj *o, const char *name) { char b[96]; gd_snprintf(b, sizeof b, "theme_sb_%s", name); Var *p = prop(o, intern(b)); return p && p->t == T_OBJ ? p->u.p : NULL; }
static int filter_of(Obj *o)
{
    ND *n = NDOF(o);
    if (n->mouse_filter) return n->mouse_filter - 1;
    if (o->fam & FAM_LABEL || eng_kind_is(o->ekind, N_TextureRect) || eng_kind_is(o->ekind, N_HSeparator) || eng_kind_is(o->ekind, N_VSeparator)) return 2;
    if (o->fam & FAM_CONTAINER) return eng_kind_is(o->ekind, N_PanelContainer) ? 0 : 1;
    return 0;
}
static Obj *tops[64]; static int ntops; static int tops_layer[64];

/* ---------------------------------------------------------------- minimum sizes */
static float stylebox_margin(Obj *sb, int side)   /* 0 left 1 top 2 right 3 bottom */
{
    if (!sb) return 0;
    static const u32 names[4] = { 0, 0, 0, 0 };
    (void)names;
    const char *nm[4] = { "content_margin_left", "content_margin_top", "content_margin_right", "content_margin_bottom" };
    return (float)propf(sb, intern(nm[side]), 0);
}
static void compute_min(Obj *o);
static int is_visible_ctl(Obj *k) { return k->is_node && NDOF(k)->isctl && NDOF(k)->visible; }
static const char *label_text(Obj *o) { return props(o, N_text, ""); }
static float strip_bb(const char *in, char *out, int cap)   /* BBCode removed for RichTextLabel */
{
    int n = 0, depth = 0;
    for (const char *p = in; *p && n < cap - 1; p++) {
        if (*p == '[') { const char *q = strchr(p, ']'); if (q && (q - p) < 40) { p = q; continue; } }
        (void)depth;
        out[n++] = *p;
    }
    out[n] = 0;
    return (float)n;
}
static void wrap_text(const char *text, float size, float width, char *out, int cap)
{
    float cw = 8 * size / 16.f; int maxc = (int)(width / cw); if (maxc < 1) maxc = 1;
    int n = 0, col = 0; const char *p = text;
    while (*p && n < cap - 2) {
        if (*p == '\n') { out[n++] = '\n'; col = 0; p++; continue; }
        const char *e = p; int wl = 0; while (*e && *e != ' ' && *e != '\n') { if (((unsigned char)*e & 0xc0) != 0x80) wl++; e++; }
        if (col && col + wl > maxc) { out[n++] = '\n'; col = 0; }
        while (p < e && n < cap - 2) { out[n++] = *p; if (((unsigned char)*p & 0xc0) != 0x80) col++; p++; }
        if (*p == ' ') { if (col < maxc) { out[n++] = ' '; col++; } p++; }
    }
    out[n] = 0;
}
static void content_min(Obj *o, float *w, float *h)
{
    ND *n = NDOF(o);
    *w = *h = 0;
    if (o->fam & FAM_CONTAINER) {
        int kids = 0;
        float sepx = (float)theme_k(o, "separation", eng_kind_is(o->ekind, N_GridContainer) ? 4 : 4);
        if (eng_kind_is(o->ekind, N_VBoxContainer) || eng_kind_is(o->ekind, N_HBoxContainer)) {
            int vert = eng_kind_is(o->ekind, N_VBoxContainer);
            for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); float cw = NDOF(k)->minsz[0], ch = NDOF(k)->minsz[1]; if (vert) { if (cw > *w) *w = cw; *h += ch; } else { *w += cw; if (ch > *h) *h = ch; } kids++; }
            if (kids > 1) { if (vert) *h += sepx * (kids - 1); else *w += sepx * (kids - 1); }
        } else if (eng_kind_is(o->ekind, N_GridContainer)) {
            int cols = (int)propi(o, N_columns, 1); if (cols < 1) cols = 1;
            float colw[32] = {0}, rowh[64] = {0}; int idx = 0, rows = 0;
            for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); int c = idx % cols, r = idx / cols; if (c < 32 && NDOF(k)->minsz[0] > colw[c]) colw[c] = NDOF(k)->minsz[0]; if (r < 64 && NDOF(k)->minsz[1] > rowh[r]) rowh[r] = NDOF(k)->minsz[1]; idx++; rows = r + 1; }
            for (int c = 0; c < cols && c < 32; c++) *w += colw[c]; for (int r = 0; r < rows && r < 64; r++) *h += rowh[r];
            *w += sepx * (cols > 1 ? cols - 1 : 0); *h += sepx * (rows > 1 ? rows - 1 : 0);
        } else if (eng_kind_is(o->ekind, N_HFlowContainer)) {
            for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); if (NDOF(k)->minsz[0] > *w) *w = NDOF(k)->minsz[0]; if (NDOF(k)->minsz[1] > *h) *h = NDOF(k)->minsz[1]; }
        } else if (eng_kind_is(o->ekind, N_ScrollContainer)) {
            for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); }
            *w = 0; *h = 0;
        } else {   /* Panel, Margin, Center: the largest child plus margins */
            for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); if (NDOF(k)->minsz[0] > *w) *w = NDOF(k)->minsz[0]; if (NDOF(k)->minsz[1] > *h) *h = NDOF(k)->minsz[1]; }
            float ml = 0, mt = 0, mr = 0, mb = 0;
            if (eng_kind_is(o->ekind, N_MarginContainer)) { ml = (float)theme_k(o, "margin_left", 0); mt = (float)theme_k(o, "margin_top", 0); mr = (float)theme_k(o, "margin_right", 0); mb = (float)theme_k(o, "margin_bottom", 0); }
            else if (eng_kind_is(o->ekind, N_PanelContainer)) { Obj *sb = theme_sb(o, "panel"); ml = stylebox_margin(sb, 0); mt = stylebox_margin(sb, 1); mr = stylebox_margin(sb, 2); mb = stylebox_margin(sb, 3); }
            *w += ml + mr; *h += mt + mb;
        }
        return;
    }
    if (o->fam & FAM_LABEL || o->fam & FAM_BUTTON || eng_kind_is(o->ekind, N_LineEdit)) {
        const char *t = label_text(o); char tmp[1024];
        float size = theme_fs(o);
        if (eng_kind_is(o->ekind, N_RichTextLabel)) { strip_bb(t, tmp, sizeof tmp); t = tmp; }
        int wrap = propi(o, N_autowrap_mode, 0) != 0;
        if (wrap) { *w = 0; float lw, lh; char wb[2048]; float avail = NDOF(o)->rect[2] > 0 ? NDOF(o)->rect[2] : 200; wrap_text(t, size, avail, wb, sizeof wb); ui_text_size(wb, size, &lw, &lh); *h = lh; }
        else { float lw, lh; ui_text_size(t, size, &lw, &lh); *w = lw; *h = lh; }
        if (eng_kind_is(o->ekind, N_RichTextLabel) && !propb(o, N_fit_content, 0)) { *w = 0; *h = 0; }
        if (o->fam & FAM_BUTTON) { *w += 16; *h += 8; if (eng_kind_is(o->ekind, N_CheckButton) || eng_kind_is(o->ekind, N_CheckBox)) *w += 24; if (eng_kind_is(o->ekind, N_OptionButton)) *w += 20; }
        if (eng_kind_is(o->ekind, N_LineEdit)) { *w = 100; *h = 31; if (t[0]) *w += 0; }
        return;
    }
    if (eng_kind_is(o->ekind, N_ProgressBar)) { *w = 4; *h = 27; if (propb(o, N_show_percentage, 1)) *h = 27; return; }
    if (eng_kind_is(o->ekind, N_HSlider)) { *w = 0; *h = 16; return; }
    if (eng_kind_is(o->ekind, N_HSeparator)) { *w = 0; *h = 4; return; }
    if (eng_kind_is(o->ekind, N_VSeparator)) { *w = 4; *h = 0; return; }
}
static void compute_min(Obj *o)
{
    ND *n = NDOF(o);
    float w, h; content_min(o, &w, &h);
    Var *cm = prop(o, N_custom_minimum_size);
    if (cm && cm->t == T_VEC2) { if (cm->u.v[0] > w) w = cm->u.v[0]; if (cm->u.v[1] > h) h = cm->u.v[1]; }
    n->minsz[0] = w; n->minsz[1] = h;
}

/* ---------------------------------------------------------------- placement */
static void place(Obj *o, float x, float y, float w, float h, float px, float py);
static void place_child_free(Obj *k, float pw, float ph, float pgx, float pgy)
{
    ND *c = NDOF(k);
    compute_min(k);
    float x0 = pw * c->anch[0] + c->off[0], x1 = pw * c->anch[2] + c->off[2], y0 = ph * c->anch[1] + c->off[1], y1 = ph * c->anch[3] + c->off[3];
    float w = x1 - x0, h = y1 - y0;
    if (w < c->minsz[0]) w = c->minsz[0];
    if (h < c->minsz[1]) h = c->minsz[1];
    place(k, x0, y0, w, h, pgx, pgy);
}
static void place_in_box(Obj *k, float x, float y, float w, float h, float ox, float oy, int fill_w, int fill_h, float mw, float mh, int align_w, int align_h, float gx, float gy)
{
    (void)ox; (void)oy;
    float cw = fill_w ? w : (mw < w ? mw : w), ch = fill_h ? h : (mh < h ? mh : h);
    float cx = x + (align_w == 1 ? (w - cw) / 2 : align_w == 2 ? w - cw : 0), cy = y + (align_h == 1 ? (h - ch) / 2 : align_h == 2 ? h - ch : 0);
    place(k, cx, cy, cw, ch, gx, gy);
}
static void place(Obj *o, float x, float y, float w, float h, float pgx, float pgy)
{
    ND *n = NDOF(o);
    n->rect[0] = x; n->rect[1] = y; n->rect[2] = w; n->rect[3] = h;
    n->grect[0] = pgx + x; n->grect[1] = pgy + y; n->grect[2] = w; n->grect[3] = h;
    float gx = n->grect[0], gy = n->grect[1];
    if (!(o->fam & FAM_CONTAINER)) {
        for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (k->is_node && NDOF(k)->isctl && NDOF(k)->visible) place_child_free(k, w, h, gx, gy); }
        return;
    }
    int sep = theme_k(o, "separation", 4);
    if (eng_kind_is(o->ekind, N_VBoxContainer) || eng_kind_is(o->ekind, N_HBoxContainer)) {
        int vert = eng_kind_is(o->ekind, N_VBoxContainer);
        Obj *list[128]; int nl = 0; float total = 0, stretch = 0;
        for (int i = 0; i < n->nkids && nl < 128; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); list[nl++] = k; total += vert ? NDOF(k)->minsz[1] : NDOF(k)->minsz[0]; ND *c = NDOF(k); int fl = vert ? c->size_v : c->size_h; if (fl & 2) stretch += c->stretch; }
        total += nl > 1 ? (float)sep * (nl - 1) : 0;
        float extra = (vert ? h : w) - total; if (extra < 0) extra = 0;
        int align = (int)propi(o, N_alignment, 0);
        float pos = (!stretch && align == 1) ? extra / 2 : (!stretch && align == 2) ? extra : 0;
        for (int i = 0; i < nl; i++) {
            Obj *k = list[i]; ND *c = NDOF(k);
            int fl = vert ? c->size_v : c->size_h;
            float size = vert ? c->minsz[1] : c->minsz[0];
            if ((fl & 2) && stretch > 0) size += extra * c->stretch / stretch;
            int cf = vert ? c->size_h : c->size_v;
            int fill_cross = (cf & 1) != 0, align_cross = (cf & 4) ? 1 : (cf & 8) ? 2 : 0;
            if (vert) place_in_box(k, 0, pos, w, size, 0, 0, fill_cross, (fl & 1) != 0 || (fl & 2), c->minsz[0], c->minsz[1], align_cross, 0, gx, gy);
            else place_in_box(k, pos, 0, size, h, 0, 0, (fl & 1) != 0 || (fl & 2), fill_cross, c->minsz[0], c->minsz[1], 0, align_cross, gx, gy);
            pos += size + sep;
        }
    } else if (eng_kind_is(o->ekind, N_GridContainer)) {
        int cols = (int)propi(o, N_columns, 1); if (cols < 1) cols = 1; if (cols > 32) cols = 32;
        float colw[32] = {0}, rowh[64] = {0}; Obj *list[256]; int nl = 0, rows = 0; float cstr[32] = {0}; float totalc = 0;
        for (int i = 0; i < n->nkids && nl < 256; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); list[nl++] = k; }
        for (int i = 0; i < nl; i++) { int c = i % cols, r = i / cols; if (r >= 64) break; rows = r + 1; if (NDOF(list[i])->minsz[0] > colw[c]) colw[c] = NDOF(list[i])->minsz[0]; if (NDOF(list[i])->minsz[1] > rowh[r]) rowh[r] = NDOF(list[i])->minsz[1]; if (NDOF(list[i])->size_h & 2) cstr[c] = 1; }
        for (int c = 0; c < cols; c++) { totalc += colw[c]; }
        float stre = 0; for (int c = 0; c < cols; c++) stre += cstr[c];
        float extra = w - totalc - (float)sep * (cols - 1); if (extra < 0) extra = 0;
        for (int c = 0; c < cols; c++) if (stre > 0 && cstr[c]) colw[c] += extra / stre;
        float yy = 0;
        for (int r = 0; r < rows; r++) {
            float xx = 0;
            for (int c = 0; c < cols; c++) { int i = r * cols + c; if (i >= nl) break; ND *cn = NDOF(list[i]); place_in_box(list[i], xx, yy, colw[c], rowh[r], 0, 0, (cn->size_h & 1) != 0, (cn->size_v & 1) != 0, cn->minsz[0], cn->minsz[1], 0, 0, gx, gy); xx += colw[c] + sep; }
            yy += rowh[r] + sep;
        }
    } else if (eng_kind_is(o->ekind, N_HFlowContainer)) {
        float xx = 0, yy = 0, rowh = 0;
        for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); ND *c = NDOF(k); if (xx > 0 && xx + c->minsz[0] > w) { xx = 0; yy += rowh + sep; rowh = 0; } place(k, xx, yy, c->minsz[0], c->minsz[1], gx, gy); xx += c->minsz[0] + sep; if (c->minsz[1] > rowh) rowh = c->minsz[1]; }
    } else if (eng_kind_is(o->ekind, N_ScrollContainer)) {
        for (int i = 0; i < n->nkids; i++) { Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); ND *c = NDOF(k); float cw = c->minsz[0] < w ? w : c->minsz[0], ch = c->minsz[1]; if (propb(o, N_horizontal_scroll_disabled, 0) || 1) cw = w; if (ch < h) ch = h; float maxs = ch - h; if (n->scroll[1] > maxs) n->scroll[1] = maxs > 0 ? maxs : 0; place(k, 0, -n->scroll[1], cw, ch, gx, gy); }
    } else {   /* Panel, Margin, Center */
        float ml = 0, mt = 0, mr = 0, mb = 0;
        if (eng_kind_is(o->ekind, N_MarginContainer)) { ml = (float)theme_k(o, "margin_left", 0); mt = (float)theme_k(o, "margin_top", 0); mr = (float)theme_k(o, "margin_right", 0); mb = (float)theme_k(o, "margin_bottom", 0); }
        else if (eng_kind_is(o->ekind, N_PanelContainer)) { Obj *sb = theme_sb(o, "panel"); ml = stylebox_margin(sb, 0); mt = stylebox_margin(sb, 1); mr = stylebox_margin(sb, 2); mb = stylebox_margin(sb, 3); }
        for (int i = 0; i < n->nkids; i++) {
            Obj *k = n->kids[i]; if (!is_visible_ctl(k)) continue; compute_min(k); ND *c = NDOF(k);
            if (eng_kind_is(o->ekind, N_CenterContainer)) place(k, (w - c->minsz[0]) / 2, (h - c->minsz[1]) / 2, c->minsz[0], c->minsz[1], gx, gy);
            else place_in_box(k, ml, mt, w - ml - mr, h - mt - mb, 0, 0, 1, 1, c->minsz[0], c->minsz[1], 0, 0, gx, gy);
        }
    }
}
static void collect_tops(Obj *o, int layer)
{
    ND *n = NDOF(o);
    if (!n->visible) return;
    int lay = layer;
    if (o->fam & FAM_CANVAS_LAYER) lay = n->layer;
    if (n->isctl && (!n->parent || !NDOF(n->parent)->isctl)) { if (ntops < 64) { tops[ntops] = o; tops_layer[ntops++] = lay; } return; }
    for (int i = 0; i < n->nkids; i++) collect_tops(n->kids[i], lay);
}
void ui_layout_all(void)
{
    ntops = 0;
    collect_tops(nd_root(), 0);
    for (int i = 0; i < ntops; i++) for (int j = i + 1; j < ntops; j++) if (tops_layer[j] < tops_layer[i]) { Obj *t = tops[i]; tops[i] = tops[j]; tops[j] = t; int l = tops_layer[i]; tops_layer[i] = tops_layer[j]; tops_layer[j] = l; }
    for (int i = 0; i < ntops; i++) place_child_free(tops[i], (float)eng_ui_w, (float)eng_ui_h, 0, 0);
}
void ui_get_rect(Obj *o, float *r)
{
    ND *n = NDOF(o);
    float pw = eng_ui_w, ph = eng_ui_h;
    if (n->parent && NDOF(n->parent)->isctl) { pw = NDOF(n->parent)->rect[2]; ph = NDOF(n->parent)->rect[3]; }
    if (n->rect[2] == 0 && n->rect[3] == 0) { compute_min(o); float x0 = pw * n->anch[0] + n->off[0], x1 = pw * n->anch[2] + n->off[2], y0 = ph * n->anch[1] + n->off[1], y1 = ph * n->anch[3] + n->off[3]; r[0] = x0; r[1] = y0; r[2] = x1 - x0 > n->minsz[0] ? x1 - x0 : n->minsz[0]; r[3] = y1 - y0 > n->minsz[1] ? y1 - y0 : n->minsz[1]; return; }
    memcpy(r, n->rect, 16);
}
void ui_set_pos(Obj *o, float x, float y)
{
    ND *n = NDOF(o); float r[4]; ui_get_rect(o, r);
    float pw = eng_ui_w, ph = eng_ui_h;
    if (n->parent && NDOF(n->parent)->isctl) { pw = NDOF(n->parent)->rect[2]; ph = NDOF(n->parent)->rect[3]; }
    float w = r[2], h = r[3];
    n->off[0] = x - pw * n->anch[0]; n->off[2] = x + w - pw * n->anch[2]; n->off[1] = y - ph * n->anch[1]; n->off[3] = y + h - ph * n->anch[3];
    n->rect[0] = x; n->rect[1] = y;
}
void ui_set_size(Obj *o, float w, float h)
{
    ND *n = NDOF(o); float r[4]; ui_get_rect(o, r);
    float pw = eng_ui_w, ph = eng_ui_h;
    if (n->parent && NDOF(n->parent)->isctl) { pw = NDOF(n->parent)->rect[2]; ph = NDOF(n->parent)->rect[3]; }
    n->off[2] = r[0] + w - pw * n->anch[2]; n->off[3] = r[1] + h - ph * n->anch[3];
    n->rect[2] = w; n->rect[3] = h;
}
void ui_preset(Obj *o, int p, int mode)
{
    ND *n = NDOF(o);
    static const float A[16][4] = { {0,0,0,0}, {1,0,1,0}, {0,1,0,1}, {1,1,1,1}, {0,.5f,0,.5f}, {.5f,0,.5f,0}, {1,.5f,1,.5f}, {.5f,1,.5f,1}, {.5f,.5f,.5f,.5f},
                                    {0,0,0,1}, {0,0,1,0}, {1,0,1,1}, {0,1,1,1}, {.5f,0,.5f,1}, {0,.5f,1,.5f}, {0,0,1,1} };
    if (p < 0 || p > 15) return;
    float r[4]; ui_get_rect(o, r);
    float pw = eng_ui_w, ph = eng_ui_h;
    if (n->parent && NDOF(n->parent)->isctl) { pw = NDOF(n->parent)->rect[2]; ph = NDOF(n->parent)->rect[3]; }
    compute_min(o);
    memcpy(n->anch, A[p], 16);
    if (mode == 0) return;   /* anchors only */
    float w = r[2] > n->minsz[0] ? r[2] : n->minsz[0], h = r[3] > n->minsz[1] ? r[3] : n->minsz[1];
    if (p == 15 || mode == 2) { n->off[0] = n->off[1] = n->off[2] = n->off[3] = 0; if (p != 15) {} return; }
    /* offsets that keep the current size at the anchor point */
    float ax = pw * (n->anch[0] + n->anch[2]) / 2, ay = ph * (n->anch[1] + n->anch[3]) / 2;
    n->off[0] = (n->anch[0] == n->anch[2]) ? (n->anch[0] == 0 ? 0 : n->anch[0] == 1 ? -w : -w / 2) : 0;
    n->off[2] = (n->anch[0] == n->anch[2]) ? n->off[0] + w : 0;
    n->off[1] = (n->anch[1] == n->anch[3]) ? (n->anch[1] == 0 ? 0 : n->anch[1] == 1 ? -h : -h / 2) : 0;
    n->off[3] = (n->anch[1] == n->anch[3]) ? n->off[1] + h : 0;
    (void)ax; (void)ay;
}
static Obj *focused;
void ui_focus(Obj *o) { if (focused && focused->is_node) NDOF(focused)->focus = 0; focused = o; NDOF(o)->focus = 1; }

/* ---------------------------------------------------------------- drawing */
static Obj *pressed_btn; static Obj *hover_btn; static Obj *drag_slider;
static void draw_stylebox(Obj *sb, float x, float y, float w, float h, float mod, unsigned dflt_rgb, int dflt_a)
{
    unsigned rgb = dflt_rgb; int a = dflt_a;
    if (sb) { Var bg = propv(sb, N_bg_color); if (bg.t == T_COLOR) { rgb = rgb_of(bg); a = alpha_of(bg, mod); } else a = 0; if (!(bg.t == T_COLOR)) { rgb = 0x333333; a = (int)(0.6f * 255 * mod); } }
    else a = (int)(a * mod);
    fill(x, y, w, h, rgb, a);
    if (sb) {
        float bl = (float)propf(sb, N_border_width_left, 0), bt = (float)propf(sb, N_border_width_top, 0), br = (float)propf(sb, N_border_width_right, 0), bb = (float)propf(sb, N_border_width_bottom, 0);
        float bwa = (float)propf(sb, N_border_width_all, 0); if (bwa > 0) bl = bt = br = bb = bwa;
        Var bc = propv(sb, N_border_color);
        if ((bl || bt || br || bb) && bc.t == T_COLOR) { unsigned c = rgb_of(bc); int ba = alpha_of(bc, mod); fill(x, y, w, bt, c, ba); fill(x, y + h - bb, w, bb, c, ba); fill(x, y, bl, h, c, ba); fill(x + w - br, y, br, h, c, ba); }
    }
}
static void blit_texture(Obj *tex, float x, float y, float w, float h, float mod)
{
    u32 *rgba = tex->nat; int tw = (int)propi(tex, N_width, 0), th = (int)propi(tex, N_height, 0);
    if (!rgba || tw <= 0 || th <= 0) return;
    int x0 = (int)(x * S), y0 = (int)(y * S), x1 = (int)((x + w) * S), y1 = (int)((y + h) * S);
    for (int yy = y0 < cy0 ? cy0 : y0; yy < y1 && yy < cy1; yy++) {
        u32 *line = cv->pixels + yy * cv->width;
        for (int xx = x0 < cx0 ? cx0 : x0; xx < x1 && xx < cx1; xx++) {
            u32 s = rgba[((yy - y0) * th / (y1 - y0 ? y1 - y0 : 1)) * tw + (xx - x0) * tw / (x1 - x0 ? x1 - x0 : 1)];
            int a = (int)((s >> 24) * mod); if (a <= 0) continue;
            u32 d = line[xx]; u32 rb = (((s & 0xff00ff) * a + (d & 0xff00ff) * (255 - a)) >> 8) & 0xff00ff, g = (((s & 0x00ff00) * a + (d & 0x00ff00) * (255 - a)) >> 8) & 0x00ff00;
            line[xx] = rb | g;
        }
    }
}
static void draw_ctl(Obj *o, float mod);
static void draw_text_in(Obj *o, const char *text, float x, float y, float w, float h, unsigned rgb, int alpha, int halign, int valign, int wrap)
{
    float size = theme_fs(o); char wb[2048];
    if (wrap) { wrap_text(text, size, w, wb, sizeof wb); text = wb; }
    float tw, th; ui_text_size(text, size, &tw, &th);
    float tx = x + (halign == 1 ? (w - tw) / 2 : halign == 2 ? w - tw : 0), ty = y + (valign == 1 ? (h - th) / 2 : valign == 2 ? h - th : 0);
    if (halign == 1 || halign == 2) {   /* per line alignment for multi line text */
        const char *p = text; float yy = ty;
        while (*p) { const char *e = p; while (*e && *e != '\n') e++; char ln[512]; u32 l = (u32)(e - p); if (l > 511) l = 511; memcpy(ln, p, l); ln[l] = 0; float lw = text_w(ln, size); ui_draw_text(cv, x + (halign == 1 ? (w - lw) / 2 : w - lw), yy, ln, size, rgb, alpha); yy += 16 * size / 16.f; p = *e ? e + 1 : e; }
        return;
    }
    ui_draw_text(cv, tx, ty, text, size, rgb, alpha);
}
static void draw_ctl(Obj *o, float mod)
{
    ND *n = NDOF(o);
    if (!n->visible) return;
    Var mv = propv(o, N_modulate); if (mv.t == T_COLOR) mod *= mv.u.v[3];
    Var smv = propv(o, N_self_modulate); float smod = smv.t == T_COLOR ? mod * smv.u.v[3] : mod;
    float x = n->grect[0], y = n->grect[1], w = n->grect[2], h = n->grect[3];
    int old[4] = { cx0, cy0, cx1, cy1 };
    int clipping = n->clip || eng_kind_is(o->ekind, N_ScrollContainer);
    if (clipping) { if ((int)(x * S) > cx0) cx0 = (int)(x * S); if ((int)(y * S) > cy0) cy0 = (int)(y * S); if ((int)((x + w) * S) < cx1) cx1 = (int)((x + w) * S); if ((int)((y + h) * S) < cy1) cy1 = (int)((y + h) * S); }
    u32 k = (u32)o->ekind;
    if (eng_kind_is(k, N_ColorRect)) { Var c = propv(o, N_color); if (c.t != T_COLOR) c = v_color(1, 1, 1, 1); fill(x, y, w, h, rgb_of(c), alpha_of(c, smod)); }
    else if (eng_kind_is(k, N_Panel) || eng_kind_is(k, N_PanelContainer)) { Obj *sb = theme_sb(o, "panel"); draw_stylebox(sb, x, y, w, h, smod, 0x1a1a1a, 150); }
    else if (o->fam & FAM_BUTTON) {
        int pressed = pressed_btn == o, hover = hover_btn == o, tog = propb(o, N_button_pressed, 0), dis = propb(o, N_disabled, 0);
        const char *state = dis ? "disabled" : (pressed || tog) ? "pressed" : hover ? "hover" : "normal";
        Obj *sb = theme_sb(o, state); if (!sb && (pressed || tog || hover)) sb = theme_sb(o, "normal");
        unsigned bg = dis ? 0x2a2c30 : (pressed || tog) ? 0x262a30 : hover ? 0x4a5058 : 0x3a3f46;
        if (!propb(o, N_flat, 0) || pressed || hover) { draw_stylebox(sb && !prop(sb, N_bg_color) ? NULL : sb, x, y, w, h, smod, bg, 255); fill(x, y, w, 1, 0x6a717a, (int)(255 * smod)); fill(x, y + h - 1, w, 1, 0x1c1e22, (int)(255 * smod)); }
        Var fc = theme_c(o, "font_color", v_color(0.88f, 0.88f, 0.88f, 1)); if (hover) fc = theme_c(o, "font_hover_color", fc); if (dis) fc = v_color(0.5f, 0.5f, 0.5f, 1);
        float bx = x;
        if (eng_kind_is(k, N_CheckButton) || eng_kind_is(k, N_CheckBox)) { fill(x + 6, y + h / 2 - 8, 16, 16, 0x202428, 255); if (tog) fill(x + 9, y + h / 2 - 5, 10, 10, 0x4fc3f7, 255); bx = x + 24; }
        if (eng_kind_is(k, N_OptionButton)) { fill(x + w - 18, y + h / 2 - 2, 8, 2, 0xdddddd, 255); }
        draw_text_in(o, label_text(o), bx, y, w - (bx - x), h, rgb_of(fc), alpha_of(fc, smod), eng_kind_is(k, N_CheckButton) || eng_kind_is(k, N_CheckBox) ? 0 : (int)propi(o, N_alignment, 1), 1, 0);
    }
    else if (o->fam & FAM_LABEL) {
        const char *t = label_text(o); char tmp[2048];
        if (eng_kind_is(k, N_RichTextLabel)) { strip_bb(t, tmp, sizeof tmp); t = tmp; }
        Var fc = theme_c(o, "font_color", v_color(1, 1, 1, 1));
        Var oc = theme_c(o, "font_outline_color", v_color(0, 0, 0, 0)); int outl = theme_k(o, "outline_size", 0);
        int wrap = propi(o, N_autowrap_mode, 0) != 0 || eng_kind_is(k, N_RichTextLabel);
        Var ssc = theme_c(o, "font_shadow_color", v_color(0, 0, 0, 0));
        int halign = (int)propi(o, N_horizontal_alignment, 0), valign = (int)propi(o, N_vertical_alignment, 0);
        if (ssc.u.v[3] > 0) draw_text_in(o, t, x + (float)theme_k(o, "shadow_offset_x", 1), y + (float)theme_k(o, "shadow_offset_y", 1), w, h, rgb_of(ssc), alpha_of(ssc, smod), halign, valign, wrap);
        if (outl > 0 && oc.u.v[3] > 0) for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) if (dx || dy) draw_text_in(o, t, x + dx, y + dy, w, h, rgb_of(oc), alpha_of(oc, smod), halign, valign, wrap);
        draw_text_in(o, t, x, y, w, h, rgb_of(fc), alpha_of(fc, smod), halign, valign, wrap);
    }
    else if (eng_kind_is(k, N_ProgressBar)) {
        double mn = propf(o, N_min_value, 0), mx = propf(o, N_max_value, 100), v = propf(o, N_value, 0);
        float f = mx > mn ? (float)((v - mn) / (mx - mn)) : 0; if (f < 0) f = 0; if (f > 1) f = 1;
        Obj *bg = theme_sb(o, "background"), *fg = theme_sb(o, "fill");
        draw_stylebox(bg, x, y, w, h, smod, 0x222428, 255);
        draw_stylebox(fg, x, y, w * f, h, smod, 0x4fc3f7, 255);
        if (propb(o, N_show_percentage, 1)) { char b[16]; gd_snprintf(b, sizeof b, "%d%%", (int)(f * 100 + 0.5f)); draw_text_in(o, b, x, y, w, h, 0xffffff, 255, 1, 1, 0); }
    }
    else if (eng_kind_is(k, N_HSlider)) {
        double mn = propf(o, N_min_value, 0), mx = propf(o, N_max_value, 100), v = propf(o, N_value, 0);
        float f = mx > mn ? (float)((v - mn) / (mx - mn)) : 0; if (f < 0) f = 0; if (f > 1) f = 1;
        fill(x, y + h / 2 - 2, w, 4, 0x2a2d32, 255); fill(x, y + h / 2 - 2, w * f, 4, 0x4fc3f7, 255); fill(x + w * f - 5, y + h / 2 - 8, 10, 16, 0xdddddd, 255);
    }
    else if (eng_kind_is(k, N_LineEdit)) {
        fill(x, y, w, h, 0x15171a, 255); fill(x, y, w, 1, 0x4a4f56, 255); fill(x, y + h - 1, w, 1, 0x4a4f56, 255);
        const char *t = label_text(o); int empty = !t[0];
        if (empty) t = props(o, N_placeholder_text, "");
        draw_text_in(o, t, x + 6, y, w - 12, h, empty ? 0x777777 : 0xeeeeee, 255, 0, 1, 0);
        if (n->focus && (plat_millis() / 500) % 2 == 0) { float tw = empty ? 0 : text_w(label_text(o), theme_fs(o)); fill(x + 6 + tw, y + 5, 2, h - 10, 0xffffff, 255); }
    }
    else if (eng_kind_is(k, N_HSeparator)) fill(x, y + h / 2, w, 1, 0x5a5f66, (int)(255 * smod));
    else if (eng_kind_is(k, N_VSeparator)) fill(x + w / 2, y, 1, h, 0x5a5f66, (int)(255 * smod));
    else if (eng_kind_is(k, N_TextureRect)) { Var t = propv(o, N_texture); if (t.t == T_OBJ) blit_texture(t.u.p, x, y, w, h, smod); }
    for (int i = 0; i < n->nkids; i++) { Obj *c = n->kids[i]; if (c->is_node && NDOF(c)->isctl) draw_ctl(c, mod); }
    clip_set(old[0], old[1], old[2], old[3]);
}
void ui_draw_all(void *canvas)
{
    cv = canvas;
    S = (float)cv->width / (float)eng_ui_w;
    clip_set(0, 0, cv->width, cv->height);
    for (int i = 0; i < ntops; i++) draw_ctl(tops[i], 1.f);
}

/* ---------------------------------------------------------------- input */
static Obj *hit_test(Obj *o, int x, int y, int *consumed)
{
    ND *n = NDOF(o);
    if (!n->visible) return NULL;
    int inside = x >= n->grect[0] && y >= n->grect[1] && x < n->grect[0] + n->grect[2] && y < n->grect[1] + n->grect[3];
    int clipped = n->clip || eng_kind_is(o->ekind, N_ScrollContainer);
    if (clipped && !inside) return NULL;
    for (int i = n->nkids - 1; i >= 0; i--) { Obj *c = n->kids[i]; if (c->is_node && NDOF(c)->isctl) { Obj *h = hit_test(c, x, y, consumed); if (h) return h; } }
    if (inside && filter_of(o) != 2) { *consumed = filter_of(o) == 0; return o; }
    return NULL;
}
static void slider_set(Obj *o, int x)
{
    ND *n = NDOF(o); double mn = propf(o, N_min_value, 0), mx = propf(o, N_max_value, 100), step = propf(o, N_step, 0);
    float f = (x - n->grect[0]) / (n->grect[2] ? n->grect[2] : 1); if (f < 0) f = 0; if (f > 1) f = 1;
    double v = mn + (mx - mn) * f; if (step > 0) v = floor(v / step + 0.5) * step;
    if (v != propf(o, N_value, 0)) { prop_set(o, N_value, v_float(v)); Var ov = v_obj(o), a = v_float(v); gd_emit(ov, N_value_changed, &a, 1); v_drop(&ov); }
}
int ui_mouse(int x, int y, int button, int pressed)
{
    int consumed = 0, took = 0;
    Obj *hit = NULL;
    for (int i = ntops - 1; i >= 0 && !hit; i--) hit = hit_test(tops[i], x, y, &consumed);
    if (button == 0) {   /* motion */
        hover_btn = hit && (hit->fam & FAM_BUTTON) ? hit : NULL;
        if (drag_slider) slider_set(drag_slider, x);
        return consumed;
    }
    if (button == 1 && pressed) {
        Obj *b = hit;
        while (b && !(b->fam & FAM_BUTTON) && !eng_kind_is(b->ekind, N_HSlider) && !eng_kind_is(b->ekind, N_LineEdit)) { b = NDOF(b)->parent && NDOF(NDOF(b)->parent)->isctl ? NDOF(b)->parent : NULL; }
        if (b && (b->fam & FAM_BUTTON) && !propb(b, N_disabled, 0)) { pressed_btn = b; took = 1; }
        else if (b && eng_kind_is(b->ekind, N_HSlider)) { drag_slider = b; slider_set(b, x); took = 1; }
        else if (b && eng_kind_is(b->ekind, N_LineEdit)) { ui_focus(b); took = 1; }
        return took || consumed;
    }
    if (button == 1 && !pressed) {
        drag_slider = NULL;
        if (pressed_btn) {
            Obj *b = pressed_btn; pressed_btn = NULL;
            Obj *h = hit; while (h && h != b) h = NDOF(h)->parent && NDOF(NDOF(h)->parent)->isctl ? NDOF(h)->parent : NULL;
            if (h == b) {
                Var ov = v_obj(b);
                if (propb(b, N_toggle_mode, 0) || eng_kind_is(b->ekind, N_CheckButton) || eng_kind_is(b->ekind, N_CheckBox)) { int nv = !propb(b, N_button_pressed, 0); prop_set(b, N_button_pressed, v_bool(nv)); Var a = v_bool(nv); gd_emit(ov, N_toggled, &a, 1); }
                if (eng_kind_is(b->ekind, N_OptionButton)) {
                    Arr *items = prop(b, N_items) ? prop(b, N_items)->u.p : NULL;
                    if (items && items->n) { i64 s = (propi(b, N_selected, 0) + 1) % (i64)items->n; prop_set(b, N_selected, v_int(s)); prop_set(b, N_text, items->a[s]); Var a = v_int(s); gd_emit(ov, N_item_selected, &a, 1); }
                }
                gd_emit(ov, N_pressed, NULL, 0);
                v_drop(&ov);
            }
            return 1;
        }
        return consumed;
    }
    if ((button == 4 || button == 5) && pressed) {
        for (Obj *c = hit; c; c = NDOF(c)->parent && NDOF(NDOF(c)->parent)->isctl ? NDOF(c)->parent : NULL) {
            if (eng_kind_is(c->ekind, N_ScrollContainer)) { ND *n = NDOF(c); n->scroll[1] += button == 4 ? -48 : 48; if (n->scroll[1] < 0) n->scroll[1] = 0; return 1; }
        }
    }
    return consumed;
}
void ui_key(int key, int pressed, int unicode)
{
    if (!pressed) return;
    if (focused && focused->is_node && NDOF(focused)->focus && eng_kind_is(focused->ekind, N_LineEdit)) {
        Var cur = v_str(props(focused, N_text, ""));
        Str *s = cur.u.p;
        if (key == 4194308) { u32 l = s->len; while (l > 0 && ((u8)s->s[l - 1] & 0xc0) == 0x80) l--; if (l > 0) l--; Var nv = v_strn(s->s, l); prop_set(focused, N_text, nv); v_drop(&nv); Var ov = v_obj(focused), a = v_dup(nv); (void)a; gd_emit(ov, N_text_changed, NULL, 0); v_drop(&ov); }
        else if (key == 4194309 || key == 4194310) { Var ov = v_obj(focused); Var a = v_dup(cur); gd_emit(ov, N_text_submitted, &a, 1); v_drop(&ov); v_drop(&a); }
        else if (unicode >= 32 && unicode < 0x110000) { char b[4]; unsigned l = utf8_encode((unsigned)unicode, b); Var add = v_strn(b, l); Var nv = bi_str_cat(cur, add); prop_set(focused, N_text, nv); v_drop(&nv); v_drop(&add); Var ov = v_obj(focused); gd_emit(ov, N_text_changed, NULL, 0); v_drop(&ov); }
        v_drop(&cur);
    } else if (focused && focused->is_node && NDOF(focused)->focus && (focused->fam & FAM_BUTTON) && (key == 32 || key == 4194309)) {
        Var ov = v_obj(focused); gd_emit(ov, N_pressed, NULL, 0); v_drop(&ov);
    }
}
