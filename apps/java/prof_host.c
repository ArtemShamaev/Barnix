/* Host-only sampling profiler: BJVM_PROF=1 samples the running Java method
 * every millisecond and prints the top methods on SIGINT/SIGTERM or exit.
 * Samples count the method on top of the Java stack, natives it calls included. */
#include "jvm.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>
#include <time.h>

#define SLOTS 8192
static Method *seen[SLOTS];
static unsigned int count[SLOTS], total, idle;

static time_t start_time;
static int after_seconds;
static void sample(int sig)
{
    (void)sig;
    if (after_seconds && time(0) - start_time < after_seconds) return;
    Thread *t = thread_current;
    total++;
    if (!t || !t->fp || !t->fp->method) { idle++; return; }
    Method *m = t->fp->method;
    unsigned int h = (unsigned int)(((uintptr_t)m >> 4) * 2654435761U) % SLOTS;
    for (int i = 0; i < SLOTS; i++, h = (h + 1) % SLOTS)
        if (!seen[h] || seen[h] == m) { seen[h] = m; count[h]++; return; }
}
static int cmp(const void *a, const void *b) { return (int)count[*(const int *)b] - (int)count[*(const int *)a]; }
static void report(void)
{
    static int done;
    if (done) return;
    done = 1;
    int order[SLOTS], n = 0;
    for (int i = 0; i < SLOTS; i++) if (seen[i]) order[n++] = i;
    qsort(order, (size_t)n, sizeof(int), cmp);
    fprintf(stderr, "bjvm-prof: %u samples, %u without Java frame\n", total, idle);
    for (int i = 0; i < n && i < 40; i++) {
        Method *m = seen[order[i]];
        char name[256];
        fprintf(stderr, "%6.2f%%  %s.%s%s\n", count[order[i]] * 100.0 / (total ? total : 1), class_java_name(m->owner, name, sizeof(name)), m->name, m->desc);
    }
}
static void stop(int sig) { report(); _exit(0); (void)sig; }
__attribute__((constructor)) static void prof_start(void)
{
    if (!getenv("BJVM_PROF")) return;
    start_time = time(0);
    if (getenv("BJVM_PROF_AFTER")) after_seconds = atoi(getenv("BJVM_PROF_AFTER"));
    signal(SIGPROF, sample);
    signal(SIGINT, stop); signal(SIGTERM, stop);
    struct itimerval it = {{0, 1000}, {0, 1000}};
    setitimer(ITIMER_PROF, &it, 0);
}
