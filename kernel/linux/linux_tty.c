#include "console_video.h"
#include "linux_input.h"
#include "linux_tty.h"
#include "linux_task.h"
#include "linux_abi.h"
#include "barnix.h"
#include "keyboard.h"
#include "text.h"
#include "elf.h"
#include <stdint.h>

/* Linux i386 termios: flags, line discipline, 19 control characters. */
typedef struct __attribute__((packed)) {
    unsigned int iflag, oflag, cflag, lflag;
    unsigned char line, cc[19];
    unsigned int ispeed, ospeed;   /* termios2 only */
} Termios;
enum { ICRNL = 0x100, INLCR = 0x40, IGNCR = 0x80, OPOST = 1, ONLCR = 4,
       ISIG = 1, ICANON = 2, ECHO = 8, ECHOE = 0x10, ECHOCTL = 0x200, IEXTEN = 0x8000 };
enum { VINTR = 0, VQUIT = 1, VERASE = 2, VKILL = 3, VEOF = 4, VTIME = 5, VMIN = 6, VSUSP = 10, VWERASE = 14 };
enum { QUEUE = 4096 };
static Termios mode;
static unsigned char queue[QUEUE];
static unsigned int head, used;
static unsigned char line[256];   /* canonical mode without echo: the line being typed */
static unsigned int line_used, lines;   /* lines: complete lines waiting in queue */
static int foreground, console_mode;
int linux_tty_foreground(void) { return foreground; }
/* console_ansi_write's state that keys and newlines depend on. */
extern int console_ansi_cursor_keys, console_ansi_lf_cr;
extern void (*console_ansi_reply)(const char *text, unsigned int length);

