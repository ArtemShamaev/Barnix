#include "syscall.h"
/* kill, ignored signals and nanosleep; "spin" and "read" wait for Ctrl+C
 * (the QEMU test presses it: the shell must see status 130). */
#define CHECK(x) do { if (!(x)) return fail("signal probe failed: " #x); } while (0)
static int call4(unsigned int nr, unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    int result;
    __asm__ volatile("int $0x80" : "=a"(result) : "a"(nr), "b"(a), "c"(b), "d"(c), "S"(d) : "memory", "cc");
    return result;
}
static unsigned int milliseconds(void)
{
    unsigned int now[2];
    CALL(clock_gettime, 1, now, 0);   /* CLOCK_MONOTONIC */
    return now[0] * 1000U + now[1] / 1000000U;
}
static void nap(unsigned int ms)
{
    unsigned int request[2] = {ms / 1000U, ms % 1000U * 1000000U};
    CALL(nanosleep, request, 0, 0);
}
static volatile unsigned int counter;
int main(int argc, const char *const *argv)
{
    if (argc == 2 && equal(argv[1], "spin")) for (;;) counter++;
    if (argc == 2 && equal(argv[1], "read")) { char c; CALL(read, 0, &c, 1); return 3; }
    unsigned int start = milliseconds();
    nap(100);
    unsigned int slept = milliseconds() - start;
    CHECK(slept >= 100 && slept < 5000);
    /* A child that never stops computing is ended by kill. */
    int child = CALL(fork, 0, 0, 0);
    CHECK(child >= 0);
    if (!child) for (;;) counter++;
    nap(30);
    CHECK(CALL(kill, child, 0, 0) == 0);
    CHECK(CALL(kill, child, 15, 0) == 0);
    int status;
    CHECK(CALL(waitpid, child, &status, 0) == child && status == 15);
    CHECK(CALL(kill, child, 15, 0) == -3);
    /* SIGTERM ignored: only SIGKILL ends it. */
    child = CALL(fork, 0, 0, 0);
    CHECK(child >= 0);
    if (!child) {
        unsigned int action[5] = {1, 0, 0, 0, 0};   /* SIG_IGN */
        if (call4(__NR_rt_sigaction, 15, (unsigned int)action, 0, 8)) return 1;
        for (;;) counter++;
    }
    nap(30);
    CHECK(CALL(kill, child, 15, 0) == 0);
    nap(30);
    CHECK(CALL(kill, child, 0, 0) == 0);
    CHECK(CALL(kill, child, 9, 0) == 0);
    CHECK(CALL(waitpid, child, &status, 0) == child && status == 9);
    CHECK(text(1, "signals passed\n") == 0);
    return 45;
}
