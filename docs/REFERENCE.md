# Barnix: подробный справочник

Полное техническое описание системы: загрузка, файловая система, команды,
USB, тесты, BDK и приложения. Краткое введение — в [README](../README.md).

## Publish changes to GitHub

```sh
./scripts/update-repo.sh "Describe your changes"
```

The script checks that `origin` points to `github.com/ArtemShamaev/Barnix`,
fetches the remote state, stages **all non-ignored changes**, commits them, and
pushes the current branch. Without a message it uses `Update Barnix`. With no
changes it pushes existing commits without creating an empty commit. It works
when called from another directory and requires Git authentication already set
up (HTTPS credential helper or SSH agent); no token is stored in the script.

It stops on detached HEAD, unfinished Git operations, or a remote branch that
is ahead/diverged. It never force-pushes or automatically resolves conflicts.
If the remote has advanced, commit/stash local work and integrate the remote
changes manually before running it again. See `--help` for usage.

## Boot from CD/DVD

`make` builds **barnix.iso**, including GRUB, the kernel and a separate clean
**live-ext2.img** containing all shell commands in `/usr/bin`, plus `hello.elf` and `fileio.elf`. Burn the ISO **as a disc image** to CD-R/RW or DVD-R/RW and
select the optical drive in the computer's boot menu. It boots on Legacy BIOS and x64 UEFI. The installer
`barnix-setup.iso`, built by `make setup`, boots both ways too; its wizard also offers a live shell. The ISO uses GRUB's [bootable optical-disc support](https://www.gnu.org/software/grub/manual/grub/html_node/Making-a-GRUB-bootable-CD_002dROM.html).

GRUB offers two entries:

- **ATA disk or CD/DVD live fallback** (default): use a supported primary ATA
  ext2 disk if present; otherwise load the filesystem from the optical disc.
- **Live CD/DVD (RAM only)**: always use the bundled filesystem in memory,
  including when an ATA hard disk is attached.

In Live mode, file commands work but changes disappear on reboot. `sync`
confirms completion of RAM writes; it does not write to the CD/DVD or HDD.
The persistent `barnix-ext2.img` is not included in the ISO. GRUB reads the
optical medium and passes the ext2 image as a Multiboot module; the kernel
copies it into RAM before mounting. This does not add a general-purpose ATAPI
or ISO9660 driver for browsing other discs after boot.

```sh
make run-cd   # CD/DVD-only VM, no hard disk
make run      # ISO plus a persistent ATA ext2 disk
```

## Filesystems: ext4 and FAT32

`format DRIVE`, Barnix Setup and `make img` now create **ext4** volumes
(1 or 4 KiB blocks, up to 2.005 TB). The driver also mounts ext4 made by Linux:

- Understood features: `filetype`, `sparse_super`, `large_file`, `huge_file`,
  `dir_nlink`, `extra_isize`, `extents`, `flex_bg`, `dir_index`, `resize_inode`,
  `ext_attr`, `orphan_file` and a clean `has_journal`. Refused: `metadata_csum`,
  `uninit_bg`/`gdt_csum`, `64bit`, `meta_bg`, `bigalloc`, inline data, an unclean
  journal (`needs_recovery`) and block sizes other than 1 KiB. When making a disk for
  Barnix on Linux use

  ```sh
  mke2fs -t ext4 -b 1024 -O ^metadata_csum,^64bit,^uninit_bg /dev/DISK
  ```
- Files stored with **extents** are read directly (a tree of any depth, holes and
  unwritten extents read as zeros). Barnix writes new files with classic block maps,
  which every ext4 accepts; an extent file is converted to a block map the first time
  it must grow, shrink or get a new block, and freed without conversion when removed
  or replaced. Overwriting data that is already allocated changes no mapping.
  An edited indexed (htree) folder drops its index flag; `e2fsck -fD` rebuilds it.
- There is no journal replay or journalling: an unclean volume is refused until
  `e2fsck` has run on Linux, exactly as with ext2.

**FAT32** (flash drives, raw or in an MBR partition of type 0x0B/0x0C or a GPT
"basic data" partition) mounts like any other volume, for example
`mount usb0 /flash`. Reading and writing, long file names (UTF-8 in Barnix, UCS-2 on
disk), folders, rename and move work. Limits: 512-byte sectors, no
permissions (all files belong to root, mode 755; read-only files lose the write bits),
no links, `chmod` is accepted and ignored, new names up to 255 bytes, files up to 1 GiB. `devices lsblk` shows `fat32`.
FAT12/16, exFAT and NTFS are not supported. Tests: `make test-fat` (checked with
`fsck.fat`), `make test-ext4` (checked with `e2fsck`) and `python3 tests/fat_usb_test.py`
(real guest in QEMU).

The older description of the ext2 profile follows; the 268 KiB limits in it no longer
apply (files up to 1 GiB, double and triple indirect blocks, symlinks, hard links).

## Filesystem: ext2

Barnix now reads and writes real ext2 superblocks, group descriptors, allocation
bitmaps, inode tables, and directory entries. Images can be created with
`mke2fs` and inspected with `debugfs` and `e2fsck`.

`make` creates **barnix-ext2.img** when it is absent; `make run` attaches it as
the primary ATA disk. The old **barnix.img** is preserved. Its private Barnix
format is not ext2 and cannot be mounted by this driver; there is no automatic
conversion. Unknown, unsupported, or unclean images are rejected without
formatting them. If no supported ATA filesystem can be mounted, the kernel
loads the bundled ext2 filesystem from the CD/DVD into a writable RAM disk.

Supported profile:

- Raw filesystem at byte zero or the first Linux primary MBR partition,
  1 or 4 KiB blocks, up to **2.005 TB** across at most 15,000 block groups.
  A bounded block cache replaces the old whole-volume RAM copy.
- Ext2 revision 0 or 1; 128-byte or 256-byte inodes.
- Optional `filetype`, `sparse_super`, `large_file`, extents, `flex_bg`, and
  other feature flags listed in the driver; metadata checksums and 64-bit
  block addresses remain unsupported.
- Regular files up to **1 GiB**, using direct and indirect block maps or extents.
  Binary reads, sparse-file holes, copying, appending, truncation, removal,
  and symbolic links are supported.
- Directories can use direct and singly indirect blocks; navigation uses `cd name`,
  `cd ..`, and `cd /`. Bssh supports quoted names, including spaces.
- New names are limited to 255 bytes.
- The default image has 256 inodes, of which ext2 reserves 10 and `lost+found`
  occupies one: 245 are available before importing programs, fewer after importing `/bin`, configuration and example executables. Existing compatible images retain
  their files and gain the larger per-file limit without reformatting.

Create a separate compatible image (use a new filename):

```sh
truncate -s 2M example-ext2.img
mke2fs -t ext2 -F -b 1024 -I 128 -N 64 -O none,filetype example-ext2.img
```

While Barnix is stopped, inspect its disk with:

```sh
e2fsck -fn barnix-ext2.img
debugfs -R 'ls -l /' barnix-ext2.img
debugfs -R 'cat /example' barnix-ext2.img
```

All successful changes are flushed immediately. Before writing, Barnix marks
the superblock unclean, and restores the clean flag only after the operation
completes. Logical failures (no space, invalid name, unsupported file) roll
back in memory without disk writes. A disk I/O failure disables further
operations; repair the unmounted image with `e2fsck` before rebooting. This is
not journaling and does not provide atomic recovery after power loss.
Barnix has no wall clock yet, so new inode timestamps use the volume's stored
last-write time.

