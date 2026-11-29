/* FAT32 engine for USB flash drives and other FAT32 volumes. It mirrors the
 * ext2 engine's path API (fat_* next to ext_*), and vfs.inc picks one per
 * mounted volume. Limits: 512-byte sectors, long names (UTF-8 <-> UCS-2),
 * no permissions (every file is owned by root, mode 0755), no links.
 * Writes go straight to the device; the FAT copies are kept in step. */
#define FAT_EOC 0x0FFFFFF8U
#define FAT_ATTR_DIR 0x10
#define FAT_ATTR_LABEL 0x08
#define FAT_ATTR_LFN 0x0F
#define FAT_OPEN_SLOTS 32

typedef struct {
    char name[256];
    unsigned char attr, checksum_ok;
    unsigned int first, size, idx, lfn_first, wtime, wdate;
} FatEnt;

static unsigned int f_spc, f_reserved, f_nfats, f_fatsz, f_root, f_clusters;
static unsigned int f_data_start, f_fsinfo, f_cb, f_free, f_hint, f_cwd;
static int f_mounted, f_err, f_info_dirty;
static unsigned char f_fat[512], f_sec[512];
static unsigned int f_fat_lba = ~0U, f_sec_lba = ~0U;
/* Open files outlive a switch to another volume and back, so each entry
 * remembers the device it belongs to. */
static struct { unsigned int first, size; DiskSelection disk; } f_open[FAT_OPEN_SLOTS];
static unsigned int f_open_next;
/* Cursor into a directory's cluster chain, so walks are not quadratic. */
static unsigned int f_cur_dir, f_cur_index = ~0U, f_cur_cluster;
static unsigned char f_zero[4096];

extern unsigned int rtc_unix_time(void) __attribute__((weak));

static int fat_ready(void)
{
    if (f_mounted && !disk_present()) {
        f_mounted = 0;
        println(RED, tr("device removed; filesystem unmounted"));
    }
    return f_mounted;
}
static unsigned int f_lba(unsigned int c) { return f_data_start + (c - 2) * f_spc; }
static int f_valid(unsigned int c) { return c >= 2 && c < f_clusters + 2; }

static unsigned int f_get(unsigned int c)
{
    unsigned int lba = f_reserved + c / 128;
    if (f_fat_lba != lba) {
        if (disk_read(lba, f_fat)) { f_err = 1; f_fat_lba = ~0U; return 0x0FFFFFFF; }
        f_fat_lba = lba;
    }
    return get32(f_fat + (c % 128) * 4) & 0x0FFFFFFF;
}
static int f_set(unsigned int c, unsigned int v)
{
    f_get(c);
    if (f_err) return -1;
    unsigned char *p = f_fat + (c % 128) * 4;
    put32(p, (get32(p) & 0xF0000000U) | (v & 0x0FFFFFFF));
    for (unsigned int k = 0; k < f_nfats; k++)
        if (disk_write(f_reserved + k * f_fatsz + c / 128, f_fat)) { f_err = 1; return -1; }
    return 0;
}
/* Next cluster of a chain, 0 at its end (or when the chain is damaged). */
static unsigned int f_next(unsigned int c)
{
    unsigned int n = f_get(c);
    if (f_err) return 0;
    if (n >= FAT_EOC) return 0;
    if (!f_valid(n)) { f_err = 1; return 0; }
    return n;
}
static int f_load(unsigned int lba)
{
    if (f_sec_lba != lba) {
        if (disk_read(lba, f_sec)) { f_err = 1; f_sec_lba = ~0U; return -1; }
        f_sec_lba = lba;
    }
    return 0;
}
static int f_store(void)
{
    if (disk_write(f_sec_lba, f_sec)) { f_err = 1; return -1; }
    return 0;
}
static int f_write_run(unsigned int lba, const void *data, unsigned int sectors)
{
    f_sec_lba = ~0U;
    while (sectors) {
        unsigned int n = sectors > DISK_MAX_WRITE_SECTORS ? DISK_MAX_WRITE_SECTORS : sectors;
        if (disk_write_many(lba, data, n)) { f_err = 1; return -1; }
        lba += n; data = (const unsigned char *)data + n * 512; sectors -= n;
    }
    return 0;
}
static int f_read_run(unsigned int lba, void *data, unsigned int sectors)
{
    while (sectors) {
        unsigned int n = sectors > DISK_MAX_WRITE_SECTORS ? DISK_MAX_WRITE_SECTORS : sectors;
        if (disk_read_many(lba, data, n)) { f_err = 1; return -1; }
        lba += n; data = (unsigned char *)data + n * 512; sectors -= n;
    }
    return 0;
}
static void f_forget_files(void) { memset(f_open, 0, sizeof(f_open)); }
static void f_forget(void) { f_forget_files(); f_cur_index = ~0U; }
/* A file changed: update (new_first != 0) or drop the handles that point at it. */
static void f_open_update(unsigned int old_first, unsigned int new_first, unsigned int new_size)
{
    DiskSelection now = disk_selection();
    if (!old_first) return;
    for (int i = 0; i < FAT_OPEN_SLOTS; i++)
        if (f_open[i].first == old_first && f_open[i].disk.id == now.id &&
            f_open[i].disk.offset == now.offset && f_open[i].disk.generation == now.generation) {
            if (new_first) { f_open[i].first = new_first; f_open[i].size = new_size; }
            else memset(&f_open[i], 0, sizeof(f_open[i]));
        }
}
static int f_open_valid(unsigned int n)
{
    DiskSelection now = disk_selection();
    return fat_ready() && n >= 1 && n <= FAT_OPEN_SLOTS && f_open[n - 1].disk.id == now.id &&
           f_open[n - 1].disk.offset == now.offset && f_open[n - 1].disk.generation == now.generation;
}

