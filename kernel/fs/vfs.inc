/* Namespace routing over the ext2 engine. Only one image is cached: switching
 * volumes reloads it, while every mutation is already committed by ext2. */
#define MOUNT_COUNT 8
#define PATH_CAP 512
static struct { int used, type, ext4; DiskSelection disk; char path[PATH_CAP]; } mounts[MOUNT_COUNT];
static char working[PATH_CAP] = "/";
static int namespace_active, active_volume = -1;
enum { VOL_EXT, VOL_FAT };
static int active_type;   /* filesystem of the volume the engines point at */
/* ext2 and FAT32 engines share one API; the active volume picks one. */
static int vol_exec_check(const char *a) { return active_type == VOL_FAT ? fat_exec_check(a) : ext_exec_check(a); }
static int vol_size(const char *a) { return active_type == VOL_FAT ? fat_size(a) : ext_size(a); }
static int vol_read_inode(unsigned int a, unsigned int b, void *c, unsigned int d) { return active_type == VOL_FAT ? fat_read_inode(a, b, c, d) : ext_read_inode(a, b, c, d); }
static int vol_inode_of(const char *a, unsigned int *b) { return active_type == VOL_FAT ? fat_inode_of(a, b) : ext_inode_of(a, b); }
static int vol_inode_size(unsigned int a) { return active_type == VOL_FAT ? fat_inode_size(a) : ext_inode_size(a); }
static int vol_read(const char *a, unsigned int b, void *c, unsigned int d) { return active_type == VOL_FAT ? fat_read(a, b, c, d) : ext_read(a, b, c, d); }
static int vol_touch(const char *a) { return active_type == VOL_FAT ? fat_touch(a) : ext_touch(a); }
static int vol_write(const char *a, const char *b, int c) { return active_type == VOL_FAT ? fat_write(a, b, c) : ext_write(a, b, c); }
static int vol_pwrite(const char *a, unsigned int b, const void *c, unsigned int d, int e) { return active_type == VOL_FAT ? fat_pwrite(a, b, c, d, e) : ext_pwrite(a, b, c, d, e); }
static int vol_rm(const char *a) { return active_type == VOL_FAT ? fat_rm(a) : ext_rm(a); }
static int vol_mkdir(const char *a) { return active_type == VOL_FAT ? fat_mkdir(a) : ext_mkdir(a); }
static int vol_cd(const char *a) { return active_type == VOL_FAT ? fat_cd(a) : ext_cd(a); }
static int vol_getcwd(char *a, unsigned int b) { return active_type == VOL_FAT ? fat_getcwd(a, b) : ext_getcwd(a, b); }
static int vol_space(unsigned int *a, unsigned int *b) { return active_type == VOL_FAT ? fat_space(a, b) : ext_space(a, b); }
static int vol_stat(const char *a) { return active_type == VOL_FAT ? fat_stat(a) : ext_stat(a); }
static int vol_file_info(const char *a, FsFileInfo *b) { return active_type == VOL_FAT ? fat_file_info(a, b) : ext_file_info(a, b); }
static int vol_chmod(const char *a, unsigned int b) { return active_type == VOL_FAT ? fat_chmod(a, b) : ext_chmod(a, b); }
static int vol_append(const char *a, const char *b, int c) { return active_type == VOL_FAT ? fat_append(a, b, c) : ext_append(a, b, c); }
static int vol_cp(const char *a, const char *b) { return active_type == VOL_FAT ? fat_cp(a, b) : ext_cp(a, b); }
static int vol_mv(const char *a, const char *b) { return active_type == VOL_FAT ? fat_mv(a, b) : ext_mv(a, b); }
static int vol_hardlink(unsigned int a, const char *b, unsigned int c, const char *d) { return active_type == VOL_FAT ? fat_hardlink(a, b, c, d) : ext_hardlink(a, b, c, d); }
static int vol_move(unsigned int a, const char *b, unsigned int c, const char *d) { return active_type == VOL_FAT ? fat_move(a, b, c, d) : ext_move(a, b, c, d); }
static int vol_rmdir(const char *a) { return active_type == VOL_FAT ? fat_rmdir(a) : ext_rmdir(a); }
static int vol_sync(void) { return active_type == VOL_FAT ? fat_sync() : ext_sync(); }
static int vol_is_dir(const char *a) { return active_type == VOL_FAT ? fat_is_dir(a) : ext_is_dir(a); }
static int vol_link_info(const char *a, FsFileInfo *b) { return active_type == VOL_FAT ? fat_link_info(a, b) : ext_link_info(a, b); }
static int vol_readlink(const char *a, char *b, unsigned int c) { return active_type == VOL_FAT ? fat_readlink(a, b, c) : ext_readlink(a, b, c); }
static int vol_symlink(const char *a, const char *b) { return active_type == VOL_FAT ? fat_symlink(a, b) : ext_symlink(a, b); }
static int vol_getdents(const char *a, void *b, unsigned int c, unsigned int *d) { return active_type == VOL_FAT ? fat_getdents(a, b, c, d) : ext_getdents(a, b, c, d); }
static void vol_ls(void) { if (active_type == VOL_FAT) fat_ls(); else ext_ls(); }
static void vol_cat(const char *a) { if (active_type == VOL_FAT) fat_cat(a); else ext_cat(a); }
static void vol_pwd(void) { if (active_type == VOL_FAT) fat_pwd(); else ext_pwd(); }
static void vol_df(void) { if (active_type == VOL_FAT) fat_df(); else ext_df(); }
static int vol_ready(void) { return active_type == VOL_FAT ? fat_ready() : engine_ready(); }
static int vol_init(int type) { active_type = type; return type == VOL_FAT ? fat_init() : ext_init(); }
static void vol_drop(int type) { if (type == VOL_FAT) { f_mounted = 0; f_forget_files(); } else mounted = 0; }
static int normalize(const char *name, char *out)
{
    if (!name || !*name) return -1;
    char input[PATH_CAP * 2];
    int n = strlen(name);
    if (n >= PATH_CAP) return -1;
    input[0] = 0;
    if (*name != '/') { strcpy(input, working); if (strcmp(input, "/")) strcpy(input + strlen(input), "/"); }
    strcpy(input + strlen(input), name);
    int len = 1; out[0] = '/'; out[1] = 0;
    const char *p = input;
    while (*p) {
        while (*p == '/') p++;
        const char *start = p; while (*p && *p != '/') p++;
        int size = p - start;
        if (!size || (size == 1 && *start == '.')) continue;
        if (size == 2 && start[0] == '.' && start[1] == '.') {
            while (len > 1 && out[len - 1] != '/') len--;
            if (len > 1) len--;
        } else {
            if (size > MAX_NAME || len + size + 1 >= PATH_CAP) return -1;
            if (len > 1) out[len++] = '/';
            memcpy(out + len, start, size); len += size;
        }
        out[len] = 0;
    }
    return 0;
}
static int beneath(const char *path, const char *prefix)
{
    int n = strlen(prefix);
    return !strcmp(prefix, "/") || (!strncmp(path, prefix, n) && (!path[n] || path[n] == '/'));
}
static void namespace_start(void)
{
    if (namespace_active) return;
    memset(mounts, 0, sizeof(mounts));
    mounts[0].used = engine_ready(); mounts[0].type = VOL_EXT; mounts[0].ext4 = extent_fs; mounts[0].disk = disk_selection(); strcpy(mounts[0].path, "/");
    if (vol_getcwd(working, sizeof(working)) < 0) strcpy(working, "/");
    active_volume = mounts[0].used ? 0 : -1; namespace_active = 1;
}
static int volume_for(const char *path)
{
    int best = -1;
    for (int i = 0; i < MOUNT_COUNT; i++)
        if (mounts[i].used && beneath(path, mounts[i].path) &&
            (best < 0 || strlen(mounts[i].path) > strlen(mounts[best].path))) best = i;
    return best;
}
static int activate(int index)
{
    if (index < 0) return -1;
    if (active_volume != index) {
        disk_restore(mounts[index].disk); active_volume = -1;
        if (vol_init(mounts[index].type)) return -1;
        active_volume = index;
    }
    return vol_ready() ? 0 : -1;
}
static int route(const char *name, char *local, int parent)
{
    char path[PATH_CAP];
    if (normalize(name, path)) return -1;
    int v = volume_for(path);
    if (activate(v)) return -1;
    const char *p = path + (strcmp(mounts[v].path, "/") ? strlen(mounts[v].path) : 0);
    if (!*p) p = "/";
    strcpy(local, p);
    cwd = ROOT_INO;
    if (parent) {
        char *slash = local;
        for (char *s = local; *s; s++) if (*s == '/') slash = s;
        char base[MAX_NAME + 1]; strcpy(base, slash + 1);
        if (!*base) return -1;
        if (slash == local) slash[1] = 0; else *slash = 0;
        if (vol_cd(local)) return -1;
        strcpy(local, base);
    }
    return v;
}
static int protects_mount(const char *name)
{
    char path[PATH_CAP]; if (normalize(name, path)) return 1;
    for (int i = 0; i < MOUNT_COUNT; i++)
        if (mounts[i].used && beneath(mounts[i].path, path)) return 1;
    return beneath(working, path);
}
int fs_init(void) { namespace_active = 0; active_volume = -1; strcpy(working, "/"); f_mounted = 0; active_type = VOL_EXT; return ext_init(); }
#define PATH_WRAPPER(fn, parent, mode) \
int fs_##fn(const char *name) { \
    if (!check_permission(name, mode)) return -13; \
    if (!namespace_active) return vol_##fn(name); \
    char local[PATH_CAP]; if (route(name, local, parent) < 0) return -1; \
    return vol_##fn(local); }
