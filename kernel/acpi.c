#include <stdint.h>
#include "acpi.h"
#include "barnix.h"
#include "lang.h"
#include "fs.h"
#include "restart.h"

typedef struct { char signature[4]; uint32_t length; uint8_t revision, checksum; char rest[26]; } __attribute__((packed)) AcpiHeader;
typedef struct { char signature[8]; uint8_t checksum; char oem[6]; uint8_t revision; uint32_t rsdt, length; uint64_t xsdt; uint8_t extended; } __attribute__((packed)) Rsdp;
#define MAX_TABLES 64
#define MAX_TABLE_SIZE (8U << 20)
static struct { char signature[5]; uint32_t address, length; } tables[MAX_TABLES];
static unsigned int table_count;
static int found;
static uint8_t revision;
/* From the FADT. */
static uint32_t smi_command, pm1a, pm1b, reset_port;
static uint8_t acpi_enable, reset_value, reset_space, reset_supported;
static int s5_a = -1, s5_b = -1;

static int sum_ok(const void *data, uint32_t length)
{
    uint8_t sum = 0;
    for (uint32_t i = 0; i < length; i++) sum += ((const uint8_t *)data)[i];
    return !sum;
}
static const uint8_t *at(uint64_t address) { return (const uint8_t *)(uintptr_t)address; }
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return rd32(p) | (uint64_t)rd32(p + 4) << 32; }

static const Rsdp *rsdp_in(uint64_t start, uint64_t end)
{
    for (uint64_t a = start & ~15ULL; a + 20 <= end && a < (1ULL << 32); a += 16) {
        const Rsdp *r = (const Rsdp *)at(a);
        if (memcmp(r->signature, "RSD PTR ", 8) || !sum_ok(r, 20)) continue;
        if (r->revision >= 2 && (r->length < 36 || r->length > 4096 || !sum_ok(r, r->length))) continue;
        return r;
    }
    return 0;
}
/* BIOS: the EBDA and the BIOS ROM area. UEFI under Multiboot 1: GRUB does not pass the
 * RSDP, but firmware keeps it in ACPI reclaim/NVS memory, which the memory map names. */
static const Rsdp *rsdp_find(const MultibootInfo *info)
{
    volatile uintptr_t bda = 0x40E;   /* the BIOS data area: a real address, not a null-page access */
    uint64_t ebda = (uint64_t)*(const volatile uint16_t *)bda << 4;
    const Rsdp *r = 0;
    if (ebda >= 0x80000 && ebda < 0xA0000) r = rsdp_in(ebda, ebda + 1024);
    if (!r) r = rsdp_in(0xE0000, 0x100000);
    if (r || !info || !(info->flags & (1U << 6))) return r;
    for (uint32_t offset = 0; !r && offset + 24 <= info->mmap_length;) {
        const uint32_t *m = (const uint32_t *)(uintptr_t)(info->mmap_addr + offset);
        uint64_t base = m[1] | (uint64_t)m[2] << 32, size = m[3] | (uint64_t)m[4] << 32;
        if ((m[5] == 3 || m[5] == 4) && base < (1ULL << 32)) r = rsdp_in(base, base + (size > (16U << 20) ? (16U << 20) : size));
        offset += m[0] + 4;
    }
    return r;
}
static void add_table(uint64_t address)
{
    if (!address || address >= (1ULL << 32) - sizeof(AcpiHeader) || table_count == MAX_TABLES) return;
    const AcpiHeader *h = (const AcpiHeader *)at(address);
    if (h->length < sizeof(AcpiHeader) || h->length > MAX_TABLE_SIZE || address + h->length > (1ULL << 32) || !sum_ok(h, h->length)) return;
    memcpy(tables[table_count].signature, h->signature, 4);
    tables[table_count].signature[4] = 0;
    tables[table_count].address = (uint32_t)address; tables[table_count++].length = h->length;
}

/* \_S5_ in the AML: NameOp _S5_ PackageOp PkgLength NumElements, then the two sleep types. */
static int aml_value(const uint8_t **p, const uint8_t *end)
{
    if (*p >= end) return -1;
    uint8_t op = *(*p)++;
    if (op == 0x0A) return *p < end ? *(*p)++ : -1;   /* BytePrefix */
    return op == 0 || op == 1 ? op : op == 0xFF ? 0xFF : -1;   /* ZeroOp, OneOp, OnesOp */
}
static void find_s5(uint32_t address, uint32_t length)
{
    const uint8_t *t = at(address), *end = t + length;
    for (const uint8_t *p = t + sizeof(AcpiHeader); s5_a < 0 && p + 8 < end; p++) {
        if (memcmp(p, "_S5_", 4) || p[4] != 0x12 || (p[-1] != 0x08 && !(p[-1] == '\\' && p[-2] == 0x08))) continue;
        const uint8_t *q = p + 5;
        q += 1 + (*q >> 6);   /* PkgLength: lead byte plus 0-3 more */
        if (q + 1 >= end || *q++ < 2) continue;   /* NumElements */
        int a = aml_value(&q, end), b = a < 0 ? -1 : aml_value(&q, end);
        if (b >= 0) { s5_a = a & 7; s5_b = b & 7; }
    }
}