/* ---- allocation ---- */
static unsigned int f_alloc(unsigned int prev)
{
    if (!f_free) return 0;
    for (unsigned int n = 0; n < f_clusters; n++) {
        unsigned int c = f_hint + n;
        if (c >= f_clusters + 2) c -= f_clusters;
        if (c < 2) c = 2;
        if (f_get(c) || f_err) { if (f_err) return 0; continue; }
        if (f_set(c, 0x0FFFFFFF)) return 0;
        if (prev && f_set(prev, c)) { f_set(c, 0); return 0; }
        f_free--; f_info_dirty = 1;
        f_hint = c + 1;
        return c;
    }
    return 0;
}
static void f_zero_cluster(unsigned int c)
{
    f_sec_lba = ~0U;
    for (unsigned int s = 0; s < f_spc; s++)
        if (disk_write(f_lba(c) + s, f_zero)) { f_err = 1; return; }
}
static void f_free_chain(unsigned int c)
{
    f_cur_index = ~0U;
    for (unsigned int guard = 0; f_valid(c) && guard <= f_clusters; guard++) {
        unsigned int n = f_next(c);
        if (f_set(c, 0)) return;
        f_free++; f_info_dirty = 1;
        c = n;
    }
}
static int f_count_free(void)
{
    unsigned int free = 0;
    static unsigned char scan[64 * 512];
    for (unsigned int c = 0; c < f_clusters + 2;) {
        unsigned int lba = f_reserved + c / 128, left = (f_clusters + 2 - c + 127) / 128;
        unsigned int n = left > 64 ? 64 : left;
        if (disk_read_many(lba, scan, n)) return -1;
        for (unsigned int i = 0; i < n * 128 && c < f_clusters + 2; i++, c++)
            if (c >= 2 && !(get32(scan + i * 4) & 0x0FFFFFFF)) free++;
    }
    f_free = free; f_info_dirty = 1;
    return 0;
}

/* ---- directories ---- */
/* Position of 32-byte entry index in directory dir; -1 past the chain. */
static int f_dloc(unsigned int dir, unsigned int index, unsigned int *lba, unsigned int *off)
{
    unsigned int per = f_cb / 32, k = index / per, c, at;
    if (f_cur_index != ~0U && f_cur_dir == dir && f_cur_index <= k) { c = f_cur_cluster; at = f_cur_index; }
    else { c = dir; at = 0; }
    while (at < k) { c = f_next(c); if (!c) return -1; at++; }
    f_cur_dir = dir; f_cur_index = k; f_cur_cluster = c;
    unsigned int in = (index % per) * 32;
    *lba = f_lba(c) + in / 512; *off = in % 512;
    return 0;
}
static int f_eget(unsigned int dir, unsigned int index, unsigned char *out)
{
    unsigned int lba, off;
    if (f_dloc(dir, index, &lba, &off) || f_load(lba)) return -1;
    memcpy(out, f_sec + off, 32);
    return 0;
}
static int f_eput(unsigned int dir, unsigned int index, const unsigned char *in)
{
    unsigned int lba, off;
    if (f_dloc(dir, index, &lba, &off) || f_load(lba)) return -1;
    memcpy(f_sec + off, in, 32);
    return f_store();
}
static int f_lower(int ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; }
static int f_upper(int ch) { return ch >= 'a' && ch <= 'z' ? ch - 32 : ch; }
static unsigned char f_checksum(const unsigned char *short_name)
{
    unsigned char sum = 0;
    for (int i = 0; i < 11; i++) sum = ((sum & 1) ? 0x80 : 0) + (sum >> 1) + short_name[i];
    return sum;
}
static int f_name_equal(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (f_lower((unsigned char)*a) != f_lower((unsigned char)*b)) return 0;
    return *a == *b;
}
static unsigned int f_utf8(unsigned int unit, char *out)
{
    if (unit < 0x80) { out[0] = unit; return 1; }
    if (unit < 0x800) { out[0] = 0xC0 | (unit >> 6); out[1] = 0x80 | (unit & 63); return 2; }
    out[0] = 0xE0 | (unit >> 12); out[1] = 0x80 | ((unit >> 6) & 63); out[2] = 0x80 | (unit & 63);
    return 3;
}
static const unsigned char f_lfn_offsets[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};