/* The size of a program one may run (x) is no secret: shells and Gouse
 * Prompt look commands up by it, though the bytes stay unreadable. */
int fs_size(const char *name) {
    if (!check_permission(name, 'r') && !check_permission(name, 'x')) return -13;
    if (!namespace_active) return vol_size(name);
    char local[PATH_CAP]; if (route(name, local, 0) < 0) return -1;
    return vol_size(local);
}
PATH_WRAPPER(exec_check, 0, 'x')
PATH_WRAPPER(stat, 0, 'r')
int fs_file_info(const char *name, FsFileInfo *info) {
    if (!info || (!check_permission(name, 'r') && !check_permission(name, 'w') &&
                  !check_permission(name, 'x'))) return -13;
    if (!namespace_active) return vol_file_info(name, info);
    char local[PATH_CAP]; if (route(name, local, 0) < 0) return -1;
    return vol_file_info(local, info);
}
int fs_link_info(const char *name, FsFileInfo *info) {
    if (!info || (!check_permission(name, 'r') && !check_permission(name, 'w') &&
                  !check_permission(name, 'x'))) return -13;
    if (!namespace_active) return vol_link_info(name, info);
    char local[PATH_CAP]; if (route(name, local, 0) < 0) return -1;
    return vol_link_info(local, info);
}
int fs_readlink(const char *name, char *out, unsigned int capacity) {
    if (!namespace_active) return vol_readlink(name, out, capacity);
    char local[PATH_CAP]; if (route(name, local, 0) < 0) return -2;
    return vol_readlink(local, out, capacity);
}
int fs_symlink(const char *target, const char *name) {
    if (!check_permission(name, 'w')) return -13;
    namespace_start();
    char local[PATH_CAP]; if (route(name, local, 1) < 0) return -1;
    return vol_symlink(target, local);
}
/* A hard link: name becomes another name of existing (same volume). */
int fs_link(const char *existing, const char *name) {
    if (!check_permission(existing, 'r') || !check_permission(name, 'w')) return -13;
    namespace_start();
    char src[PATH_CAP], dst[PATH_CAP];
    int from_volume = route(existing, src, 1);
    if (from_volume < 0) return -1;
    unsigned int from = cwd;
    int to_volume = route(name, dst, 1);
    if (to_volume < 0 || to_volume != from_volume) return -1;
    return vol_hardlink(from, src, cwd, dst);
}
int fs_chmod(const char *name, unsigned int mode) {
    if (!check_permission(name, 'w')) return -13;
    if (!namespace_active) return vol_chmod(name, mode);
    char local[PATH_CAP]; if (route(name, local, 0) < 0) return -1;
    return vol_chmod(local, mode);
}
PATH_WRAPPER(touch, 1, 'w')
int fs_mkdir(const char *name) {
    if (!check_permission(name, 'w')) return -13;
    namespace_start();
    char local[PATH_CAP]; if (route(name, local, 1) < 0) return -1;
    return vol_mkdir(local);
}
int fs_is_dir(const char *name) {
    if (!check_permission(name, 'x')) return 0;
    if (!namespace_active) return vol_is_dir(name);
    char local[PATH_CAP]; return route(name, local, 0) < 0 ? 0 : vol_is_dir(local);
}
int fs_rm(const char *name) {
    if (!check_permission(name, 'w')) return -13;
    if (!namespace_active) return vol_rm(name);
    char local[PATH_CAP]; if (protects_mount(name) || route(name, local, 1) < 0) return -1;
    return vol_rm(local);
}
int fs_rmdir(const char *name) {
    if (!check_permission(name, 'w')) return -13;
    if (!namespace_active) return vol_rmdir(name);
    char local[PATH_CAP]; if (protects_mount(name) || route(name, local, 1) < 0) return -1;
    return vol_rmdir(local);
}
int fs_read(const char *name, unsigned int offset, void *buffer, unsigned int size) {
    if (!check_permission(name, 'r')) return -13;
    if (!namespace_active) return vol_read(name, offset, buffer, size);
    char local[PATH_CAP]; if (route(name, local, 0) < 0) return -1;
    return vol_read(local, offset, buffer, size);
}
/* A file found once (permission and path), then read by its inode: what
 * Linux programs do with an open descriptor (thousands of small reads). */
