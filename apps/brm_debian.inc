/* brm and Debian: any package of Debian 13 (trixie, i386) as "debian/NAME".
 * Included by brm.c (its output, database and SHA-256 helpers).
 *
 *   brm -Sy                 also refreshes /etc/brm/debian once it exists
 *   brm -Ss debian/TEXT     search Debian (downloads its list the first time)
 *   brm -Si debian/NAME     details
 *   sudo brm -S debian/NAME [...]   with everything it depends on
 *   sudo brm -R NAME        as any package; brm -Syu updates them too
 *
 * The list is Debian's Packages.xz, kept as one line per package in
 * /etc/brm/debian: name|version|file|size|sha256|installed KiB|depends|
 * provides|description, where depends is "a,b/c" (alternatives with /).
 * A .deb is checked against that SHA-256 and unpacked while it downloads:
 * ar, then data.tar.xz (xz-embedded), then tar. Maintainer scripts do not
 * run; what they would make for Barnix is done here (debian_extras). */
#define XZ_USE_CRC64
#include "xz/xz.h"

#define DEBIAN_MIRROR "https://deb.debian.org/debian"
#define DEBIAN_LIST DEBIAN_MIRROR "/dists/trixie/main/binary-i386/Packages.xz"
#define DEBIAN_INDEX "/etc/brm/debian"
#define DEBIAN_DICT (64U << 20)
#define DEBIAN_OUT 65536U

/* ------------------------------------------------------------- memory */
/* xz-embedded's allocations: a bump arena, reset for every stream. */
static unsigned char *arena;
static unsigned int arena_used, arena_size;
void *xz_arena(size_t size)
{
    size = (size + 15) & ~15U;
    if (!arena || size > arena_size - arena_used) return 0;
    void *block = arena + arena_used;
    arena_used += (unsigned int)size;
    return block;
}
/* memory: [arena: dictionary][xz output][stanza/tar scratch][index or files] */
static unsigned char *xz_out, *scratch;
static unsigned int scratch_size;
static unsigned char *debian_free;   /* after the fixed buffers */
static unsigned int debian_free_size;
static int debian_memory(void)
{
    unsigned int fixed = DEBIAN_DICT + 65536 + DEBIAN_OUT + 2 * FILES_LIMIT + 262144;
    if (memory_size < fixed + (24U << 20)) return error("not enough memory for Debian packages (about 120 MiB)", 0);
    arena = memory; arena_size = DEBIAN_DICT + 65536;
    xz_out = memory + arena_size;
    scratch = xz_out + DEBIAN_OUT; scratch_size = 262144;
    debian_free = scratch + scratch_size; debian_free_size = memory_size - (unsigned int)(debian_free - memory);
    return 0;
}

/* ------------------------------------------------------------- an xz stream */
static struct xz_dec *xz;
static struct xz_buf xz_state;
static int (*xz_sink)(const unsigned char *data, unsigned int length);
static int xz_done;
static int xz_begin(int (*sink)(const unsigned char *, unsigned int))
{
    arena_used = 0;
    xz_crc32_init();
    xz_crc64_init();
    xz = xz_dec_init(XZ_DYNALLOC, DEBIAN_DICT);
    if (!xz) return -1;
    xz_sink = sink; xz_done = 0;
    xz_state.out = xz_out; xz_state.out_pos = 0; xz_state.out_size = DEBIAN_OUT;
    return 0;
}
/* 0 more please, 1 failed (message in bz.why), 2 the stream ended. */
static int xz_feed(const unsigned char *data, unsigned int length)
{
    if (xz_done) return length ? 0 : 2;   /* padding after the stream */
    xz_state.in = data; xz_state.in_pos = 0; xz_state.in_size = length;
    while (xz_state.in_pos < xz_state.in_size || xz_state.out_pos == xz_state.out_size) {
        enum xz_ret ret = xz_dec_run(xz, &xz_state);
        if (xz_state.out_pos) {
            if (xz_sink(xz_out, (unsigned int)xz_state.out_pos)) return 1;
            xz_state.out_pos = 0;
        }
        if (ret == XZ_STREAM_END) { xz_done = 1; return 2; }
        if (ret == XZ_MEM_ERROR || ret == XZ_MEMLIMIT_ERROR) return bundle_fail("the package needs more memory to unpack", 0);
        if (ret != XZ_OK && ret != XZ_UNSUPPORTED_CHECK) return bundle_fail("the package is damaged (xz)", 0);
    }
    return 0;
}

