#include "file_args.h"
/* mkdir [-p] [-v] [-m MODE] NAME... (-m is accepted; Barnix rights are per user) */
static int make(const char *name, int parents, int verbose)
{
    if (parents) {
        char path[512];
        copy_to(path, name, sizeof(path));
        for (char *q = path + 1; *q; q++) {
            if (*q != '/') continue;
            *q = 0;
            if (!is_dir(path)) barnix->mkdir(path);   /* one we may not read exists: the last step tells */
            *q = '/';
        }
        if (is_dir(path)) return 0;
    } else if (exists(name)) { complain("mkdir", "already exists", name); return 1; }
    if (barnix->mkdir(name)) { complain("mkdir", "cannot create folder", name); return 1; }
    if (verbose) { barnix->print(15, "mkdir: created "); barnix->println(15, name); }
    return 0;
}
int main(int argc, const char *const *argv)
{
    int parents = 0, verbose = 0, failed = 0, names = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (same(a, "-p") || same(a, "--parents")) parents = 1;
        else if (same(a, "-v") || same(a, "--verbose")) verbose = 1;
        else if (same(a, "-pv") || same(a, "-vp")) parents = verbose = 1;
        else if (same(a, "-m")) i++;
        else if (a[0] == '-' && a[1] == 'm') {}
        else if (a[0] == '-' && a[1] && !same(a, "--")) { complain("mkdir", "unknown option", a); return 1; }
        else if (same(a, "--")) { for (i++; i < argc; i++, names++) failed |= make(argv[i], parents, verbose); }
        else { names++; failed |= make(a, parents, verbose); }
    }
    if (!names) return fail("usage: mkdir [-p] <name>...");
    return failed;
}