/* Read the next directory entry at or after *index. 1 = entry, 0 = end. */
static int f_next_entry(unsigned int dir, unsigned int *index, FatEnt *e)
{
    unsigned short units[260];
    unsigned int expected = 0, run_first = 0, seen = 0;
    unsigned char sum = 0, raw[32];
    for (;;) {
        unsigned int i = *index;
        if (f_eget(dir, i, raw)) return 0;
        *index = i + 1;
        if (raw[0] == 0x00) { *index = i; return 0; }
        if (raw[0] == 0xE5) { expected = 0; continue; }
        if (raw[11] == FAT_ATTR_LFN) {
            unsigned int ord = raw[0];
            if (ord & 0x40) { expected = ord & 0x3F; sum = raw[13]; run_first = i; seen = 0; memset(units, 0, sizeof(units)); }
            else if (!expected || (ord & 0x3F) != expected || raw[13] != sum) { expected = 0; continue; }
            if (!expected || expected > 20) { expected = 0; continue; }
            for (int k = 0; k < 13; k++) units[(expected - 1) * 13 + k] = get16(raw + f_lfn_offsets[k]);
            seen++; expected--;
            continue;
        }
        if (raw[11] & FAT_ATTR_LABEL) { expected = 0; continue; }
        int long_name = seen && !expected && f_checksum(raw) == sum;
        int n = 0;
        if (long_name) {
            for (unsigned int k = 0; k < seen * 13 && units[k] && units[k] != 0xFFFF; k++) {
                if (n + 3 > 255) break;
                n += f_utf8(units[k], e->name + n);
            }
            e->lfn_first = run_first;
        } else {
            int base_lower = raw[12] & 0x08, ext_lower = raw[12] & 0x10;
            for (int k = 0; k < 8 && raw[k] != ' '; k++) {
                int ch = raw[k]; if (k == 0 && ch == 0x05) ch = 0xE5;
                e->name[n++] = base_lower ? f_lower(ch) : ch;
            }
            if (raw[8] != ' ') {
                e->name[n++] = '.';
                for (int k = 8; k < 11 && raw[k] != ' '; k++)
                    e->name[n++] = ext_lower ? f_lower(raw[k]) : raw[k];
            }
            e->lfn_first = i;
        }
        e->name[n] = 0;
        e->attr = raw[11];
        e->first = get16(raw + 26) | ((unsigned int)get16(raw + 20) << 16);
        e->size = get32(raw + 28);
        e->wtime = get16(raw + 22); e->wdate = get16(raw + 24);
        e->idx = i;
        return 1;
    }
}
static int f_find(unsigned int dir, const char *name, FatEnt *out)
{
    FatEnt e; unsigned int i = 0;
    while (f_next_entry(dir, &i, &e)) {
        if (f_name_equal(e.name, name)) { if (out) *out = e; return 0; }
    }
    return -1;
}
static unsigned int f_parent_of(unsigned int dir)
{
    FatEnt e;
    if (dir == f_root) return f_root;
    if (f_find(dir, "..", &e)) return f_root;
    return e.first ? e.first : f_root;
}
/* Resolve a path to its entry; the root has no entry, so it is synthesised. */
static int f_resolve(const char *path, FatEnt *out)
{
    unsigned int dir = *path == '/' ? f_root : f_cwd;
    FatEnt e; memset(&e, 0, sizeof(e));
    e.attr = FAT_ATTR_DIR; e.first = dir;
    int is_root = 1;
    while (*path) {
        while (*path == '/') path++;
        if (!*path) break;
        char part[256]; unsigned int n = 0;
        while (*path && *path != '/') { if (n >= 255) return -1; part[n++] = *path++; }
        part[n] = 0;
        if (!(e.attr & FAT_ATTR_DIR)) return -1;
        dir = e.first ? e.first : f_root;
        if (!strcmp(part, ".")) { continue; }
        if (!strcmp(part, "..")) {
            unsigned int up = f_parent_of(dir);
            memset(&e, 0, sizeof(e)); e.attr = FAT_ATTR_DIR; e.first = up;
            is_root = up == f_root; continue;
        }
        if (f_find(dir, part, &e)) return -1;
        is_root = 0;
    }
    if (f_err) return -1;
    if (is_root && (e.attr & FAT_ATTR_DIR) && e.first == f_root) e.idx = ~0U;
    if (out) *out = e;
    return 0;
}
/* Split into the directory that holds the last component and that name. */
static int f_split(const char *path, unsigned int *dir, char *base)
{
    char head[512]; unsigned int len = strlen(path);
    if (!len || len >= sizeof(head)) return -1;
    memcpy(head, path, len + 1);
    while (len > 1 && head[len - 1] == '/') head[--len] = 0;
    unsigned int slash = len;
    while (slash > 0 && head[slash - 1] != '/') slash--;
    if (len - slash > 255 || len == slash) return -1;
    memcpy(base, head + slash, len - slash + 1);
    if (slash == 0) { *dir = f_cwd; return 0; }
    head[slash == 1 ? 1 : slash - 1] = 0;
    FatEnt e;
    if (f_resolve(head, &e) || !(e.attr & FAT_ATTR_DIR)) return -1;
    *dir = e.first ? e.first : f_root;
    return 0;
}

/* ---- time ---- */
static int f_days_from_civil(int y, unsigned m, unsigned d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int)doe - 719468;
}
static void f_stamp(unsigned int *wdate, unsigned int *wtime)
{
    unsigned int t = rtc_unix_time ? rtc_unix_time() : 0;
    if (t < 315532800U) { *wdate = 0x21; *wtime = 0; return; }   /* 1980-01-01 */
    unsigned int days = t / 86400, rest = t % 86400;
    int z = days + 719468;
    int era = z / 146097;
    unsigned doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int y = yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    *wdate = ((y - 1980) << 9) | (m << 5) | d;
    *wtime = ((rest / 3600) << 11) | ((rest / 60 % 60) << 5) | (rest % 60 / 2);
}
static unsigned int f_unix(unsigned int wdate, unsigned int wtime)
{
    if (!wdate) return 0;
    int days = f_days_from_civil(1980 + (wdate >> 9), (wdate >> 5) & 15 ? (wdate >> 5) & 15 : 1, wdate & 31 ? wdate & 31 : 1);
    return (unsigned int)days * 86400U + (wtime >> 11) * 3600U + ((wtime >> 5) & 63) * 60U + (wtime & 31) * 2U;
}