int fs_open_read(const char *name, FsHandle *handle)
{
    if (!check_permission(name, 'r')) return -13;
    unsigned int size;
    if (!namespace_active) { handle->volume = -1; handle->inode = vol_inode_of(name, &size); }
    else {
        char local[PATH_CAP];
        handle->volume = route(name, local, 0);
        if (handle->volume < 0) return -1;
        handle->inode = vol_inode_of(local, &size);
    }
    return (int)handle->inode > 0 ? 0 : -1;
}
int fs_read_handle(const FsHandle *handle, unsigned int offset, void *buffer, unsigned int size)
{
    if (handle->volume >= 0 && (!namespace_active || activate(handle->volume))) return -1;
    return vol_read_inode(handle->inode, offset, buffer, size);
}
int fs_handle_size(const FsHandle *handle)
{
    if (handle->volume >= 0 && (!namespace_active || activate(handle->volume))) return -1;
    return vol_inode_size(handle->inode);
}
int fs_write_at(const char *name, unsigned int offset, const void *data,
                unsigned int size, int append) {
    if (!namespace_active) return vol_pwrite(name, offset, data, size, append);
    char local[PATH_CAP]; if (route(name, local, 1) < 0) return -1;
    return vol_pwrite(local, offset, data, size, append);
}
int fs_getdents(const char *name, void *buffer, unsigned int capacity, unsigned int *position) {
    if (!check_permission(name, 'r')) return -13;
    if (!namespace_active) return vol_getdents(name, buffer, capacity, position);
    char local[PATH_CAP]; if (route(name, local, 0) < 0) return -1;
    return vol_getdents(local, buffer, capacity, position);
}
#define WRITE_WRAPPER(fn) \
int fs_##fn(const char *name, const char *data, int size) { \
    if (!check_permission(name, 'w')) return -13; \
    if (!namespace_active) return vol_##fn(name, data, size); \
    char local[PATH_CAP]; if (route(name, local, 1) < 0) return -1; \
    return vol_##fn(local, data, size); }