/* ------------------------------------------------------------- the package list */
static struct { char field[16]; unsigned int used, in_value, skip_line; char value[4096]; } stanza_line;
static struct {
    char name[96], version[64], file[200], size[16], sha[72], installed[16], description[100];
    char depends[2048], provides[512];
} stanza;
static unsigned char *index_out;
static unsigned int index_used, index_lines, list_received, list_size;
static int index_flush(void)
{
    if (index_used && barnix->append(DEBIAN_INDEX ".new", (const char *)index_out, (int)index_used)) return bundle_fail("cannot write ", DEBIAN_INDEX);
    index_used = 0;
    return 0;
}
static int index_put(const char *text)
{
    unsigned int n = len(text);
    if (index_used + n > 262144 && index_flush()) return 1;
    for (unsigned int i = 0; i < n; i++) index_out[index_used++] = (unsigned char)text[i];
    return 0;
}
/* "libc6 (>= 2.38), a | b:any" -> "libc6,a/b" */
static void relation_names(const char *in, char *out, unsigned int capacity)
{
    unsigned int n = 0;
    while (*in && n + 2 < capacity) {
        while (*in == ' ') in++;
        if (*in == '(' || *in == '[' || *in == '<') {   /* version, architecture or profile */
            char close = *in == '(' ? ')' : *in == '[' ? ']' : '>';
            while (*in && *in != close) in++;
            if (*in) in++;
            continue;
        }
        if (*in == ',' || *in == '|') { while (n && out[n - 1] == ' ') n--; out[n++] = *in == '|' ? '/' : ','; in++; continue; }
        if (*in == ':') { while (*in && *in != ' ' && *in != ',' && *in != '|' && *in != '(') in++; continue; }   /* :any */
        out[n++] = *in++;
    }
    while (n && (out[n - 1] == ' ' || out[n - 1] == ',')) n--;
    out[n] = 0;
    /* no spaces left inside names */
    unsigned int k = 0;
    for (unsigned int i = 0; i < n; i++) if (out[i] != ' ') out[k++] = out[i];
    out[k] = 0;
}
static int stanza_end(void)
{
    if (!stanza.name[0] || !stanza.file[0] || !stanza.sha[0]) { stanza.name[0] = 0; return 0; }
    for (char *d = stanza.description; *d; d++) if (*d == '|') *d = '/';
    const char *fields[9] = {stanza.name, stanza.version, stanza.file, stanza.size, stanza.sha, stanza.installed,
                             stanza.depends, stanza.provides, stanza.description};
    for (int i = 0; i < 9; i++) { if (index_put(fields[i]) || index_put(i < 8 ? "|" : "\n")) return 1; }
    index_lines++;
    stanza.name[0] = stanza.version[0] = stanza.file[0] = stanza.size[0] = stanza.sha[0] = 0;
    stanza.installed[0] = stanza.depends[0] = stanza.provides[0] = stanza.description[0] = 0;
    return 0;
}
static int stanza_field(void)
{
    char *v = stanza_line.value, *f = stanza_line.field;
    while (*v == ' ') v++;
    if (same(f, "Package")) copy(stanza.name, v, sizeof(stanza.name));
    else if (same(f, "Version")) copy(stanza.version, v, sizeof(stanza.version));
    else if (same(f, "Filename")) copy(stanza.file, v, sizeof(stanza.file));
    else if (same(f, "Size")) copy(stanza.size, v, sizeof(stanza.size));
    else if (same(f, "SHA256")) copy(stanza.sha, v, sizeof(stanza.sha));
    else if (same(f, "Installed-Size")) copy(stanza.installed, v, sizeof(stanza.installed));
    else if (same(f, "Description")) copy(stanza.description, v, sizeof(stanza.description));
    else if (same(f, "Pre-Depends") || same(f, "Depends")) {
        char names[2048];
        relation_names(v, names, sizeof(names));
        if (names[0]) {
            if (stanza.depends[0]) add(stanza.depends, sizeof(stanza.depends), ",");
            add(stanza.depends, sizeof(stanza.depends), names);
        }
    } else if (same(f, "Provides")) relation_names(v, stanza.provides, sizeof(stanza.provides));
    return 0;
}
/* Decoded bytes of Packages: lines, "Field: value", blank line ends a package. */
static int list_text(const unsigned char *data, unsigned int length)
{
    for (unsigned int i = 0; i < length; i++) {
        char c = (char)data[i];
        if (c == '\n') {
            if (!stanza_line.used && !stanza_line.skip_line) { if (stanza_end()) return 1; }
            else if (stanza_line.in_value) { stanza_line.value[stanza_line.used] = 0; stanza_field(); }
            stanza_line.used = 0; stanza_line.in_value = 0; stanza_line.skip_line = 0;
            continue;
        }
        if (stanza_line.skip_line) continue;
        if (!stanza_line.in_value) {
            if (!stanza_line.used && (c == ' ' || c == '\t')) { stanza_line.skip_line = 1; continue; }   /* continuation */
            if (c == ':') { stanza_line.field[stanza_line.used < 15 ? stanza_line.used : 15] = 0; stanza_line.used = 0; stanza_line.in_value = 1; continue; }
            if (stanza_line.used < 15) stanza_line.field[stanza_line.used] = c;
            stanza_line.used++;
            continue;
        }
        if (stanza_line.used + 1 < sizeof(stanza_line.value)) stanza_line.value[stanza_line.used++] = c;
    }
    return 0;
}
static int list_data(void *context, const void *data, unsigned int length)
{
    (void)context;
    list_received += length;
    download_total = list_size; progress(list_received);
    return xz_feed(data, length) == 1;
}
static int debian_sync(void)
{
    if (debian_memory()) return 1;
    for (unsigned int i = 0; i < sizeof(bz); i++) ((unsigned char *)&bz)[i] = 0;
    memset(&stanza, 0, sizeof(stanza)); memset(&stanza_line, 0, sizeof(stanza_line));
    index_out = scratch; index_used = index_lines = list_received = 0; list_size = 10U << 20; marks = 0;
    if (xz_begin(list_text)) return error("not enough memory for Debian packages", 0);
    barnix->mkdir("/etc/brm");
    barnix->write(DEBIAN_INDEX ".new", "", 0);
    print(15, " debian                   [");
    char why[160] = "";
    int failed = request(DEBIAN_LIST, list_data, why, sizeof(why), 0);
    while (marks < 20) { print(10, "#"); marks++; }
    print(15, "] ");
    if (!failed && !xz_done) { failed = 1; copy(why, T("the list ended too early"), sizeof(why)); }
    if (!failed && (stanza_end() || index_flush())) failed = 1;
    if (failed) {
        line(15, "");
        barnix->rm(DEBIAN_INDEX ".new");
        return error(bz.why[0] ? bz.why : "failed retrieving file: ", bz.why[0] ? 0 : why);
    }
    char text[24]; size_text(text, sizeof(text), (list_received + 1023) / 1024); print(15, text);
    print(15, ", "); number(15, index_lines); line(15, T(" packages"));
    barnix->rm(DEBIAN_INDEX);
    if (barnix->mv(DEBIAN_INDEX ".new", DEBIAN_INDEX)) return error("cannot write ", DEBIAN_INDEX);
    return 0;
}

