#ifndef FS_H
#define FS_H
#define FS_BIOS_MAX_SECTORS 3906250000U /* 2 TB in decimal bytes */
#define FS_UEFI_MAX_SECTORS 3916015625U /* 2 TB + 5 GB */
#define FS_MAX_BLOCKS 489501953U       /* rounded down to 4 KiB blocks */
int fs_fdisk(int argc, const char *const *argv);
int fs_format_selected(void);
int fs_import_template(const void *image, unsigned int bytes);
/* Ext2 direct, singly, doubly and triply indirect blocks; files up to 1 GiB. */
#define FS_MAX_FILE_SIZE (1U * 1024U * 1024U * 1024U)
#define FS_MAX_EXECUTABLE_SIZE (64U * 1024U * 1024U)
typedef struct {
    unsigned int inode, mode, links, uid, gid, size, blocks;
    unsigned int atime, mtime, ctime;
} FsFileInfo;
int fs_file_info(const char *path, FsFileInfo *info);
/* The link itself (lstat), its target text (no zero added; length or -errno),
 * and a new link name -> target. Other calls follow links. */
int fs_link_info(const char *path, FsFileInfo *info);
int fs_readlink(const char *path, char *out, unsigned int capacity);
int fs_symlink(const char *target, const char *path);
int fs_chmod(const char *path, unsigned int mode);
int fs_init(void);
int fs_format(const char *device);
int fs_unmount_path(const char *path);
int fs_mount(const char *device, const char *mountpoint);
int fs_unmount(void);
void fs_mount_info(void);
int fs_file_size(const char *path);
int fs_pwrite(const char *path, unsigned int position, const void *bytes, unsigned int count, int append);
int fs_write_at(const char *path, unsigned int position, const void *bytes, unsigned int count, int append);
int fs_load_executable(const char *path, void *buffer, unsigned int capacity);
void fs_executable_path(char *path, unsigned int capacity);
int fs_exec_check(const char *name);
int fs_size(const char *name);
int fs_read(const char *name, unsigned int offset, void *buffer, unsigned int size);
/* A file opened for reading: found once, then read by inode. */
typedef struct { int volume; unsigned int inode; } FsHandle;
int fs_open_read(const char *name, FsHandle *handle);
int fs_read_handle(const FsHandle *handle, unsigned int offset, void *buffer, unsigned int size);
int fs_handle_size(const FsHandle *handle);
void fs_ls(void);
void fs_cat(const char *name);
int fs_touch(const char *name);
int fs_write(const char *name, const char *data, int size);
int fs_rm(const char *name);
int fs_mkdir(const char *name);
int fs_cd(const char *name);
void fs_pwd(void);
int fs_getcwd(char *out, unsigned int capacity);
void fs_df(void);
int fs_space(const char *path, unsigned int *free_kib, unsigned int *free_files);
void fs_disk_info(void);
void fs_lsblk(void);
int fs_stat(const char *name);
int fs_append(const char *name, const char *data, int size);
int fs_cp(const char *source, const char *destination);
int fs_mv(const char *source, const char *destination);
int fs_link(const char *existing, const char *name);   /* a hard link */
int fs_rmdir(const char *name);
int fs_sync(void);
void fs_bulk_begin(void);
int fs_bulk_end(void);
int fs_is_dir(const char *name);
int fs_getdents(const char *name, void *buffer, unsigned int capacity, unsigned int *position);
#endif