WRITE_WRAPPER(write)
WRITE_WRAPPER(append)
int fs_cd(const char *name) {
    if (!check_permission(name, 'x')) return -13;
    if (!namespace_active) return vol_cd(name);
    char path[PATH_CAP]; if (normalize(name, path) || !fs_is_dir(path)) return -1;
    strcpy(working, path); return 0;
}
int fs_getcwd(char *out, unsigned int capacity) {
    if (!namespace_active) return vol_getcwd(out, capacity);
    unsigned int n = strlen(working) + 1;
    if (!out || n > capacity) return -34;
    strcpy(out, working); return n;
}
void fs_pwd(void) { if (!namespace_active) vol_pwd(); else println(WHITE, working); }
void fs_ls(void) {
    if (!check_permission(".", 'r')) { println(RED, "Permission denied"); return; }
    if (!namespace_active) { vol_ls(); return; }
    char local[PATH_CAP]; if (route(working, local, 0) >= 0 && !vol_cd(local)) vol_ls();
}
/* Free room of the filesystem that holds path (ABI 14 disk_space). */
int fs_space(const char *path, unsigned int *free_kib, unsigned int *free_files) {
    if (!namespace_active) return vol_space(free_kib, free_files);
    char local[PATH_CAP]; if (route(path && *path ? path : working, local, 0) < 0) return -1;
    return vol_space(free_kib, free_files);
}
void fs_df(void) {
    if (!namespace_active) { vol_df(); return; }
    char local[PATH_CAP]; if (route(working, local, 0) >= 0) vol_df();
}
void fs_cat(const char *name) {
    if (!check_permission(name, 'r')) { println(RED, "Permission denied"); return; }
    if (!namespace_active) { vol_cat(name); return; }
    char local[PATH_CAP]; if (route(name, local, 0) >= 0) vol_cat(local);
}
int fs_cp(const char *source, const char *dest) {
    if (!check_permission(source, 'r') || !check_permission(dest, 'w')) return -13;
    if (!namespace_active) return vol_cp(source, dest);
    char *buffer = file_scratch;
    int size = fs_size(source);
    if (size < 0 || (unsigned int)size > scratch_capacity || fs_size(dest) >= 0 ||
        fs_is_dir(dest) || fs_read(source, 0, buffer, size) != size) return -1;
    return fs_write(dest, buffer, size);
}
int fs_mv(const char *source, const char *dest) {
    if (!check_permission(source, 'w') || !check_permission(dest, 'w')) return -13;
    if (permissions_move_prepare(source,dest)) return -13;
    if (!namespace_active) return vol_mv(source, dest);
    char a[PATH_CAP], b[PATH_CAP];
    if (protects_mount(source) || normalize(source, a) || normalize(dest, b)) return -1;
    int va = volume_for(a), vb = volume_for(b);
    if (va != vb) return -1;
    char src[PATH_CAP], dst[PATH_CAP];
    if (route(source, src, 1) < 0) return -1;
    unsigned int parent = cwd;
    if (route(dest, dst, 1) < 0) return -1;
    unsigned int target = cwd;   /* another folder: vol_move */
    if(permissions_move_commit())return -1;
    /* Publishing ACLs changes the cached directory; select the source again. */
    if(route(source,src,1)<0)return -1;
    int result=target==parent?vol_mv(src,dst):vol_move(parent,src,target,dst);
    if(!result)permissions_move_finish();
    return result;
}
int fs_sync(void) {
    if (!namespace_active) return vol_sync();
    int result = 0;
    for (int i = 0; i < MOUNT_COUNT; i++) if (mounts[i].used && (activate(i) || vol_sync())) result = -1;
    return result;
}
int fs_mount(const char *device, const char *mountpoint) {
    if (!permissions_root()) return -13;
    namespace_start();
    char path[PATH_CAP]; if (normalize(mountpoint, path)) return -1;
    int root = !strcmp(path, "/"), slot = -1;
    for (int i = 0; i < MOUNT_COUNT; i++) {
        if (mounts[i].used && !strcmp(mounts[i].path, path)) { if (!root) return -1; slot = i; break; }
        if (!mounts[i].used && slot < 0) slot = i;
    }
    if (slot < 0 || (!root && !fs_is_dir(path))) return -1;
    if (root) for (int i = 0; i < MOUNT_COUNT; i++) if (mounts[i].used && strcmp(mounts[i].path, "/")) return -1;
    if (disk_select(device)) return -1;
    DiskSelection next = disk_selection(); active_volume = -1;
    for (int i = 0; i < MOUNT_COUNT; i++) if (mounts[i].used && i != slot && mounts[i].disk.id == next.id && mounts[i].disk.offset == next.offset) return -1;
    int type = fat_probe() ? VOL_FAT : VOL_EXT;
    if (vol_init(type)) { active_type = VOL_EXT; return -1; }
    mounts[slot].type = type; mounts[slot].ext4 = type == VOL_EXT && extent_fs;
    mounts[slot].used = 1; mounts[slot].disk = next; strcpy(mounts[slot].path, path);
    active_volume = slot;
    if (root) strcpy(working, "/");
    return 0;
}
int fs_unmount_path(const char *name) {
    if (!permissions_root()) return -13;
    namespace_start();
    char path[PATH_CAP]; if (normalize(name ? name : working, path)) return -1;
    int v = volume_for(path);
    if (v < 0 || (name && strcmp(path, mounts[v].path))) return -1;
    for (int i = 0; i < MOUNT_COUNT; i++)
        if (i != v && mounts[i].used && beneath(mounts[i].path, mounts[v].path)) return -1;
    disk_restore(mounts[v].disk); active_volume = -1;
    if (disk_present() && (activate(v) || vol_sync())) return -1;
    vol_drop(mounts[v].type); mounts[v].used = 0; active_volume = -1; mounted = 0; disk_deselect();
    if (beneath(working, mounts[v].path)) strcpy(working, "/");
    return 0;
}
int fs_unmount(void) { return fs_unmount_path(NULL); }
void fs_mount_info(void) {
    namespace_start(); int any = 0;
    for (int i = 0; i < MOUNT_COUNT; i++) if (mounts[i].used) {
        DiskSelection previous = disk_selection(); disk_restore(mounts[i].disk);
        print(WHITE, tr("mounted ")); print(WHITE, disk_name()); print(WHITE, tr(" on "));
        print(WHITE, mounts[i].path); println(WHITE, mounts[i].type == VOL_FAT ? " (fat32)" : mounts[i].ext4 ? " (ext4)" : " (ext2)"); disk_restore(previous); any = 1;
    }
    if (!any) println(WHITE, tr("no filesystem mounted"));
}
int fs_format(const char *device)
{
    if (!permissions_root()) return -13;
    namespace_start();
    if (disk_select_raw(device)) return -1;
    DiskSelection target = disk_selection(); active_volume = -1;
    for (int i = 0; i < MOUNT_COUNT; i++)
        if (mounts[i].used && mounts[i].disk.id == target.id &&
            target.offset < mounts[i].disk.offset + mounts[i].disk.sectors &&
            mounts[i].disk.offset < target.offset + target.sectors) return -1;
    return fs_format_selected();
}

