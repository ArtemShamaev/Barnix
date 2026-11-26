#ifndef FILE_ARGS_H
#define FILE_ARGS_H
/* Linux-style options for the file commands (mkdir -p, rm -rf, mv -f):
 * Linux scripts and shells such as fish call them that way. */
#include "command.h"

__attribute__((unused)) static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
__attribute__((unused)) static void copy_to(char *out, const char *in, unsigned int capacity)
{
    unsigned int n = 0;
    while (in[n] && n + 1 < capacity) { out[n] = in[n]; n++; }
    out[n] = 0;
}
__attribute__((unused)) static void add_to(char *out, const char *in, unsigned int capacity)
{
    unsigned int n = (unsigned int)strlen(out);
    if (n < capacity) copy_to(out + n, in, capacity - n);
}
__attribute__((unused)) static int is_dir(const char *path)
{
    unsigned int position = 0;
    BarnixDirEntry entry;
    return barnix->directory(path, &position, &entry) >= 0;
}
__attribute__((unused)) static int exists(const char *path) { return barnix->size(path) >= 0 || is_dir(path); }
/* Leading options: letters in known set bits (bit i for known[i]), "--"
 * ends them; *first is the first name. 0, or 1 after an unknown option. */
__attribute__((unused)) static int options(int argc, const char *const *argv, const char *known, unsigned int *flags, int *first)
{
    *flags = 0;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (same(argv[i], "--")) { i++; break; }
        if (argv[i][1] == '-') {   /* the long names scripts use */
            const char *word = argv[i] + 2;
            char letter = same(word, "parents") ? 'p' : same(word, "recursive") ? 'r' : same(word, "force") ? 'f' :
                          same(word, "verbose") ? 'v' : same(word, "ignore-fail-on-non-empty") ? 'i' : 0;
            const char *k = known;
            while (letter && *k && *k != letter) k++;
            if (!letter || !*k) { barnix->print(4, "unknown option: "); barnix->println(4, argv[i]); return 1; }
            *flags |= 1U << (k - known);
            continue;
        }
        for (const char *c = argv[i] + 1; *c; c++) {
            const char *k = known;
            char letter = *c == 'R' ? 'r' : *c;
            while (*k && *k != letter) k++;
            if (!*k) { barnix->print(4, "unknown option: "); barnix->println(4, argv[i]); return 1; }
            *flags |= 1U << (k - known);
        }
    }
    *first = i;
    return 0;
}
__attribute__((unused)) static void complain(const char *command, const char *what, const char *name)
{
    barnix->print(4, command); barnix->print(4, ": "); barnix->print(4, barnix->translate(what));
    barnix->print(4, ": "); barnix->println(4, name);
}
#endif
