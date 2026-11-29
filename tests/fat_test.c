/* FAT32 engine on a mkfs.fat image: mount, long names, big files, rename,
 * move, delete and remount. tests/fat_test.py checks the result with fsck.fat. */
#define FS_FILE_BACKED
#define main original_main
#include "fs_test.c"
#undef main
static long atoi_(const char *s) { long n = 0; while (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0'; return n; }
static const char *strstr_(const char *h, const char *n)
{
    for (; *h; h++) { const char *a = h, *b = n; while (*a && *b && *a == *b) { a++; b++; } if (!*b) return h; }
    return 0;
}
static unsigned char pattern[1 << 20], back[1 << 20];
static int names(const char *dir, char *out, int capacity)
{
    unsigned char buffer[2048]; unsigned int position = 0; int length = 0;
    out[0] = 0;
    for (;;) {
        int n = fs_getdents(dir, buffer, sizeof(buffer), &position);
        CHECK(n >= 0);
        if (!n) break;
        for (int at = 0; at < n; at += buffer[at + 8] | (buffer[at + 9] << 8)) {
            const char *name = (const char *)buffer + at + 10;
            if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
            length += strlen(name) + 1; CHECK(length < capacity);
            strcpy(out + strlen(out), name); strcpy(out + strlen(out), "/");
        }
    }
    return length;
}
int main(int argc, char **argv)
{
    CHECK(argc == 3);
    disk_stream = fopen(argv[1], "r+b"); CHECK(disk_stream);
    mock_disk_sectors = mock_selection.sectors = (unsigned int)atoi_(argv[2]);
    for (unsigned int i = 0; i < sizeof(pattern); i++) pattern[i] = (unsigned char)(i * 31 + i / 251);
    CHECK(fs_mount("ram0", "/") == 0);
    char list[1024];
    CHECK(fs_write("/hello.txt", "hi", 2) == 0);
    CHECK(fs_size("/HELLO.TXT") == 2);                       /* case-insensitive */
    CHECK(fs_write("/Long File Name.Text", "abc", 3) == 0);   /* needs a long entry */
    CHECK(fs_write("/\xd0\xbf\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82.txt", "ru", 2) == 0);
    CHECK(fs_mkdir("/Docs") == 0);
    CHECK(fs_mkdir("/Docs/sub dir") == 0);
    CHECK(fs_write("/Docs/sub dir/big.bin", (const char *)pattern, sizeof(pattern)) == 0);
    CHECK(fs_size("/Docs/sub dir/big.bin") == (int)sizeof(pattern));
    CHECK(fs_read("/Docs/sub dir/big.bin", 12345, back, 700000) == 700000);
    CHECK(!memcmp(back, pattern + 12345, 700000));
    CHECK(fs_pwrite("/Docs/sub dir/big.bin", 1000, "XYZ", 3, 0) == 1003);
    CHECK(fs_pwrite("/Docs/sub dir/big.bin", 0, "END", 3, 1) == (int)sizeof(pattern) + 3);
    CHECK(fs_size("/Docs/sub dir/big.bin") == (int)sizeof(pattern) + 3);
    CHECK(fs_read("/Docs/sub dir/big.bin", 998, back, 8) == 8 && !memcmp(back + 2, "XYZ", 3) && back[0] == pattern[998]);
    CHECK(fs_read("/Docs/sub dir/big.bin", sizeof(pattern), back, 8) == 3 && !memcmp(back, "END", 3));
    CHECK(fs_pwrite("/sparse", 5000, "Z", 1, 0) == 5001);        /* hole reads as zeros */
    CHECK(fs_size("/sparse") == 5001);
    CHECK(fs_read("/sparse", 0, back, 5001) == 5001 && !back[0] && !back[4999] && back[5000] == 'Z');
    names("/", list, sizeof(list));
    CHECK(strstr_(list, "Long File Name.Text/") && strstr_(list, "hello.txt/") && strstr_(list, "Docs/"));
    CHECK(strstr_(list, "\xd0\xbf\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82.txt/"));
    CHECK(fs_mv("/hello.txt", "/renamed-with-a-long-name.txt") == 0);
    CHECK(fs_size("/hello.txt") < 0 && fs_size("/renamed-with-a-long-name.txt") == 2);
    CHECK(fs_mv("/Docs/sub dir", "/moved") == 0);             /* directory to another folder */
    CHECK(fs_size("/moved/big.bin") == (int)sizeof(pattern) + 3);
    CHECK(fs_mv("/moved", "/Docs/moved2") == 0);
    CHECK(fs_mv("/Docs", "/Docs/moved2/inside") != 0);        /* never into itself */
    CHECK(fs_cd("/Docs/moved2") == 0);
    char path[128]; CHECK(fs_getcwd(path, sizeof(path)) > 0 && !strcmp(path, "/Docs/moved2"));
    CHECK(fs_cd("/") == 0);
    CHECK(fs_rmdir("/Docs") != 0);                            /* not empty */
    CHECK(fs_rm("/Docs/moved2/big.bin") == 0);
    CHECK(fs_rmdir("/Docs/moved2") == 0 && fs_rmdir("/Docs") == 0);
    FsFileInfo info; CHECK(fs_file_info("/sparse", &info) == 0 && info.size == 5001 && (info.mode & 0170000) == 0100000);
    CHECK(fs_is_dir("/") && !fs_is_dir("/sparse"));
    unsigned int kib = 0, files = 0; CHECK(fs_space("/", &kib, &files) == 0 && kib > 1000);
    CHECK(fs_write("/bad:name", "x", 1) != 0);
    for (int i = 0; i < 200; i++) {                           /* directory growth */
        char name[40]; strcpy(name, "/many-files-with-long-names-"); int n = strlen(name);
        name[n++] = '0' + i / 100; name[n++] = '0' + i / 10 % 10; name[n++] = '0' + i % 10; name[n] = 0;
        CHECK(fs_write(name, "x", 1) == 0);
    }
    for (int i = 0; i < 200; i += 2) {
        char name[40]; strcpy(name, "/many-files-with-long-names-"); int n = strlen(name);
        name[n++] = '0' + i / 100; name[n++] = '0' + i / 10 % 10; name[n++] = '0' + i % 10; name[n] = 0;
        CHECK(fs_rm(name) == 0);
    }
    /* Relative names and open handles, as the shell and Linux programs use them. */
    CHECK(fs_mkdir("/work") == 0 && fs_cd("/work") == 0);
    CHECK(fs_write("note", "usbdata", 7) == 0 && fs_chmod("note", 0644) == 0 && fs_chmod("missing", 0644) != 0);
    CHECK(fs_size("note") == 7 && fs_read("note", 0, back, 7) == 7 && !memcmp(back, "usbdata", 7));
    FsHandle handle; CHECK(fs_open_read("note", &handle) == 0);
    CHECK(fs_handle_size(&handle) == 7 && fs_read_handle(&handle, 2, back, 5) == 5 && !memcmp(back, "bdata", 5));
    CHECK(fs_mkdir("deeper") == 0 && fs_write("deeper/inner.txt", "inside", 6) == 0);
    CHECK(fs_size("deeper/inner.txt") == 6 && fs_size("/work/deeper/inner.txt") == 6);
    CHECK(fs_cd("/") == 0);
    CHECK(fs_unmount_path("/") == 0);
    CHECK(fs_mount("ram0", "/") == 0);                        /* everything survives a remount */
    CHECK(fs_size("/renamed-with-a-long-name.txt") == 2);
    CHECK(fs_size("/many-files-with-long-names-001") == 1 && fs_size("/many-files-with-long-names-000") < 0);
    CHECK(fs_unmount_path("/") == 0);
    CHECK(fclose(disk_stream) == 0);
    puts("FAT32: names, big files, rename, move, delete, growth and remount passed");
    return 0;
}