void fs_disk_info(void) {
    if (namespace_active) {
        char local[PATH_CAP];
        if (route(working, local, 0) < 0) { println(RED, "no active device"); return; }
    }
    disk_info();
}

static void block_column(const char *value, unsigned int width)
{
    print(WHITE, value);
    unsigned int length = strlen(value);
    do { print(WHITE, " "); } while (++length < width);
}
static void block_number(unsigned int value, unsigned int width)
{
    print_uint(WHITE, value);
    unsigned int length = 1;
    for (unsigned int n = value; n >= 10; n /= 10) length++;
    do { print(WHITE, " "); } while (++length < width);
}
/* Inspect on-disk superblocks without replacing the active ext2 image or cwd.
 * Unknown/unsupported statistics are shown as '-', never as zero free space. */
void fs_lsblk(void)
{
    DiskSelection previous = disk_selection();
    int count = disk_device_count();
    println(WHITE, "NAME    TYPE SIZE_KiB  FSTYPE  USED_KiB  FREE_KiB  MOUNTPOINT");
    for (int i = 0; i < count; i++) {
        const char *name = disk_device_name(i);
        if (disk_select_raw(name)) continue;
        DiskSelection physical = disk_selection();
        const char *type = disk_type();
        uint64_t capacity = disk_capacity();
        const char *filesystem = "-", *point = "-";
        unsigned int total = 0, free = 0;
        int have_usage = 0;
        unsigned char super[512];
        if (!disk_select(name) && !disk_read(2, super) && get16(super + 56) == 0xef53 &&
            get32(super + 76) <= 1 && (!get32(super + 76) ||
            (!(get32(super + 92) & ~EXT_COMPAT_OK) && !(get32(super + 96) & ~EXT_INCOMPAT_OK) &&
             !(get32(super + 100) & ~EXT_RO_COMPAT_OK)))) {
            filesystem = get32(super + 76) && ((get32(super + 96) & 0x240) || (get32(super + 100) & 0x68)) ? "ext4" : "ext2";
            unsigned int shift = get32(super + 24);
            total = get32(super + 4); free = get32(super + 12);
            /* The physical capacity bounds multiplication and rejects corrupt
             * counts, including superblocks that extend past the device. */
            DiskSelection volume = disk_selection();
            unsigned int available = physical.sectors - volume.offset;
            if (shift <= 6 && total && free <= total && total <= (available >> (shift + 1))) {
                total <<= shift; free <<= shift; have_usage = 1;
            }
        }
        if (!strcmp(filesystem, "-")) {
            DiskSelection saved = disk_selection();
            if (!disk_select(name) && fat_probe()) filesystem = "fat32";
            disk_restore(saved);
        }
        DiskSelection volume = disk_selection();
        if (!namespace_active) {
            if (mounted && previous.id == volume.id && previous.offset == volume.offset &&
                previous.generation == volume.generation) point = "/";
        } else {
            for (int m = 0; m < MOUNT_COUNT; m++)
                if (mounts[m].used && mounts[m].disk.id == volume.id &&
                    mounts[m].disk.offset == volume.offset &&
                    mounts[m].disk.generation == volume.generation) { point = mounts[m].path; break; }
        }
        block_column(name, 8); block_column(type, 5);
        char capacity_text[21]; disk_u64toa(capacity >> 1, capacity_text);
        block_column(capacity_text, 10); block_column(filesystem, 8);
        if (have_usage) { block_number(total - free, 10); block_number(free, 10); }
        else { block_column("-", 10); block_column("-", 10); }
        println(WHITE, point);
    }
    disk_restore(previous);
}
