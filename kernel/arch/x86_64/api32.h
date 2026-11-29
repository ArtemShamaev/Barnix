#ifndef ARCH_X86_64_API32_H
#define ARCH_X86_64_API32_H
#include <stdint.h>
#include "app_abi.h"
/* Barnix programs are 32-bit code in a ring-0 compatibility segment (compat.S).
 * Runs the program's entry point with the API table turned into 32-bit thunks. */
int api32_run(unsigned int entry, BarnixAPI *api, int argc, const char *const *argv, void *stack_top);
/* Calls a 32-bit function f(a, b, c) of the running program. */
unsigned int compat_call(unsigned int function, unsigned int a, unsigned int b, unsigned int c);
#endif
