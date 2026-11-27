# Barnix Linux ABI

Barnix keeps its own kernel and implements the Linux **i386** userspace ABI
well enough to run ordinary programs of a Linux distribution unchanged:
Debian 13 (trixie, i386) builds of bash, fish, Python 3.13, coreutils and
util-linux run with their shared libraries. The launcher accepts Linux ELF
directly (`./program`, or a name found in `/usr/bin`, `/bin`).

## Installing Linux programs

`brm` installs Debian programs with their libraries from BarnixRepo:

```text
sudo brm -Sy
sudo brm -S fish        fish, fish-common, libc6, libpcre2... in order
fish
```

Any other Debian package comes straight from Debian:

```text
brm -Ss debian/editor          search Debian (its list is downloaded once)
sudo brm -S debian/htop        htop and what it needs, checked by SHA-256
sudo brm -R htop               as any package; brm -Syu updates them too
```

brm keeps Debian's list in `/etc/brm/debian`, unpacks `.deb` files itself
(ar, `data.tar.xz` with xz-embedded, tar) and does what maintainer scripts
would for Barnix: `/bin/sh` (dash), `/lib/ld-linux.so.2`, the CA bundle of
`ca-certificates`. Barnix's own commands (`ls`, `cat`...) are kept.

BarnixRepo's `linux/apps.txt` lists the programs offered; its build runs
`scripts/debian_packages.py`, which resolves Depends/Pre-Depends, leaves out
documentation and Barnix's own commands, and writes one `.bpz` per Debian
package (symbolic links included). Libraries get the category `libs` and
BarnStore does not list them. For a quick test without brm:

```sh
python3 scripts/debian_packages.py /tmp/root fish bash coreutils
python3 tests/linux_run.py /tmp/root '/usr/bin/fish /script.fish' [--trace]
```

`--trace` (kernel command line `linux-trace`) prints every system call and
its result to the debug console.

## Executable formats

Static and dynamic ELF32 i386 `ET_EXEC` and `ET_DYN` (PIE) are loaded. A
`PT_INTERP` loader (`/lib/ld-linux.so.2`, a link into `/usr/lib`) is read
from the disk and started with the auxiliary vector glibc expects (`AT_PHDR`,
`AT_BASE`, `AT_ENTRY`, `AT_RANDOM`, `AT_HWCAP`, `AT_PLATFORM`, `AT_EXECFN`...).
`#!` scripts run their interpreter (four levels deep at most). ELF64 is
not supported yet.

## Address space

Linux processes own the addresses from 2 GiB to 3 GiB: stack (8 MiB at the
top), `mmap` areas (downwards), PIE programs and the `brk` heap (upwards).
A program linked at a fixed address below 2 GiB (0x08048000) gets the
4 MiB pieces its segments need; programs there must start at 32 MiB. Pages
are made when first touched, so reservations cost nothing. `mmap` supports
files (a private copy: writes to `MAP_SHARED` files are not written back),
`MAP_FIXED`, `MAP_FIXED_NOREPLACE`, `mremap` and `mprotect` including
`PROT_NONE`. `fork` copies memory; threads share it.

## Processes, threads and signals

Up to 64 threads per launch. `clone` covers fork, vfork (the parent waits
for exec or exit), `posix_spawn` and pthreads (`CLONE_VM`, `CLONE_THREAD`,
`CLONE_SETTLS`, `CLONE_CHILD_CLEARTID`); `futex` (wait, wake, requeue,
wake_op, bitsets, timeouts) backs mutexes, condition variables and joins.
Signals have handlers with the i386 frame layouts (`SA_SIGINFO`,
`SA_RESTART`, `SA_ONSTACK`, `sigreturn`, `rt_sigreturn`), masks,
`sigsuspend`, `kill`/`tkill`/`tgkill`, process groups and sessions. A
system call that has to wait (pipes, terminal, `poll`, `select`, `futex`,
`wait4`, `nanosleep`) gives the CPU to others; the timer preempts programs
every 10 ms.

## Files and the terminal