void acpi_init(const MultibootInfo *info)
{
    const Rsdp *r = rsdp_find(info);
    if (!r) return;
    revision = r->revision;
    uint64_t root = r->revision >= 2 && r->xsdt && r->xsdt < (1ULL << 32) ? r->xsdt : r->rsdt;
    int wide = root == r->xsdt && r->revision >= 2;
    add_table(root);
    if (!table_count) return;
    found = 1;
    const uint8_t *rt = at(tables[0].address);
    for (uint32_t i = 36; i + (wide ? 8 : 4) <= tables[0].length; i += wide ? 8 : 4) add_table(wide ? rd64(rt + i) : rd32(rt + i));
    uint32_t fa = 0, fl = 0;
    if (acpi_table("FACP", 0, &fa, &fl) && fl >= 116) {   /* ACPI 1.0 FADTs are 116 bytes: no reset register */
        const uint8_t *f = at(fa);
        smi_command = rd32(f + 48); acpi_enable = f[52];
        pm1a = rd32(f + 64); pm1b = rd32(f + 68);
        if (fl >= 129) {
            reset_supported = rd32(f + 112) >> 10 & 1;
            reset_space = f[116]; reset_port = rd32(f + 120); reset_value = f[128];
        }
        uint64_t dsdt = fl >= 148 && rd64(f + 140) ? rd64(f + 140) : rd32(f + 40);
        add_table(dsdt);
    }
    uint32_t da, dl;
    if (acpi_table("DSDT", 0, &da, &dl)) find_s5(da, dl);
    for (unsigned int i = 0; s5_a < 0 && acpi_table("SSDT", i, &da, &dl); i++) find_s5(da, dl);
}

int acpi_available(void) { return found; }
int acpi_table(const char *signature, unsigned int index, unsigned int *address, unsigned int *length)
{
    for (unsigned int i = 0; i < table_count; i++)
        if (!memcmp(tables[i].signature, signature, 4) && !index--) { *address = tables[i].address; *length = tables[i].length; return 1; }
    return 0;
}

void acpi_report(void)
{
    if (!found) { println(RED, tr("ACPI tables not found")); return; }
    print(WHITE, "ACPI revision "); print_int(WHITE, revision); println(WHITE, "");
    for (unsigned int i = 0; i < table_count; i++) {
        print(LIGHT_GREY, tables[i].signature); print(LIGHT_GREY, " "); print_hex(LIGHT_GREY, tables[i].address);
        print(LIGHT_GREY, " "); print_int(LIGHT_GREY, (int)tables[i].length); println(LIGHT_GREY, tr(" bytes"));
    }
    uint32_t fa, fl;
    if (!acpi_table("FACP", 0, &fa, &fl)) return;
    print(WHITE, "PM1a_CNT "); print_hex(WHITE, pm1a); print(WHITE, " PM1b_CNT "); print_hex(WHITE, pm1b);
    print(WHITE, " SMI_CMD "); print_hex(WHITE, smi_command); println(WHITE, "");
    print(WHITE, "RESET_REG "); print(WHITE, reset_supported ? (reset_space == 1 ? "port " : "memory ") : tr("none")); 
    if (reset_supported) print_hex(WHITE, reset_port);
    print(WHITE, " \\_S5_ ");
    if (s5_a < 0) println(WHITE, tr("not found"));
    else { print_int(WHITE, s5_a); print(WHITE, ","); print_int(WHITE, s5_b); println(WHITE, ""); }
}

static void delay(void) { for (int i = 0; i < 1000; i++) restart_inb(0x80); }
static unsigned int inw(unsigned int port) { unsigned short v; __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"((unsigned short)port)); return v; }
static void outw(unsigned int port, unsigned int v) { __asm__ volatile("outw %0, %1" :: "a"((unsigned short)v), "Nd"((unsigned short)port)); }

int acpi_poweroff(void)
{
    if (!found || !pm1a) return -1;
    if (s5_a < 0) return -2;
    fs_sync();
    __asm__ volatile("cli");
    if (!(inw(pm1a) & 1) && smi_command && acpi_enable) {   /* SCI_EN clear: hand ACPI over from the firmware */
        restart_outb((unsigned short)smi_command, acpi_enable);
        for (int i = 0; i < 300 && !(inw(pm1a) & 1); i++) delay();
    }
    outw(pm1a, s5_a << 10 | 1 << 13);
    if (pm1b) outw(pm1b, s5_b << 10 | 1 << 13);
    for (int i = 0; i < 2000; i++) delay();   /* the machine should be off by now */
    __asm__ volatile("sti");
    return -3;
}

void acpi_reboot(void)
{
    fs_sync();
    __asm__ volatile("cli");
    if (found && reset_supported && reset_space <= 1 && (reset_space == 0 || reset_port < 0x10000)) {
        if (reset_space == 1) restart_outb((unsigned short)reset_port, reset_value);
        else *(volatile uint8_t *)(uintptr_t)reset_port = reset_value;
        for (int i = 0; i < 100; i++) delay();
    }
    restart_outb(0xCF9, 0x02); delay();   /* a hard reset: 0x02 arms it, 0x06 pulls it */
    restart_outb(0xCF9, 0x06);
    for (int i = 0; i < 100; i++) delay();
    restart_keyboard_pulse();
}