static void push(unsigned char byte)
{
    if (used == QUEUE) return;
    queue[(head + used++) % QUEUE] = byte;
    if (byte == '\n') lines++;
}
static void push_text(const char *text, unsigned int length)
{
    for (unsigned int i = 0; i < length; i++) push((unsigned char)text[i]);
    linux_io_event();
}
static void flush_input(void) { head = used = lines = line_used = 0; }
void linux_tty_reset(int group)
{
    memset(&mode, 0, sizeof(mode));
    console_mode = 0;
    mode.iflag = ICRNL | 0x400;   /* ICRNL | IXON */
    mode.oflag = OPOST | ONLCR;
    mode.cflag = 0xbf;            /* B38400 | CS8 | CREAD */
    mode.lflag = 0x8a3b;          /* ISIG ICANON ECHO ECHOE ECHOK ECHOCTL ECHOKE IEXTEN */
    static const unsigned char cc[19] = {3, 28, 127, 21, 4, 0, 1, 0, 17, 19, 26, 0, 18, 15, 23, 22, 0, 0, 0};
    memcpy(mode.cc, cc, sizeof(cc));
    mode.ispeed = mode.ospeed = 38400;
    flush_input();
    foreground = group;
    console_ansi_cursor_keys = 0; console_ansi_lf_cr = 1;
    console_ansi_reply = push_text;
}
static void echo(const char *text, unsigned int length)
{
    if (mode.lflag & ECHO) console_ansi_write(text, length);
}
/* One byte through the line discipline: signals, newline mapping, editing. */
static void input_byte(unsigned char byte)
{
    if (byte == '\r' && (mode.iflag & IGNCR)) return;
    if (byte == '\r' && (mode.iflag & ICRNL)) byte = '\n';
    else if (byte == '\n' && (mode.iflag & INLCR)) byte = '\r';
    if ((mode.lflag & ISIG) && byte && (byte == mode.cc[VINTR] || byte == mode.cc[VQUIT] || byte == mode.cc[VSUSP])) {
        int sig = byte == mode.cc[VINTR] ? 2 : byte == mode.cc[VQUIT] ? 3 : 20;
        flush_input();
        if (mode.lflag & ECHO) echo(sig == 2 ? "^C\n" : sig == 3 ? "^\\\n" : "^Z\n", 3);
        linux_signal_group(foreground, sig);
        linux_io_event();
        return;
    }
    if (!(mode.lflag & ICANON)) {
        push(byte);
        if (mode.lflag & ECHO) echo((const char *)&byte, 1);
        linux_io_event();
        return;
    }
    if (byte == mode.cc[VERASE] || byte == 8) {
        if (line_used) {
            do line_used--; while (line_used && (line[line_used] & 0xc0) == 0x80);   /* a whole UTF-8 character */
            if (mode.lflag & ECHOE) echo("\b \b", 3);
        }
        return;
    }
    if (byte == mode.cc[VKILL]) { while (line_used) { line_used--; if (mode.lflag & ECHOE) echo("\b \b", 3); } return; }
    if (byte == mode.cc[VEOF] && byte) {
        for (unsigned int i = 0; i < line_used; i++) push(line[i]);
        push(0); lines++;   /* the line ends without a newline; alone it is end of input */
        line_used = 0;
        linux_io_event();
        return;
    }
    if (line_used < sizeof(line) - 1 || byte == '\n') line[line_used++] = byte;
    echo((const char *)&byte, 1);
    if (byte == '\n') {
        for (unsigned int i = 0; i < line_used; i++) push(line[i]);
        line_used = 0;
        linux_io_event();
    }
}
static void input_text(const char *text)
{
    while (*text) input_byte((unsigned char)*text++);
}
/* A key as a Linux console sends it. */
static void input_key(unsigned int key)
{
    const char *cursor = console_ansi_cursor_keys ? "\033O" : "\033[";
    char text[8];
    switch (key) {
    case KEY_MOUSE: return;
    case KEY_UP: case KEY_DOWN: case KEY_RIGHT: case KEY_LEFT:
        text[0] = cursor[0]; text[1] = cursor[1];
        text[2] = "ABCD"[key == KEY_UP ? 0 : key == KEY_DOWN ? 1 : key == KEY_RIGHT ? 2 : 3]; text[3] = 0;
        input_text(text); return;
    case KEY_HOME: input_text("\033[1~"); return;
    case KEY_END: input_text("\033[4~"); return;
    case KEY_DELETE: input_text("\033[3~"); return;
    case KEY_ESCAPE: input_byte(27); return;
    case '\b': input_byte(127); return;   /* Backspace sends DEL */
    case '\n': input_byte('\r'); return;  /* Enter sends CR */
    default:
        if (key < 0x80) { input_byte((unsigned char)key); return; }
        if (key >= 0x100 && key < 0x200) return;   /* other function keys */
        unsigned int n = utf8_encode(key, text);
        for (unsigned int i = 0; i < n; i++) input_byte((unsigned char)text[i]);
    }
}
/* Canonical mode with echo keeps Barnix's own line editor (history, paste):
 * its keys stay in the keyboard until read() asks for a line. */