ext2 symbolic links are followed everywhere; `lstat`, `readlink`, `symlink`
and the `*at` calls with directory descriptors work. `/dev/null`,
`/dev/zero`, `/dev/urandom`, `/dev/tty`, `/dev/stdin` (and `/dev/fd/N`)
exist; `/etc/passwd` and `/etc/group` are made from Barnix's accounts when
the disk has none. 64 descriptors per process, pipes, `eventfd`.

The console is a Linux terminal (`TERM=linux`): termios modes, raw input
(keys arrive as the bytes a Linux console sends), Ctrl+C as `SIGINT` to the
foreground group, cursor and color sequences, and replies to the device
attribute and cursor position queries. In canonical mode with echo, reads
keep Barnix's own line editor (history, paste).

## /proc

`kernel/linux/linux_proc.c` makes `/proc` from the kernel's tables when a
file is read: `meminfo`, `stat`, `uptime`, `loadavg`, `cpuinfo`, `version`,
`mounts`, `sys/kernel/*` and friends, and for every process `/proc/PID`
with `stat`, `statm`, `status`, `cmdline`, `comm`, `maps`, `exe`, `cwd`,
`fd/`, `task/`. `/proc/self` and `/proc/thread-self` are links. `ps`, `top`,
`free`, `uptime` and `pgrep` from Debian's procps work; CPU time is counted
by the timer. Opening `/proc/self/fd/N` (or `/dev/stdin`) gives that
descriptor again, so `cat /dev/stdin` reads a pipe.

## Barnix commands from Linux programs

A Linux process may `execve` a Barnix program (native ABI), as fish or
bash do for `brm`, `devices` or `bnm`. The program runs at once while every
Linux process waits; its memory arena (where Linux page tables live) is
saved and put back around it. When standard output is the terminal it
prints to the screen as usual; otherwise what it prints is collected (up
to 1 MiB) and the process turns into a tiny program that writes it to its
standard output and exits with the program's status, so `brm -Q | wc -l`,
`set x (devices)` and `$status` behave as for any command. A piped
program's "press a key" prompts go on by themselves. `sudo COMMAND` asks
root's password and runs a Barnix command as root; Linux programs still run
as root only from bssh. Barnix programs do not read a pipe on standard
input.

Shells and scripts call the file commands the Linux way, so Barnix's
`mkdir` takes `-p` and several names, `rm` takes `-r` and `-f`, `rmdir`
takes `-p`, and `mv` moves into another folder (several sources into a
folder; the ext2 driver now moves files and folders between folders, which
Linux `rename` uses too). `uname` is one of the Barnix Linux commands.

## Games and graphical programs

