/* Gouse Web: JPEG images (ITU T.81): baseline and progressive Huffman, 1 or 3 components, any
 * sampling, restart intervals. Coefficients are collected first, then dequantized, transformed
 * and upsampled (nearest neighbour). */
#ifdef WEB_H_STUB
#else
#include "web.h"
#endif

static const unsigned char zigzag[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
typedef struct { unsigned char bits[17], values[256]; int mincode[17], maxcode[18], valptr[17]; int ready; } Huff;
typedef struct { int id, h, v, tq, td, ta, blocks_w, blocks_h, stride; short *coef; int pred; } Comp;
typedef struct {
    const unsigned char *d; int len, pos;
    unsigned int bitbuf; int bitcnt; int eobrun, marker;
    unsigned short quant[4][64];
    Huff dc[4], ac[4];
    Comp comp[3]; int ncomp, width, height, hmax, vmax, mcux, mcuy, progressive, restart;
} J;

static void huff_build(Huff *h)
{
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        h->valptr[l] = k; h->mincode[l] = code;
        code += h->bits[l]; k += h->bits[l];
        h->maxcode[l] = h->bits[l] ? code - 1 : -1;
        code <<= 1;
    }
    h->maxcode[17] = 0x7fffffff;
    h->ready = 1;
}
static int get_bit(J *j)
{
    if (!j->bitcnt) {
        int b = 0;
        if (j->pos < j->len && !j->marker) {
            b = j->d[j->pos++];
            if (b == 0xff) {
                int n = j->pos < j->len ? j->d[j->pos] : 0;
                if (n == 0) j->pos++;
                else { j->marker = n; b = 0; j->pos--; }
            }
        }
        j->bitbuf = (unsigned int)b; j->bitcnt = 8;
    }
    j->bitcnt--;
    return (int)(j->bitbuf >> j->bitcnt) & 1;
}
static int get_bits(J *j, int n) { int v = 0; while (n--) v = v << 1 | get_bit(j); return v; }
static int receive_extend(J *j, int s) { if (!s) return 0; int v = get_bits(j, s); return v < (1 << (s - 1)) ? v - (1 << s) + 1 : v; }
static int decode_huff(J *j, const Huff *h)
{
    int code = 0;
    for (int l = 1; l <= 16; l++) {
        code = code << 1 | get_bit(j);
        if (h->maxcode[l] >= 0 && code <= h->maxcode[l] && code >= h->mincode[l]) return h->values[h->valptr[l] + code - h->mincode[l]];
    }
    return 0;
}
static void reset_decoder(J *j) { j->bitcnt = 0; j->eobrun = 0; j->marker = 0; for (int i = 0; i < j->ncomp; i++) j->comp[i].pred = 0; }

