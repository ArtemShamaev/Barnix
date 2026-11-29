/* Drivers: the hardware of this computer and the state of its drivers. It reads the PCI bus
 * (programs run in ring 0, so configuration ports are open), says which device has a built-in
 * Barnix driver, which needs firmware and whether the firmware file is installed, and sends the
 * missing firmware to BarnStore (brm packages firmware-iwlwifi and firmware-rtw88). */
#include "gouse.h"

#define MAX_DEV 96
enum { B_RESCAN = 1, B_INSTALL, B_STORE, B_ROW = 100 };
enum { ST_OK, ST_FIRMWARE, ST_NONE, ST_INFO, ST_READY };
typedef struct {
    int bus, dev, fn;
    unsigned int vendor, device, cls, bar0;
    char name[56], driver[48], need_file[72], package[28];
    int status;
} Dev;
typedef struct {
    Dev dev[MAX_DEV];
    int count, selected, first;
    char summary[4][80];
    char status[160];
} State;
#define S ((State *)w->state)

static inline void port_out32(unsigned short port, unsigned int value) { __asm__ volatile("outl %0,%1" :: "a"(value), "Nd"(port)); }
static inline unsigned int port_in32(unsigned short port) { unsigned int v; __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(port)); return v; }
static unsigned int pci_read(int bus, int dev, int fn, int reg)
{
    port_out32(0xcf8, 0x80000000U | (unsigned int)bus << 16 | (unsigned int)dev << 11 | (unsigned int)fn << 8 | (unsigned int)(reg & 0xfc));
    return port_in32(0xcfc);
}