Debian's graphical programs run as they are, on the whole screen:
`sudo brm -S debian/ltris`, then `ltris2` in bssh or fish. For a program
that needs libX11, brm also installs the X server (Xorg with its fbdev and
evdev drivers), matchbox-window-manager (it makes windows full-screen) and
the ALSA OSS plugin, and writes `/etc/X11/xorg.conf`, `/etc/asound.conf`
and `/usr/bin/x`. A program whose libraries include SDL, X11, OpenGL, GTK,
Qt and the like (its ELF's DT_NEEDED) is started through `x PROGRAM`, which
brings up the X server first and ends it with the program; `x` can be
typed too. 3D goes through Mesa's llvmpipe on the processor: simple 3D
games run, heavy ones are slow; there is no driver for a graphics card's
3D (NVIDIA's drivers are far beyond Barnix's means).

What the kernel gives the X server and the programs:

- `/dev/fb0`: the boot framebuffer (UEFI GOP) or, on a BIOS boot, QEMU's
  Bochs adapter switched to 1024x768x32; `mmap` maps the screen itself,
  the text console stays off it until the launch is over (KDSETMODE).
- `/dev/input/event0` (keyboard) and `event1` (mouse): evdev events from
  Barnix's key events (set-1 codes are Linux key codes) and mouse motion;
  while the keyboard is open keys go there, Ctrl+C included, and only
  Ctrl+Alt+Backspace ends everything.
- `/dev/dsp`: OSS sound into the Barnix mixer (HD Audio, AC'97): 8, 16 or
  32-bit samples at any rate, mono or stereo, the position (GETOPTR) and
  fragments the ALSA OSS plugin uses; a WAV header first sets the format.
- AF_UNIX sockets (`linux_unix.c`): stream, datagram and seqpacket, path
  and abstract names, socketpair, SO_PEERCRED; no descriptor passing yet.
- `epoll`, hard links, `link`, `clock_nanosleep` until an absolute time,
  real `getrlimit` limits, `mkdir` with its mode.

Reads of open files go by inode (`fs_open_read`): about 1 microsecond
instead of 100, which games loading thousands of small pieces need.

How a graphical launch goes, step by step:

1. bssh or fish sees that the program's ELF needs SDL, X11, GTK, Qt or
   OpenGL libraries and runs `x PROGRAM` instead.
2. `x` starts Xorg (fbdev driver on `/dev/fb0`, evdev on the two input
   devices) and matchbox-window-manager, waits for the display `:0`, runs
   the program with `DISPLAY=:0` (joystick probing through udev is off).
3. When the program ends, `x` stops the X server and gives the screen back
   to the text console. Ctrl+Alt+Backspace does the same by force.

To try it in QEMU: `make test-linux-games` installs LTris from a local
Debian repository, starts it, and checks the screenshot (many colors) and
the recorded sound (not silence).

## Network

IPv4 sockets over Barnix's network stack: TCP clients (blocking and
non-blocking `connect`, `send`/`recv`, `shutdown`, `poll`, `SO_ERROR`) and
UDP (`bind`, `sendto`, `recvfrom`, `sendmmsg`), through the direct system
calls and `socketcall`. glibc resolves names itself: `/etc/resolv.conf`
names the DNS server DHCP gave, `/etc/hosts` has localhost. curl, git,
OpenSSL (HTTPS with Debian's CA bundle) and Python's `urllib` work. The
stack is polled by the timer and the idle loop. 16 TCP connections at once.

## Not yet

- Listening IPv4 sockets (servers) and IPv6.
- Passing descriptors over AF_UNIX (SCM_RIGHTS) and SysV shared memory
  (some X clients want it; the X server works without).
- x86_64 Linux programs (the kernel itself is being moved to 64 bit; see
  the README).
- Write-back of shared file mappings, `/proc/net`, timers (`setitimer`,
  `timerfd`), inotify.
- 3D acceleration on graphics cards (llvmpipe on the processor is used).

## Migrated commands

These `/bin` programs now use Linux syscalls, run in ring 3 in Barnix and also
run as the same unmodified binaries on Linux:

`echo`, `pwd`, `cat`, `ls`, `touch`, `write`, `append`, `cp`, `true`, `false`.

Sources live in `userland/commands.c`, with a freestanding startup and syscall
wrappers. They do not link `BarnixAPI` or `barnixiolib`. `cat` preserves raw file
bytes and does not append a newline; `cp` continues to refuse existing targets.
`touch` currently creates a missing file without updating existing timestamps.
Other commands, including device tools, `cd` and the editor, still use the
legacy ABI. These are small commands, not full GNU coreutils implementations.

Bssh now accepts two-command foreground pipelines (`echo hello | cat`) and
`<`, `>`, `>>` for Linux programs. Single/double quotes and backslash escapes
protect literal arguments. A small embedded Linux ELF, built from
`userland/bssh-run.c`, wires descriptors, forks both stages, execs the commands,
and waits for both. It returns the last stage's status, including 128 + signal
for a fault. The parent and two stages occupy all three task slots; commands
that themselves fork may reach that limit. The helper is embedded in the kernel,
so existing disks do not need a new helper installed. Standalone legacy commands
keep the original launcher and can use quoted arguments, but cannot participate
in pipelines or redirections.

## Implemented kernel path

- Ring 3 with a hardware TSS, separate syscall stack, and protected supervisor
  mappings. User exceptions finish with status 139 and restore the caller;
  kernel exceptions stop with a diagnostic.
- `int 0x80` register/DF preservation, negative errno results, `exit/exit_group`.
- Aligned `argc/argv/envp` and auxv including `AT_PHDR`, `AT_PHENT`,
  `AT_PHNUM`, `AT_PAGESZ`, `AT_BASE`, `AT_ENTRY`, user/group IDs, `AT_SECURE` and `AT_EXECFN`.
  Program headers are copied to the stack if they are not mapped by PT_LOAD.
- Regular-file I/O, shared positions through `dup/dup2`, a subset of `fcntl`,
  scatter/gather I/O, `chdir/getcwd`, bounded `brk`, basic IDs and `uname`.
  Linux i386 `stat64`, `lstat64` and `fstat64` return ext2 metadata for files
  and directories; `fstat64` also identifies terminal and pipe descriptors.
  `open` accepts `O_LARGEFILE`.
- Anonymous `pipe`/`pipe2` with 4 KiB buffers, blocking `read/write/readv/writev`,
  `O_NONBLOCK`, `O_CLOEXEC`, `F_GETPIPE_SZ` and `FIONREAD`. Writes up to 4096 bytes
  (including all vectors of a `writev`) are atomic. Larger blocking writes
  continue across process switches; nonblocking writes may return a partial
  count. Empty reads wait for data or EOF; writers wait for buffer space.
  Forked and duplicated descriptors keep endpoints alive until their last
  reference closes, including automatic closes on exit and exec. A write with
  no readers terminates the writer with the default SIGPIPE action (status 13
  for `waitpid`, 141 for the launcher). General signal delivery is incomplete.
  There are at most 24 pipes per launch and 16 descriptors per process.
- Read-only directory descriptors and Linux i386 `getdents` records, including
  correct name offsets, record alignment, directory types and small-buffer errors.
- `execve` replaces the calling image without returning to its old entry point.
  ELF, executable mode bits, user vectors and strings are checked before commit.
  Invalid input leaves the old image and descriptors intact. Cwd and descriptors
  survive exec, except `FD_CLOEXEC`/`O_CLOEXEC` descriptors. Up to 64 arguments,
  64 environment entries and 8192 bytes of combined strings are accepted.
- `fork`, `waitpid` (specific child or any child, with optional `WNOHANG`),
  process IDs and cooperative `sched_yield`. A fork copies memory, registers,
  heap state and cwd; inherited descriptors share open-file descriptions.
  Exited children retain wait status until reaped. User faults terminate only
  the affected process, currently with SIGSEGV status.
- There are three process slots. Scheduling happens on yield, blocking wait,
  pipe I/O that must wait, exit or a user exception; the child runs first after fork.
  There is no timer preemption. Toolchain processes reserve 256 MiB per saved
  address space; use **at least 2 GiB RAM** for the GCC image.
- The synchronous launch returns to Bssh when no runnable processes remain;
  Bssh's cwd is restored then. Background jobs, full init/orphan lifecycle and
  sessions are not yet supported. Unsupported operations fail explicitly.
  If all remaining processes are waiting with no runnable peer, the launcher
  reports the deadlock, closes their descriptors and returns status 125.
  No blocked processes survive that return to Bssh.

## Validation

```sh
make test-process-shell    # process probes through the normal ISO and ATA disk
make test-exec             # fork/wait/exec, environment, FD inheritance and failures
make test-pipe             # Linux/Barnix pipes, exec pipeline, normal ISO and deadlock recovery
make test-pipeline         # Bssh syntax, native sh comparison, pipes/redirections in the ISO
make test-linux            # same ELF on Linux and Barnix, plus fault recovery
make test-linux-large-loader # 1 MiB ELF through execve and the normal launcher
make test-linux-commands   # all ten migrated command binaries on Linux
make test-linux-shell      # ./ launch, commands, legacy programs in the same VM
make test test-elf         # filesystem interoperability and ELF validation
```

Native tests require Linux i386 execution support; sandbox policies may block
these calls with SIGSYS. QEMU tests use temporary/RAM filesystems. Test payloads
and the selftest boot entry are linked only into `kernel-test.elf`, not the
normal kernel or ISO. The probe writes `linux-probe.dat` and exits with 37 on
success. To use it manually, install `userland/linux-probe.elf` into an offline
image with `scripts/install_apps.py`.

## Remaining work for Bash

Timer preemption, general signal delivery, job control and TTY/termios remain
incomplete. A CPU-bound process cannot be preempted. `clone` covers the
process-creation form used by glibc `posix_spawn`, not general Linux threading.
TLS and FPU/SSE context are supported for static glibc, but the user window
still has limited memory protection semantics. `execve` accepts supported
static ELF only: scripts with shebangs, dynamic interpreters and set-ID
execution are absent.
Longer pipelines, descriptor redirections, here-documents, command lists and
shell expansions are not implemented in Bssh. Terminal reads still block in
the kernel; pipeline sources should use files/input redirection when input is needed.
Named FIFOs, `poll/select`, asynchronous pipe I/O and pipe resizing are absent.

Ext2 currently limits files to 1 GiB and the volume to 5 GiB. File descriptions
store absolute paths rather than inode references; rename/unlink semantics,
permissions, special files, symlinks and precise filesystem errno mapping need
further work. Together with the ABI gaps above, these limitations prevent
running a normal Bash binary today.

## GCC inside Barnix

Barnix can run static i386 GCC 16.2.0 and binutils 2.47 in its Linux ABI. The
toolchain image contains `gcc`, `g++`, `cc1`, `cc1plus`, `as`, `ld`, headers,
32-bit glibc archives, and libstdc++ archives. GCC uses a 256 MiB process
window starting at `0x80000000`; the guest needs at least 2 GiB RAM for the
compiler, its child processes, and the filesystem image. Native compilation
requires static output placed in that window:

```sh
linux /usr/bin/gcc -static -no-pie -Wl,-Ttext-segment=0x80000000 -o hello hello.c
linux /usr/bin/g++ -std=c++23 -static -no-pie -Wl,-Ttext-segment=0x80000000 -o hello-cpp hello.cpp
```

Build the tool binaries from local upstream tarballs, then create the separate
384 MiB live image. The host also needs 32-bit glibc and libstdc++ development
headers and static archives.

```sh
python3 scripts/build_gcc_toolchain.py --sources /path/to/tarballs --work /path/to/build --jobs 4
make live-ext2-gcc.img GCC_BUILD=/path/to/build/gcc-build/gcc BINUTILS_BUILD=/path/to/build/binutils-build
make barnix-gcc.iso GCC_BUILD=/path/to/build/gcc-build/gcc BINUTILS_BUILD=/path/to/build/binutils-build
make run-cd-gcc
```

`python3 tests/linux_gcc_stdlib_test.py --gcc-build ... --binutils-build ...`
checks C/glibc and C++/libstdc++ compilation and execution inside QEMU. The
current ABI supports single-threaded static i386 programs; dynamic linking,
PIE, ELF64, and general Linux process compatibility remain incomplete. `bcc`
is a separate small self-hosted compiler.

## Removed obsolete code

`BarnixOld/` (the duplicate snapshot), the unused `kernel/` scaffold, the inactive
process-table stub, unused `ata.c/ata.h`, empty `io.c`, and old source versions
of the migrated commands were removed. Active drivers, remaining legacy tools,
custom application sources and persistent disk images were retained.

References: [ELF headers](https://refspecs.linuxfoundation.org/elf/gabi4+/ch4.eheader.html),
[ELF program loading](https://refspecs.linuxfoundation.org/elf/gabi4+/ch5.pheader.html),
[Linux TSS layout](https://github.com/torvalds/linux/blob/master/arch/x86/include/asm/processor.h).

Process ABI reference: [Linux execve semantics](https://man7.org/linux/man-pages/man2/execve.2.html).
Pipe ABI references: [pipe/pipe2](https://man7.org/linux/man-pages/man2/pipe.2.html),
[pipe I/O and atomicity](https://man7.org/linux/man-pages/man7/pipe.7.html),
[readv/writev](https://man7.org/linux/man-pages/man2/readv.2.html).
Shell behavior references: [Bash pipelines](https://www.gnu.org/software/bash/manual/html_node/Pipelines.html),
[quoting](https://www.gnu.org/software/bash/manual/html_node/Quoting.html).
