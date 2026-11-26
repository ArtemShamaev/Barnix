#include "syscall.h"
/* The child runs first after fork and computes without a system call for
 * far longer than a time slice. Only a preempting kernel lets the parent
 * write its "P" into the shared pipe before the child's "C". */
#define CHECK(x) do { if (!(x)) return fail("preempt probe failed: " #x); } while (0)
static volatile unsigned int counter;
int main(void)
{
    int fds[2];
    CHECK(CALL(pipe, fds, 0, 0) == 0);
    int child = CALL(fork, 0, 0, 0);
    CHECK(child >= 0);
    if (!child) {
        for (unsigned int i = 0; i < 100000000U; i++) counter++;
        return CALL(write, fds[1], "C", 1) == 1 ? 0 : 1;
    }
    CHECK(CALL(write, fds[1], "P", 1) == 1);
    char order[2];
    CHECK(CALL(read, fds[0], order, 1) == 1 && CALL(read, fds[0], order + 1, 1) == 1);
    int status;
    CHECK(CALL(waitpid, child, &status, 0) == child && status == 0);
    CHECK(order[0] == 'P' && order[1] == 'C');
    CHECK(text(1, "preemption passed\n") == 0);
    return 44;
}