static const char *vendor_name(unsigned int v)
{
    switch (v) {
    case 0x8086: return "Intel"; case 0x10ec: return "Realtek"; case 0x1022: return "AMD"; case 0x1002: return "AMD/ATI";
    case 0x10de: return "NVIDIA"; case 0x1234: return "QEMU/Bochs"; case 0x1af4: return "Red Hat virtio"; case 0x15ad: return "VMware";
    case 0x14e4: return "Broadcom"; case 0x168c: return "Qualcomm Atheros"; case 0x14c3: return "MediaTek"; case 0x144d: return "Samsung";
    case 0x1b36: return "Red Hat QEMU"; case 0x80ee: return "VirtualBox"; case 0x1d97: return "YMTC"; case 0x1e0f: return "KIOXIA";
    default: return "";
    }
}
static const char *class_name(unsigned int cls)
{
    switch (cls >> 8) {
    case 0x0101: return "IDE controller"; case 0x0106: return "SATA controller"; case 0x0108: return "NVMe controller"; case 0x0100: return "SCSI controller";
    case 0x0200: return "Ethernet adapter"; case 0x0280: return "Wireless network adapter"; case 0x0300: return "VGA graphics"; case 0x0380: return "Display controller";
    case 0x0401: return "Audio (AC'97)"; case 0x0403: return "Audio (HD Audio)"; case 0x0600: return "Host bridge"; case 0x0601: return "ISA bridge";
    case 0x0604: return "PCI bridge"; case 0x0680: return "Bridge"; case 0x0c03: return "USB controller"; case 0x0c05: return "SMBus"; case 0x0c80: return "Serial bus controller";
    case 0x0700: return "Serial controller"; case 0x0780: return "Communication controller"; case 0x0805: return "SD host controller";
    case 0x0880: return "System peripheral"; case 0x1180: return "Signal processing"; case 0x0d11: return "Bluetooth"; default: return "PCI device";
    }
}
static void classify(Dev *d)
{
    unsigned int c = d->cls >> 8, v = d->vendor, dv = d->device, prog = d->cls & 0xff;
    g_copy(d->need_file, "", sizeof(d->need_file)); g_copy(d->package, "", sizeof(d->package));
    const char *driver = "no driver";
    d->status = ST_NONE;
    if (c == 0x0101 || c == 0x0106 || c == 0x0108 || (v == 0x1af4 && (dv == 0x1001 || dv == 0x1042))) { driver = "storage (IDE/AHCI/NVMe/virtio)"; d->status = ST_OK; }
    else if (c == 0x0c03) { driver = prog == 0x30 ? "xHCI (USB 3)" : prog == 0x20 ? "EHCI (USB 2)" : prog == 0x10 ? "OHCI (USB 1)" : "UHCI (USB 1)"; d->status = ST_OK; }
    else if (c == 0x0200 && (v == 0x8086 || v == 0x10ec || v == 0x1022)) { driver = v == 0x8086 ? "e1000" : v == 0x10ec ? "Realtek RTL81xx" : "PCnet"; d->status = ST_OK; }
    else if (c == 0x0401 || c == 0x0403) { driver = c == 0x0403 ? "HD Audio" : "AC'97"; d->status = ST_OK; }
    else if (c == 0x0300 || c == 0x0380) { driver = "framebuffer (UEFI GOP / VBE)"; d->status = ST_INFO; }
    else if (c == 0x0600 || c == 0x0601 || c == 0x0604 || c == 0x0c05) { driver = "not needed (bus)"; d->status = ST_INFO; }
    else if (c == 0x0280 && v == 0x8086) {
        g_copy(d->need_file, "/lib/firmware/iwlwifi-so-a0-hr-b0-89.ucode", sizeof(d->need_file)); g_copy(d->package, "firmware-iwlwifi", sizeof(d->package));
        driver = "Intel Wi-Fi (iwlwifi port)";
        d->status = barnix->size(d->need_file) > 0 ? ST_READY : ST_FIRMWARE;
    } else if ((c == 0x0280 || c == 0x0200) && v == 0x10ec && dv == 0xc821) {
        g_copy(d->need_file, "/lib/firmware/rtw88/rtw8821c_fw.bin", sizeof(d->need_file)); g_copy(d->package, "firmware-rtw88", sizeof(d->package));
        driver = "Realtek RTL8821CE Wi-Fi";
        d->status = barnix->size(d->need_file) > 0 ? ST_READY : ST_FIRMWARE;
    }
    g_copy(d->driver, driver, sizeof(d->driver));
}
static void scan(GWindow *w)
{
    State *s = S;
    s->count = 0;
    for (int bus = 0; bus < 64 && s->count < MAX_DEV; bus++)
        for (int dev = 0; dev < 32 && s->count < MAX_DEV; dev++) {
            unsigned int id0 = pci_read(bus, dev, 0, 0);
            if ((id0 & 0xffff) == 0xffff) continue;
            int functions = (pci_read(bus, dev, 0, 0x0c) >> 16 & 0x80) ? 8 : 1;
            for (int fn = 0; fn < functions && s->count < MAX_DEV; fn++) {
                unsigned int id = pci_read(bus, dev, fn, 0);
                if ((id & 0xffff) == 0xffff) continue;
                Dev *d = &s->dev[s->count++];
                d->bus = bus; d->dev = dev; d->fn = fn; d->vendor = id & 0xffff; d->device = id >> 16;
                d->cls = pci_read(bus, dev, fn, 8) >> 8; d->bar0 = pci_read(bus, dev, fn, 0x10);
                const char *vn = vendor_name(d->vendor);
                char name[56];
                if (vn[0]) g_format(name, sizeof(name), "%s %s", vn, g_tr(class_name(d->cls)));
                else g_format(name, sizeof(name), "%s", g_tr(class_name(d->cls)));
                g_copy(d->name, name, sizeof(d->name));
                classify(d);
            }
        }
    /* devices that need work go first */
    for (int i = 1; i < s->count; i++) {
        Dev t = s->dev[i];
        int j = i - 1, rank = t.status == ST_FIRMWARE ? 0 : t.status == ST_NONE ? 1 : 2;
        while (j >= 0 && (s->dev[j].status == ST_FIRMWARE ? 0 : s->dev[j].status == ST_NONE ? 1 : 2) > rank) { s->dev[j + 1] = s->dev[j]; j--; }
        s->dev[j + 1] = t;
    }
    g_format(s->summary[0], 80, "%s: %d", g_tr("Processors"), (int)barnix->cpus());
    g_format(s->summary[1], 80, "%s: %d MiB", g_tr("Memory"), (int)(g_memory_total() >> 20));
    int ns = barnix->net_state();
    g_format(s->summary[2], 80, "%s: %s", g_tr("Network"), ns < 0 ? g_tr("no supported adapter") : ns == 2 ? g_tr("connected (cable)") : ns == 1 ? g_tr("connected (Wi-Fi)") : g_tr("adapter found, not connected"));
    char card[64] = ""; int sk = barnix->sound_device(card, sizeof(card));
    g_format(s->summary[3], 80, "%s: %s", g_tr("Sound"), sk ? card : g_tr("none"));
    int need = 0, none = 0;
    for (int i = 0; i < s->count; i++) { need += s->dev[i].status == ST_FIRMWARE; none += s->dev[i].status == ST_NONE; }
    if (need) g_format(s->status, sizeof(s->status), "%d %s", need, g_tr("device(s) need firmware: select one and press Install."));
    else if (none) g_format(s->status, sizeof(s->status), "%d %s", none, g_tr("device(s) have no Barnix driver (they are not needed for the system to work)."));
    else g_copy(s->status, g_tr("All devices that have drivers are ready."), sizeof(s->status));
}
static void open(GWindow *w, const char *argument) { (void)argument; scan(w); }

static unsigned int status_color(int st) { return st == ST_OK || st == ST_READY ? 0x2e9e4e : st == ST_FIRMWARE ? 0xd07a10 : st == ST_NONE ? 0xb03030 : 0x6a7480; }
static const char *status_text(int st) { return st == ST_OK ? "driver loaded" : st == ST_READY ? "firmware installed" : st == ST_FIRMWARE ? "needs firmware" : st == ST_NONE ? "no driver" : "info"; }