static void decode_block(J *j, Comp *c, short *blk, int ss, int se, int ah, int al)
{
    if (!j->progressive) {
        int t = decode_huff(j, &j->dc[c->td]);
        c->pred += receive_extend(j, t);
        blk[0] = (short)c->pred;
        for (int k = 1; k < 64;) {
            int rs = decode_huff(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15;
            if (!s) { if (r != 15) break; k += 16; continue; }
            k += r;
            if (k > 63) break;
            blk[zigzag[k++]] = (short)receive_extend(j, s);
        }
        return;
    }
    if (ss == 0) {
        if (ah == 0) { int t = decode_huff(j, &j->dc[c->td]); c->pred += receive_extend(j, t); blk[0] = (short)(c->pred * (1 << al)); }
        else if (get_bit(j)) blk[0] |= (short)(1 << al);
        return;
    }
    if (ah == 0) {   /* AC first pass */
        if (j->eobrun > 0) { j->eobrun--; return; }
        for (int k = ss; k <= se;) {
            int rs = decode_huff(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15;
            if (!s) {
                if (r < 15) { j->eobrun = (1 << r) - 1; if (r) j->eobrun += get_bits(j, r); break; }
                k += 16; continue;
            }
            k += r;
            if (k > 63) break;
            blk[zigzag[k++]] = (short)(receive_extend(j, s) * (1 << al));
        }
        return;
    }
    /* AC refinement */
    int p1 = 1 << al, m1 = -1 * (1 << al), k = ss;
    if (j->eobrun <= 0) {
        for (; k <= se; k++) {
            int rs = decode_huff(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15, val = 0;
            if (!s) {
                if (r < 15) { j->eobrun = (1 << r); if (r) j->eobrun += get_bits(j, r); break; }
            } else val = get_bit(j) ? p1 : m1;
            while (k <= se) {
                short *cf = &blk[zigzag[k]];
                if (*cf) { if (get_bit(j) && (*cf & p1) == 0) *cf = (short)(*cf >= 0 ? *cf + p1 : *cf + m1); }
                else { if (r == 0) break; r--; }
                k++;
            }
            if (val && k <= se) blk[zigzag[k]] = (short)val;
        }
    }
    if (j->eobrun > 0) {
        for (; k <= se; k++) { short *cf = &blk[zigzag[k]]; if (*cf && get_bit(j) && (*cf & p1) == 0) *cf = (short)(*cf >= 0 ? *cf + p1 : *cf + m1); }
        j->eobrun--;
    }
}

static int decode_scan(J *j, int *cs, int ns, int ss, int se, int ah, int al)
{
    reset_decoder(j);
    int count = 0;
    if (ns == 1) {
        Comp *c = &j->comp[cs[0]];
        int bw = (j->width * c->h / j->hmax + 7) / 8, bh = (j->height * c->v / j->vmax + 7) / 8;
        for (int by = 0; by < bh; by++) for (int bx = 0; bx < bw; bx++) {
            if (j->restart && count && count % j->restart == 0) {
                j->bitcnt = 0;
                if (j->marker >= 0xd0 && j->marker <= 0xd7) { j->pos += 2; j->marker = 0; } else if (j->pos + 1 < j->len && j->d[j->pos] == 0xff && j->d[j->pos + 1] >= 0xd0 && j->d[j->pos + 1] <= 0xd7) j->pos += 2;
                reset_decoder(j);
            }
            decode_block(j, c, c->coef + ((by * c->blocks_w) + bx) * 64, ss, se, ah, al);
            count++;
        }
    } else {
        for (int my = 0; my < j->mcuy; my++) for (int mx = 0; mx < j->mcux; mx++) {
            if (j->restart && count && count % j->restart == 0) {
                j->bitcnt = 0;
                if (j->marker >= 0xd0 && j->marker <= 0xd7) { j->pos += 2; j->marker = 0; } else if (j->pos + 1 < j->len && j->d[j->pos] == 0xff && j->d[j->pos + 1] >= 0xd0 && j->d[j->pos + 1] <= 0xd7) j->pos += 2;
                reset_decoder(j);
            }
            for (int i = 0; i < ns; i++) {
                Comp *c = &j->comp[cs[i]];
                for (int v = 0; v < c->v; v++) for (int h = 0; h < c->h; h++)
                    decode_block(j, c, c->coef + ((my * c->v + v) * c->blocks_w + mx * c->h + h) * 64, ss, se, ah, al);
            }
            count++;
        }
    }
    /* skip to the next marker */
    j->bitcnt = 0;
    while (j->pos + 1 < j->len && !(j->d[j->pos] == 0xff && j->d[j->pos + 1] != 0 && !(j->d[j->pos + 1] >= 0xd0 && j->d[j->pos + 1] <= 0xd7))) j->pos++;
    return 0;
}

static float cos_table[8][8];
static int cos_ready;
static void idct_block(const short *in, const unsigned short *q, unsigned char *out, int stride)
{
    float tmp[64], blk[64];
    for (int i = 0; i < 64; i++) blk[i] = (float)in[i] * q[i];
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {   /* rows */
        float s = 0;
        for (int u = 0; u < 8; u++) s += (u ? 1.0f : 0.70710678f) * blk[y * 8 + u] * cos_table[x][u];
        tmp[y * 8 + x] = s * 0.5f;
    }
    for (int x = 0; x < 8; x++) for (int y = 0; y < 8; y++) {   /* columns */
        float s = 0;
        for (int v = 0; v < 8; v++) s += (v ? 1.0f : 0.70710678f) * tmp[v * 8 + x] * cos_table[y][v];
        int p = (int)(s * 0.5f + 128.5f);
        out[y * stride + x] = (unsigned char)(p < 0 ? 0 : p > 255 ? 255 : p);
    }
}
static int be16(const unsigned char *p) { return p[0] << 8 | p[1]; }

WImage *web_jpeg(const unsigned char *data, int length)
{
    if (length < 4 || data[0] != 0xff || data[1] != 0xd8) return 0;
    if (!cos_ready) {
        for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) {
            /* cos((2x+1) u pi / 16) from a short series: no libm in the engine */
            float a = (2 * x + 1) * u * 0.19634954f, r = a;
            while (r > 3.14159265f) r -= 6.2831853f;
            float r2 = r * r;
            cos_table[x][u] = 1 - r2 / 2 + r2 * r2 / 24 - r2 * r2 * r2 / 720 + r2 * r2 * r2 * r2 / 40320 - r2 * r2 * r2 * r2 * r2 / 3628800;
        }
        cos_ready = 1;
    }
    J *j = web_alloc(sizeof(J));
    if (!j) return 0;
    j->d = data; j->len = length; j->pos = 2;
    int have_frame = 0;
    while (j->pos + 3 < length) {
        if (data[j->pos] != 0xff) { j->pos++; continue; }
        int m = data[j->pos + 1];
        if (m == 0xff || m == 0 || m == 0x01 || (m >= 0xd0 && m <= 0xd8)) { j->pos += (m == 0xff) ? 1 : 2; continue; }
        if (m == 0xd9) break;
        int len = be16(data + j->pos + 2);
        const unsigned char *p = data + j->pos + 4;
        const unsigned char *end = data + j->pos + 2 + len;
        if (end > data + length) break;
        if (m == 0xdb) {
            while (p < end) {
                int pq = *p >> 4, tq = *p & 3; p++;
                for (int i = 0; i < 64 && p < end; i++) { j->quant[tq][zigzag[i]] = (unsigned short)(pq ? be16(p) : *p); p += pq ? 2 : 1; }
            }
        } else if (m == 0xc4) {
            while (p + 17 <= end) {
                int tc = *p >> 4, th = *p & 3; p++;
                Huff *h = tc ? &j->ac[th] : &j->dc[th];
                int total = 0;
                for (int i = 1; i <= 16; i++) { h->bits[i] = *p++; total += h->bits[i]; }
                for (int i = 0; i < total && i < 256 && p < end; i++) h->values[i] = *p++;
                huff_build(h);
            }
        } else if (m == 0xc0 || m == 0xc1 || m == 0xc2) {
            j->progressive = m == 0xc2;
            j->height = be16(p + 1); j->width = be16(p + 3); j->ncomp = p[5];
            if (j->ncomp != 1 && j->ncomp != 3) return 0;
            if (j->width <= 0 || j->height <= 0 || j->width > 4096 || j->height > 4096) return 0;
            for (int i = 0; i < j->ncomp; i++) { Comp *c = &j->comp[i]; c->id = p[6 + i * 3]; c->h = p[7 + i * 3] >> 4; c->v = p[7 + i * 3] & 15; c->tq = p[8 + i * 3]; if (!c->h || !c->v) return 0; if (c->h > j->hmax) j->hmax = c->h; if (c->v > j->vmax) j->vmax = c->v; }
            j->mcux = (j->width + 8 * j->hmax - 1) / (8 * j->hmax); j->mcuy = (j->height + 8 * j->vmax - 1) / (8 * j->vmax);
            for (int i = 0; i < j->ncomp; i++) {
                Comp *c = &j->comp[i];
                c->blocks_w = j->mcux * c->h; c->blocks_h = j->mcuy * c->v;
                c->coef = web_alloc_big((unsigned int)c->blocks_w * c->blocks_h * 64 * 2);
                if (!c->coef) return 0;
            }
            have_frame = 1;
        } else if (m == 0xc3 || (m >= 0xc5 && m <= 0xcf && m != 0xc8 && m != 0xcc)) return 0;   /* lossless, arithmetic: not supported */
        else if (m == 0xdd) j->restart = be16(p);
        else if (m == 0xda && have_frame) {
            int ns = p[0], cs[3];
            if (ns < 1 || ns > 3) return 0;
            for (int i = 0; i < ns; i++) {
                int cid = p[1 + i * 2], tt = p[2 + i * 2], k;
                for (k = 0; k < j->ncomp; k++) if (j->comp[k].id == cid) break;
                if (k == j->ncomp) return 0;
                cs[i] = k; j->comp[k].td = tt >> 4; j->comp[k].ta = tt & 15;
            }
            int ss = p[1 + ns * 2], se = p[2 + ns * 2], ahl = p[3 + ns * 2];
            if (!j->progressive) { ss = 0; se = 63; }
            j->pos = (int)(end - data);
            decode_scan(j, cs, ns, ss, se, ahl >> 4, ahl & 15);
            continue;
        }
        j->pos = (int)(end - data);
    }
    if (!have_frame) return 0;
    /* inverse transform every block into component planes */
    unsigned char *plane[3];
    for (int i = 0; i < j->ncomp; i++) {
        Comp *c = &j->comp[i];
        c->stride = c->blocks_w * 8;
        plane[i] = web_alloc_big((unsigned int)c->stride * c->blocks_h * 8);
        if (!plane[i]) return 0;
        for (int by = 0; by < c->blocks_h; by++) for (int bx = 0; bx < c->blocks_w; bx++)
            idct_block(c->coef + (by * c->blocks_w + bx) * 64, j->quant[c->tq & 3], plane[i] + by * 8 * c->stride + bx * 8, c->stride);
    }
    WImage *img = web_alloc(sizeof(WImage));
    if (!img) return 0;
    img->width = j->width; img->height = j->height;
    img->pixels = web_alloc_big((unsigned int)j->width * j->height * 4);
    if (!img->pixels) return 0;
    for (int y = 0; y < j->height; y++) for (int x = 0; x < j->width; x++) {
        int v[3];
        for (int i = 0; i < j->ncomp; i++) { Comp *c = &j->comp[i]; v[i] = plane[i][(y * c->v / j->vmax) * c->stride + (x * c->h / j->hmax)]; }
        int r, g, b;
        if (j->ncomp == 1) r = g = b = v[0];
        else {
            int Y = v[0], cb = v[1] - 128, cr = v[2] - 128;
            r = Y + (91881 * cr >> 16); g = Y - ((22554 * cb + 46802 * cr) >> 16); b = Y + (116130 * cb >> 16);
            r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
        }
        img->pixels[y * j->width + x] = 0xff000000U | (unsigned int)r << 16 | (unsigned int)g << 8 | (unsigned int)b;
    }
    return img;
}
