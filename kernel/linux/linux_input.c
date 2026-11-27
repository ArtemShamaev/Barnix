/* The keyboard and the mouse as Linux input devices (evdev):
 * /dev/input/event0 is the keyboard, event1 the mouse. The X server and
 * SDL read them; while the keyboard is open, keys go there and not to the
 * terminal (Ctrl+Alt+Backspace still ends everything). Barnix key events
 * carry set-1 scan codes, which are Linux key codes for most keys. */
#include "linux_input.h"
#include "linux_task.h"
#include "linux_abi.h"
#include "barnix.h"
#include "keyboard.h"
#include "mouse.h"
#include "irq.h"
#include <stdint.h>

enum { DEVICES = 2, EVENTS = 1024, EAGAIN = 11, EFAULT = 14, EINVAL = 22, ENOTTY = 25 };
enum { EV_SYN = 0, EV_KEY = 1, EV_REL = 2, EV_MSC = 4, EV_LED = 0x11, EV_REP = 0x14 };
enum { BTN_LEFT = 0x110, BTN_RIGHT = 0x111, BTN_MIDDLE = 0x112, BTN_SIDE = 0x113, BTN_EXTRA = 0x114,
       REL_X = 0, REL_Y = 1, REL_HWHEEL = 6, REL_WHEEL = 8 };
typedef struct { unsigned int seconds, microseconds; unsigned short type, code; int value; } InputEvent;
typedef struct {
    unsigned int opened, head, count;
    InputEvent queue[EVENTS];
} Device;
static Device devices[DEVICES];
static unsigned int buttons;
static int wheel, horizontal, wheel_known;
static unsigned char pressed[32];   /* keys down (EVIOCGKEY) */

void linux_input_reset(void)
{
    for (int i = 0; i < DEVICES; i++) { devices[i].opened = 0; devices[i].head = devices[i].count = 0; }
    buttons = 0; wheel_known = 0;
    memset(pressed, 0, sizeof(pressed));
}
int linux_input_keyboard_open(void) { return devices[0].opened != 0; }

static void push(int device, unsigned int type, unsigned int code, int value)
{
    Device *d = &devices[device];
    if (!d->opened) return;
    if (d->count == EVENTS) { d->head = (d->head + 1) % EVENTS; d->count--; }   /* the oldest go */
    InputEvent *e = &d->queue[(d->head + d->count++) % EVENTS];
    unsigned int ms = irq_ticks();
    e->seconds = ms / 1000; e->microseconds = ms % 1000 * 1000;
    e->type = (unsigned short)type; e->code = (unsigned short)code; e->value = value;
}
/* Set-1 code (0x80 | code for E0 keys) to a Linux key code. */
static unsigned int key_code(unsigned int code)
{
    if (code < 0x80) return code;   /* KEY_ESC 1 ... KEY_F12 88: the scan code itself */
    switch (code & 0x7f) {
    case 0x1c: return 96;  case 0x1d: return 97;  case 0x35: return 98;  case 0x37: return 99;
    case 0x38: return 100; case 0x47: return 102; case 0x48: return 103; case 0x49: return 104;
    case 0x4b: return 105; case 0x4d: return 106; case 0x4f: return 107; case 0x50: return 108;
    case 0x51: return 109; case 0x52: return 110; case 0x53: return 111; case 0x5b: return 125;
    case 0x5c: return 126; case 0x5d: return 127;
    }
    return 0;
}
void linux_input_pump(void)
{
    if (!devices[0].opened && !devices[1].opened) return;
    int any[DEVICES] = {0, 0};
    BarnixKeyEvent event;
    for (int n = 0; n < 64 && keyboard_key_event(&event); n++) {
        unsigned int code = key_code(event.code);
        if (!code) continue;
        if (event.pressed) pressed[code / 8] |= (unsigned char)(1U << (code & 7));
        else pressed[code / 8] &= (unsigned char)~(1U << (code & 7));
        push(0, EV_MSC, 4, (int)event.code);   /* MSC_SCAN */
        push(0, EV_KEY, code, event.pressed ? (event.repeat ? 2 : 1) : 0);
        push(0, EV_SYN, 0, 0);
        any[0] = 1;
    }
    if (devices[0].opened) while (keyboard_poll()) {}   /* the same keys as characters: not for the terminal */
    int dx = 0, dy = 0;
    mouse_motion(&dx, &dy);
    BarnixPointer pointer;
    mouse_pointer(&pointer);
    if (!wheel_known) { wheel = pointer.wheel; horizontal = pointer.horizontal; wheel_known = 1; }
    if (dx) push(1, EV_REL, REL_X, dx);
    if (dy) push(1, EV_REL, REL_Y, dy);
    if (pointer.wheel != wheel) push(1, EV_REL, REL_WHEEL, -(pointer.wheel - wheel));
    if (pointer.horizontal != horizontal) push(1, EV_REL, REL_HWHEEL, pointer.horizontal - horizontal);
    static const unsigned int bits[5] = {BARNIX_MOUSE_LEFT, BARNIX_MOUSE_RIGHT, BARNIX_MOUSE_MIDDLE,
                                         BARNIX_MOUSE_BACK, BARNIX_MOUSE_FORWARD};
    static const unsigned int codes[5] = {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA};
    int changed = dx || dy || pointer.wheel != wheel || pointer.horizontal != horizontal;
    for (int i = 0; i < 5; i++)
        if ((pointer.mouse.buttons ^ buttons) & bits[i]) { push(1, EV_KEY, codes[i], (pointer.mouse.buttons & bits[i]) != 0); changed = 1; }
    buttons = pointer.mouse.buttons; wheel = pointer.wheel; horizontal = pointer.horizontal;
    if (changed) { push(1, EV_SYN, 0, 0); any[1] = 1; }
    if (any[0] || any[1]) linux_io_event();
}

