/* Register-level test of the real Barnix RTL8821CE firmware upload code.
 * QEMU has no RTL8821CE device; this models only beacon TX and channel-0
 * DDMA transitions from the public rtw88 register definitions. */
#define _GNU_SOURCE
#define RTW8821CE_EMULATOR
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include "../drivers/net/wifi_rtw8821ce.c"
#include "../drivers/net/rtw8821c_tables.c"

static unsigned char regs[0x10000];
static unsigned int command, beacon_packets, ddma_chunks;
static int ring_reset, block_beacon, powered_off;

static unsigned int load16(unsigned int reg)
{
    return (unsigned int)regs[reg] | (unsigned int)regs[reg + 1] << 8;
}
static unsigned int load32(unsigned int reg)
{
    return load16(reg) | load16(reg + 2) << 16;
}
static void store16(unsigned int reg, unsigned int value)
{
    regs[reg] = value;
    regs[reg + 1] = value >> 8;
}
static void store32(unsigned int reg, unsigned int value)
{
    store16(reg, value);
    store16(reg + 2, value >> 16);
}
unsigned char rtw_emu_read8(unsigned int reg) { assert(reg < sizeof(regs)); return regs[reg]; }
unsigned int rtw_emu_read16(unsigned int reg) { assert(reg + 1 < sizeof(regs)); return load16(reg); }
unsigned int rtw_emu_read32(unsigned int reg) { assert(reg + 3 < sizeof(regs)); return load32(reg); }
void rtw_emu_write8(unsigned int reg, unsigned char value)
{
    assert(reg < sizeof(regs));
    regs[reg] = value;
    if (reg == 0x0090) powered_off = 1;
    if (reg == 0x0005 && (value & 0x03)) {
        if (value & 1) regs[0x100] = 0;
        regs[reg] &= ~0x03U;
    }
    if (reg == 0x0075 && (value & 1)) regs[0x0006] |= 2;
    if (reg == 0x383 && (value & 0x10) && !block_beacon) {
        uint32_t bd_addr = load32(0x308);
        assert(bd_addr && bd_addr < 0x80000000U);
        const unsigned char *bd = (const unsigned char *)(uintptr_t)bd_addr;
        uint32_t pkt_addr = (uint32_t)bd[4] | (uint32_t)bd[5] << 8 |
                            (uint32_t)bd[6] << 16 | (uint32_t)bd[7] << 24;
        const unsigned char *pkt = (const unsigned char *)(uintptr_t)pkt_addr;
        unsigned int size = load16(0x204);
        assert(size == 0); /* write-one-to-clear beacon-valid */
        assert((command & 6) == 6 && ring_reset && (load32(0x300) & (1U << 20)));
        assert((regs[0x100] & 5) == 5 && (regs[0x101] & 1));
        assert(((unsigned int)bd[0] | (unsigned int)bd[1] << 8) == 48);
        assert(((unsigned int)bd[2] | (unsigned int)bd[3] << 8) & 0x8000);
        assert((pkt[2] == 48) && (pkt[3] & 0x84) == 0x84);
        assert((pkt[5] & 0x1f) == 16);
        store16(0x204, 0x8000);
        beacon_packets++;
    }
    if (reg == 0x0208 && (value & 1)) regs[0x208] &= ~1U;   /* LLT init done */
    if (reg == 0x0003 && (value & 4) && (load16(0x80) & 0x4078) == 0x4078)
        store16(0x80, load16(0x80) | 0x8000);
}
void rtw_emu_write16(unsigned int reg, unsigned int value)
{
    assert(reg + 1 < sizeof(regs));
    if (reg == 0x204 && (value & 0x8000)) value &= ~0x8000U;
    store16(reg, value);
}
void rtw_emu_write32(unsigned int reg, unsigned int value)
{
    assert(reg + 3 < sizeof(regs));
    if (reg == 0x39c && value == 0xffffffffU) ring_reset = 1;
    if (reg == 0x0030 && !(value & 0x80000000U)) value |= 0x80000000U | 0xffU;  /* empty efuse */
    if (reg == 0x1700) value |= 0x20000000U;                                  /* LTE coex ready */
    if (reg == 0x1208 && (value & (1U << 31))) {
        assert(beacon_packets > ddma_chunks);
        assert(load32(0x1200) == 0x18780030U);
        assert(load32(0x1204) == radio.section_addr[radio.fw_stage - 1] +
               (ddma_chunks % 2) * 4096U);
        value &= ~(1U << 31);
        ddma_chunks++;
    }
    store32(reg, value);
}
unsigned int rtw_emu_pci_read(unsigned int reg)
{
    if (reg == 4) return command;
    return 0xffffffffU;
}
void rtw_emu_pci_command(unsigned int value) { command = value; }
void rtw_emu_pci_write(unsigned int reg, unsigned int value) { (void)reg; (void)value; }
int fs_size(const char *path) { (void)path; return 64 + 3 * 4104; }
int fs_read(const char *path, unsigned int offset, void *buffer, unsigned int size)
{
    (void)path;
    assert(offset >= 64 && offset + size <= 64 + 3 * 4104);
    memset(buffer, 0x5a, size);
    return (int)size;
}
void *memory_kernel_alloc(unsigned int bytes)
{
    void *p = mmap(0, (bytes + 4095U) & ~4095U, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    assert(p != MAP_FAILED && (uintptr_t)p < 0x80000000U);
    return p;
}
void usb_delay_ms(unsigned int ms) { (void)ms; }
void timer_delay_us(unsigned int us) { (void)us; }
unsigned int net_ms(void) { static unsigned int now; return now += 50; }
void wifi_attach(const WifiHw *hw) { (void)hw; }
void wifi_card_mac(const unsigned char mac[6]) { (void)mac; }
unsigned int wifi_count(int which) { (void)which; return 0; }
unsigned int storage_pci_mmio_bar(unsigned int pci, unsigned int bar)
{ (void)pci; (void)bar; return 0x10000000U; }
int linux_memory_map_mmio(unsigned int base, unsigned int size)
{ (void)base; (void)size; return 0; }
void print(int color, const char *text) { (void)color; (void)text; }
void println(int color, const char *text) { (void)color; (void)text; }
void print_uint(int color, unsigned int value) { (void)color; (void)value; }
void print_int(int color, int value) { (void)color; (void)value; }

static void reset_model(int fail)
{
    memset(regs, 0, sizeof(regs));
    memset(&radio, 0, sizeof(radio));
    command = beacon_packets = ddma_chunks = ring_reset = powered_off = 0;
    block_beacon = fail;
    radio.pci = 0;
    radio.base = 0x10000000U;
    radio.section_size[0] = radio.section_size[1] = radio.section_size[2] = 4104;
    radio.section_addr[0] = 0x200000U;
    radio.section_addr[1] = 0x30000U;
    radio.section_addr[2] = 0x100000U;
    static unsigned char *keep[11];
    if (!keep[0]) {
        assert(!alloc_dma());
        unsigned char *p[11] = {radio.packet, radio.descriptor, radio.empty_ring, radio.tx_bd[0],
                                radio.tx_bd[1], radio.tx_buf[0], radio.tx_buf[1], radio.rx_bd, radio.rx_buf,
                                radio.h2c_bd, radio.h2c_buf};
        memcpy(keep, p, sizeof(keep));
        memset(&radio, 0, sizeof(radio));
        radio.section_size[0] = radio.section_size[1] = radio.section_size[2] = 4104;
        radio.section_addr[0] = 0x200000U;
        radio.section_addr[1] = 0x30000U;
        radio.section_addr[2] = 0x100000U;
    }
    radio.packet = keep[0]; radio.descriptor = keep[1]; radio.empty_ring = keep[2];
    radio.tx_bd[0] = keep[3]; radio.tx_bd[1] = keep[4];
    radio.tx_buf[0] = keep[5]; radio.tx_buf[1] = keep[6];
    radio.rx_bd = keep[7]; radio.rx_buf = keep[8];
    radio.h2c_bd = keep[9]; radio.h2c_buf = keep[10];
    pci_command(6);
    hci_setup();
    assert(load32(0x308) == (uint32_t)(uintptr_t)radio.descriptor && load32(0x338) == (uint32_t)(uintptr_t)radio.rx_bd);
    assert(load32(0x318) == (uint32_t)(uintptr_t)radio.empty_ring && load16(0x384) == 1);
    assert(load16(0x382) == RX_SLOTS && load32(0x30c) == 0 && load32(0xb0) == 0);
}
int main(void)
{
    reset_model(0);
    regs[0x100] = 0xea;
    store16(0x80, 0xc078);
    regs[0x3d9] = 0x80;
    assert(!power_mac() && radio.power_ok && !powered_off);
    assert(regs[0x3d9] == 0); /* HRPWM toggled to wake old firmware */
    reset_model(0);
    assert(!power_mac() && radio.power_ok && powered_off);
    upload_firmware();
    assert(!radio.error && radio.upload_ok && radio.fw_stage == 3);
    assert(beacon_packets == 6 && ddma_chunks == 6);
    reset_model(1);
    assert(!power_mac() && radio.power_ok && powered_off);
    upload_firmware();
    assert(radio.error && !strcmp(radio.error, "firmware beacon TX timed out"));
    assert(radio.bcn_timeout && radio.fw_stage == 1 && ddma_chunks == 0);
    assert(radio.bd_psb & 0x8000U);

    /* Stage 2 on a model that accepts every register write. */
    reset_model(0);
    store32(0x1700, 0x20000000U);
    assert(!power_mac());
    upload_firmware();
    assert(radio.upload_ok);
    radio.syscfg = 0x00491d3dU;
    radio_start();
    assert(radio.ready && !radio.error && radio.efuse_ok && radio.cut == 1);
    assert(radio.rfe == 0x1f && radio.tables > 1000 && radio.channel == 1);
    assert(radio.mac[0] == 0x02 && regs[0x610] == 0x02);
    /* general info and phydm info went to the H2C ring */
    assert(radio.h2c_sent == 2 && load16(0x132c) == 2 && load32(0x1320) == (uint32_t)(uintptr_t)radio.h2c_bd);
    uint32_t *h2c = (uint32_t *)(void *)(radio.h2c_buf + 128);
    assert(h2c[0] == 32 && ((h2c[1] >> 8) & 0x1fU) == 19 && h2c[12] == 0x0011ff01U && (h2c[13] & 0xffffU) == 16);
    assert(*(uint16_t *)(void *)(radio.h2c_bd + 16 + 8) == 32);
    assert(load16(0x380) == TX_SLOTS && load16(0x382) == RX_SLOTS);
    assert(load32(0x338) == (uint32_t)(uintptr_t)radio.rx_bd);

    /* RX: the card fills slot 0 and moves its index to 1. */
    unsigned char *slot = radio.rx_buf;
    memset(slot, 0, 256);
    unsigned int frame_len = 40 + 4;
    *(uint32_t *)(void *)slot = frame_len | (4U << 16) | (1U << 26);
    slot[24] = 1; slot[25] = 70;               /* PHY status page 1, PWDB 70 */
    slot[24 + 32] = 0x80;                      /* beacon */
    for (int i = 0; i < 6; i++) slot[24 + 32 + 16 + i] = (unsigned char)(0x10 + i);
    store32(0x3b4, 1U << 16);
    radio.scan_active = 1;
    unsigned char got[64];
    int rssi = 0;
    assert(rtw_rx(got, sizeof(got), &rssi) == 40 && rssi == -40 && got[0] == 0x80);
    assert(radio.rx_rp == 1 && load16(0x3b4) == 1 && radio.heard_count == 1);
    assert(rtw_rx(got, sizeof(got), &rssi) == 0);
    radio.scan_active = 0;

    /* TX: a management frame goes to the MGMT ring at 1 Mbps. */
    unsigned char auth[30] = {0xb0};
    auth[4] = 0x10;
    assert(!rtw_tx(auth, sizeof(auth)));
    assert(load16(0x3b0) == 1 && radio.tx_wp[0] == 1);
    uint32_t *desc = (uint32_t *)(void *)radio.tx_buf[0];
    assert((desc[0] & 0xffffU) == 30 && ((desc[1] >> 8) & 0x1fU) == 0x12 && desc[4] == 0);
    assert(*(uint16_t *)(void *)(radio.tx_bd[0] + 8) == 30);
    /* EAPOL goes at the management rate, other data at the join rate. */
    radio.data_rate = 0x04;
    unsigned char data[40] = {0x08, 0x01};
    data[24] = data[25] = 0xaa; data[26] = 3; data[30] = 0x88; data[31] = 0x8e;
    assert(!rtw_tx(data, sizeof(data)));
    desc = (uint32_t *)(void *)(radio.tx_buf[0] + SLOT_BYTES);
    assert(load16(0x3b0) == 2 && desc[4] == 0 && ((desc[1] >> 8) & 0x1fU) == 0x12 && radio.tx_eapol == 1);
    data[30] = 0x08; data[31] = 0x00;          /* IPv4 */
    assert(!rtw_tx(data, sizeof(data)));
    desc = (uint32_t *)(void *)(radio.tx_buf[0] + 2 * SLOT_BYTES);
    assert(load16(0x3b0) == 3 && desc[4] == 4 && radio.tx_data == 1);

    /* Scan walks every channel and stops. */
    assert(!rtw_scan());
    int polls = 0;
    while (rtw_scanning()) polls++;
    assert(polls > 30 && radio.channel == 165);
    puts("RTL8821CE emulator: firmware upload, beacon timeout and radio stage passed");
    return 0;
}