/* ------------------------------------------------------------- the loaded list */
typedef struct { char *name, *version, *file, *sha, *depends, *provides, *description; unsigned int size, installed; } Deb;
static Deb *debs;
static unsigned int deb_count;
static unsigned int *deb_hash, *provide_hash;   /* slot -> index + 1 */
enum { DEB_HASH = 1U << 17 };
static unsigned int hash_text(const char *s, unsigned int n)
{
    unsigned int h = 2166136261U;
    for (unsigned int i = 0; i < n && s[i]; i++) h = (h ^ (unsigned char)s[i]) * 16777619U;
    return h;
}
static Deb *deb_find(const char *name, unsigned int n)
{
    if (!debs) return 0;
    for (unsigned int h = hash_text(name, n) & (DEB_HASH - 1);; h = (h + 1) & (DEB_HASH - 1)) {
        if (!deb_hash[h]) return 0;
        Deb *d = &debs[deb_hash[h] - 1];
        unsigned int k = 0;
        while (k < n && d->name[k] == name[k]) k++;
        if (k == n && !d->name[k]) return d;
    }
}
/* A package by name, or one that provides it. */
static Deb *deb_real(const char *name, unsigned int n)
{
    Deb *d = deb_find(name, n);
    if (d) return d;
    for (unsigned int h = hash_text(name, n) & (DEB_HASH - 1);; h = (h + 1) & (DEB_HASH - 1)) {
        if (!provide_hash[h]) return 0;
        unsigned int entry = provide_hash[h] - 1;
        Deb *p = &debs[entry & 0xfffff];
        const char *q = p->provides;
        unsigned int skip = entry >> 20;   /* which provided name */
        while (skip--) { while (*q && *q != ',') q++; if (*q) q++; }
        unsigned int k = 0;
        while (k < n && q[k] == name[k]) k++;
        if (k == n && (!q[k] || q[k] == ',')) return p;
    }
}
static char *split_field(char **at)
{
    char *start = *at, *p = start;
    while (*p && *p != '|' && *p != '\n') p++;
    char end = *p;
    *p = 0;
    *at = end ? p + 1 : p;
    return start;
}
static int debian_load(int sync_if_missing)
{
    if (debs) return 0;
    if (debian_memory()) return 1;
    int size = barnix->size(DEBIAN_INDEX);
    if (size < 0) {
        if (!sync_if_missing) return error("the Debian list is not downloaded: run sudo brm -Sy debian", 0);
        if (need_root()) return 1;
        heading("Downloading the list of Debian packages...");
        if (debian_sync()) return 1;
        size = barnix->size(DEBIAN_INDEX);
        if (size < 0) return 1;
    }
    unsigned int tables = 2 * DEB_HASH * 4, need = (unsigned int)size + 1 + tables + 80000 * sizeof(Deb);
    if (need > debian_free_size) return error("not enough memory for the Debian list", 0);
    char *text = (char *)debian_free;
    if (barnix->read(DEBIAN_INDEX, 0, text, (unsigned int)size) != size) return error("cannot read ", DEBIAN_INDEX);
    text[size] = 0;
    deb_hash = (unsigned int *)(debian_free + (((unsigned int)size + 16) & ~15U));
    provide_hash = deb_hash + DEB_HASH;
    debs = (Deb *)(provide_hash + DEB_HASH);
    memset(deb_hash, 0, tables);
    deb_count = 0;
    for (char *at = text; *at && deb_count < 80000;) {
        Deb *d = &debs[deb_count];
        d->name = split_field(&at); d->version = split_field(&at); d->file = split_field(&at);
        d->size = to_number(split_field(&at)); d->sha = split_field(&at); d->installed = to_number(split_field(&at));
        d->depends = split_field(&at); d->provides = split_field(&at); d->description = split_field(&at);
        if (!d->name[0]) continue;
        unsigned int h = hash_text(d->name, 0xffffffffU) & (DEB_HASH - 1);
        while (deb_hash[h]) h = (h + 1) & (DEB_HASH - 1);
        deb_hash[h] = ++deb_count;
    }
    for (unsigned int i = 0; i < deb_count; i++) {   /* virtual names, after real ones */
        unsigned int which = 0;
        for (const char *q = debs[i].provides; *q && which < 2048; which++) {
            unsigned int n = 0;
            while (q[n] && q[n] != ',') n++;
            unsigned int h = hash_text(q, n) & (DEB_HASH - 1);
            int duplicate = 0;
            while (provide_hash[h]) {
                unsigned int entry = provide_hash[h] - 1;
                const char *r = debs[entry & 0xfffff].provides;
                unsigned int skip = entry >> 20;
                while (skip--) { while (*r && *r != ',') r++; if (*r) r++; }
                unsigned int k = 0;
                while (k < n && r[k] == q[k]) k++;
                if (k == n && (!r[k] || r[k] == ',')) { duplicate = 1; break; }
                h = (h + 1) & (DEB_HASH - 1);
            }
            if (!duplicate) provide_hash[h] = (which << 20 | i) + 1;
            q += n; if (*q) q++;
        }
    }
    unsigned int used = (unsigned int)((unsigned char *)(debs + deb_count) - debian_free);
    debian_free += (used + 15) & ~15U; debian_free_size -= (used + 15) & ~15U;
    return 0;
}

/* ------------------------------------------------------------- versions */
/* dpkg's order: epoch, then upstream and revision with ~ before anything. */
static int order(char c)
{
    if (c >= '0' && c <= '9') return 0;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return c;
    if (c == '~') return -1;
    if (c) return c + 256;
    return 0;
}
static int compare_part(const char *a, const char *a_end, const char *b, const char *b_end)
{
    while (a < a_end || b < b_end) {
        int first = 0;
        while ((a < a_end && (*a < '0' || *a > '9')) || (b < b_end && (*b < '0' || *b > '9'))) {
            int ac = a < a_end ? order(*a) : 0, bc = b < b_end ? order(*b) : 0;
            if (ac != bc) return ac - bc;
            if (a < a_end) a++;
            if (b < b_end) b++;
        }
        while (a < a_end && *a == '0') a++;
        while (b < b_end && *b == '0') b++;
        while (a < a_end && *a >= '0' && *a <= '9' && b < b_end && *b >= '0' && *b <= '9') {
            if (!first) first = *a - *b;
            a++; b++;
        }
        if (a < a_end && *a >= '0' && *a <= '9') return 1;
        if (b < b_end && *b >= '0' && *b <= '9') return -1;
        if (first) return first;
    }
    return 0;
}
static int debian_compare(const char *a, const char *b)
{
    unsigned int ea = 0, eb = 0;
    const char *ca = a, *cb = b;
    for (const char *p = a; *p; p++) if (*p == ':') { ea = to_number(a); ca = p + 1; break; }
    for (const char *p = b; *p; p++) if (*p == ':') { eb = to_number(b); cb = p + 1; break; }
    if (ea != eb) return ea < eb ? -1 : 1;
    const char *ra = 0, *rb = 0;
    for (const char *p = ca; *p; p++) if (*p == '-') ra = p;
    for (const char *p = cb; *p; p++) if (*p == '-') rb = p;
    const char *ua_end = ra ? ra : ca + len(ca), *ub_end = rb ? rb : cb + len(cb);
    int r = compare_part(ca, ua_end, cb, ub_end);
    if (r) return r;
    return compare_part(ra ? ra + 1 : "", ra ? ra + 1 + len(ra + 1) : "", rb ? rb + 1 : "", rb ? rb + 1 + len(rb + 1) : "");
}