int linux_input_open(unsigned int device)
{
    if (device >= DEVICES) return -2;
    if (!devices[device].opened++) {
        devices[device].head = devices[device].count = 0;
        if (device == 1) { int dx, dy; mouse_motion(&dx, &dy); wheel_known = 0; }
    }
    return 0;
}
void linux_input_close(unsigned int device)
{
    if (device < DEVICES && devices[device].opened) devices[device].opened--;
}
int linux_input_read(unsigned int device, unsigned char *data, unsigned int count, int nonblocking)
{
    Device *d = &devices[device];
    if (count < sizeof(InputEvent)) return -EINVAL;
    linux_input_pump();
    if (!d->count) {
        if (nonblocking) return -EAGAIN;
        linux_io_deadline = 0;
        return LINUX_IO_BLOCK;
    }
    unsigned int n = 0;
    while (d->count && n + sizeof(InputEvent) <= count) {
        memcpy(data + n, &d->queue[d->head], sizeof(InputEvent));
        d->head = (d->head + 1) % EVENTS; d->count--;
        n += sizeof(InputEvent);
    }
    return (int)n;
}
unsigned int linux_input_ready(unsigned int device)
{
    linux_input_pump();
    return devices[device].count ? 1U : 0U;
}

/* Bits of a capability set into user memory (EVIOCGBIT and friends). */
static int put_bits(unsigned int address, unsigned int size, const unsigned int *codes, unsigned int count)
{
    unsigned char bits[96];
    memset(bits, 0, sizeof(bits));
    for (unsigned int i = 0; i < count; i++) if (codes[i] / 8 < sizeof(bits)) bits[codes[i] / 8] |= (unsigned char)(1U << (codes[i] & 7));
    if (size > sizeof(bits)) { if (!linux_user_range(address, size)) return -EFAULT; memset((void *)(uintptr_t)address, 0, size); }
    unsigned int n = size < sizeof(bits) ? size : sizeof(bits);
    if (n && !linux_user_range(address, n)) return -EFAULT;
    memcpy((void *)(uintptr_t)address, bits, n);
    return (int)n;
}
static int put_text(unsigned int address, unsigned int size, const char *text)
{
    unsigned int n = (unsigned int)strlen(text) + 1;
    if (n > size) n = size;
    if (n && !linux_user_range(address, n)) return -EFAULT;
    memcpy((void *)(uintptr_t)address, text, n);
    if (n == size && n) ((char *)(uintptr_t)address)[n - 1] = 0;
    return (int)n;
}
int linux_input_ioctl(unsigned int device, unsigned int request, unsigned int argument)
{
    unsigned int type = (request >> 8) & 0xff, nr = request & 0xff, size = (request >> 16) & 0x3fff;
    if (type != 'E') return -ENOTTY;
    int keyboard = device == 0;
    if (nr == 0x01) {   /* EVIOCGVERSION */
        unsigned int version = 0x010001;
        if (!linux_user_range(argument, 4)) return -EFAULT;
        memcpy((void *)(uintptr_t)argument, &version, 4);
        return 0;
    }
    if (nr == 0x02) {   /* EVIOCGID: bustype, vendor, product, version */
        unsigned short id[4] = {0x11, 1, (unsigned short)(keyboard ? 1 : 2), 1};   /* BUS_I8042 */
        if (!linux_user_range(argument, 8)) return -EFAULT;
        memcpy((void *)(uintptr_t)argument, id, 8);
        return 0;
    }
    if (nr == 0x03 && request >> 30 == 1) return 0;   /* EVIOCSREP */
    if (nr == 0x03) {   /* EVIOCGREP: delay, period */
        unsigned int rep[2] = {250, 33};
        if (!linux_user_range(argument, 8)) return -EFAULT;
        memcpy((void *)(uintptr_t)argument, rep, 8);
        return 0;
    }
    if (nr == 0x90 || nr == 0x91 || nr == 0xa0) return 0;   /* EVIOCGRAB, EVIOCREVOKE, EVIOCSCLOCKID */
    if (nr == 0x06) return put_text(argument, size, keyboard ? "Barnix keyboard" : "Barnix mouse");   /* EVIOCGNAME */
    if (nr == 0x07) return put_text(argument, size, keyboard ? "isa0060/serio0/input0" : "isa0060/serio1/input0");
    if (nr == 0x08) return put_text(argument, size, "");                    /* EVIOCGUNIQ */
    if (nr == 0x09) return put_bits(argument, size, 0, 0);                  /* EVIOCGPROP */
    if (nr == 0x18) {   /* EVIOCGKEY: keys down now */
        if (!keyboard) return put_bits(argument, size, 0, 0);
        unsigned int n = size < sizeof(pressed) ? size : sizeof(pressed);
        if (size && !linux_user_range(argument, size)) return -EFAULT;
        memset((void *)(uintptr_t)argument, 0, size);
        memcpy((void *)(uintptr_t)argument, pressed, n);
        return (int)n;
    }
    if (nr == 0x19 || nr == 0x1a || nr == 0x1b) return put_bits(argument, size, 0, 0);   /* LED, SND, SW state */
    if (nr >= 0x20 && nr < 0x40) {   /* EVIOCGBIT(type) */
        unsigned int ev = nr - 0x20;
        if (keyboard) {
            static const unsigned int types[] = {EV_SYN, EV_KEY, EV_MSC, EV_REP};
            static unsigned int keys[128];
            unsigned int count = 0;
            for (unsigned int code = 1; code <= 88; code++) if (code != 84 && code != 85 && code != 86) keys[count++] = code;
            for (unsigned int code = 96; code <= 111; code++) if (code != 101) keys[count++] = code;
            keys[count++] = 125; keys[count++] = 126; keys[count++] = 127;
            static const unsigned int misc[] = {4};
            if (ev == 0) return put_bits(argument, size, types, 4);
            if (ev == EV_KEY) return put_bits(argument, size, keys, count);
            if (ev == EV_MSC) return put_bits(argument, size, misc, 1);
            return put_bits(argument, size, 0, 0);
        }
        static const unsigned int types[] = {EV_SYN, EV_KEY, EV_REL};
        static const unsigned int keys[] = {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA};
        static const unsigned int rels[] = {REL_X, REL_Y, REL_HWHEEL, REL_WHEEL};
        if (ev == 0) return put_bits(argument, size, types, 3);
        if (ev == EV_KEY) return put_bits(argument, size, keys, 5);
        if (ev == EV_REL) return put_bits(argument, size, rels, 4);
        return put_bits(argument, size, 0, 0);
    }
    if (nr >= 0x40 && nr < 0x80) return -EINVAL;   /* EVIOCGABS: no absolute axes */
    if (nr == 0x04 || nr == 0x05) return -EINVAL;  /* keycode tables: not remappable */
    return -EINVAL;
}
