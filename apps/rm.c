#include "file_args.h"
/* rm [-r] [-f] [-v] NAME... */
static int force, verbose;
static int remove(const char *name, int recursive, int depth)
{
    if (is_dir(name)) {
        if (!recursive) { complain("rm", "is a folder (use -r)", name); return 1; }
        if (depth > 32) { complain("rm", "too deep", name); return 1; }
        int failed = 0;
        for (;;) {   /* the first entry again each time: the listing shrinks */
            unsigned int position = 0;
            BarnixDirEntry entry;
            int found = 0;
            while (barnix->directory(name, &position, &entry) > 0) {
                if (same(entry.name, ".") || same(entry.name, "..")) continue;
                char path[512];
                copy_to(path, name, sizeof(path));
                if (!same(path, "/")) add_to(path, "/", sizeof(path));
                add_to(path, entry.name, sizeof(path));
                if (remove(path, recursive, depth + 1)) { failed = 1; continue; }
                found = 1;
                break;
            }
            if (!found) break;
        }
        if (failed) return 1;
        if (barnix->rmdir(name)) { complain("rm", "cannot remove", name); return 1; }
    } else if (!exists(name)) {
        if (force) return 0;
        complain("rm", "no such file", name);
        return 1;
    } else if (barnix->rm(name)) { complain("rm", "cannot remove", name); return 1; }
    if (verbose) { barnix->print(15, "removed "); barnix->println(15, name); }
    return 0;
}
int main(int argc, const char *const *argv)
{
    unsigned int flags;
    int first;
    if (options(argc, argv, "rfvi", &flags, &first)) return 1;
    force = (flags & 2) != 0; verbose = (flags & 4) != 0;
    if (first == argc) return force ? 0 : fail("usage: rm [-r] [-f] <name>...");
    int failed = 0;
    for (int i = first; i < argc; i++) failed |= remove(argv[i], flags & 1, 0);
    return failed;
}