/* ------------------------------------------------------------- Barnix's own rules */
/* Never installed: Barnix has its own init, users and package database,
 * and nothing runs maintainer scripts. */
static const char *const skipped[] = {"debconf", "debconf-2.0", "init-system-helpers", "dpkg", "base-files",
    "usrmerge", "usr-is-merged", "sensible-utils", "adduser", "passwd", "login", "systemd", "systemd-sysv",
    "libpam-modules", "libpam-runtime", "install-info", "man-db", "ucf", 0};
/* Taken for granted by Debian (Essential), needed here. */
static const char *const extra[][4] = {{"libc6", "dash", "libc-bin", "netbase"}, {"fish", "ncurses-base", 0, 0},
    {"bash", "ncurses-base", 0, 0}, {"nano", "ncurses-base", 0, 0}, {"htop", "ncurses-base", 0, 0},
    {"less", "ncurses-base", 0, 0}, {"vim", "ncurses-base", 0, 0}, {"mc", "ncurses-base", 0, 0},
    /* TLS libraries: Debian only recommends the certificates, apt installs them anyway */
    {"libssl3t64", "ca-certificates", 0, 0}, {"libgnutls30t64", "ca-certificates", 0, 0},
    {"libcurl4t64", "ca-certificates", 0, 0}, {"libcurl3t64-gnutls", "ca-certificates", 0, 0},
    /* Graphical programs (games): the X server on /dev/fb0 and /dev/input, a
     * window manager that makes their windows full-screen, ALSA into /dev/dsp. */
    {"libx11-6", "xserver-xorg-core", "xserver-xorg-video-fbdev", "xserver-xorg-input-evdev"},
    {"libx11-6", "matchbox-window-manager", "libasound2-plugins", 0},
    {"libasound2t64", "libasound2-plugins", 0, 0}};
/* Dependencies a package does not need on Barnix (help pages, ps). */
static const char *const optional[][6] = {{"fish", "python3", "groff-base", "man-db", "procps", "bsdextrautils"}};
static int listed_in(const char *const *list, unsigned int count, const char *name, unsigned int n)
{
    for (unsigned int i = 0; i < count && list[i]; i++) {
        unsigned int k = 0;
        while (k < n && list[i][k] == name[k]) k++;
        if (k == n && !list[i][k]) return 1;
    }
    return 0;
}
static int is_skipped(const char *package, const char *name, unsigned int n)
{
    if (listed_in(skipped, sizeof(skipped) / sizeof(skipped[0]), name, n)) return 1;
    for (unsigned int i = 0; i < sizeof(optional) / sizeof(optional[0]); i++)
        if (same(optional[i][0], package) && listed_in(optional[i] + 1, 5, name, n)) return 1;
    return 0;
}

/* ------------------------------------------------------------- choosing */
static Deb *chosen[MAX_PACKAGES], *visiting_deb[64];
static int chosen_count;
static int installed_debian(const char *name)
{
    Package *p = find(local, local_count, name);
    return p != 0;
}
static int deb_visit(Deb *d, int asked, int depth)
{
    for (int i = 0; i < chosen_count; i++) if (chosen[i] == d) return 0;
    if (!asked && installed_debian(d->name)) return 0;
    for (int i = 0; i < depth; i++) if (visiting_deb[i] == d) return 0;
    if (depth >= 64) return error("dependencies go too deep: ", d->name);
    visiting_deb[depth] = d;
    for (unsigned int e = 0; e < sizeof(extra) / sizeof(extra[0]); e++) {
        if (!same(extra[e][0], d->name)) continue;
        for (int k = 1; k < 4 && extra[e][k]; k++) {
            Deb *x = deb_find(extra[e][k], len(extra[e][k]));
            if (x && deb_visit(x, 0, depth + 1)) return 1;
        }
    }
    for (const char *group = d->depends; *group;) {
        const char *end = group;
        while (*end && *end != ',') end++;
        /* skipped when any alternative is skipped; else one already chosen or installed, else the first there is */
        Deb *pick = 0; int skip = 0;
        for (const char *alt = group; alt < end;) {
            const char *stop = alt; while (stop < end && *stop != '/') stop++;
            unsigned int n = (unsigned int)(stop - alt);
            if (n && is_skipped(d->name, alt, n)) skip = 1;
            alt = stop < end ? stop + 1 : stop;
        }
        for (const char *alt = group; !skip && alt < end && !pick;) {
            const char *stop = alt; while (stop < end && *stop != '/') stop++;
            Deb *x = deb_real(alt, (unsigned int)(stop - alt));
            if (x && installed_debian(x->name)) { pick = x; break; }
            for (int i = 0; x && i < chosen_count; i++) if (chosen[i] == x) pick = x;
            alt = stop < end ? stop + 1 : stop;
        }
        for (const char *alt = group; !skip && alt < end && !pick;) {
            const char *stop = alt; while (stop < end && *stop != '/') stop++;
            pick = deb_real(alt, (unsigned int)(stop - alt));
            alt = stop < end ? stop + 1 : stop;
        }
        if (!skip && !pick) {
            char what[96]; unsigned int n = (unsigned int)(end - group);
            if (n >= sizeof(what)) n = sizeof(what) - 1;
            for (unsigned int i = 0; i < n; i++) what[i] = group[i];
            what[n] = 0;
            print(15, d->name); print(15, ": ");
            return error("nothing provides ", what);
        }
        if (pick && pick != d && deb_visit(pick, 0, depth + 1)) return 1;
        group = *end ? end + 1 : end;
    }
    if (chosen_count == MAX_PACKAGES) return error("too many packages", 0);
    chosen[chosen_count++] = d;
    return 0;
}

