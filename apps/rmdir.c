#include "file_args.h"
/* rmdir [-p] [--ignore-fail-on-non-empty] NAME... */
int main(int argc, const char *const *argv)
{
    unsigned int flags;
    int first;
    if (options(argc, argv, "pvi", &flags, &first)) return 1;
    if (first == argc) return fail("usage: rmdir [-p] <name>...");
    int failed = 0;
    for (int i = first; i < argc; i++) {
        char path[512];
        copy_to(path, argv[i], sizeof(path));
        for (;;) {
            if (barnix->rmdir(path)) {
                if (!(flags & 4)) { complain("rmdir", "cannot remove (missing or not empty)", path); failed = 1; }
                break;
            }
            if (!(flags & 1)) break;
            char *slash = 0;   /* -p: its parents too */
            for (char *q = path; *q; q++) if (*q == '/') slash = q;
            if (!slash || slash == path) break;
            *slash = 0;
        }
    }
    return failed;
}