/* ---- creating entries ---- */
static int f_bad_char(unsigned char ch)
{ return ch < 32 || ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|' || ch == 0x7F; }
static int f_valid_name(const char *name)
{
    unsigned int n = strlen(name);
    if (!n || n > 255 || !strcmp(name, ".") || !strcmp(name, "..")) return 0;
    if (name[n - 1] == '.' || name[n - 1] == ' ') return 0;
    for (unsigned int i = 0; i < n; i++) if (f_bad_char((unsigned char)name[i])) return 0;
    return 1;
}
static int f_short_char(int ch)
{ return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch == '-' || ch == '$' || ch == '~' ||
         ch == '!' || ch == '#' || ch == '%' || ch == '&' || ch == '\'' || ch == '(' || ch == ')' || ch == '@' || ch == '^' || ch == '`' || ch == '{' || ch == '}'; }
/* Does the name fit 8.3 without losing anything (case aside)? */
static int f_fits_short(const char *name, unsigned char *out, unsigned char *flags)
{
    unsigned int n = strlen(name), dot = n;
    for (unsigned int i = 0; i < n; i++) if (name[i] == '.') dot = i;
    for (unsigned int i = 0; i < dot; i++) if (name[i] == '.') return 0;   /* only one dot */
    if (dot == 0 || dot > 8 || (dot < n && n - dot - 1 > 3) || (dot < n && n - dot - 1 == 0)) return 0;
    int base_lower = 0, base_upper = 0, ext_lower = 0, ext_upper = 0;
    memset(out, ' ', 11);
    for (unsigned int i = 0; i < n; i++) {
        if (i == dot) continue;
        int ch = (unsigned char)name[i];
        if (ch >= 0x80) return 0;
        int in_ext = i > dot;
        if (ch >= 'a' && ch <= 'z') { if (in_ext) ext_lower = 1; else base_lower = 1; }
        if (ch >= 'A' && ch <= 'Z') { if (in_ext) ext_upper = 1; else base_upper = 1; }
        if (!f_short_char(f_upper(ch))) return 0;
        if (in_ext) out[8 + (i - dot - 1)] = f_upper(ch); else out[i] = f_upper(ch);
    }
    if ((base_lower && base_upper) || (ext_lower && ext_upper)) return 0;
    *flags = (base_lower ? 0x08 : 0) | (ext_lower ? 0x10 : 0);
    return 1;
}
static int f_short_taken(unsigned int dir, const unsigned char *short_name)
{
    unsigned char raw[32];
    for (unsigned int i = 0;; i++) {
        if (f_eget(dir, i, raw) || raw[0] == 0) return 0;
        if (raw[0] != 0xE5 && raw[11] != FAT_ATTR_LFN && !memcmp(raw, short_name, 11)) return 1;
    }
}
/* Make a unique NAME~N for a long name. */
static int f_make_short(unsigned int dir, const char *name, unsigned char *out)
{
    unsigned int n = strlen(name), dot = n;
    for (unsigned int i = 0; i < n; i++) if (name[i] == '.') dot = i;
    for (unsigned int tail = 1; tail < 1000000; tail++) {
        char digits[8]; unsigned int d = 0, t = tail;
        do { digits[d++] = '0' + t % 10; t /= 10; } while (t);
        memset(out, ' ', 11);
        unsigned int k = 0, limit = 7 - d;
        for (unsigned int i = 0; i < dot && k < limit; i++) {
            int ch = f_upper((unsigned char)name[i]);
            if (ch == ' ' || ch == '.') continue;
            out[k++] = f_short_char(ch) ? ch : '_';
        }
        if (!k) out[k++] = '_';
        out[k++] = '~';
        while (d) out[k++] = digits[--d];
        unsigned int e = 8;
        for (unsigned int i = dot + 1; i < n && e < 11; i++) {
            int ch = f_upper((unsigned char)name[i]);
            if (ch == ' ' || ch == '.') continue;
            out[e++] = f_short_char(ch) ? ch : '_';
        }
        if (!f_short_taken(dir, out)) return 0;
    }
    return -1;
}
static int f_ucs2(const char *name, unsigned short *units)
{
    unsigned int n = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p;) {
        unsigned int c = *p;
        if (c < 0x80) { p++; }
        else if ((c & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) { c = ((c & 31) << 6) | (p[1] & 63); p += 2; }
        else if ((c & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) { c = ((c & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63); p += 3; }
        else return -1;
        if (n >= 255) return -1;
        units[n++] = c;
    }
    return n;
}
/* Add an entry named name to dir. Returns 0 and the short entry's index. */
static int f_add(unsigned int dir, const char *name, unsigned int attr, unsigned int first,
                 unsigned int size, unsigned int wdate, unsigned int wtime, unsigned int *index_out)
{
    if (!f_valid_name(name) || !f_find(dir, name, NULL)) return -1;
    unsigned char sh[11], flags = 0, raw[32];
    unsigned short units[260];
    int count = f_ucs2(name, units), lfn = 0;
    if (count < 0) return -1;
    if (!f_fits_short(name, sh, &flags)) { if (f_make_short(dir, name, sh)) return -1; lfn = (count + 12) / 13; flags = 0; }
    unsigned int need = lfn + 1, run = 0, start = 0, i = 0;
    for (;; i++) {
        if (f_eget(dir, i, raw)) {
            /* End of the chain: grow the directory by one cluster. */
            unsigned int last = dir;
            for (unsigned int c; (c = f_next(last)); ) last = c;
            if (f_err) return -1;
            unsigned int c = f_alloc(last);
            if (!c) return -1;
            f_zero_cluster(c);
            if (f_err) return -1;
            if (!run) start = i;
            f_eget(dir, i, raw);
        }
        if (raw[0] == 0x00 || raw[0] == 0xE5) {
            if (!run) start = i;
            run++;
            if (raw[0] == 0x00) { run = need; }
            if (run >= need) break;
        } else run = 0;
    }
    /* A run that ended in the unused tail may still need more entries. */
    for (unsigned int k = 0; k < need; k++) {
        unsigned int at = start + k;
        if (f_eget(dir, at, raw)) {
            unsigned int last = dir;
            for (unsigned int c; (c = f_next(last)); ) last = c;
            unsigned int c = f_alloc(last);
            if (!c) return -1;
            f_zero_cluster(c);
            if (f_err) return -1;
        }
    }
    unsigned char sum = f_checksum(sh);
    for (int k = lfn; k >= 1; k--) {
        memset(raw, 0, 32);
        raw[0] = k | (k == lfn ? 0x40 : 0);
        raw[11] = FAT_ATTR_LFN; raw[13] = sum;
        for (int u = 0; u < 13; u++) {
            unsigned int at = (k - 1) * 13 + u;
            unsigned int v = at < (unsigned int)count ? units[at] : at == (unsigned int)count ? 0 : 0xFFFF;
            put16(raw + f_lfn_offsets[u], v);
        }
        if (f_eput(dir, start + (lfn - k), raw)) return -1;
    }
    memset(raw, 0, 32);
    memcpy(raw, sh, 11);
    raw[11] = attr; raw[12] = flags;
    put16(raw + 14, wtime); put16(raw + 16, wdate); put16(raw + 18, wdate);
    put16(raw + 20, first >> 16); put16(raw + 22, wtime); put16(raw + 24, wdate);
    put16(raw + 26, first & 0xFFFF); put32(raw + 28, size);
    if (f_eput(dir, start + lfn, raw)) return -1;
    if (index_out) *index_out = start + lfn;
    return 0;
}
static int f_remove_entry(unsigned int dir, const FatEnt *e)
{
    unsigned char raw[32];
    for (unsigned int i = e->lfn_first; i <= e->idx; i++) {
        if (f_eget(dir, i, raw)) return -1;
        raw[0] = 0xE5;
        if (f_eput(dir, i, raw)) return -1;
    }
    return 0;
}
static int f_update(unsigned int dir, const FatEnt *e, unsigned int first, unsigned int size)
{
    unsigned char raw[32]; unsigned int wdate, wtime;
    if (f_eget(dir, e->idx, raw)) return -1;
    f_stamp(&wdate, &wtime);
    put16(raw + 20, first >> 16); put16(raw + 26, first & 0xFFFF); put32(raw + 28, size);
    put16(raw + 22, wtime); put16(raw + 24, wdate); put16(raw + 18, wdate);
    return f_eput(dir, e->idx, raw);
}

/* ---- file data ---- */
/* Cluster holding byte offset (walking at most from first). 0 if past end. */
static unsigned int f_seek(unsigned int first, unsigned int offset)
{
    unsigned int c = first;
    for (unsigned int k = offset / f_cb; c && k; k--) c = f_next(c);
    return c;
}
static int f_chain_read(unsigned int first, unsigned int offset, unsigned char *out, unsigned int count)
{
    unsigned int c = f_seek(first, offset), p = offset % f_cb, done = 0;
    unsigned char tmp[512];
    while (count && c) {
        unsigned int run = f_cb - p, end = c;
        while (run < count) { unsigned int n = f_next(end); if (n != end + 1) break; end = n; run += f_cb; }
        if (f_err) return -1;
        unsigned int take = run < count ? run : count;
        unsigned int lba = f_lba(c) + p / 512, head = p % 512;
        if (head) {
            if (disk_read(lba, tmp)) return -1;
            unsigned int n = 512 - head < take ? 512 - head : take;
            memcpy(out + done, tmp + head, n);
            done += n; take -= n; count -= n; lba++; run -= n;
        }
        unsigned int whole = take / 512;
        if (whole) { if (f_read_run(lba, out + done, whole)) return -1; done += whole * 512; take -= whole * 512; count -= whole * 512; lba += whole; }
        if (take) { if (disk_read(lba, tmp)) return -1; memcpy(out + done, tmp, take); done += take; count -= take; }
        c = f_next(end); p = 0;
    }
    return f_err ? -1 : (int)done;
}
static int f_chain_write(unsigned int first, unsigned int offset, const unsigned char *in, unsigned int count)
{
    unsigned int c = f_seek(first, offset), p = offset % f_cb;
    unsigned char tmp[512];
    f_sec_lba = ~0U;
    while (count) {
        if (!c) return -1;
        unsigned int run = f_cb - p, end = c;
        while (run < count) { unsigned int n = f_next(end); if (n != end + 1) break; end = n; run += f_cb; }
        if (f_err) return -1;
        unsigned int take = run < count ? run : count;
        unsigned int lba = f_lba(c) + p / 512, head = p % 512;
        if (head) {
            if (disk_read(lba, tmp)) return -1;
            unsigned int n = 512 - head < take ? 512 - head : take;
            memcpy(tmp + head, in, n);
            if (disk_write(lba, tmp)) return -1;
            in += n; take -= n; count -= n; lba++;
        }
        unsigned int whole = take / 512;
        if (whole) { if (f_write_run(lba, in, whole)) return -1; in += whole * 512; take -= whole * 512; count -= whole * 512; lba += whole; }
        if (take) {
            if (disk_read(lba, tmp)) return -1;
            memcpy(tmp, in, take);
            if (disk_write(lba, tmp)) return -1;
            in += take; count -= take;
        }
        c = f_next(end); p = 0;
    }
    return 0;
}
static int f_zero_range(unsigned int first, unsigned int from, unsigned int to)
{
    while (from < to) {
        unsigned int n = to - from > sizeof(f_zero) ? sizeof(f_zero) : to - from;
        if (f_chain_write(first, from, f_zero, n)) return -1;
        from += n;
    }
    return 0;
}
/* Make the chain of a file cover bytes bytes. Returns the (possibly new) first. */
static int f_extend(unsigned int *first, unsigned int bytes)
{
    unsigned int need = (bytes + f_cb - 1) / f_cb, have = 0, last = 0;
    for (unsigned int c = *first; c; c = f_next(c)) { last = c; have++; }
    if (f_err) return -1;
    while (have < need) {
        unsigned int c = f_alloc(last);
        if (!c) return -1;
        f_zero_cluster(c);
        if (f_err) return -1;
        if (!*first) *first = c;
        last = c; have++;
    }
    return 0;
}
static int f_commit(int flush)
{
    f_cur_index = ~0U;
    if (f_err) { f_mounted = 0; println(RED, tr("FAT32 I/O error; filesystem unmounted")); return -1; }
    if (f_info_dirty && f_fsinfo) {
        unsigned char info[512];
        if (!disk_read(f_fsinfo, info)) {
            put32(info + 488, f_free); put32(info + 492, f_hint);
            disk_write(f_fsinfo, info);
        }
        f_info_dirty = 0;
    }
    if (flush && !bulk_filesystem_updates && disk_flush()) { f_err = 1; f_mounted = 0; return -1; }
    return 0;
}
static int fat_fail(void)
{
    if (f_err) { f_commit(0); }
    return -1;
}

/* ---- engine entry points ---- */
static int fat_probe(void)
{
    unsigned char b[512];
    if (disk_read(0, b) || b[510] != 0x55 || b[511] != 0xAA || (b[0] != 0xEB && b[0] != 0xE9)) return 0;
    return get16(b + 11) == 512 && get16(b + 17) == 0 && get16(b + 22) == 0 && get32(b + 36) != 0 &&
           get16(b + 14) != 0 && b[16] >= 1 && b[16] <= 2;
}
int fat_init(void)
{
    unsigned char b[512];
    f_mounted = 0; f_err = 0; f_fat_lba = f_sec_lba = ~0U; f_cur_index = ~0U;
    if (!fat_probe() || disk_read(0, b)) return -1;
    f_spc = b[13]; f_reserved = get16(b + 14); f_nfats = b[16]; f_fatsz = get32(b + 36);
    f_root = get32(b + 44); f_fsinfo = get16(b + 48);
    unsigned int total = get32(b + 32);
    if (!f_spc || (f_spc & (f_spc - 1)) || f_spc > 128 || !total || total > disk_selection().sectors ||
        f_reserved + f_nfats * f_fatsz >= total || get16(b + 42)) {
        println(RED, tr("Unsupported FAT32: needs 512-byte sectors and a valid boot sector")); return -1;
    }
    f_data_start = f_reserved + f_nfats * f_fatsz;
    f_clusters = (total - f_data_start) / f_spc;
    if (!f_clusters || f_clusters + 2 > f_fatsz * 128 || f_clusters > 0x0FFFFFF0U || !f_valid(f_root)) return -1;
    f_cb = f_spc * 512;
    f_free = 0xFFFFFFFFU; f_hint = 2;
    if (f_fsinfo && f_fsinfo < f_reserved && !disk_read(f_fsinfo, b) && get32(b) == 0x41615252U &&
        get32(b + 484) == 0x61417272U && get32(b + 508) == 0xAA550000U) {
        f_free = get32(b + 488); f_hint = get32(b + 492);
        if (f_free > f_clusters) f_free = 0xFFFFFFFFU;
        if (!f_valid(f_hint)) f_hint = 2;
    } else f_fsinfo = 0;
    if (f_free == 0xFFFFFFFFU && f_count_free()) return -1;
    f_cwd = f_root; f_info_dirty = 0;
    f_mounted = 1; cwd = f_root;
    return 0;
}
int fat_cd(const char *name)
{
    FatEnt e;
    if (!fat_ready() || f_resolve(name, &e) || !(e.attr & FAT_ATTR_DIR)) return -1;
    f_cwd = e.first ? e.first : f_root; cwd = f_cwd;
    return 0;
}
static int f_file(const char *name, FatEnt *e)
{
    return fat_ready() && !f_resolve(name, e) && !(e->attr & FAT_ATTR_DIR) ? 0 : -1;
}
int fat_size(const char *name)
{ FatEnt e; return f_file(name, &e) ? -1 : (int)e.size; }
int fat_exec_check(const char *name)
{
    FatEnt e;
    if (!fat_ready()) return -5;
    if (f_resolve(name, &e)) return -2;
    return e.attr & FAT_ATTR_DIR ? -13 : 0;
}
int fat_is_dir(const char *name)
{ FatEnt e; return fat_ready() && !f_resolve(name, &e) && (e.attr & FAT_ATTR_DIR) ? 1 : 0; }
int fat_read(const char *name, unsigned int offset, void *buffer, unsigned int size)
{
    FatEnt e;
    if (f_file(name, &e)) return -1;
    if (offset >= e.size) return 0;
    if (size > e.size - offset) size = e.size - offset;
    if (!size) return 0;
    int n = f_chain_read(e.first, offset, buffer, size);
    return n < 0 ? fat_fail() : n;
}
int fat_inode_of(const char *name, unsigned int *size)
{
    FatEnt e;
    if (f_file(name, &e)) return -1;
    unsigned int slot = f_open_next++ % FAT_OPEN_SLOTS;
    f_open[slot].first = e.first; f_open[slot].size = e.size; f_open[slot].disk = disk_selection();
    if (size) *size = e.size;
    return slot + 1;
}
int fat_inode_size(unsigned int n)
{ return f_open_valid(n) ? (int)f_open[n - 1].size : -1; }
int fat_read_inode(unsigned int n, unsigned int offset, void *buffer, unsigned int size)
{
    if (!f_open_valid(n)) return -1;
    unsigned int total = f_open[n - 1].size;
    if (offset >= total || !size) return 0;
    if (size > total - offset) size = total - offset;
    int r = f_chain_read(f_open[n - 1].first, offset, buffer, size);
    return r < 0 ? fat_fail() : r;
}
void fat_ls(void)
{
    FatEnt e; unsigned int i = 0;
    if (!fat_ready()) return;
    while (f_next_entry(f_cwd, &i, &e)) {
        if (!strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
        print(WHITE, e.name);
        if (e.attr & FAT_ATTR_DIR) print(CYAN, "/");
        println(WHITE, "");
    }
}
void fat_cat(const char *name)
{
    int size = fat_size(name);
    if (size < 0) { println(RED, tr("file missing or unsupported")); return; }
    char buffer[257];
    for (int offset = 0; offset < size;) {
        int count = fat_read(name, offset, buffer, sizeof(buffer) - 1);
        if (count <= 0) { println(RED, tr("read failed")); return; }
        buffer[count] = 0; print(WHITE, buffer); offset += count;
    }
    println(WHITE, "");
}
int fat_touch(const char *name)
{
    unsigned int dir, wdate, wtime; char base[256];
    if (!fat_ready() || f_split(name, &dir, base)) return -1;
    f_stamp(&wdate, &wtime);
    if (!f_find(dir, base, NULL)) return -1;
    int r = f_add(dir, base, 0x20, 0, 0, wdate, wtime, NULL);
    f_commit(1);
    return r ? fat_fail() : 0;
}
int fat_mkdir(const char *name)
{
    unsigned int dir, wdate, wtime, index; char base[256];
    if (!fat_ready() || f_split(name, &dir, base)) return -1;
    if (!f_find(dir, base, NULL) || !f_valid_name(base)) return -1;
    unsigned int c = f_alloc(0);
    if (!c) return fat_fail();
    f_zero_cluster(c);
    f_stamp(&wdate, &wtime);
    unsigned char raw[32];
    for (int k = 0; k < 2; k++) {
        memset(raw, ' ', 11); memset(raw + 11, 0, 21);
        raw[0] = '.'; if (k) raw[1] = '.';
        raw[11] = FAT_ATTR_DIR;
        unsigned int target = k ? (dir == f_root ? 0 : dir) : c;
        put16(raw + 20, target >> 16); put16(raw + 26, target & 0xFFFF);
        put16(raw + 22, wtime); put16(raw + 24, wdate); put16(raw + 16, wdate); put16(raw + 18, wdate); put16(raw + 14, wtime);
        if (f_eput(c, k, raw)) { f_free_chain(c); return fat_fail(); }
    }
    if (f_add(dir, base, FAT_ATTR_DIR, c, 0, wdate, wtime, &index)) { f_free_chain(c); f_commit(1); return fat_fail(); }
    return f_commit(1);
}
static int f_dir_empty(unsigned int dir)
{
    FatEnt e; unsigned int i = 0;
    while (f_next_entry(dir, &i, &e)) if (strcmp(e.name, ".") && strcmp(e.name, "..")) return 0;
    return 1;
}
static int f_delete(const char *name, int want_dir)
{
    unsigned int dir; char base[256]; FatEnt e;
    if (!fat_ready() || f_split(name, &dir, base) || f_find(dir, base, &e)) return -1;
    if (!!(e.attr & FAT_ATTR_DIR) != want_dir) return -1;
    if (want_dir && (e.first == f_cwd || !f_dir_empty(e.first))) return -1;
    if (f_remove_entry(dir, &e)) return fat_fail();
    if (e.first) { f_open_update(e.first, 0, 0); f_free_chain(e.first); }
    return f_commit(1);
}
int fat_rm(const char *name) { return f_delete(name, 0); }
int fat_rmdir(const char *name) { return f_delete(name, 1); }
int fat_pwrite(const char *name, unsigned int offset, const void *data, unsigned int size, int append)
{
    unsigned int dir, wdate, wtime; char base[256]; FatEnt e;
    if (!fat_ready() || f_split(name, &dir, base)) return -1;
    if (f_find(dir, base, &e)) {
        f_stamp(&wdate, &wtime);
        unsigned int index;
        if (f_add(dir, base, 0x20, 0, 0, wdate, wtime, &index)) return fat_fail();
        if (f_find(dir, base, &e)) return -1;
    } else if (e.attr & FAT_ATTR_DIR) return -1;
    if (append) offset = e.size;
    if (offset > FS_MAX_FILE_SIZE || size > FS_MAX_FILE_SIZE - offset) return -1;
    unsigned int first = e.first, end = offset + size, final = end > e.size ? end : e.size;
    if (f_extend(&first, final)) { f_commit(0); return fat_fail(); }
    if (offset > e.size && f_zero_range(first, e.size, offset)) return fat_fail();
    if (size && f_chain_write(first, offset, data, size)) return fat_fail();
    if (f_update(dir, &e, first, final)) return fat_fail();
    f_open_update(e.first, first, final);
    if (f_commit(1)) return -1;
    return (int)(offset + size);   /* like ext2: where the write ended */
}
int fat_write(const char *name, const char *data, int size)
{
    unsigned int dir; char base[256]; FatEnt e;
    if (size < 0 || !fat_ready() || f_split(name, &dir, base)) return -1;
    if (!f_find(dir, base, &e)) {
        if (e.attr & FAT_ATTR_DIR) return -1;
        if (e.first) { f_open_update(e.first, 0, 0); f_free_chain(e.first); }
        if (f_update(dir, &e, 0, 0)) return fat_fail();
        f_commit(0);
    }
    int r = fat_pwrite(name, 0, data, size, 0);
    return r < 0 ? -1 : 0;
}
int fat_append(const char *name, const char *data, int size)
{ int r = size < 0 ? -1 : fat_pwrite(name, 0, data, size, 1); return r < 0 ? -1 : 0; }
int fat_cp(const char *source, const char *destination)
{
    int size = fat_size(source);
    if (size < 0 || (unsigned int)size > scratch_capacity || fat_size(destination) >= 0 || fat_is_dir(destination) ||
        fat_read(source, 0, file_scratch, size) != size) return -1;
    return fat_write(destination, file_scratch, size);
}
static int f_rename(unsigned int from, const char *src, unsigned int to, const char *dst)
{
    FatEnt e, t; unsigned int index, wdate, wtime;
    if (!fat_ready() || f_find(from, src, &e) || !f_find(to, dst, &t) || !f_valid_name(dst)) return -1;
    if (e.attr & FAT_ATTR_DIR) {
        /* Never into itself or one of its own subfolders. */
        for (unsigned int up = to, guard = 0; guard < 4096; guard++) {
            if (up == e.first) return -1;
            if (up == f_root) break;
            up = f_parent_of(up);
        }
        if (e.first == f_cwd) return -1;
    }
    unsigned char raw[32];
    if (f_eget(from, e.idx, raw)) return fat_fail();
    wdate = get16(raw + 24); wtime = get16(raw + 22);
    if (f_add(to, dst, e.attr, e.first, e.size, wdate, wtime, &index)) return fat_fail();
    if (f_eget(to, index, raw)) return fat_fail();
    unsigned char fresh[32];
    if (f_eget(from, e.idx, fresh)) return fat_fail();
    /* Keep the original times and archive/read-only bits. */
    memcpy(raw + 14, fresh + 14, 12); raw[11] = fresh[11];
    if (f_eput(to, index, raw)) return fat_fail();
    if (f_remove_entry(from, &e)) return fat_fail();
    if (from != to && (e.attr & FAT_ATTR_DIR) && e.first) {
        unsigned char dd[32];
        if (f_eget(e.first, 1, dd)) return fat_fail();
        unsigned int parent = to == f_root ? 0 : to;
        put16(dd + 20, parent >> 16); put16(dd + 26, parent & 0xFFFF);
        if (f_eput(e.first, 1, dd)) return fat_fail();
    }
    return f_commit(1);
}
int fat_mv(const char *source, const char *destination)
{ return f_rename(f_cwd, source, f_cwd, destination); }
int fat_move(unsigned int from, const char *source, unsigned int to, const char *destination)
{ return f_rename(from, source, to, destination); }
int fat_hardlink(unsigned int from, const char *source, unsigned int to, const char *destination)
{ (void)from; (void)source; (void)to; (void)destination; return -1; }
/* No permissions on FAT: a file is created, then chmod'ed, by every open(O_CREAT). */
int fat_chmod(const char *name, unsigned int mode)
{ FatEnt e; (void)mode; return fat_ready() && !f_resolve(name, &e) ? 0 : -1; }
int fat_symlink(const char *target, const char *name) { (void)target; (void)name; return -1; }
int fat_readlink(const char *name, char *out, unsigned int capacity)
{ (void)out; (void)capacity; return fat_ready() && !f_resolve(name, NULL) ? -22 : -2; }
int fat_getcwd(char *out, unsigned int capacity)
{
    unsigned int chain[64], count = 0, dir = f_cwd, length = 0;
    if (!out || capacity < 2) return -34;
    if (!fat_ready()) return -5;
    while (dir != f_root) {
        if (count == 64) return -36;
        chain[count++] = dir;
        dir = f_parent_of(dir);
    }
    out[0] = '/'; length = 1;
    while (count) {
        unsigned int want = chain[--count], parent = dir, i = 0; FatEnt e; int found = 0;
        while (f_next_entry(parent, &i, &e))
            if ((e.attr & FAT_ATTR_DIR) && e.first == want && strcmp(e.name, ".") && strcmp(e.name, "..")) { found = 1; break; }
        if (!found) return -5;
        unsigned int n = strlen(e.name);
        if (length + n + 2 > capacity) return -34;
        if (length > 1) out[length++] = '/';
        memcpy(out + length, e.name, n); length += n; dir = want;
    }
    out[length] = 0;
    return length + 1;
}
void fat_pwd(void)
{
    char path[512];
    if (fat_getcwd(path, sizeof(path)) > 0) println(WHITE, path);
}
int fat_file_info(const char *name, FsFileInfo *info)
{
    FatEnt e;
    if (!fat_ready() || !info || f_resolve(name, &e)) return -1;
    int dir = e.attr & FAT_ATTR_DIR;
    memset(info, 0, sizeof(*info));
    info->inode = e.first ? e.first : 1;
    info->mode = dir ? 040755 : 0100755;
    if (e.attr & 1) info->mode &= ~0222U;
    info->links = 1;
    info->size = dir ? f_cb : e.size;
    info->blocks = ((dir ? f_cb : e.size) + f_cb - 1) / f_cb * f_spc;
    info->atime = info->ctime = info->mtime = f_unix(e.wdate, e.wtime);
    return 0;
}
int fat_link_info(const char *name, FsFileInfo *info) { return fat_file_info(name, info); }
int fat_stat(const char *name)
{
    FatEnt e;
    if (!fat_ready() || f_resolve(name, &e)) return -1;
    print(WHITE, tr("Name: ")); println(WHITE, name);
    print(WHITE, tr("Type: ")); println(WHITE, e.attr & FAT_ATTR_DIR ? tr("directory") : tr("file"));
    print(WHITE, tr("Bytes: ")); print_uint(WHITE, e.size); println(WHITE, "");
    return 0;
}
int fat_space(unsigned int *free_kib, unsigned int *free_files)
{
    if (!fat_ready()) return -1;
    if (free_kib) *free_kib = f_free * (f_cb / 1024U) + (f_cb < 1024 ? f_free / 2 : 0);
    if (free_files) *free_files = f_free;
    return 0;
}
void fat_df(void)
{
    if (!fat_ready()) return;
    println(WHITE, "FAT32");
    print(WHITE, tr("Cluster bytes: ")); print_uint(WHITE, f_cb);
    print(WHITE, tr("   Free clusters: ")); print_uint(WHITE, f_free);
    print(WHITE, " / "); print_uint(WHITE, f_clusters); println(WHITE, "");
}
int fat_sync(void)
{
    if (!fat_ready()) { println(RED, tr("FAT32 is not mounted")); return -1; }
    f_commit(0);
    if (disk_flush()) { println(RED, tr("device flush failed")); return -1; }
    return 0;
}
int fat_getdents(const char *name, void *buffer, unsigned int capacity, unsigned int *position)
{
    FatEnt dir, e;
    if (!fat_ready() || !buffer || !position || f_resolve(name, &dir) || !(dir.attr & FAT_ATTR_DIR)) return -1;
    unsigned int d = dir.first ? dir.first : f_root;
    unsigned int index = *position, written = 0, current = 0, i = 0;
    int root = d == f_root;
    for (;;) {
        const char *entry_name; unsigned int ino, type;
        if (root && current < 2) { entry_name = current ? ".." : "."; ino = 1; type = 4; }
        else if (f_next_entry(d, &i, &e)) { entry_name = e.name; ino = e.first ? e.first : 1; type = e.attr & FAT_ATTR_DIR ? 4 : 8; }
        else break;
        current++;
        if (current <= index) continue;
        unsigned int name_len = strlen(entry_name), reclen = (10 + name_len + 2 + 3) & ~3U;
        if (reclen > capacity - written) { *position = index; return written ? (int)written : -22; }
        unsigned char *out = (unsigned char *)buffer + written; memset(out, 0, reclen);
        put32(out, ino); put32(out + 4, current); put16(out + 8, reclen);
        out[reclen - 1] = type;
        memcpy(out + 10, entry_name, name_len); out[10 + name_len] = 0;
        written += reclen; index++;
    }
    *position = index;
    return f_err ? fat_fail() : (int)written;
}