/* ------------------------------------------------------------- unpacking a .deb */
static struct {
    Deb *deb;
    int stage;                      /* 0 magic, 1 member header, 2 member data, 3 padding, 4 done */
    unsigned int got, member_left, odd;
    unsigned char header[60];
    int member;                     /* 0 skip, 1 xz, 2 plain tar */
    /* tar */
    unsigned char block[512]; unsigned int block_used;
    unsigned int entry_left, entry_pad;
    int entry_type, entry_write, data_member;
    char long_name[260], long_link[260], path[260], link[260];
    int have_long_name, have_long_link;
    unsigned int written_files;
} deb_io;
static int barnix_command(const char *path)
{
    if (!(path[0] == '/' && path[1] == 'u' && path[2] == 's' && path[3] == 'r' && path[4] == '/' &&
          path[5] == 'b' && path[6] == 'i' && path[7] == 'n' && path[8] == '/')) return 0;
    char list[64]; files_path(list, sizeof(list), path + 9);
    Package *p = find(local, local_count, path + 9);
    return p && (p->flags & BASE);
}
static int boring(const char *path)
{
    static const char *const prefixes[] = {"/usr/share/doc/", "/usr/share/man/", "/usr/share/locale/",
                                           "/usr/share/lintian/", "/usr/share/info/", "/usr/share/bug/", 0};
    for (int i = 0; prefixes[i]; i++) {
        unsigned int n = len(prefixes[i]), k = 0;
        while (k < n && path[k] == prefixes[i][k]) k++;
        if (k == n) return 1;
    }
    return 0;
}
static int remember_file(const char *path)
{
    unsigned int n = len(path);
    if (listed(bz.list, path)) return 0;
    if (bz.list_used + n + 2 >= FILES_LIMIT) return bundle_fail("the package has too many files", 0);
    copy(bz.list + bz.list_used, path, n + 1);
    bz.list_used += n; bz.list[bz.list_used++] = '\n'; bz.list[bz.list_used] = 0;
    bz.files++;
    return 0;
}
static unsigned int octal(const unsigned char *p, unsigned int n)
{
    unsigned int v = 0;
    for (unsigned int i = 0; i < n && p[i]; i++) if (p[i] >= '0' && p[i] <= '7') v = v * 8 + (p[i] - '0');
    return v;
}
/* A tar header: where the entry goes, and whether its data is written. */
static int tar_entry(void)
{
    unsigned char *h = deb_io.block;
    char name[260] = "";
    unsigned int size = octal(h + 124, 12), mode = octal(h + 100, 8);
    char type = (char)h[156];
    deb_io.entry_left = size; deb_io.entry_pad = (512 - size % 512) % 512; deb_io.entry_type = type; deb_io.entry_write = 0;
    if (type == 'L' || type == 'K' || type == 'x' || type == 'g') { deb_io.entry_write = 2; deb_io.link[0] = 0; deb_io.path[0] = 0; return 0; }   /* names in the data */
    if (deb_io.have_long_name) copy(name, deb_io.long_name, sizeof(name));
    else {
        if (h[345]) { unsigned int n = 0; while (n < 155 && h[345 + n]) { name[n] = (char)h[345 + n]; n++; } name[n++] = '/'; name[n] = 0; }
        unsigned int n = len(name);
        for (unsigned int i = 0; i < 100 && h[i] && n + 1 < sizeof(name); i++) name[n++] = (char)h[i];
        name[n] = 0;
    }
    char link[260] = "";
    if (deb_io.have_long_link) copy(link, deb_io.long_link, sizeof(link));
    else { unsigned int n = 0; while (n < 100 && h[157 + n]) { link[n] = (char)h[157 + n]; n++; } link[n] = 0; }
    deb_io.have_long_name = deb_io.have_long_link = 0;
    /* "./usr/bin/x" -> "/usr/bin/x" */
    const char *p = name;
    while (p[0] == '.' && p[1] == '/') p++;
    char path[260] = "/";
    while (*p == '/') p++;
    add(path, sizeof(path), p);
    unsigned int n = len(path);
    while (n > 1 && path[n - 1] == '/') path[--n] = 0;
    if (n <= 1 || contains_ci(path, "/../") || ends_with(path, "/..")) return 0;
    copy(deb_io.path, path, sizeof(deb_io.path));
    if (boring(path)) return 0;
    if (type == '5') { make_parents(path); unsigned int pos = 0; BarnixDirEntry e; if (barnix->directory(path, &pos, &e) < 0) barnix->mkdir(path); return 0; }
    if (!overwrite && barnix_command(path)) { warning(" (Barnix has its own; --overwrite replaces it)", path); return 0; }
    int ours = listed(bz.old_files, path) || listed(bz.list, path);
    if (!ours && !overwrite && exists(path) && type != '5') { warning(" is in the system already: kept", path); return 0; }
    if (make_parents(path)) return bundle_fail("cannot make the folder for ", path);
    if (type == '2') {   /* symbolic link */
        barnix->rm(path);
        if (barnix->symlink(link, path)) return bundle_fail("cannot make the link ", path);
        return remember_file(path);
    }
    if (type == '1') {   /* hard link: a copy here */
        const char *q = link; while (q[0] == '.' && q[1] == '/') q++;
        char target[260] = "/"; while (*q == '/') q++; add(target, sizeof(target), q);
        barnix->rm(path);
        if (barnix->cp(target, path)) return bundle_fail("cannot copy ", path);
        if (mode & 0111) make_executable(path);
        return remember_file(path);
    }
    if (type != '0' && type != 0 && type != '7') return 0;   /* devices, fifos */
    if (barnix->write(path, "", 0)) return bundle_fail("cannot write ", path);
    deb_io.entry_write = 1;
    deb_io.written_files++;
    if (remember_file(path)) return 1;
    if (mode & 0111) bz.mode = 0100755; else bz.mode = 0100644;
    copy(bz.path, path, sizeof(bz.path));
    return 0;
}
/* pax "N path=..." records: the long names of entries. */
static void pax_names(const char *text, unsigned int length, int global)
{
    (void)global;
    unsigned int at = 0;
    while (at < length) {
        unsigned int size = 0, start = at;
        while (at < length && text[at] >= '0' && text[at] <= '9') size = size * 10 + (unsigned int)(text[at++] - '0');
        if (!size || start + size > length) return;
        const char *record = text + at + 1;
        unsigned int record_length = start + size - at - 2;   /* without the space and newline */
        if (record_length > 5 && !memcmp(record, "path=", 5)) {
            unsigned int n = record_length - 5 < 259 ? record_length - 5 : 259;
            memcpy(deb_io.long_name, record + 5, n); deb_io.long_name[n] = 0; deb_io.have_long_name = 1;
        } else if (record_length > 9 && !memcmp(record, "linkpath=", 9)) {
            unsigned int n = record_length - 9 < 259 ? record_length - 9 : 259;
            memcpy(deb_io.long_link, record + 9, n); deb_io.long_link[n] = 0; deb_io.have_long_link = 1;
        }
        at = start + size;
    }
}
static unsigned int name_used;
static int tar_data(const unsigned char *data, unsigned int length)
{
    while (length) {
        if (deb_io.entry_left) {
            unsigned int take = length < deb_io.entry_left ? length : deb_io.entry_left;
            if (deb_io.entry_write == 1 && barnix->append(bz.path, (const char *)data, (int)take)) return bundle_fail("cannot write ", bz.path);
            if (deb_io.entry_write == 2) {   /* a long name or pax header, kept in scratch */
                for (unsigned int i = 0; i < take && name_used < 4095; i++) scratch[name_used++] = data[i];
            }
            data += take; length -= take; deb_io.entry_left -= take;
            if (!deb_io.entry_left) {
                if (deb_io.entry_write == 1 && (bz.mode & 0111) && make_executable(bz.path)) return bundle_fail("cannot make it executable: ", bz.path);
                if (deb_io.entry_write == 2) {
                    scratch[name_used] = 0;
                    if (deb_io.entry_type == 'L') { copy(deb_io.long_name, (const char *)scratch, sizeof(deb_io.long_name)); deb_io.have_long_name = 1; }
                    else if (deb_io.entry_type == 'K') { copy(deb_io.long_link, (const char *)scratch, sizeof(deb_io.long_link)); deb_io.have_long_link = 1; }
                    else if (deb_io.entry_type == 'x') pax_names((const char *)scratch, name_used, 0);
                    name_used = 0;
                }
                deb_io.entry_write = 0;
            }
            continue;
        }
        if (deb_io.entry_pad) {
            unsigned int take = length < deb_io.entry_pad ? length : deb_io.entry_pad;
            data += take; length -= take; deb_io.entry_pad -= take;
            continue;
        }
        unsigned int take = 512 - deb_io.block_used;
        if (take > length) take = length;
        memcpy(deb_io.block + deb_io.block_used, data, take);
        deb_io.block_used += take; data += take; length -= take;
        if (deb_io.block_used < 512) continue;
        deb_io.block_used = 0;
        int empty = 1;
        for (int i = 0; i < 512; i++) if (deb_io.block[i]) { empty = 0; break; }
        if (empty) continue;   /* the end blocks */
        name_used = 0;
        if (tar_entry()) return 1;
        if (!deb_io.entry_left && deb_io.entry_write == 1 && (bz.mode & 0111) && make_executable(bz.path))
            return bundle_fail("cannot make it executable: ", bz.path);
    }
    return 0;
}
static int deb_member_data(const unsigned char *data, unsigned int length)
{
    if (deb_io.member == 1) return xz_feed(data, length) == 1;
    if (deb_io.member == 2) return tar_data(data, length);
    return 0;
}
static int deb_bytes(void *context, const void *data, unsigned int length)
{
    (void)context;
    const unsigned char *in = data;
    sha256_update(&bz.hash, in, length);
    bz.received += length;
    progress(bz.received);
    while (length) {
        if (deb_io.stage == 0) {   /* "!<arch>\n" */
            if (*in != (unsigned char)"!<arch>\n"[deb_io.got]) return bundle_fail("this is not a Debian package", 0);
            in++; length--;
            if (++deb_io.got == 8) { deb_io.stage = 1; deb_io.got = 0; }
            continue;
        }
        if (deb_io.stage == 1) {
            deb_io.header[deb_io.got++] = *in++; length--;
            if (deb_io.got < 60) continue;
            deb_io.got = 0;
            unsigned int size = 0;
            for (int i = 48; i < 58 && deb_io.header[i] >= '0' && deb_io.header[i] <= '9'; i++) size = size * 10 + (deb_io.header[i] - '0');
            deb_io.member_left = size; deb_io.odd = size & 1;
            const char *name = (const char *)deb_io.header;
            deb_io.member = 0;
            if (!memcmp(name, "data.tar.xz", 11)) { deb_io.member = 1; if (xz_begin(tar_data)) return bundle_fail("not enough memory to unpack", 0); }
            else if (!memcmp(name, "data.tar ", 9) || !memcmp(name, "data.tar/", 9)) deb_io.member = 2;
            else if (!memcmp(name, "data.tar", 8)) return bundle_fail("this package is compressed in a way brm cannot unpack yet (zstd/gzip)", 0);
            if (deb_io.member) deb_io.data_member = 1;
            deb_io.stage = size ? 2 : 1;
            continue;
        }
        if (deb_io.stage == 2) {
            unsigned int take = length < deb_io.member_left ? length : deb_io.member_left;
            if (deb_member_data(in, take)) return 1;
            in += take; length -= take; deb_io.member_left -= take;
            if (!deb_io.member_left) deb_io.stage = deb_io.odd ? 3 : 1;
            continue;
        }
        if (deb_io.stage == 3) { in++; length--; deb_io.stage = 1; continue; }
    }
    return 0;
}
/* What maintainer scripts would make, as Barnix needs it. */
static int debian_extras(const Deb *d)
{
    if (same(d->name, "libc6") && !exists("/lib/ld-linux.so.2")) {
        make_parents("/lib/ld-linux.so.2");
        barnix->mkdir("/lib");
        if (!barnix->symlink("/usr/lib/i386-linux-gnu/ld-linux.so.2", "/lib/ld-linux.so.2")) remember_file("/lib/ld-linux.so.2");
    }
    if (same(d->name, "dash") && !exists("/bin/sh")) {
        barnix->mkdir("/bin");
        if (!barnix->symlink("/usr/bin/dash", "/bin/sh")) remember_file("/bin/sh");
        if (!exists("/usr/bin/sh") && !barnix->symlink("dash", "/usr/bin/sh")) remember_file("/usr/bin/sh");
    }
    if (same(d->name, "fish")) {
        static const char config[] = "# Barnix: /usr/bin/git is a Barnix program, not a Linux one;\n"
                                     "# the prompt does not ask it about repositories.\nfunction fish_vcs_prompt; end\n";
        const char *path = "/etc/fish/conf.d/barnix.fish";
        make_parents(path);
        if (!barnix->write(path, config, (int)sizeof(config) - 1)) remember_file(path);
    }
    if (same(d->name, "xserver-xorg-core")) {   /* the screen and input devices of Barnix, and x */
        static const char xorg_config[] =
            "# Barnix: the X server draws on /dev/fb0 and reads /dev/input (made by brm).\n"
            "Section \"ServerFlags\"\n    Option \"AutoAddDevices\" \"false\"\n"
            "    Option \"AutoEnableDevices\" \"false\"\n    Option \"DontVTSwitch\" \"true\"\nEndSection\n"
            "Section \"Device\"\n    Identifier \"Barnix screen\"\n    Driver \"fbdev\"\n"
            "    Option \"fbdev\" \"/dev/fb0\"\nEndSection\n"
            "Section \"Screen\"\n    Identifier \"screen\"\n    Device \"Barnix screen\"\nEndSection\n"
            "Section \"InputDevice\"\n    Identifier \"keyboard\"\n    Driver \"evdev\"\n"
            "    Option \"Device\" \"/dev/input/event0\"\nEndSection\n"
            "Section \"InputDevice\"\n    Identifier \"mouse\"\n    Driver \"evdev\"\n"
            "    Option \"Device\" \"/dev/input/event1\"\nEndSection\n"
            "Section \"ServerLayout\"\n    Identifier \"layout\"\n    Screen \"screen\"\n"
            "    InputDevice \"keyboard\" \"CoreKeyboard\"\n    InputDevice \"mouse\" \"CorePointer\"\nEndSection\n";
        static const char launcher[] =
            "#!/bin/sh\n"
            "# x PROGRAM [ARGUMENTS]: a Linux graphical program (a game) on the whole\n"
            "# screen: the X server, a window manager that makes windows full-screen,\n"
            "# then the program; all of it ends with the program. Made by brm.\n"
            "if [ $# -eq 0 ]; then echo \"usage: x PROGRAM [ARGUMENTS]\" >&2; exit 2; fi\n"
            "if [ -n \"$DISPLAY\" ]; then exec \"$@\"; fi\n"
            "export DISPLAY=:0 SDL_JOYSTICK_DISABLE_UDEV=1 SDL_JOYSTICK_HIDAPI=0   # also for xkbcomp, which the server runs\n"
            "rm -f /tmp/.X0-lock /tmp/.X11-unix/X0\n"
            "Xorg :0 -config /etc/X11/xorg.conf -keeptty -novtswitch -nolisten tcp -logfile /tmp/Xorg.0.log vt1 >/tmp/Xorg.out 2>&1 &\n"
            "server=$!\n"
            "waited=0\n"
            "while [ ! -e /tmp/.X11-unix/X0 ]; do\n"
            "    if ! kill -0 $server 2>/dev/null || [ $waited -ge 300 ]; then\n"
            "        echo \"x: the X server did not start (see /tmp/Xorg.0.log)\" >&2; exit 1\n"
            "    fi\n"
            "    sleep 0.1; waited=$((waited + 1))\n"
            "done\n"
            "matchbox-window-manager -use_titlebar no -use_cursor yes >/dev/null 2>&1 &\n"
            "manager=$!\n"
            "\"$@\"\n"
            "status=$?\n"
            "kill $manager $server 2>/dev/null\n"
            "wait\n"
            "exit $status\n";
        const char *path = "/etc/X11/xorg.conf";
        make_parents(path);
        if (!barnix->write(path, xorg_config, (int)sizeof(xorg_config) - 1)) remember_file(path);
        if (!barnix->write("/usr/bin/x", launcher, (int)sizeof(launcher) - 1)) {
            barnix->file_mode("/usr/bin/x", 0755);
            remember_file("/usr/bin/x");
        }
    }
    if (same(d->name, "libasound2-plugins")) {   /* ALSA programs play through /dev/dsp */
        static const char alsa_config[] = "# Barnix: ALSA programs play through /dev/dsp, the Barnix mixer (made by brm).\n"
                                     "pcm.!default {\n    type plug\n    slave.pcm \"barnix\"\n}\n"
                                     "pcm.barnix {\n    type oss\n    device \"/dev/dsp\"\n}\n";
        const char *path = "/etc/asound.conf";
        if (!barnix->write(path, alsa_config, (int)sizeof(alsa_config) - 1)) remember_file(path);
    }
    if (same(d->name, "ca-certificates")) {   /* update-ca-certificates: one file of all certificates */
        const char *bundle = "/etc/ssl/certs/ca-certificates.crt", *folder = "/usr/share/ca-certificates/mozilla";
        make_parents(bundle);
        barnix->write(bundle, "", 0);
        unsigned int position = 0; BarnixDirEntry entry;
        while (barnix->directory(folder, &position, &entry) > 0) {
            if (!ends_with(entry.name, ".crt")) continue;
            char path[300]; copy(path, folder, sizeof(path)); add(path, sizeof(path), "/"); add(path, sizeof(path), entry.name);
            int n = barnix->size(path);
            if (n <= 0 || (unsigned int)n >= scratch_size) continue;
            if (barnix->read(path, 0, scratch, (unsigned int)n) != n) continue;
            barnix->append(bundle, (const char *)scratch, n);
            if (scratch[n - 1] != '\n') barnix->append(bundle, "\n", 1);
        }
        remember_file(bundle);
    }
    return 0;
}
static int install_deb(Deb *d)
{
    for (unsigned int i = 0; i < sizeof(bz); i++) ((unsigned char *)&bz)[i] = 0;
    memset(&deb_io, 0, sizeof(deb_io));
    deb_io.deb = d;
    static Package as_package;
    memset(&as_package, 0, sizeof(as_package));
    copy(as_package.name, d->name, sizeof(as_package.name));
    copy(as_package.version, d->version, sizeof(as_package.version));
    copy(as_package.description, d->description, sizeof(as_package.description));
    copy(as_package.description_ru, d->description, sizeof(as_package.description_ru));
    copy(as_package.category, "debian", sizeof(as_package.category));
    bz.package = &as_package;
    char *old = (char *)debian_free;
    bz.list = (char *)debian_free + FILES_LIMIT;
    old[0] = 0; bz.list[0] = 0;
    if (find(local, local_count, d->name)) owned_files(&as_package, old, FILES_LIMIT);
    bz.old_files = old;
    sha256_init(&bz.hash);
    download_total = d->size; marks = 0;
    char url[400];
    copy(url, DEBIAN_MIRROR "/", sizeof(url)); add(url, sizeof(url), d->file);
    char why[160] = "";
    int failed = request(url, deb_bytes, why, sizeof(why), 0);
    while (marks < 20) { print(10, "#"); marks++; }
    print(15, "] ");
    char text[24]; size_text(text, sizeof(text), (bz.received + 1023) / 1024); line(15, text);
    unsigned char digest[32]; char sha[65];
    sha256_final(&bz.hash, digest); hex(digest, sha);
    if (!failed && (!deb_io.data_member || deb_io.stage != 1 || (deb_io.member == 1 && !xz_done)))
        { failed = 1; copy(bz.why, T("the package ended too early"), sizeof(bz.why)); }
    if (!failed && (bz.received != d->size || !same(sha, d->sha)))
        { failed = 1; copy(bz.why, T("invalid or corrupted package (checksum): "), sizeof(bz.why)); add(bz.why, sizeof(bz.why), d->name); }
    if (!failed) debian_extras(d);
    if (failed) {
        remove_listed(bz.list, old);
        return error(bz.why[0] ? bz.why : "failed retrieving file: ", bz.why[0] ? 0 : why);
    }
    remove_listed(old, bz.list);
    char path[64];
    barnix->mkdir("/etc/brm"); barnix->mkdir("/etc/brm/files");
    files_path(path, sizeof(path), d->name);
    if (barnix->write(path, bz.list, (int)bz.list_used)) return error("cannot write ", path);
    print(15, "    "); number(15, bz.files); line(15, T(" files"));
    return remember(&as_package);
}