static void paint(GWindow *w, BgxCanvas *c)
{
    State *s = S;
    bgx_fill(c, 0, 0, w->w, w->h, g_theme.face);
    g_button(w, c, B_RESCAN, 8, 6, 90, 26, "Rescan");
    Dev *cur = s->selected >= 0 && s->selected < s->count ? &s->dev[s->selected] : 0;
    if (cur && cur->status == ST_FIRMWARE) g_button(w, c, B_INSTALL, 104, 6, 190, 26, "Install firmware");
    g_button(w, c, B_STORE, w->w - 128, 6, 120, 26, "BarnStore");
    for (int i = 0; i < 4; i++) g_text_fit(c, 8 + (i % 2) * (w->w / 2), 40 + (i / 2) * 16, w->w / 2 - 12, s->summary[i], g_theme.text);
    int top = 76, rows = (w->h - top - 120) / 20;
    g_panel(c, 6, top - 4, w->w - 12, rows * 20 + 8, g_theme.window, 1);
    g_text(c, 12, top - 1, "Device", g_theme.title_active);
    g_text(c, w->w - 250, top - 1, "Status", g_theme.title_active);
    for (int r = 0; r < rows; r++) {
        int i = s->first + r;
        if (i >= s->count) break;
        Dev *d = &s->dev[i];
        int y = top + 16 + r * 20 - 18 + 18;
        if (i == s->selected) bgx_fill(c, 8, y - 1, w->w - 16, 20, g_theme.highlight);
        unsigned int tc = i == s->selected ? g_theme.highlight_text : g_theme.text;
        bgx_fill(c, 12, y + 4, 8, 8, status_color(d->status));
        g_text_fit(c, 26, y, w->w - 290, d->name, tc);
        g_text(c, w->w - 250, y, status_text(d->status), i == s->selected ? g_theme.highlight_text : status_color(d->status));
        g_zone(w, B_ROW + i, 8, y - 1, w->w - 16, 20);
    }
    g_scrollbar(c, w->w - 16, top, rows * 20, s->count, s->first, rows);
    /* details */
    int dy = w->h - 112;
    g_panel(c, 6, dy, w->w - 12, 82, g_theme.face, 1);
    if (cur) {
        char line[160];
        g_format(line, sizeof(line), "%s   PCI %d:%d.%d   ID %x:%x   class %x", cur->name, cur->bus, cur->dev, cur->fn, (int)cur->vendor, (int)cur->device, (int)(cur->cls >> 8));
        g_text_fit(c, 12, dy + 6, w->w - 24, line, g_theme.text);
        g_format(line, sizeof(line), "%s: %s", g_tr("Driver"), g_tr(cur->driver));
        g_text_fit(c, 12, dy + 24, w->w - 24, line, g_theme.text);
        if (cur->need_file[0]) {
            g_format(line, sizeof(line), "%s: %s (%s)", g_tr("Firmware"), cur->need_file, barnix->size(cur->need_file) > 0 ? g_tr("present") : g_tr("missing"));
            g_text_fit(c, 12, dy + 42, w->w - 24, line, cur->status == ST_FIRMWARE ? 0xd07a10 : g_theme.text);
            g_format(line, sizeof(line), "%s: brm -S %s", g_tr("Package"), cur->package);
            g_text_fit(c, 12, dy + 58, w->w - 24, line, g_theme.shadow);
        }
    }
    g_text_fit(c, 10, w->h - 22, w->w - 20, s->status, g_theme.title_active);
}
extern const GApp app_store;
static void event(GWindow *w, GEvent *e)
{
    State *s = S;
    if (e->type == EV_COMMAND) {
        if (e->id == B_RESCAN) { scan(w); g_invalidate(w); }
        else if (e->id == B_STORE) g_open(&app_store, 0);
        else if (e->id == B_INSTALL && s->selected >= 0 && s->selected < s->count && s->dev[s->selected].package[0]) {
            g_open(&app_store, s->dev[s->selected].package);   /* BarnStore selects the package: press Install there */
            g_copy(s->status, g_tr("BarnStore opened: choose Install for the firmware package, then Rescan."), sizeof(s->status));
        } else if (e->id >= B_ROW && e->id < B_ROW + MAX_DEV) s->selected = e->id - B_ROW;
        g_invalidate(w);
    } else if (e->type == EV_WHEEL) { s->first += e->id > 0 ? 3 : -3; if (s->first < 0) s->first = 0; if (s->first > s->count - 1) s->first = s->count > 0 ? s->count - 1 : 0; g_invalidate(w); }
    else if (e->type == EV_KEY) {
        if (e->code == BGX_KEY_DOWN && s->selected + 1 < s->count) s->selected++;
        else if (e->code == BGX_KEY_UP && s->selected > 0) s->selected--;
        else if (e->code == 0x3f || e->key == 'r') scan(w);
        g_invalidate(w);
    }
}
const GApp app_drivers = {"Drivers", "Devices, drivers and firmware", ICON_DRIVERS, 700, 520, 520, 420, APP_RESIZABLE | APP_SINGLE, 0, 0, sizeof(State), open, event, 0, paint, 0};