The implementation follows the [Linux ext2 documentation](https://cdn.kernel.org/doc/html/latest/filesystems/ext2.html)
and is checked against e2fsprogs rather than relying only on its own reader.

## Cyrillic, keyboard layouts and system language

Barnix stores text as UTF-8 and renders Russian Cyrillic glyphs directly in
the VGA text console. File names, file contents, command arguments and
translated diagnostics can contain `А-Я`, `а-я`, `Ё` and `ё`. Invalid UTF-8 is
displayed as `?` without corrupting the input buffer. Backspace removes the
whole UTF-8 character.

The keyboard starts in the English layout. Press `Shift+Alt` to switch between
English and Russian; the shortcut is edge-triggered, so holding either key or
receiving a repeated make code does not toggle repeatedly. Caps Lock and Shift
work in both layouts. The VGA font is initialized during kernel startup and
contains the complete Russian alphabet plus `№`.

The system language is configured in `/etc/sys-lang.cfg`:

```text
LANG=ru
```

`LANG=en` selects English. The parser also accepts a bare `ru` or `en`, UTF-8
config BOMs, blank lines and `#` comments, but rejects multiple or unknown
settings without changing the current language. `init` is an ELF command in
`/bin`; it rereads this file and applies a valid change immediately. It does
not reboot and does not change the current working directory. Newly generated
images contain `/etc/sys-lang.cfg` with `LANG=en`.

## GCC ELF applications (legacy Barnix ABI)

Build and try the bundled examples in Live mode:

```sh
make apps
make run-cd
```

At the Barnix prompt:

```text
./hello.elf hello-from-barnix
./fileio.elf
stat program.dat
```

`hello.elf` prints its arguments, checks initialized data and zero-initialized
BSS, and returns status 7. `fileio.elf` writes and verifies a binary file of
32768 bytes through the kernel API and returns 0. Both return to the shell.
New live and USB images also contain copies under `/usr/bin`. A bare command
name is looked up in `/usr/bin`, then in `/bin`, and loaded by the ELF loader, so
`hello.elf argument` and `/usr/bin/hello.elf argument` both execute the ELF file.
Shell commands, including `help`, `cd`, `mount`, `init`, `macro` and `panic`, are
separate ELF executables in `/usr/bin` (without an `.elf` suffix). `/bin` is kept
for your own programs and old disks; an absolute `/bin/NAME` that does not exist
runs `/usr/bin/NAME`, so old shortcuts and scripts keep working. The shell has no
built-in command handlers. Absolute and relative executable paths also work.
Ten basic commands now use Linux syscalls (see the ABI status above). Remaining
commands use kernel filesystem/device services through the Barnix ABI;
`cd` changes the shared working directory and persists after the program exits.
The loader caches validated boot copies of `mount`, `unmount` and `devices`
from the Live image so they remain executable after unmounting, device removal,
or switching to an older filesystem without `/usr/bin`. Other missing commands
report an error; there is no built-in fallback.

Existing persistent images are preserved. With QEMU stopped, run
`make install-apps` to install/update `/usr/bin` in `barnix-ext2.img` (old copies
in `/bin` are removed). Installation
validates a temporary copy before replacing the image, preserving other files.
For one custom program, use `make add-programm apps/calc.elf`; the target also
builds `apps/calc.elf` from `apps/calc.c` when it is missing or stale. The
program is installed as both `/usr/bin/calc.elf` and `/calc.elf`, with executable
permissions. `make add-programm PROGRAM=apps/calc.elf` is an equivalent form.
Back up important disk images before updating them. To update another offline
image, use `python3 scripts/install_apps.py IMAGE apps/bin/* apps/hello.elf apps/fileio.elf`.
Booting an old image before installing commands still permits `mount ram0 /`
to switch to the bundled Live filesystem.
The examples are included in every newly built Live image and newly created
ATA image. An existing `barnix-ext2.img` is never overwritten by a rebuild.
To import the examples into that image, stop QEMU first, then run (the target
names must not already exist):

```sh
debugfs -w -R 'write apps/hello.elf /hello.elf' barnix-ext2.img
debugfs -w -R 'write apps/fileio.elf /fileio.elf' barnix-ext2.img
e2fsck -fn barnix-ext2.img
```

Create `apps/myprog.c`, for example:

```c
#include "barnix_app.h"

int main(int argc, const char *const *argv)
{
    barnix->puts("My GCC program is running");
    if (argc > 1) barnix->puts(argv[1]);
    return 0;
}
```

Compile it with `make apps/myprog.elf` from the project root, or run `make
myprog.elf` inside `apps/`; the `.elf` file is produced from `myprog.c`. Then
import it into the stopped ATA
image with `debugfs -w -R 'write apps/myprog.elf /myprog.elf' barnix-ext2.img`.
Run `./myprog.elf argument` in Barnix. Add it to `APPS` in the makefile to
include it in the Live ISO instead.

The build uses GCC `-m32 -march=i386 -ffreestanding`, disables PIE, stack
protectors and floating-point/SIMD instructions, and statically links with
`apps/app.ld`. `apps/start.c` adapts the entry point to C `main`; `runtime.c`
supplies GCC's basic memory helpers. This is the **Barnix ABI**, not Linux:
ordinary Linux executables using glibc, Linux syscalls, a dynamic interpreter,
TLS or PIE cannot be run. There is no libc, heap allocator or C++ runtime.
Compiler helpers for operations such as 64-bit division require a suitable
32-bit freestanding library supplied by the application build.

The shared `include/abi/app_abi.h` defines API version 7: binary file I/O, console output,
filesystem operations, directory state, mount management and device queries.
It also provides configuration reload, localized message lookup, raw keyboard
events, nonblocking polling, timed waits, mouse state, screen blitting and cursor
positioning for full-screen applications.
Applications must be rebuilt against this version. The original prefix
(`puts`, `size`, `read`, `write`, `append`) remains in place. Names resolve in the shell's current directory. `read` returns
bytes read (including zero at EOF), `size` returns byte length, mutations return
0 on success; errors are negative (including -13 for denied access). File APIs preserve embedded zero bytes.

The legacy execution path accepts static little-endian ELF32 i386 `ET_EXEC` files. It
validates all load ranges and the executable entry point before copying any
segment, zeroes BSS, and rejects overlaps, invalid lengths, out-of-bounds loads,
dynamic linking and TLS. It reserves 16–20 MiB for one program, with the last
64 KiB used as a separate stack. The linker reserves this memory so GRUB modules
cannot overlap it. Use at least 64 MiB of RAM (the default VM uses 256 MiB).

Programs run synchronously at **ring 0**, without paging or process isolation.
An invalid memory access, infinite loop or privileged instruction can hang or
crash Barnix; only run trusted programs built for this ABI. A normal return from
`main` restores the kernel stack and reports the exit status in the shell.
This legacy execution path has no scheduler or recovery from application faults.
The separate experimental Linux ABI path is described above.

Format and compiler references: [ELF program loading](https://gabi.xinuos.com/v42/elf/07-pheader.html)
and [GCC link options](https://gcc.gnu.org/onlinedocs/gcc/Link-Options.html).

## Shell commands

| Command | Action |
| --- | --- |
| `ls`, `pwd` | List entries / print current directory |
| `mkdir name`, `cd name` | Create / enter a directory |
| `rmdir name` | Remove an empty directory |
| `touch name`, `cat name`, `rm name` | Create / read / remove a file |
| `write name text` | Replace file contents, creating the file if needed |
| `append name text` | Append text, creating the file if needed; no automatic newline |
| `cp source destination` | Copy a file to a new name in the current directory |
| `mv old new` | Rename a file or directory in the current directory |
| `stat name` | Display type and byte count; `stat .` inspects the current directory |
| `df` | Show free ext2 inodes, free blocks, and driver limits |
| `diskinfo` | Show storage backend, device sectors, and accessible sector count |
| `devices` | List RAM, IDE, USB, SATA/AHCI, NVMe, and VirtIO disks |
| `mount device /mountpoint` | Mount an ext2 device at `/` or an existing directory |
| `unmount` | Flush and unmount the current filesystem |
| `sync` | Confirm that the filesystem remains mounted; operations are synchronous |
| `poweroff` | Save the filesystem and turn the computer off through ACPI (`\_S5_`); any user |
| `reboot` | Save the filesystem and restart: ACPI reset register, port 0xCF9, keyboard controller |
| `acpi` | List ACPI tables (signature, address, length) and the FADT power fields |
| `./file.elf args` | Run a Barnix ELF32 application |
| `help`, `clear`, `echo text`, `panic`, `init` | Help, screen, output, halt test, and reload `/etc/sys-lang.cfg` |
| `macro file` | Full-screen UTF-8 text editor |

`cp` and `mv` reject existing destinations. Oversized writes and appends fail
without truncating the file. The shell accepts up to 127 characters per line.

Bssh supports a foreground pipeline of **two Linux commands**, plus input,
output and append redirection:

```text
echo hello | cat
echo first > result
echo second >> result
cat < result | cat > copy
echo "literal | > and spaces" > "two words"
```

Operators also work without spaces. Single/double quotes and backslash escapes
preserve literal arguments; adjacent quoted and unquoted text forms one argument.
Redirections are applied left to right, after pipe connections. The shell waits
for both commands and reports the last command's exit status. Syntax errors are
rejected before execution. There are at most eight redirections per command.

Pipelines and redirections require Linux programs. Legacy tools such as `cd`,
`help`, and the editor still work as standalone commands. Bssh does not support
longer pipelines, `&&`, `||`, background jobs, descriptor syntax such as `2>`,
here-documents, or expansions of variables, wildcards or command substitutions.
Terminal reads are still synchronous; use files or input redirection for pipe
sources that need input. This remains a small shell, not Bash.

`macro file` opens the full-screen Barnino System(s) Macro text editor. The
top line identifies the editor and the next line shows the file. The editor
supports UTF-8 text, Russian and English keyboard layouts, cursor movement
with the arrow keys, Backspace/Delete, and scrolling through the file. Its
bottom bar always shows the shortcuts: `Ctrl+S` saves, `Ctrl+Q` exits, and
`Ctrl+F` searches forward from the cursor. Saving writes the complete buffer
back to the file and keeps the editor open.

The shell completes a unique command when `Tab` is pressed. `Up` and `Down`
recall the last 16 non-empty commands; repeated adjacent commands are stored
only once. Completion and history are available in both keyboard layouts.

`barnixiolib/stdio.h` and `barnixiolib/stdio.c` provide a small stdio-like
library for Barnix ELF applications. It includes `putchar`, `puts`, `printf`,
`getchar`, `scanf`, `fopen`, `fclose`, `fread` and `fwrite`, backed by the Barnix ABI rather than
Linux file descriptors. Application targets link it automatically; include
`barnixiolib/stdio.h` when writing a program for this environment; the build
also maps ordinary `#include <stdio.h>` to this Barnix header. For example,
save `calc.c` under `apps/` and run `make apps/calc.elf`; this supplies the
freestanding flags, startup code and Barnix I/O library. The headers use paths
relative to the project, so they also work when included by an application
compiled from inside `apps/`.

Command-line arguments are available through `argument_count()`,
`argument_value(index)` and `argument_int(index, &value)` in the same header.
`argument_value(0)` is the name used to launch the program; invalid indexes
return `NULL`, and `argument_int` returns `0` only for a valid complete integer.

## USB flash drives

Barnix supports USB Mass Storage Bulk-Only Transport (SCSI, LUN 0,
512-byte sectors) on UHCI, OHCI, EHCI and xHCI controllers. UHCI/OHCI
handle low/full-speed ports; EHCI handles high-speed devices and hands direct
low/full-speed devices to companion controllers. xHCI handles USB 1.x/2.0/3.x
ports, including mice and storage behind USB hubs. The shared disk namespace
has 48 entries (`usb0`..`usb47`).

`devices` lists raw USB disks even when their filesystem cannot be mounted.
It also prints USB controller initialization counts and connected legacy ports
without a supported storage/mouse interface. Mounting requires the supported
ext2/ext4 or FAT32 profile, raw or in a supported partition (MBR types 0x83, 0x0B, 0x0C;
GPT Linux or Microsoft basic data). exFAT/NTFS, UAS-only storage,
USB keyboards and hubs on legacy controllers are not implemented. A working
USB port does not imply support for every USB device class.

USB reset/debounce uses the PIT hardware timer. EHCI/xHCI firmware ownership
handoff and OHCI ownership change run before device enumeration. Root-bus
64-bit MMIO BARs can use the existing low-address PCI allocator under UEFI;
bridge children still need firmware-assigned BARs below 4 GiB.

In QEMU, attach a flash image with a UHCI controller:

```sh
qemu-system-i386 -cdrom barnix.iso -device piix3-usb-uhci,id=uhci \
  -drive if=none,id=flashfile,file=flash.img,format=raw \
  -device usb-storage,bus=uhci.0,drive=flashfile,id=flash
```

Then use `devices` and `mount usb0 /` (or `mount usb0 /flash` for a FAT32 stick next
to the system disk). The mount operation validates the filesystem before
switching the active root; it never formats an unknown device. `unmount`
flushes the filesystem first, then clears the active device. If the USB device
is removed while mounted, the next filesystem operation detects the removal,
invalidates the cached filesystem, and refuses further I/O until another
device is mounted. Reconnecting a flash drive performs a new USB enumeration. USB names follow
controller/port order for legacy controllers; xHCI disks use the first free
entry after those ports. An xHCI disk name can change when several devices are
removed/reinserted. A fresh enumeration generation invalidates old mounts.

`mount ata0 /` and `mount ram0 /` switch back to the ATA or Live RAM filesystem.
Up to eight filesystems can be mounted at different paths. A mounted USB filesystem uses
the same ext2 limits as ATA: 1 KiB blocks, up to 268 KiB per regular file, and
up to 12 direct plus one singly indirect block. Changes are flushed through
SCSI READ(10)/WRITE(10) and SYNCHRONIZE CACHE commands.

Create a fresh virtual flash drive and automatically format it as ext2:

```sh
make usb-disk                         # creates barnix-usb.img
python3 scripts/make_usb_disk.py usb.img apps/hello.elf apps/fileio.elf
make run_usb                          # build and boot with barnix-usb.img
```

With no program arguments, the script imports `apps/*.elf` and `apps/bin/*`. The
image defaults to 2 MiB; `--size 5120` creates a sparse 5 GiB ext2 image.
An existing output is protected; pass `--force` when it is intentional to
reformat it. Attach `barnix-usb.img` to QEMU using the USB example above, then
run `devices` and `mount usb0 /` in the shell.

`make run_usb` starts QEMU with the UHCI controller and attaches the generated
image as a USB Mass Storage device. Set another image with
`make run_usb USB_DISK=/path/to/flash.img`.


## Tests

### Nova on BJVM

The Nova compiler supplied in `nova-lang.zip` is under `tools/nova`. Run
`make nova nova-check` on the host to build Java 8 compatible JAR files and
check the compiler. `make nova-image` adds the four source examples and their
JAR files to the Live image. In Barnix, run an example with
`java -jar /usr/share/nova/examples/hello.jar`. The compiler itself needs
host JDK 21 and ASM; BJVM executes the generated programs.

`make test` uses images created by `mke2fs`, imports Linux-side files through
`debugfs`, runs the real filesystem code with a sector-device mock, checks
exported contents, and runs `e2fsck -fn` after modifications. Tests cover both
ext2 revisions, both supported inode sizes, directory record variants, directory
growth, exhausted inodes/blocks, binary files up to 268 KiB, indirect blocks,
sparse files, truncation, name/file limits, rollback, rejected unsupported
objects, corrupt headers/records, and injected disk-write failures.

`make test-shell` boots the ISO in QEMU on a temporary ext2 image, exercises
shell commands, checks persistence after restart, and verifies the resulting
image with `e2fsck` and `debugfs`. It also tests CD/DVD-only boot, volatile
RAM writes across reboots, Live-only isolation from an attached ATA disk, and
fallback with an unsupported disk. GCC ELF examples are run from both Live and
ATA filesystems, checking arguments, return status, repeat loading/BSS clearing,
copying executables, and 32 KiB binary file I/O across reboot. No test writes to
the user's disk image.

`make test-install` verifies repeated offline installation, preservation of user
files and rollback on failed imports.

`make test-pipeline` tests quoting and syntax bounds, compares the Linux runner
with `sh` for supported pipelines/redirections, then exercises Bssh through
QEMU keyboard input. It checks binary output, last-command status, invalid
syntax, legacy rejection, process faults, cwd, repeated launches and live boot.

`make test-elf` tests the ELF validator with real GCC output and malformed
headers/segments, including out-of-bounds loads, entry points, overlap,
truncation, wrong architectures, PIE, TLS, and dynamic loading.

`make test-usb` boots QEMU with a USB Mass Storage image, tests enumeration,
raw and MBR-partitioned ext2, mounting, writing, ELF execution, unmounting,
reconnection, removal detection, and e2fsck validation.

`make test-lang` boots QEMU and verifies Cyrillic input/output, UTF-8 names and
contents, Shift+Alt layout switching, boot-time language selection and `init`.
`make test-text` covers the keyboard decoder, UTF-8 validation and config
parser without QEMU.

`make test-repo` verifies the publication script against temporary local bare
Git repositories, including ignored artifacts, new branches, remote updates,
diverged history and rejected URLs. It never contacts GitHub.

Build dependencies: GCC/binutils, grub-mkrescue and xorriso; ext2 image creation
and tests require e2fsprogs (`mke2fs`, `debugfs`, `e2fsck`), Python 3 for tests,
and QEMU for `test-shell`.

### ELF compatibility

The launcher selects Linux ABI for supported System V/Linux ELF32 i386 files
and legacy Barnix ABI for rebuilt files marked with standalone OSABI 255,
version 7. Linux loading supports standard virtual addresses such as
`0x08048000` within a bounded 4 MiB window, with a separate 256 MiB window for
large static toolchain binaries at `0x80000000`. i386 TLS and static glibc are
supported for single-threaded programs. Dynamic linking, PIE and ELF64 remain
unsupported. See [the compatibility status](README-LINUX-REWRITE.md) for GCC
image build commands, limits and tests.


### Additional disks and directory mounts

```sh
make img work       # create disks/work.img, an empty 2 MiB ext2 disk
make img backup SIZE_MIB=5120  # create a sparse 5 GiB ext2 disk
make run            # automatically attach both registered disks
```

The default disk is `disk1` (`ata0` remains an alias). The first two registered
images are `disk2` and `disk3`; the CD-ROM occupies IDE slot 3.
Further images use VirtIO (`virtio0` onwards), up to ten additional images total. Images are
registered in `disks/registry.json` and included on subsequent starts through
all `make run*` targets. This does not hot-plug disks into a running VM.
Existing images are never overwritten by `make img`. Names may contain ASCII
letters, digits, dots, underscores and hyphens; `make img NAME=work` also works.
Use `SIZE_MIB=2..1912117` to choose a new image size; the default remains 2 MiB.

Inside Barnix:

```text
devices
mkdir data
mount disk2 /data
write /data/note hello
cat /data/note
cd /data
pwd
cd ..
unmount /data
format disk2
mount disk2 /data
```

`format DRIVE` replaces the drive's filesystem with an empty ext2 volume sized
to the device, capped at **2.005 TB**. It accepts IDE, USB, SATA/AHCI, NVMe,
VirtIO and RAM devices, requires at least 2 MiB, and
refuses a drive mounted anywhere (including through an alias). Unmount it first.
Formatting starts at byte zero, replacing any partition table. Bytes beyond the
formatted volume are left untouched; this is not secure erasure. A tiny final block
group may be omitted when its metadata would not fit.
`mount` never formats automatically. Mounting in a directory preserves the
root filesystem and `/bin`; paths, `..`, nested mounts and file copies across
volumes work. Mount points must exist. `unmount [path]` flushes and detaches the
specified mount, or the filesystem containing the working directory when no
argument is given. Unmount nested filesystems before their parent. Replacing
`/` requires unmounting its child mounts first. Renames remain limited to one
parent directory; copying files can cross filesystems.

Storage checks: `make test test-vfs test-large-fs test-disks test-usb test-storage-pci test-img`.

`devices lsblk` prints every discovered supported disk with its full physical capacity, filesystem,
used/free filesystem space (all sizes in KiB), and mount point. Unmounted ext2
volumes also show space usage; unknown or unsupported filesystems show `-`. `devices` without
arguments keeps the general device/network listing.

### Barnix Setup

`make setup` builds **barnix-setup.iso** in the repository root, one installer
for Legacy BIOS (VGA text console) and x64 UEFI (GOP framebuffer console; Secure
Boot must be off). Every installation boots both ways: BIOS GRUB in the MBR and
a FAT32 EFI System Partition with `EFI/BOOT/BOOTX64.EFI`.

`make run-setup` launches Legacy; `make run-setup FIRMWARE=efi` launches UEFI
using OVMF. They use separate sparse `Setup/target.img` and
`Setup/target-efi.img` destinations, created only when absent. The new targets
hold the selected ext2 volume plus the 65 MiB boot area.
`make run-setup-gcc FIRMWARE=efi` builds and boots the GCC-enabled UEFI LiveCD
with 2 GiB RAM. At the welcome screen, Esc opens the Live shell, where `gcc`
and `g++` run directly. In the installer, select the GCC C/C++ component to
download it to the destination disk.
After installation, `make run-installed FIRMWARE=efi` (or `make run FIRMWARE=efi`)
boots the same `Setup/target-efi.img` without the installer CD. For Legacy use
`make run-installed`. Both install and installed-boot commands accept
`SETUP_DISK=disks/system.img`; use the same existing image for both commands.
Disk-only boot never creates a missing destination. Plain `make run` retains
its LiveCD behavior with `barnix-ext2.img`.
Both wizards offer disk selection, individual optional components, Ethernet or
Wi-Fi setup, language and hostname, confirmation, progress and installation
that boots without the CD. Optional packages are served by a local mirror at
`http://10.0.2.2:8073` in QEMU; the repository URL can be changed in Setup. See
[Setup/README.md](../Setup/README.md) for builds, customization and current limits.

### PCI storage controllers

The same inventory is used by `devices`, `devices lsblk`, mounts, the Setup disk
selector and UUID boot discovery:

| Controller | Device names | Support |
| --- | --- | --- |
| Legacy IDE | `disk1`..`disk4` | PIO, LBA28/LBA48, 512-byte sectors |
| USB UHCI/OHCI/EHCI/xHCI | `usb0`..`usb47` | BOT/SCSI LUN 0, 512-byte sectors; xHCI hubs |
| SATA/AHCI | `sata0`, `sata1`, ... | SATA hard disks, DMA, LBA48 |
| NVMe | `nvme0n1`, `nvme0n2`, ... | Multiple controllers and active namespaces |
| VirtIO block PCI | `virtio0`, `virtio1`, ... | Legacy and modern PCI, split virtqueues |

AHCI and NVMe accept 512/1024/2048/4096-byte logical sectors; sub-sector writes
use read/modify/write. The inventory allows 32 PCI disks, with up to eight NVMe
and eight VirtIO controllers. DMA buffers remain below 4 GiB. At EFI startup, high 64-bit BARs on root-bus
storage devices can be reassigned into a free low MMIO range after excluding
firmware memory and assigned PCI resources. Bridge children still require
firmware-assigned BARs below 4 GiB. Drivers poll
for completion; PCI controller hotplug, RAID, ATAPI storage, GPT partition
selection and USB hubs on UHCI/OHCI/EHCI are not implemented. Physical capacities use
64-bit counters for IDE/PCI disks; the block API addresses the first 2 TiB, and
the ext2 volume limit is 2.005 TB. The per-file limit is 1 GiB.

Examples with an existing image:

```sh
python3 Setup/run.py --transport sata --disk disks/system.img
python3 Setup/run.py --transport nvme --disk disks/system.img
python3 Setup/run.py --transport virtio --disk disks/system.img
make test-setup-storage  # install + CD-free boot on all three PCI transports
```


## Users, games, themes and disk partitioning

Setup now asks for a personal username/password and a separate root password.
A fresh LiveCD provisions accounts on first boot. There is no default root
password. Each account has `/home/USERNAME/useretc`; `theme NAME` applies and
saves the theme immediately, and `useretc/sys-lang.cfg` stores `LANG=en` or
`LANG=ru` for that user (`init` reloads it).

Ordinary accounts can modify their own home and execute `/bin` programs.
`su [USER]`, `exit`, `sudo COMMAND`, `useradd USER`, and `whoami` manage sessions.
This implementation of sudo authenticates with the root password. File access
is checked in the VFS and Linux syscall paths; `/etc` remains root-only.
`chmod USER=rwx [passwd=PASSWORD] file=/path` changes a user ACL. Root can set a
password protecting later ACL changes; it does not unlock ordinary I/O.
See [the complete permission model](PERMISSIONS_README.md), including the trust
boundary of legacy ring-0 native applications.

`snake` supports arrows/WASD; `pong` plays against the computer, and `pong 2`
selects two players. Both have timed movement, P to pause and Q/Esc to exit.

Setup offers automatic erase, automatic addition in free space, or a manual
MBR editor. `fdisk` manages up to four primary partitions in the running system;
partition devices use names such as `ata0p1` and `disk2p2`. See
[partitioning commands and installation details](PARTITIONING.md). GPT and
extended partitions are not supported. Automatic addition preserves existing
partition contents but installs the Barnix bootloader.

`make test-permissions` runs host policy/planner tests; `make
test-system-permissions` installs and boots real BIOS/UEFI guests, checks user
isolation, settings persistence and games, and verifies preservation of an
existing partition.


## Mouse and Paint

The PS/2 mouse driver shares the controller input path with the keyboard and
supports movement and three buttons. Setup accepts mouse selection and clicks
on Up, Down, Back and Next; text fields still use the keyboard. Disk-name
confirmation remains mandatory before writing. USB HID mice support boot and
report protocols on UHCI/OHCI/EHCI/xHCI, including hotplug and xHCI hubs.
Composite devices are searched interface by interface, so a keyboard interface
before the mouse no longer prevents mouse detection. One pointer interface per
USB device is supported.
The interrupt input queue is independent of USB storage transfers.

`paint [FILE.bmp]` opens a 78×36 pixel-art canvas with sixteen colors, brush sizes
1/3/5, eraser, flood fill, undo, save and load. Left button paints, right button
erases. It saves standard uncompressed 24-bit BMP files, defaulting to
`/home/USERNAME/picture.bmp`. Existing compatible BMPs load automatically. The
editor asks before discarding unsaved changes. It works in VGA text mode and
UEFI GOP; the same square-pixel canvas is rendered with half-block glyphs.
Without a mouse, use arrows/Space, Tab for color and the displayed shortcuts.
Paint is included in the Complete installation profile and the LiveCD.

`make test-mouse` validates PS/2 packets. `make test-mouse-paint` drives the real
installer and Paint with QEMU mouse events on BIOS and UEFI, verifies saved BMP
pixels and undo/reload, and checks that the editor cannot write to `/etc` as a user.

`make test-usb-mouse` runs installer/Paint mouse tests using USB HID on BIOS and UEFI.
Use `USB_HOST=xhci make test-usb-mouse` for xHCI.
`make test-usb-all` checks all four host controllers, xHCI hubs, disk hotplug,
raw/MBR ext2 persistence, simultaneous mouse/disk traffic, HID descriptors,
buttons, wheel, interrupt-ring wrap and pointer unplug/replug. These are QEMU
and host unit tests; physical machines still require validation with the rebuilt
ISO. See [USB implementation notes](USB.md) for limits and specification links.

Applications use `BarnixAPI.mouse(&state)` (ABI 7) to read a `BarnixMouse`
snapshot. Call `poll_key()` each iteration to service PS/2 and USB input;
`KEY_MOUSE` indicates a pointer change. `mouse()` itself only reads the snapshot.
`x`/`y` are logical coordinates in 640×400, `buttons` combines
`BARNIX_MOUSE_LEFT`, `BARNIX_MOUSE_RIGHT`, `BARNIX_MOUSE_MIDDLE`,
`BARNIX_MOUSE_BACK` and `BARNIX_MOUSE_FORWARD`. Report IDs, packed signed axes,
absolute coordinates, vertical wheel and horizontal pan are decoded from HID
report descriptors. Boot-protocol fallback supplies movement and three buttons.
`sequence` changes on movement, buttons, wheel or connection changes; `available`
means at least one pointer source is connected. Disconnecting one USB pointer
releases its buttons without releasing another pointer's buttons.
`BarnixAPI.pointer(&state)` returns the `BarnixPointer` snapshot with cumulative
`wheel` and `horizontal` counters.

```c
unsigned int key = barnix->poll_key();
BarnixMouse pointer;
barnix->mouse(&pointer);
if (pointer.available && (pointer.buttons & BARNIX_MOUSE_LEFT)) {
    /* Draw at pointer.x, pointer.y. */
}
/* Handle key as usual, excluding KEY_MOUSE. */
```

## Barnino Systems BDK

[BDK](../BDK/README.md) provides `barnix_api.h` for C, `barnix_api` for C++, and
`dotnet new bca` / `dotnet new bcawms` templates, plus `bca_cs` / `bcawms_cs`
for a native C# subset (Roslyn → C++ → ELF32, without CLR). Run `make bdk` and follow the
installation instructions. `dotnet run` builds a native Barnix executable at
`elf/app.elf`; the output name is configurable in the application source.

### Add an external ELF

```sh
make add_elf /path/to/myapp.elf
# Paths containing spaces:
make add_elf ELF="/path with spaces/myapp.elf"
```

The command validates the ELF with Barnix's loader rules, keeps a copy in
`Setup/extra-apps/` for the **Complete** installation profile, and immediately
imports it into `/bin/myapp.elf` and `/myapp.elf` on every `disks/*.img`, including
`disks/WINDAGOVNO.img`. Stop QEMU before updating its disks. Raw ext2 images and
MBR images with one Linux primary partition are supported. Imports are checked
on temporary copies before replacing images; existing files are preserved.
Repeating the command updates the same application. Bundled application names
cannot be replaced. Filenames must end in `.elf` and fit Barnix's 23-character
limit. With no disk images, only the Complete registration is performed.

Run `make setup` afterwards to rebuild the installer ISOs with the new ELF.
Minimal and Standard profiles are unchanged; the original ELF path is no longer
needed after import. `make clean` preserves `Setup/extra-apps/`.

### Format and mount a physical device on Linux

```sh
sudo make format /dev/sdb1
```

Replace `/dev/sdb1` with exactly one disk or partition. This erases its existing
filesystem, creates Barnix-compatible ext2, and mounts it immediately at
`/mnt/barnix-sdb1`. The user who invoked `sudo` owns the mounted filesystem root
and can copy files there. A whole disk such as `/dev/sdb` is formatted without a
partition table. The filesystem uses at most 2.005 TB, Barnix's current limit;
remaining space on larger targets is not included in the filesystem.

Mounted devices, swap, active storage mappings and read-only devices are rejected,
including mounted partitions of a selected whole disk. Unmount the intended
target first. Wildcards such as `/dev/*` and multiple devices are not accepted.
Mounting happens after successful formatting; this does not add an `/etc/fstab`
entry or configure mounting after reboot. If mounting fails, the command reports
that formatting already succeeded and prints the mount command to retry.

`make test-format-device` tests argument checks, format/mount order and failures
with mocked device commands; it does not format a real device.

## Barnix Execute

Run `execute` in Barnix to open the BGL desktop/file manager inspired by
MS-DOS Executive. It ships as `/bin/execute` in live and installed images.
The window works with the mouse and keyboard, on the 640×400 framebuffer
or the 80×25 text screen when no framebuffer is available.

- **Open** / Enter: enter a directory, run an ELF program, or preview text.
- **Up** / Backspace: parent directory. **Programs**: `/bin`. **Home**: your home.
- **View**: read-only text preview (first 8192 bytes / 192 wrapped lines).
- **Copy**, **Rename**, **Delete**, **New dir**: filesystem operations with
  existing Barnix permissions. Deletion requires confirmation; directory
  deletion requires an empty directory. Recursive copying is not supported.
- Tab changes focus; arrows, Home/End and the mouse wheel navigate the list.
  With the file list focused: O open, V view, C copy, M rename, D delete,
  N new directory, P programs, H home, R refresh. Esc returns to the shell.

Execute is a single-task environment. On launch it exits, the kernel runs
one native or Linux ELF without arguments, then waits for a key and reloads
Execute in the previous directory. The selection resets; in-memory application
state is not preserved. The list displays up to 256 entries, directories first.

ABI 9 adds `getcwd`, `directory`, and deferred `launch` to `BarnixAPI`.
`directory` uses `BarnixDirEntry` and an opaque cursor initialized to zero;
it returns 1 for an entry, 0 at end, or a negative error. After a successful
`launch(path)`, return 0 from main to perform the handoff. Requests from a
launched child are rejected. ABI 7 and 8 programs remain loadable.

ABI 10 adds true-color output and raw input for games: `present` shows an
XRGB8888 frame (integer-scaled and centered), `display` reports the output
size, `key_event` returns key presses, auto-repeats and releases, and `motion`
returns unclamped mouse movement. UEFI draws to the GOP framebuffer; Legacy
BIOS uses the Bochs/QEMU/VirtualBox VBE extension or VGA 320x200x256 and
restores the text console when the program leaves graphics or exits. The BDK
library `barnix_gfx.h` (BGX) wraps it; Barnocraft uses it. `memory` gives a
program the free RAM above the GRUB modules (outside its 4 MiB arena), and
files may be up to 640 KiB (ext2 doubly indirect blocks). ABI 9 programs
remain loadable. Happy Gouse (`gouse`) is the windowed environment built on it;
version 1.1 adds desktop shortcuts (`~/Desktop/*.desktop`) and Gouse Web, a
browser for HTML5 and CSS3 with QuickJS JavaScript support (see [docs/NEW_APPS.md](NEW_APPS.md)).

Happy Gouse has two more programs. **Drivers** reads the PCI bus and lists every device with its
state (driver loaded, needs firmware, firmware installed, no driver); for a Wi-Fi card that needs firmware it opens BarnStore on
the package (`firmware-iwlwifi`, `firmware-rtw88`, built by `scripts/system_packages.py` from the computer's linux-firmware and
published by BarnixRepo). **Claude Code** is a launcher that opens claude.ai in Gouse Web; "Continue with Google" is chosen on
the site's own sign-in page.

`gldemo` shows Barnix OpenGL, the BDK software OpenGL 1.1 (`<GL/gl.h>`,
`<GL/glu.h>` through `<barnix_opengl.h>`): a textured cube, a torus from a
display list and a sphere under two moving lights with fog. It rasterizes on
every core. Drag the mouse to orbit, wheel to zoom; W wireframe, L lights,
F fog, T textures, Space pause, Esc quits. See BDK/README.md for the API.

`skyforge` is a flight simulator, a port of the browser game Skyforge: the same
30x30 km volcanic archipelago (seed 1337: main island, volcano, atolls, three
airports), thirteen aircraft with their own flight models, generated from the Godot version
(`scripts/skyforge_specs.py`): Strizh trainer, Chaika floatplane, Molniya aerobatic,
Albatros glider with winch launch, Sokol jet with afterburner, Aist airliner, Shmel
helicopter with rotor inflow, vortex ring and autorotation, and the new Pchela biplane,
Kulik flying boat, Berkut jet trainer, Lastochka business jet, Shershen transport
helicopter and Burevestnik four-engine freighter, weather (clear, cloudy, overcast, rain, storm, fog), seasons
(summer, autumn, winter), time of day, wind, turbulence, thermals under cumulus
clouds and slope lift. Modes: free flight (trips of 2.5 km or more between airfields pay credits), a 16-ring
course with a saved record, cargo drop (K), photo safari, crosswind landing, forest fire
(scoop water with the floatplanes or a helicopter bucket, K to drop), rescue (hover to winch
people up, land them on the helipad) and a soaring triangle. The hangar economy works like
the Godot version: you start with the Strizh, the Albatros and 2500 credits, missions and
trips pay, a crash costs repairs, and the other aircraft are bought in the menu (Enter).
The profile is saved in `~/.skyforge.cfg`. Start it from the shell (`skyforge`, or `skyforge low|mid|high`)
or from the Gouse menu; the world takes a couple of seconds to build. W/S pitch,
A/D roll, Q/E rudder, Shift/X throttle, F flaps, G gear, B brakes, Tab afterburner,
K release the winch, C camera, M chart, P pause, H help, Esc menu. The instrument
layout follows the Godot version: speed and altitude tapes, a heading strip, a
bottom-left panel with an attitude indicator, a throttle (collective) lever you can
drag with the mouse, a trim slider and engine rows, click buttons (flaps, gear, brake,
camera, chart, help, afterburner, release), warnings, a radar, round cockpit dials in
the cockpit view and a chart where a click sets a waypoint. The server,
multiplayer, radio, replay, traffic, the carrier, the Volgograd map and the contracts are
not part of this port. `make test-skyforge` flies every aircraft on the host and
`python3 tests/skyforge_test.py` runs it in QEMU.

`barnocraft3` is Barnocraft 3D, a port of the NASM/Vulkan game Barnocraft-asm to the BDK OpenGL: a 256x256x32 world
(caves, ores, trees, lakes, snow caps, flowers), the original texture atlas, mining with hardness and tools that wear
out, placing, a 36-slot inventory with 2x2 and 3x3 crafting and the original recipes, a furnace with fuel and smelting,
torches, beds (set the spawn, sleep through the night), dyes and wool, pigs, sheep and zombies, hearts, day and night,
saving to `~/.barnocraft3.sav`. Near chunks are detailed and far ones are a coarse surface, so it runs above 60 fps in
QEMU with four cores. WASD, Space, mouse, LMB mine or hit, RMB place or use, 1-9 or the wheel, E inventory, Esc pause,
F3 frame rate. Not ported yet: the console, six world slots, creative mode, music, skins and third-person view.
`make test-barnocraft3` runs it on the host and `python3 tests/barnocraft3_test.py` in QEMU.

`nocubecraft` is NoCubeCraft, a port of the Rust/Bevy sandbox to the BDK OpenGL: an endless world streamed from a seed in 16 m
columns of 25 cm cells that hold a cube, slab, top slab, slope or corner (the shapes of the original). Terrain is NoCubeCraft's own
height map with plains, forest, taiga, snow, desert, savanna and swamp biomes, mountains, lakes, caves, coal, iron and diamond
ore, trees and bedrock. Near the player the shaped blocks are meshed with merged faces, ambient occlusion and smoothed ground
shading; farther out smooth height-field tiles of growing size take over, so hills do not look like cubes. Walking, sprinting
(Ctrl), sneaking (Shift, no falling off ledges), swimming, slopes and steps up to 55 cm; digging and building at 1 m, 50 cm and
25 cm (R) in six shapes (F); dropped items, hotbar, inventory, 2x2 and 3x3 crafting with the wood, stone, iron and diamond
tools, a furnace, hearts, hunger, day and night with clouds, saving to `~/.nocubecraft.sav` (only the changed sections are
saved). `nocubecraft [low|mid|high] [far|near]`; F3 shows the frame rate and position. Not ported yet: mobs, the Nether and the
End, villages and structures, torches, multiplayer, music. `make test-nocubecraft` runs it on the host.

`bscities` is BS: Cities, a port of the Godot city builder to the BDK OpenGL: a 120x120 map with hills, a river and trees; streets, avenues,
highways and bridges; seven zone types painted within 3 tiles of a road; buildings on lots of 1x1 to 3x3 tiles that grow to level 3;
power and water carried along the road network from plants and pumps; fire, police, health, garbage, education and park coverage;
land value, pollution, noise, traffic and happiness; taxes, loans, laws and milestones that unlock buildings (the numbers come from
Defs.gd); fire trucks that drive to burning buildings; meteors, earthquakes and tornadoes; terraforming; day and night; a minimap; saving to
`/bscities.sav`. Not ported: the space programme, railways, public transport lines, districts, seasons and the region window.
`make test-bscities` runs it on the host and `python3 tests/bscities_test.py` in QEMU.

`generals` is Generals, a port of the Godot real-time strategy game (in the spirit of Command & Conquer: Generals) to the BDK OpenGL:
USA, China and GLA against one to three AI opponents on a 320 m map with hills, trees, supply piles and oil derricks. The unit, building,
weapon and general-power tables are generated from the original `defs.gd` (`tools/gen_generals_defs.py` writes `apps/gen_defs.inc`), so
costs, hit points, damage, ranges and the armor multipliers are the original numbers. Rules ported: dozers build with scaffolding, production
queues (up to 9) slowed by low power, harvesters (Chinook, supply truck, GLA worker) and supply docks, power, veterancy and general ranks,
the seven general powers, three superweapons with charge timers visible to everyone, jets that land on airfield pads to reload, tanks that crush
infantry, capture of oil derricks, fog of war, minimap, A* paths, and the skirmish AI (build order, harvesters, production weights, waves after the
truce, defence, powers, superweapons, three levels). Not ported: the Kenney 3D models (units and buildings are drawn from boxes), the warrior
(third-person pilot) mode, the advisor, ability icons rendered from models, music, multiple teams and colours in the menu, and saving.
`make test-generals` plays an AI-versus-AI match on the host and `python3 tests/generals_test.py` runs it in QEMU.

`spacegun` is "Silence of Cassiopeia" (Тишина Кассиопеи), chapters I and II of the Godot space horror shooter, on the BDK OpenGL. Chapter I: a rescue
boat flies from 2350 m out through an asteroid field, debris and floating bodies towards the station with a newtonian arcade model (mouse as a
virtual stick, thrust, afterburner, roll, twin lasers), 18+10 glowing parasites that wake up and dive at the ship, the radio script of the original
(Ceres, Ryabov, the ghost message), hull damage and restart, the dock lights, and an automatic docking. Chapter II: the original plan of the station
(32 x 24 cells of 4 m, 7 rooms, 8 corridors, 9 sliding doors) in first person with a vertex-lit flashlight cone and a battery, a plasma pistol (36
damage), five reborn crew members (brute, leaper, spitter) that wake when you enter their room, back off in the beam and hunt by sound and sight,
the main terminal, three power cells, six notes and the captain's log, doctor Lanskaya, batteries, ammo and medkits, the reactor with four more
monsters after the surge, and the hatch to the shuttle. The voiced lines are shown as subtitles. Difficulty (story, normal, nightmare) uses the
original multipliers. Not ported: chapters III-VI, the 3D models and textures (everything is made of boxes), voices and music, the journal and
achievements, saving progress.
`make test-spacegun` runs both chapters on the host and `python3 tests/spacegun_test.py` runs chapter I in QEMU.

**Asset packs (models, textures, animations, sounds).** `generals` and `spacegun` read a `.bpk` pack from `/usr/share/NAME/NAME.bpk`; without it they
fall back to boxes and synthesized sounds. `make assets-spacegun` and `make assets-generals` build `build/NAME.bpk` from the Godot projects
(`~/SpaceGun`, `~/Generals`; needs ffmpeg and python3 with numpy and Pillow) with `tools/bpaklib.py`: glTF models are simplified (vertex clustering),
their textures are cut to 128-256 px in RGB565, skeletal and node animation is baked into 3x4 bone matrices at 15 frames per second, and sounds
become 22 kHz mono mu-law. `apps/bpak.inc` is the reader (pool allocator, textures, CPU-skinned meshes drawn with GL_TRIANGLES, sound loading).
SpaceGun gets the ship, the animated monster, doctor and engineer, wall and rock textures, all effects and the 40 voiced lines of chapters I and II
(subtitles follow the length of the voice). Generals gets the Kenney infantry with idle/walk/sprint, the dozer and trucks, 20 buildings composed from kit
pieces exactly as in `models.gd` (`apps/gen_models.inc`, generated), trees, rocks, supply crates and the Kenney sounds and voice lines. The games now ask
Barnix for 160 MB of memory and keep 48 MB of it as the asset pool (24 MB when less is granted, none below 80 MB, and then the packs are off). The live
image grows with the packs (`make_live_image.py`); `install_apps.py` and `system_packages.py` ship them with the games.

`breachline` is a 3D tactical shooter, a port of the Godot game Breachline to
the BDK OpenGL. Start it from the shell (`breachline`, or `breachline low|mid|high`
to pick the render size) or from the Gouse menu. It has the twelve Breachline
maps, bots on both teams and four modes: **Bomb Defusal** (buy phase, plant on
A or B, defuse, economy and rounds to 5), **Elimination** (90-second rounds
without a bomb), **Team Deathmatch** (respawns, first to 40) and **Arms Race**
(every kill gives the next weapon, win with a knife kill). The menu picks the
mode, map, side and bot skill over a flying camera. Weapons keep Breachline's
numbers: 3 pistols, 2 SMGs, shotgun, HMG, rocket launcher, rifles, a DMR and
a sniper with a scope, grenades (HE, smoke, flash, incendiary), armor and a
defuse kit. Controls: WASD, mouse, left button fire, right button scope,
R reload, 1-4 weapons, B or the mouse for the buy menu, E hold to plant or
defuse the bomb, Space jump, C or Ctrl crouch, Shift walk, Tab scores, F3 the
frame rate, Esc pause. `breachline auto frames=N` lets the bots play for you
and prints the frame rate at the end; `make test-breachline` runs every mode
on the host and `python3 tests/breachline_test.py` runs it in QEMU. The map
data in `apps/breachline_maps.h` is generated from Breachline's `maps.js` with
`node scripts/breachline_maps.js maps.js apps/breachline_maps.h`, and the
textures in `apps/breachline_textures.h` from its `game/assets` with
`python3 scripts/breachline_textures.py game/assets apps/breachline_textures.h`.
Soldiers and weapons are the real Breachline models: `blender -b -P scripts/breachline_models.py -- game/assets apps/breachline_models.bin`
decimates the `.glb` files (three levels of detail for soldiers), bakes the textures into vertex colors and samples
the original animations (aim, run, fire, crouch). Two big procedural maps, Metropolis (104x104 cells) and Cargo Port
(124x90), join the twelve original ones and take 7 bots per side. Bullet hits throw sparks and dust, weapons eject brass
and soldiers have soft shadows. Big solid blocks have rooftops (3.6 m) with a ramp of three cells that climbs 1.2 m per cell; walls are 4.2 m so the step from a roof does not climb them. The environment has baked sun light and
shadows per theme, ambient occlusion, wall gradients, cornices and windows, modelled crates, barrels, barriers, street
lamps and bushes, a sky with a sun and clouds, a distant skyline and ground beyond the walls (`apps/breachline_world.inc`). `breachline ultra` renders at the full display size.
The menu (and S on the pause screen) has Settings: mouse sensitivity, field of
view, view distance, textures, volume and the FPS counter; they are saved in
`~/.breachline.cfg`.

`glrunner` is an OpenGL endless runner included in the Live image and every
installer profile. Start it from the shell with `glrunner`, or select
**GL Runner** in the Gouse menu. Switch between three tracks with A/D or the
left/right arrows, jump over barriers with W/up/Space, and slide under signs
with S/down. Avoid trains, collect coins, and pick up a magnet or shield.
Every 25 coins grant a hoverboard shield (H). P pauses; Esc quits. Mouse
swipes also control movement, jumping and sliding. Gouse returns after the
game closes and provides a desktop shortcut for new Gouse profiles. The best
score is saved in the player's home directory. The city, rail bed and trains
use small procedural OpenGL textures; the runner has animated limbs, lane
lean, jump, slide and landing poses, with coin and crash particles.

ABI 11 adds processor cores and sound: `cpus` and `parallel` run pure
computation on every core (application processors are started at boot and
sleep in `hlt` between jobs); `sound_device`, `sound_play`, `sound_stop`,
`sound_playing` and `sound_volume` drive a 16-voice 48 kHz mixer on Intel HD
Audio or AC'97, and `speaker` sounds the PC speaker. The BDK library
`barnix_sound.h` (BSND) adds a synthesizer and a WAV reader; `play` and `beep`
use it. ABI 7–10 programs remain loadable. `make run` uses KVM, all cores (up
to 8), an SDL window that captures the mouse after a click, and sound when the
host has them (`scripts/qemu_host.py`).

Barnix, Happy Gouse, Barnocraft, Snake and Pong have sound effects: CC0 clips
by Kenney (www.kenney.nl) in `sounds/` (see `sounds/LICENSE.txt`), embedded as
mu-law by `scripts/sound_assets.py`. The shell chimes after login and sounds
an error tone; `sounds off` silences it.

ABI 12 adds networking: the kernel brings up wired Ethernet (Intel
PRO/1000 and I21x, Realtek 8139/8111/8168, AMD PCnet) and Wi-Fi (WPA2;
under QEMU the virtual card and network `Quemu-Password-root`, password
`root`: `bnm connect Quemu-Password-root root`; `bnm off` disconnects
everything) with DHCP, DNS and TCP, and programs call `net_open`/`net_send`/`net_recv`/`net_close`. The
BDK library `barnix_net.h` adds HTTP and TLS 1.2/1.3 with certificate
checking; `get` downloads over HTTPS, `git clone` fetches repositories and
`bnm` shows the connection. ABI 7-11 programs remain loadable.

Build with `make`; check desktop operations and native/Linux program return
with `make test-execute`. The source is `apps/execute.c`.

`timecheck` compares the clock the games use (the processor time stamp counter) with the CMOS clock over five seconds and says whether games run at the right speed.

## bwine: Barnix programs on a Linux PC

`make bwine` builds `tools/bwine/bwine`, which runs a Barnix executable (ELF32 at 0x01000000, the files in `apps/bin`) as an ordinary Linux
process: `tools/bwine/bwine apps/bin/barnocraft3`. It loads the ELF into the same arena, provides the Barnix API table (X11 window for
`present`/keys/mouse, ALSA mixer for sound, a directory for the disk) and emulates the `mov crN` instructions the BDK start code uses.
Options: `-r ROOT` (or `BWINE_ROOT`, default `~/.local/share/bwine/root`) is what absolute Barnix paths mean, `-s N` forces the window scale,
`BWINE_DISPLAY=WxH` is the size reported to the program. A click captures the mouse; Ctrl+Alt releases it; Ctrl+Alt+F toggles full screen (the picture is enlarged by the biggest whole factor and centred). Needs a 32-bit userland
(lib32 X11 and ALSA) and an x86 Linux; Mac would need an x86 emulator and is not done. Not implemented: network, `run`/`launch`, clipboard.

**Mouse speed.** The visible pointer is accelerated (drivers/input/mouse.c): 2x for slow movements up to 5x for a quick flick, because the logical
640x400 plane is stretched over the whole screen and a real mouse felt slow. The raw motion games read (`motion`) and the key-mouse are unchanged.

## BS Racing (bsracing)

`bsracing` is an arcade driving game in C on the BDK OpenGL (data: `/usr/share/bsracing/bsracing.bpk`, built by `tools/pack_bsracing.py`, `make assets-bsracing`;
models are CC0 by Kenney: Car Kit, Starter Kit Racing, Starter Kit City Builder). Start it from the shell (`bsracing`, or `bsracing low|mid|high|ultra`).

- **Career: city courier.** A city of 12x12 blocks (Kenney buildings, parks, sidewalks, intersections), an expressway loop around it (22 m wide, lane marks, walls, at-grade crossings with the streets),
  suburbs beyond it (low houses with yards and trees), and a 7.8 km ring highway with four spur roads; traffic on the streets. Delivery orders appear every 12-26 s (up to three offers, keys 1-3); pick the parcel up at the green beam, bring it to the orange beam in time.
  Pay = (30 + 0.12 per metre of the route) x kind (pizza 1.0, parcel 1.1, medicine 1.5, furniture 1.3), up to +50 % for time left, reduced by the damage of the car (fragile cargo is hit harder).
  A late order costs $25. At the depot (the garage building near the centre, press G when stopped) you repair the car, buy engine/tyre/armor upgrades (3 levels) and four more cars.
  Money, cars and upgrades are saved in `~/.bsracing`.
- **Circuit race and time trial** on three tracks with five computer drivers, laps and results.
- **Damage model:** body panels dent, wheels and the spoiler come off, engine, radiator, gearbox, tyres and suspension wear, the engine overheats, smoke and fire, sparks, debris, skid marks.
- Keys: W/Up gas, S/Down brake, A D/arrows steer, Space handbrake, C camera, R reset the car onto the road, P or Esc pause, X cancel the order, G depot, F3 fps.

**bgodot memory.** libgd reads the data pack entry by entry instead of holding it (a Vexillum export used to need 100 MB just for the menu), packs allocator blocks in quarter-power steps,
turns `AudioStreamWAV.data` into compact PCM at once and frees pixel copies of textures once they are in GL. Vexillum's menu now needs about 36 MB of script memory;
`BWINE_MEMORY_MB=96 bwine ...` tests a small machine. When libgd stops it prints the reason and the granted memory and waits for a key.