/* ------------------------------------------------------------- the operations */
static int is_debian(const char *name) { return name[0] == 'd' && name[1] == 'e' && name[2] == 'b' && name[3] == 'i' &&
                                                name[4] == 'a' && name[5] == 'n' && name[6] == '/'; }
static int debian_install(const char *const *names, int count, int upgrade_only)
{
    if (need_root()) return 1;
    load_local();
    if (debian_load(1)) return 1;
    chosen_count = 0;
    for (int i = 0; i < count; i++) {
        const char *name = is_debian(names[i]) ? names[i] + 7 : names[i];
        Deb *d = deb_real(name, len(name));
        if (!d) return error("target not found: debian/", name);
        if (deb_visit(d, 1, 0)) return 1;
    }
    unsigned int total = 0, installed = 0;
    for (int i = 0; i < chosen_count; i++) { total += (chosen[i]->size + 1023) / 1024; installed += chosen[i]->installed; }
    unsigned int free_kib = 0, free_files = 0;
    if (barnix->disk_space && !barnix->disk_space("/usr", &free_kib, &free_files) &&
        (free_kib < installed + installed / 16 + 1024)) {
        char text[32];
        error("not enough free space on the disk", 0);
        size_text(text, sizeof(text), installed); print(15, T("    needed: ")); line(15, text);
        size_text(text, sizeof(text), free_kib); print(15, T("    free:   ")); line(15, text);
        return 1;
    }
    barnix->puts("");
    print(15, T("Packages")); print(15, " ("); number(15, (unsigned int)chosen_count); print(15, ")  ");
    for (int i = 0; i < chosen_count; i++) { print(11, chosen[i]->name); print(15, "-"); print(15, chosen[i]->version); print(15, "  "); }
    barnix->puts(""); barnix->puts("");
    char text[24];
    size_text(text, sizeof(text), total); print(15, T("Total Download Size:   ")); line(15, text);
    size_text(text, sizeof(text), installed); print(15, T("Total Installed Size:  ")); line(15, text);
    barnix->puts("");
    if (!confirm(upgrade_only ? "Proceed with the upgrade?" : "Proceed with installation?")) return 1;
    heading("Retrieving packages from Debian...");
    int failures = 0;
    for (int i = 0; i < chosen_count; i++) {
        char label[48] = " ";
        add(label, sizeof(label), chosen[i]->name); add(label, sizeof(label), "-"); add(label, sizeof(label), chosen[i]->version);
        while (len(label) < 26) add(label, sizeof(label), " ");
        print(15, label); print(15, "[");
        if (install_deb(chosen[i])) failures++;
    }
    barnix->sync();
    if (failures) return 1;
    print(10, T("Done. ")); line(15, T("Linux programs run by their name, like Barnix ones."));
    return 0;
}
/* -Syu: installed Debian packages with a newer version in the list. */
static int debian_upgrade(void)
{
    if (barnix->size(DEBIAN_INDEX) < 0) return 0;
    load_local();
    const char *names[MAX_PACKAGES];
    int n = 0;
    int have = 0;
    for (int i = 0; i < local_count; i++) if (same(local[i].category, "debian")) have = 1;
    if (!have) return 0;
    if (debian_load(0)) return 1;
    for (int i = 0; i < local_count; i++) {
        if (!same(local[i].category, "debian")) continue;
        Deb *d = deb_find(local[i].name, len(local[i].name));
        if (d && debian_compare(local[i].version, d->version) < 0) names[n++] = d->name;
    }
    if (!n) return 0;
    heading("Upgrading Debian packages...");
    return debian_install(names, n, 1);
}
static int debian_search(const char *query, int details)
{
    load_local();
    if (debian_load(1)) return 1;
    int shown = 0;
    for (unsigned int i = 0; i < deb_count; i++) {
        Deb *d = &debs[i];
        if (details ? !same(d->name, query) : !(contains_ci(d->name, query) || contains_ci(d->description, query))) continue;
        print(13, "debian/"); print(15, d->name); print(15, " "); print(10, d->version);
        Package *have = find(local, local_count, d->name);
        if (have) { print(11, T(" [installed")); if (!same(have->version, d->version)) { print(11, ": "); print(11, have->version); } print(11, "]"); }
        barnix->puts("");
        print(15, "    "); line(15, d->description);
        if (details) {
            char text[24];
            size_text(text, sizeof(text), (d->size + 1023) / 1024); print(15, T("    Download Size  : ")); line(15, text);
            size_text(text, sizeof(text), d->installed); print(15, T("    Installed Size : ")); line(15, text);
            print(15, T("    Depends On     : ")); line(15, d->depends[0] ? d->depends : "-");
        }
        if (++shown == 200 && !details) { line(14, T("... more: search for a longer name")); break; }
    }
    if (!shown) return error("target not found: debian/", query);
    return 0;
}
