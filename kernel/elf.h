#ifndef ELF_H
#define ELF_H
void elf_cache_recovery(void);
/* A program run through ABI 13 run() is about to read the keyboard. */
void elf_nested_input(void);
int elf_run(const char *name, int argc, const char *const *argv, int *status);
/* A Barnix program for a Linux process (exec from fish): runs it now; with
 * capture its output is returned instead of shown. 0 or -errno. */
void elf_linux_prepare(void);   /* its arena swap, at boot */
int elf_run_for_linux(const char *path, int argc, const char *const *argv, int capture,
                      const char **output, unsigned int *length, int *status);
#endif
