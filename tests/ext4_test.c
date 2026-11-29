/* ext4 images made by mke2fs: extent files (any tree depth), flex_bg, htree
 * folders, symlinks; then every kind of change, which must leave e2fsck happy. */
#define FS_FILE_BACKED
#define main original_main
#include "fs_test.c"
#undef main
#define PATTERN(i) ((unsigned char)((i) * 7 + (i) / 251))
static unsigned char back[4 << 20];
static void expect_pattern(const char *path, unsigned int offset, unsigned int count)
{
    CHECK(fs_read(path, offset, back, count) == (int)count);
    for (unsigned int i = 0; i < count; i++) CHECK(back[i] == PATTERN(offset + i));
}
static void make_pattern(unsigned char *out, unsigned int offset, unsigned int count)
{ for (unsigned int i = 0; i < count; i++) out[i] = PATTERN(offset + i); }
int main(int argc, char **argv)
{
    CHECK(argc == 3);
    disk_stream = fopen(argv[1], "r+b"); CHECK(disk_stream);
    mock_disk_sectors = mock_selection.sectors = 0; 
    for (const char *p = argv[2]; *p; p++) mock_selection.sectors = mock_selection.sectors * 10 + (*p - '0');
    CHECK(fs_init() == 0);
    CHECK(extent_fs);
    /* Existing extent files read natively. */
    CHECK(fs_size("/small") == 11); expect_cat("/small", "hello ext4\n\n");
    CHECK(fs_size("/big.bin") == 3000000); expect_pattern("/big.bin", 0, 1000000); expect_pattern("/big.bin", 2999000, 1000);
    CHECK(fs_size("/sparse.bin") == 2800 * 1024 + 1024);
    for (unsigned int k = 0; k < 700; k += 37) {
        expect_pattern("/sparse.bin", k * 4096, 1024);
        CHECK(fs_read("/sparse.bin", k * 4096 + 1024, back, 3072) == 3072 && !back[0] && !back[3071]);
    }
    char link[64]; CHECK(fs_readlink("/link", link, sizeof(link)) == 5 && !memcmp(link, "small", 5));
    CHECK(fs_size("/link") == 11);
    CHECK(fs_size("/folder/f0123") == 4); CHECK(fs_is_dir("/folder"));
    /* Changes inside a mapped extent keep the extents. */
    unsigned char chunk[5000]; make_pattern(chunk, 100, 5000);
    for (int i = 0; i < 5000; i++) chunk[i] ^= 0xff;
    CHECK(fs_pwrite("/big.bin", 100, chunk, 5000, 0) == 5100);
    CHECK(fs_read("/big.bin", 98, back, 10) == 10 && back[0] == PATTERN(98) && back[2] == (unsigned char)(PATTERN(100) ^ 0xff));
    /* Growing and rewriting converts the file but loses nothing. */
    CHECK(fs_pwrite("/big.bin", 0, "TAIL", 4, 1) == 3000004);
    CHECK(fs_size("/big.bin") == 3000004);
    expect_pattern("/big.bin", 5100, 1000000);
    CHECK(fs_read("/big.bin", 2999999, back, 5) == 5 && !memcmp(back + 1, "TAIL", 4));
    CHECK(fs_pwrite("/sparse.bin", 1024, "hole", 4, 0) == 1028);  /* into a hole of the deep tree */
    expect_pattern("/sparse.bin", 4096 * 5, 1024);
    CHECK(fs_read("/sparse.bin", 1024, back, 6) == 6 && !memcmp(back, "hole", 4) && !back[4]);
    CHECK(fs_append("small", "more\n", 5) == 0); expect_cat("/small", "hello ext4\nmore\n\n");
    /* Replacing and deleting extent files frees their blocks. */
    unsigned int before_kib, files; CHECK(fs_space("/", &before_kib, &files) == 0);
    CHECK(fs_write("/replace.bin", "tiny", 4) == 0 && fs_size("/replace.bin") == 4);
    CHECK(fs_rm("/old.bin") == 0 && fs_size("/old.bin") < 0);
    unsigned int after_kib; CHECK(fs_space("/", &after_kib, &files) == 0);
    CHECK(after_kib > before_kib + 1000);
    CHECK(fs_rm("/sparse.bin") == 0);
    /* Folders from Linux (with a hash index) take new names and lose names. */
    for (int i = 0; i < 40; i++) {
        char name[32]; strcpy(name, "/folder/new"); int n = strlen(name);
        name[n++] = '0' + i / 10; name[n++] = '0' + i % 10; name[n] = 0;
        CHECK(fs_write(name, "new!", 4) == 0);
    }
    CHECK(fs_rm("/folder/f0001") == 0 && fs_rm("/folder/f0100") == 0);
    CHECK(fs_mv("/folder/f0123", "/renamed") == 0 && fs_size("/renamed") == 4);
    CHECK(fs_mkdir("/folder/inner") == 0 && fs_write("/folder/inner/x", "x", 1) == 0);
    CHECK(fs_mv("/folder/inner", "/moved-dir") == 0 && fs_size("/moved-dir/x") == 1);
    CHECK(fs_rm("/link") == 0);
    CHECK(fs_symlink("/small", "/newlink") == 0);
    /* The result survives a remount. */
    CHECK(fs_init() == 0);
    CHECK(fs_size("/folder/new39") == 4 && fs_size("/folder/f0001") < 0 && fs_size("/folder/f0002") == 4);
    expect_pattern("/big.bin", 5100, 100000);
    CHECK(fclose(disk_stream) == 0);
    puts("ext4: extents, flex_bg, htree folders, conversion and remount passed");
    return 0;
}