static int editor_mode(void) { return (mode.lflag & (ICANON | ECHO)) == (ICANON | ECHO); }
void linux_tty_pump(void)
{
    if (editor_mode() || linux_input_keyboard_open()) return;   /* keys go to /dev/input/event0 */
    for (int i = 0; i < 64; i++) {
        unsigned int key = keyboard_poll();
        if (!key) return;
        input_key(key);
    }
}
void linux_tty_control_c(void)
{
    if (mode.lflag & ISIG) { input_byte(mode.cc[VINTR]); return; }
    input_byte(3);
}
int linux_tty_readable(void)
{
    linux_tty_pump();
    if (mode.lflag & ICANON) return lines > 0 || (editor_mode() && used);
    return used > 0;
}
static int take(unsigned char *data, unsigned int count)
{
    unsigned int n = 0;
    while (n < count && used) {
        unsigned char byte = queue[head];
        head = (head + 1) % QUEUE; used--;
        if (mode.lflag & ICANON) {
            if (!byte) { lines--; break; }   /* VEOF: 0 bytes alone is end of input */
            data[n++] = byte;
            if (byte == '\n') { lines--; break; }
        } else data[n++] = byte;
    }
    return (int)n;
}
int linux_tty_read(unsigned char *data, unsigned int count, int nonblocking)
{
    if (!count) return 0;
    linux_tty_pump();
    if (mode.lflag & ICANON) {
        if (lines || (editor_mode() && used)) return take(data, count);
        if (!editor_mode()) {
            if (nonblocking) return -11;
            linux_io_deadline = 0;
            return LINUX_IO_BLOCK;
        }
        /* Barnix's line editor: blocks right here, as the console always did. */
        static char typed[258];
        elf_nested_input();
        /* Ctrl+C ends a program that keeps SIGINT's default; one with a
         * handler (Python's REPL) gets the signal instead. */
        input_interruptible = 1;
        input(typed, 256, "");
        input_interruptible = 0;
        if (input_interrupted) {
            input_interrupted = 0;
            if (linux_signal_handler(2) == 0) return LINUX_IO_INTERRUPT;
            linux_signal_group(foreground, 2);
            return -4;   /* EINTR */
        }
        console_capture_add(typed); console_capture_add("\n");   /* the transcript shows what was typed */
        for (const char *q = typed; *q; q++) push((unsigned char)*q);
        push('\n');
        return take(data, count);
    }
    unsigned int minimum = mode.cc[VMIN], timeout = mode.cc[VTIME];
    if (used && (used >= minimum || !minimum || timeout)) return take(data, count);
    if (!minimum && !timeout) return 0;
    if (nonblocking) return -11;
    linux_io_deadline = timeout ? linux_task_deadline(timeout * 100U) : 0;   /* tenths of a second */
    if (linux_task_expired(linux_io_deadline)) return 0;
    return LINUX_IO_BLOCK;
}
int linux_tty_write(const unsigned char *data, unsigned int count)
{
    for (unsigned int i = 0; i < count; i++) __asm__ volatile("outb %0, %1" : : "a"(data[i]), "Nd"((unsigned short)0xe9));
    console_ansi_lf_cr = !(mode.oflag & OPOST) ? 0 : (mode.oflag & ONLCR) != 0;
    console_ansi_write((const char *)data, count);
    return (int)count;
}
int linux_tty_ioctl(unsigned int request, unsigned int argument)
{
    switch (request) {
    case 0x5401: case 0x802c542aU: {   /* TCGETS, TCGETS2 */
        unsigned int size = request == 0x5401 ? 36 : 44;
        if (!linux_user_range(argument, size)) return -14;
        memcpy((void *)(uintptr_t)argument, &mode, size);
        return 0;
    }
    case 0x5402: case 0x5403: case 0x5404:   /* TCSETS, TCSETSW, TCSETSF */
    case 0x402c542bU: case 0x402c542cU: case 0x402c542dU: {
        unsigned int size = request < 0x10000 ? 36 : 44;
        if (!linux_user_range(argument, size)) return -14;
        int was_canonical = mode.lflag & ICANON;
        memcpy(&mode, (const void *)(uintptr_t)argument, size);
        if (request == 0x5404 || request == 0x402c542dU) flush_input();
        if (was_canonical && !(mode.lflag & ICANON)) {   /* a half-typed line becomes input */
            for (unsigned int i = 0; i < line_used; i++) push(line[i]);
            line_used = 0;
        }
        if (!was_canonical && (mode.lflag & ICANON)) lines = 0;
        return 0;
    }
    case 0x5413: {   /* TIOCGWINSZ */
        if (!linux_user_range(argument, 8)) return -14;
        unsigned short *size = (unsigned short *)(uintptr_t)argument;
        size[0] = VGA_HEIGHT; size[1] = VGA_WIDTH; size[2] = VGA_WIDTH * 8; size[3] = VGA_HEIGHT * 16;
        return 0;
    }
    case 0x540f: case 0x5429: {   /* TIOCGPGRP, TIOCGSID */
        if (!linux_user_range(argument, 4)) return -14;
        int value = request == 0x540f ? foreground : linux_task_sid();
        memcpy((void *)(uintptr_t)argument, &value, 4);
        return 0;
    }
    case 0x5410:   /* TIOCSPGRP */
        if (!linux_user_range(argument, 4)) return -14;
        memcpy(&foreground, (const void *)(uintptr_t)argument, 4);
        return 0;
    case 0x541b: {   /* FIONREAD */
        if (!linux_user_range(argument, 4)) return -14;
        linux_tty_pump();
        memcpy((void *)(uintptr_t)argument, &used, 4);
        return 0;
    }
    case 0x5411: {   /* TIOCOUTQ: written at once */
        if (!linux_user_range(argument, 4)) return -14;
        memset((void *)(uintptr_t)argument, 0, 4);
        return 0;
    }
    case 0x540b:   /* TCFLSH */
        if (argument != 1) flush_input();
        return 0;
    case 0x5414: case 0x540e: case 0x5422: case 0x5409: case 0x540a: case 0x5425:
        return 0;   /* TIOCSWINSZ, TIOCSCTTY, TIOCNOTTY, TCSBRK, TCXONC, TCSBRKP */
    /* The console's virtual terminal, as the X server uses it: one VT,
     * always active; graphics mode keeps the text console off the screen. */
    case 0x4b3a:   /* KDSETMODE: KD_TEXT 0, KD_GRAPHICS 1 */
        console_mode = argument == 1;
        console_hold(console_mode);
        return 0;
    case 0x4b3b: case 0x4b44: {   /* KDGETMODE, KDGKBMODE (K_XLATE 1) */
        if (!linux_user_range(argument, 4)) return -14;
        unsigned int value = request == 0x4b3b ? (unsigned int)console_mode : 1;
        memcpy((void *)(uintptr_t)argument, &value, 4);
        return 0;
    }
    case 0x4b45: case 0x4b46: case 0x4b32: case 0x4b33: case 0x4b30: case 0x4b31:
        return 0;   /* KDSKBMODE, KDGKBMETA..: keys go through /dev/input anyway; KDSETLED.. */
    case 0x5603: {   /* VT_GETSTATE: active 1, signal 0, state: VT 1 in use */
        if (!linux_user_range(argument, 6)) return -14;
        unsigned short state[3] = {1, 0, 2};
        memcpy((void *)(uintptr_t)argument, state, 6);
        return 0;
    }
    case 0x5600: {   /* VT_OPENQRY: the first free VT is ours */
        if (!linux_user_range(argument, 4)) return -14;
        unsigned int vt = 1;
        memcpy((void *)(uintptr_t)argument, &vt, 4);
        return 0;
    }
    case 0x5601: {   /* VT_GETMODE: automatic switching */
        if (!linux_user_range(argument, 8)) return -14;
        memset((void *)(uintptr_t)argument, 0, 8);
        return 0;
    }
    case 0x5602: case 0x5605: case 0x5606: case 0x5607: case 0x5608: case 0x560b:
        return 0;   /* VT_SETMODE, VT_RELDISP, VT_ACTIVATE, VT_WAITACTIVE, VT_DISALLOCATE, VT_LOCKSWITCH */
    default: {   /* others are noted on the debug console, as missing system calls */
        char note[] = "[linux: tty ioctl 00000000 is missing]\n";
        for (int i = 0; i < 8; i++) note[17 + i] = "0123456789abcdef"[(request >> (28 - 4 * i)) & 15];
        for (const char *q = note; *q; q++) __asm__ volatile("outb %0, %1" : : "a"(*q), "Nd"((unsigned short)0xe9));
        return -25;
    }
    }
}
