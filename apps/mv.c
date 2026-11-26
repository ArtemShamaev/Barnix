#include "file_args.h"
/* mv [-f] [-v] SOURCE... DESTINATION (several sources: into the folder) */
static int move(const char *source, const char *destination, int verbose)
{
    char target[512];
    copy_to(target, destination, sizeof(target));
    if (is_dir(destination)) {   /* into it, under the same name */
        const char *base = source;
        for (const char *q = source; *q; q++) if (*q == '/' && q[1]) base = q + 1;
        if (!same(target, "/")) add_to(target, "/", sizeof(target));
        add_to(target, base, sizeof(target));
        unsigned int n = (unsigned int)strlen(target);
        if (n > 1 && target[n - 1] == '/') target[n - 1] = 0;
    }
    if (!exists(source)) { complain("mv", "no such file", source); return 1; }
    if (barnix->size(target) >= 0 && !is_dir(target)) barnix->rm(target);   /* replaced, as on Linux */
    if (barnix->mv(source, target)) { complain("mv", "cannot move", source); return 1; }
    if (verbose) { barnix->print(15, source); barnix->print(15, " -> "); barnix->println(15, target); }
    return 0;
}
int main(int argc, const char *const *argv)
{
    unsigned int flags;
    int first;
    if (options(argc, argv, "fvin", &flags, &first)) return 1;
    if (argc - first < 2) return fail("usage: mv [-f] <source>... <destination>");
    const char *destination = argv[argc - 1];
    if (argc - first > 2 && !is_dir(destination)) { complain("mv", "not a folder", destination); return 1; }
    int failed = 0;
    for (int i = first; i < argc - 1; i++) failed |= move(argv[i], destination, (flags & 2) != 0);
    return failed;
}
