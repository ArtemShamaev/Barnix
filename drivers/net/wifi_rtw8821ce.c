/* RTL8821CE PCIe hardware bring-up. Register and firmware layout follows
 * Linux rtw88 (drivers/net/wireless/realtek/rtw88, Realtek Corporation,
 * SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause). This stage powers the
 * MAC and attempts firmware upload. A usable Wi-Fi link still needs radio
 * setup and packet paths tested on hardware. */
#ifdef RTW8821CE_EMULATOR
#include <stdint.h>
#include "wifi_rtw8821ce.h"
extern unsigned char rtw_emu_read8(unsigned int reg);
extern unsigned int rtw_emu_read16(unsigned int reg);
extern unsigned int rtw_emu_read32(unsigned int reg);
extern void rtw_emu_write8(unsigned int reg, unsigned char value);
extern void rtw_emu_write16(unsigned int reg, unsigned int value);
extern void rtw_emu_write32(unsigned int reg, unsigned int value);
extern unsigned int rtw_emu_pci_read(unsigned int reg);
extern void rtw_emu_pci_command(unsigned int command);
extern void rtw_emu_pci_write(unsigned int reg, unsigned int value);
extern int fs_size(const char *path);
extern int fs_read(const char *path, unsigned int offset, void *buffer, unsigned int size);
extern void *memory_kernel_alloc(unsigned int bytes);
extern void usb_delay_ms(unsigned int ms);
extern void timer_delay_us(unsigned int us);
extern unsigned int net_ms(void);
extern unsigned int storage_pci_mmio_bar(unsigned int pci, unsigned int bar);
extern int linux_memory_map_mmio(unsigned int base, unsigned int size);
enum { WHITE, YELLOW, RED };
extern void print(int color, const char *text);
extern void println(int color, const char *text);
extern void print_uint(int color, unsigned int value);
extern void print_int(int color, int value);
#else
#include "wifi_rtw8821ce.h"
#include "storage_pci.h"
#include "linux_memory.h"
#include "barnix.h"
#include "fs.h"
#include "usb_time.h"
#include "memory.h"
#include "timer.h"
#include "net.h"
#endif
#include "wifi.h"
#include "rtw8821c_tables.h"

#define FW_PATH "/lib/firmware/rtw88/rtw8821c_fw.bin"
#define REG_MCUFW_CTRL 0x0080U
#define REG_SYS_CFG1 0x00f0U
#define REG_CR 0x0100U
#define REG_DDMA_CTRL 0x1208U
#define FW_CHUNK 4096U

enum { PWR_WRITE, PWR_POLL };
typedef struct {
    unsigned short reg;
    unsigned char kind, mask, value;
} PowerStep;

/* rtw8821c.c: PCI entries of carddis -> cardemu -> active. Each register
 * access is byte-wide, as in the upstream power-sequence interpreter. */
static const PowerStep power_steps[] = {
    {0x0005, PWR_WRITE, 0x98, 0x00},
    {0x0300, PWR_WRITE, 0xff, 0x00},
    {0x0301, PWR_WRITE, 0xff, 0x00},
    {0x0005, PWR_WRITE, 0x1c, 0x00},
    {0x0075, PWR_WRITE, 0x01, 0x01},
    {0x0006, PWR_POLL,  0x02, 0x02},
    {0x0075, PWR_WRITE, 0x01, 0x00},
    {0x0006, PWR_WRITE, 0x01, 0x01},
    {0x0005, PWR_WRITE, 0x80, 0x00},
    {0x0005, PWR_WRITE, 0x18, 0x00},
    {0x0005, PWR_WRITE, 0x01, 0x01},
    {0x0005, PWR_POLL,  0x01, 0x00},
    {0x0020, PWR_WRITE, 0x08, 0x08},
    {0x0074, PWR_WRITE, 0x20, 0x20},
    {0x0022, PWR_WRITE, 0x02, 0x00},
    {0x0062, PWR_WRITE, 0xe0, 0xe0},
    {0x0061, PWR_WRITE, 0xe0, 0x00},
    {0x007c, PWR_WRITE, 0x02, 0x00},
};

/* rtw8821c.c: PCI portions of active -> card emulation -> card disabled.
 * Linux rtw_mac_power_on uses this path when the card was left powered by
 * firmware before starting the normal power-on sequence. */
static const PowerStep power_off_steps[] = {
    {0x0093, PWR_WRITE, 0x08, 0x00},
    {0x001f, PWR_WRITE, 0xff, 0x00},
    {0x0049, PWR_WRITE, 0x02, 0x00},
    {0x0006, PWR_WRITE, 0x01, 0x01},
    {0x0002, PWR_WRITE, 0x02, 0x00},
    {0x0005, PWR_WRITE, 0x02, 0x02},
    {0x0005, PWR_POLL,  0x02, 0x00},
    {0x0020, PWR_WRITE, 0x08, 0x00},
    {0x0067, PWR_WRITE, 0x20, 0x00},
    {0x0005, PWR_WRITE, 0x04, 0x04},
    {0x0081, PWR_WRITE, 0xc0, 0x00},
    {0x0090, PWR_WRITE, 0x02, 0x00},
};

static struct {
    unsigned int pci, id, base, syscfg, mcu;
    unsigned int fw_bytes, fw_version, fw_subversion;
    int fw_size_result;
    const char *error;
    unsigned int cr, power_step;
    unsigned int section_size[3], section_addr[3], fw_stage, fw_ctrl;
    unsigned int txbd, pci_ctrl, pci_command, bcn_ctrl, bcn_work, txdma_status;
    unsigned int bd_psb, pcie_cap, link_ctrl, dev_status, pci_status;
    unsigned int bridge, bridge_cmd, bridge_status, bridges;
    int bridge_found;
    unsigned char *packet, *descriptor, *empty_ring;
    int found, checked, fw_ok, mmio_ok, power_ok, upload_ok, bcn_timeout;
    /* Stage 2: radio and packet rings. */
    unsigned char efuse[512], mac[6];
    unsigned int rfe, cut, pkg, xtal, swing_2g, swing_5g, board, bt_setting;
    unsigned int tables, channel, rx_frames, rx_dropped, tx_frames, tx_full;
    unsigned int data_rate, tx_eapol, tx_data, rx_data, rx_from_ap, rx_from_ap_protected, rx_to_me;
    unsigned int rx_to_me_protected, rx_ap_to_others, rx_icv, aid, ap_beacons, tim_set, nulls;
    unsigned char bssid[6];
    unsigned int ch_param[3];
    int efuse_ok, rfe_btg, share_ant, ready;
    unsigned char *tx_bd[2], *tx_buf[2], *rx_bd, *rx_buf, *h2c_bd, *h2c_buf;
    unsigned int h2c_wp, h2c_seq, h2c_sent, iqk_done, iqk_runs, iqk_fail;
    unsigned int rx_cck, rx_ofdm;
    /* Why received frames were thrown away, and how full the RX ring got. */
    unsigned int drop_crc, drop_c2h, drop_short, drop_other, crc_to_me, crc_from_ap, crc_rate;
    unsigned int to_me_rate, from_ap_rate, ring_max, ring_full, assoc_ms;
    unsigned int tx_wp[2], rx_rp;
    /* Scan: channel list position and dwell start; where each BSS was heard. */
    unsigned int scan_index, scan_start;
    int scan_active;
    struct { unsigned char bssid[6], channel; } heard[32];
    unsigned int heard_count;
} radio;

#define TX_SLOTS 8U
#define RX_SLOTS 32U
#define SLOT_BYTES 4096U
#define H2C_SLOTS 8U

static unsigned char read8(unsigned int reg)
{
#ifdef RTW8821CE_EMULATOR
    return rtw_emu_read8(reg);
#else
    return *(volatile unsigned char *)(uintptr_t)(radio.base + reg);
#endif
}
static unsigned int read32(unsigned int reg)
{
#ifdef RTW8821CE_EMULATOR
    return rtw_emu_read32(reg);
#else
    return *(volatile unsigned int *)(uintptr_t)(radio.base + reg);
#endif
}
static void write8(unsigned int reg, unsigned char value)
{
#ifdef RTW8821CE_EMULATOR
    rtw_emu_write8(reg, value);
#else
    *(volatile unsigned char *)(uintptr_t)(radio.base + reg) = value;
#endif
}
static void write32(unsigned int reg, unsigned int value)
{
#ifdef RTW8821CE_EMULATOR
    rtw_emu_write32(reg, value);
#else
    *(volatile unsigned int *)(uintptr_t)(radio.base + reg) = value;
#endif
}
static unsigned int read16(unsigned int reg)
{
#ifdef RTW8821CE_EMULATOR
    return rtw_emu_read16(reg);
#else
    return *(volatile unsigned short *)(uintptr_t)(radio.base + reg);
#endif
}
static void write16(unsigned int reg, unsigned int value)
{
#ifdef RTW8821CE_EMULATOR
    rtw_emu_write16(reg, value);
#else
    *(volatile unsigned short *)(uintptr_t)(radio.base + reg) = (unsigned short)value;
#endif
}
static void change8(unsigned int reg, unsigned char mask, unsigned char value)
{
    write8(reg, (read8(reg) & ~mask) | (value & mask));
}

static int wait8(unsigned int reg, unsigned char mask, unsigned char value)
{
    for (unsigned int i = 0; i < 250; i++) {
        if ((read8(reg) & mask) == value) return 0;
        usb_delay_ms(1);
    }
    /* Upstream rtw88 toggles PFM_WOWL and retries failed PCIe polls. */
    unsigned char pwr = read8(0x0004);
    write8(0x0004, pwr | 8U);
    write8(0x0004, pwr & ~8U);
    for (unsigned int i = 0; i < 250; i++) {
        if ((read8(reg) & mask) == value) return 0;
        usb_delay_ms(1);
    }
    return -1;
}

static int power_mac(void)
{
    /* rtw_mac_power_switch: firmware left running by the previous OS is
     * woken from 32K through HRPWM before the power-off sequence. */
    if (read16(REG_MCUFW_CTRL) == 0xc078U)
        write8(0x03d9, (read8(0x03d9) ^ 0x80U) & 0x80U);
    radio.cr = read8(REG_CR);
    if (radio.cr != 0xea) {
        for (unsigned int i = 0; i < sizeof(power_off_steps) / sizeof(power_off_steps[0]); i++) {
            const PowerStep *step = &power_off_steps[i];
            radio.power_step = i + 1;
            if (step->kind == PWR_WRITE)
                change8(step->reg, step->mask, step->value);
            else if (wait8(step->reg, step->mask, step->value)) {
                radio.error = "MAC power-off sequence timed out";
                return -1;
            }
        }
    }
    /* rtw_mac_pre_system_cfg for the 3081 CPU and PCIe HCI. */
    write8(0x001c, 0);
    write32(0x0074, read32(0x0074) | (1U << 8));
    write32(0x0064, read32(0x0064) | (3U << 28));
    write32(0x004c, read32(0x004c) & ~(3U << 25));
    write32(0x0040, read32(0x0040) | 4U);
    change8(0x0002, 3U, 0);
    change8(0x001f, 7U, 0);
    write32(0x00ec, read32(0x00ec) & ~(7U << 24));
    for (unsigned int i = 0; i < sizeof(power_steps) / sizeof(power_steps[0]); i++) {
        const PowerStep *step = &power_steps[i];
        radio.power_step = i + 1;
        if (step->kind == PWR_WRITE)
            change8(step->reg, step->mask, step->value);
        else if (wait8(step->reg, step->mask, step->value)) {
            radio.error = "MAC power sequence timed out";
            return -1;
        }
    }
    radio.cr = read8(REG_CR);
    if (radio.cr == 0xea || radio.cr == 0xff) {
        radio.error = "MAC did not power on";
        return -1;
    }
    radio.power_ok = 1;
    return 0;
}

static unsigned int pci_read(unsigned int pci, unsigned int reg)
{
#ifdef RTW8821CE_EMULATOR
    (void)pci;
    return rtw_emu_pci_read(reg);
#else
    unsigned int address = 0x80000000U | pci | (reg & ~3U), value;
    __asm__ volatile("outl %0,%1" :: "a"(address), "Nd"((unsigned short)0xcf8));
    __asm__ volatile("inl %1,%0" : "=a"(value) : "Nd"((unsigned short)0xcfc));
    return value;
#endif
}

static void pci_command(unsigned int command)
{
#ifdef RTW8821CE_EMULATOR
    rtw_emu_pci_command(command);
#else
    __asm__ volatile("outl %0,%1" :: "a"(0x80000004U | radio.pci), "Nd"((unsigned short)0xcf8));
    __asm__ volatile("outw %0,%1" :: "a"((unsigned short)command), "Nd"((unsigned short)0xcfc));
#endif
}

static void pci_write32(unsigned int reg, unsigned int value)
{
#ifdef RTW8821CE_EMULATOR
    rtw_emu_pci_write(reg, value);
#else
    unsigned int address = 0x80000000U | radio.pci | (reg & ~3U);
    __asm__ volatile("outl %0,%1" :: "a"(address), "Nd"((unsigned short)0xcf8));
    __asm__ volatile("outl %0,%1" :: "a"(value), "Nd"((unsigned short)0xcfc));
#endif
}

static void pci_write16(unsigned int pci, unsigned int reg, unsigned int value)
{
#ifdef RTW8821CE_EMULATOR
    (void)pci; (void)reg; (void)value;
#else
    unsigned int address = 0x80000000U | pci | (reg & ~3U);
    __asm__ volatile("outl %0,%1" :: "a"(address), "Nd"((unsigned short)0xcf8));
    __asm__ volatile("outw %0,%1" :: "a"((unsigned short)value),
                     "Nd"((unsigned short)(0xcfc + (reg & 2U))));
#endif
}

/* The bridge whose secondary bus is bus; 0 when none is found. */
static int find_bridge(unsigned int bus, unsigned int *out)
{
    for (unsigned int b = 0; b < 256; b++)
        for (unsigned int slot = 0; slot < 32; slot++) {
            unsigned int base = b << 16 | slot << 11;
            if ((pci_read(base, 0) & 0xffffU) == 0xffffU) continue;
            unsigned int functions = pci_read(base, 12) & 0x800000U ? 8 : 1;
            for (unsigned int fn = 0; fn < functions; fn++) {
                unsigned int pci = base | fn << 8;
                if ((pci_read(pci, 0) & 0xffffU) == 0xffffU) continue;
                if (((pci_read(pci, 12) >> 16) & 0x7fU) != 1) continue;
                if (((pci_read(pci, 0x18) >> 8) & 0xffU) == bus) {
                    *out = pci; return 1;
                }
            }
        }
    return 0;
}

/* A bridge forwards the card's DMA upstream only with Bus Master on.
 * UEFI firmware may leave it off for devices it did not use; Linux turns
 * it on along the whole path in pci_enable_device. */
static void enable_bridges(void)
{
    unsigned int bus = (radio.pci >> 16) & 0xffU, bridge;
    for (unsigned int depth = 0; bus && depth < 8 && find_bridge(bus, &bridge); depth++) {
        unsigned int command = pci_read(bridge, 4);
        if (!radio.bridge_found) {
            radio.bridge_found = 1;
            radio.bridge = bridge;
            radio.bridge_cmd = command & 0xffffU;
        }
        pci_write16(bridge, 4, (command & 0xffffU) | 6U);
        radio.bridges++;
        bus = (bridge >> 16) & 0xffU;
    }
}

/* PCI Express capability offset, 0 when there is none. */
static unsigned int pcie_capability(void)
{
    if (!(pci_read(radio.pci, 4) & (1U << 20))) return 0;
    unsigned int at = pci_read(radio.pci, 0x34) & 0xfcU;
    for (unsigned int n = 0; at && n < 48; n++) {
        unsigned int head = pci_read(radio.pci, at);
        if ((head & 0xffU) == 0x10U) return at;
        at = (head >> 8) & 0xfcU;
    }
    return 0;
}

/* rtw_pci_phy_cfg: the 8821C gen1 MDIO parameter, the completion timeout
 * that Linux disables for this chip, and ASPM switched off at the card end
 * of the link (rtw88 disable_aspm), which keeps L1 out of the DMA path. */
static void pci_config(void)
{
    write16(0x03f4, 0x6380);
    write8(0x03f8, 0x09);
    write8(0x03fb, 0);
    write32(0x03f8, read32(0x03f8) | (1U << 5));
    for (unsigned int i = 0; i < 5 && (read32(0x03f8) & (1U << 5)); i++)
        usb_delay_ms(1);
    unsigned int cap = pcie_capability();
    radio.pcie_cap = cap;
    if (!cap) return;
    radio.link_ctrl = pci_read(radio.pci, cap + 0x10) & 0xffffU;
    pci_write32(cap + 0x10, radio.link_ctrl & ~3U);
    pci_write32(cap + 0x28, (pci_read(radio.pci, cap + 0x28) & 0xffffU) | 0x10U);
    /* Clear old error flags so a failed DMA shows up in the report. */
    pci_write32(cap + 0x08, (pci_read(radio.pci, cap + 0x08) & 0xffffU) | 0x000f0000U);
}

/* rtw_pci_reset_buf_desc + rtw_pci_dma_reset. Every ring gets an address:
 * queues Barnix does not use yet point at an empty page, so rings and
 * 64-bit mode left by the previous OS cannot be fetched or written. */
static void hci_setup(void)
{
    static const unsigned short desa[] = {0x310, 0x318, 0x320, 0x328, 0x330, 0x338, 0x340};
    static const unsigned short count[] = {0x380, 0x384, 0x386, 0x388, 0x38a, 0x382, 0x38c};
    unsigned int empty = (unsigned int)(uintptr_t)radio.empty_ring;
    write8(0x0303, read8(0x0303) | 0xf7U);
    write32(0x0308, (unsigned int)(uintptr_t)radio.descriptor);
    write32(0x030c, 0);
    write32(0x1320, empty);
    write32(0x1324, 0);
    write16(0x1328, 1);
    for (unsigned int i = 0; i < sizeof(desa) / sizeof(desa[0]); i++) {
        write32(desa[i], empty);
        write32(desa[i] + 4U, 0);
        write16(count[i], 1);  /* one entry, 2-segment mode, 32-bit DMA */
    }
    /* Packet rings: management (0x310) and best effort (0x328) TX, MPDU RX. */
    if (radio.rx_bd) {
        write32(0x1320, (unsigned int)(uintptr_t)radio.h2c_bd);
        write16(0x1328, H2C_SLOTS);
        radio.h2c_wp = 0;
        write32(0x0310, (unsigned int)(uintptr_t)radio.tx_bd[0]);
        write16(0x0380, TX_SLOTS);
        write32(0x0328, (unsigned int)(uintptr_t)radio.tx_bd[1]);
        write16(0x0388, TX_SLOTS);
        for (unsigned int i = 0; i < RX_SLOTS; i++) {
            unsigned char *bd = radio.rx_bd + i * 8U;
            *(unsigned short *)(void *)bd = (unsigned short)SLOT_BYTES;
            *(unsigned short *)(void *)(bd + 2) = 0;
            *(unsigned int *)(void *)(bd + 4) = (unsigned int)(uintptr_t)(radio.rx_buf + i * SLOT_BYTES);
        }
        write32(0x0338, (unsigned int)(uintptr_t)radio.rx_bd);
        write16(0x0382, RX_SLOTS);
        radio.tx_wp[0] = radio.tx_wp[1] = radio.rx_rp = 0;
    }
    write32(0x039c, 0xffffffffU);
    write32(0x1330, read32(0x1330) | (1U << 16) | (1U << 8));
    write32(0x0300, read32(0x0300) | (1U << 20) | (1U << 15));
    /* No interrupts until a packet path exists. */
    write32(0x00b0, 0);
    write32(0x00b8, 0);
    write32(0x10b8, 0);
}

static unsigned int get16(const unsigned char *bytes)
{
    return (unsigned int)bytes[0] | (unsigned int)bytes[1] << 8;
}
static unsigned int get32(const unsigned char *bytes)
{
    return get16(bytes) | get16(bytes + 2) << 16;
}

static int wait32_clear(unsigned int reg, unsigned int mask)
{
    for (unsigned int i = 0; i < 500; i++) {
        if (!(read32(reg) & mask)) return 0;
        usb_delay_ms(1);
    }
    return -1;
}

/* rtw88/mac.c and pci.c: the firmware is first placed in the TX FIFO by a
 * beacon queue descriptor, then copied to IMEM/DMEM/EMEM by DDMA channel 0. */
static int upload_chunk(unsigned int offset, unsigned int size,
                        unsigned int destination, int first)
{
    unsigned char *pkt = radio.packet, *bd = radio.descriptor;
    if (fs_read(FW_PATH, offset, pkt + 48, size) != (int)size) {
        radio.error = "firmware section read failed";
        return -1;
    }
    for (unsigned int i = 0; i < 48; i++) pkt[i] = 0;
    /* TX packet descriptor: size, 48-byte offset, last segment, fixed
     * beacon queue selection, hardware sequence. */
    *(unsigned int *)(void *)pkt = size | (48U << 16) | (1U << 26) | (1U << 31);
    *(unsigned int *)(void *)(pkt + 4) = (16U << 8) | (8U << 16);
    *(unsigned int *)(void *)(pkt + 12) = (1U << 8) | (1U << 10);
    *(unsigned int *)(void *)(pkt + 32) = 1U << 15;
    for (unsigned int i = 0; i < 16; i++) bd[i] = 0;
    unsigned int dma = (unsigned int)(uintptr_t)pkt;
    *(unsigned short *)(void *)bd = 48;
    *(unsigned short *)(void *)(bd + 2) = (unsigned short)(((size + 48 + 127) / 128) | 0x8000);
    *(unsigned int *)(void *)(bd + 4) = dma;
    *(unsigned short *)(void *)(bd + 8) = (unsigned short)size;
    *(unsigned int *)(void *)(bd + 12) = dma + 48;

    __asm__ volatile("" ::: "memory");
    write16(0x0204, 0x8000); /* TX FIFO page zero; clear beacon-valid. */
    unsigned char cr1 = read8(REG_CR + 1), bcn = read8(0x0550);
    unsigned char fwq = read8(0x0422);
    write8(REG_CR + 1, cr1 | 1U);
    write8(0x0550, (bcn & ~8U) | 16U);
    write8(0x0422, fwq & ~0x40U);
    write8(0x0383, read8(0x0383) | 0x10U);
    int valid = 0;
    for (unsigned int i = 0; i < 500; i++) {
        if (read16(0x0204) & 0x8000U) { valid = 1; break; }
        usb_delay_ms(1);
    }
    if (!valid) {
        radio.bcn_timeout = 1;
        radio.txbd = read32(0x0308);
        radio.pci_ctrl = read32(0x0300);
        radio.pci_command = pci_read(radio.pci, 4) & 0xffffU;
        radio.bcn_ctrl = read16(0x0204);
        radio.bcn_work = read8(0x0383);
        radio.txdma_status = read32(0x0210);
        /* OWN still set: the card never fetched the descriptor. */
        radio.bd_psb = get16(bd + 2);
        if (radio.pcie_cap)
            radio.dev_status = pci_read(radio.pci, radio.pcie_cap + 0x08) >> 16;
        radio.pci_status = pci_read(radio.pci, 4) >> 16;
        if (radio.bridge_found)
            radio.bridge_status = pci_read(radio.bridge, 0x1c) >> 16;
    }
    write16(0x0204, 0x8000);
    write8(0x0550, bcn);
    write8(0x0422, fwq);
    write8(REG_CR + 1, cr1);
    if (!valid) {
        radio.error = "firmware beacon TX timed out";
        return -1;
    }
    if (wait32_clear(REG_DDMA_CTRL, 1U << 31)) {
        radio.error = "firmware DDMA busy"; return -1;
    }
    write32(0x1200, 0x18780000U + 48);
    write32(0x1204, destination);
    write32(REG_DDMA_CTRL, (1U << 31) | (1U << 29) |
            (first ? 0 : 1U << 24) | size);
    if (wait32_clear(REG_DDMA_CTRL, 1U << 31)) {
        radio.error = "firmware DDMA timed out"; return -1;
    }
    return 0;
}

static void upload_firmware(void)
{
    /* PCI memory decoding and bus mastering are both needed for TXBD. */
    unsigned int command = pci_read(radio.pci, 4);
    pci_command(command | 6U);

    write32(0x1080, read32(0x1080) | (1U << 16) | (1U << 8));
    write8(0x0003, read8(0x0003) | 0xd8U);
    write8(0x1103, (read8(0x1103) & 0xf0U) | 0x0cU);
    write8(0x0003, read8(0x0003) & ~4U); /* stop 3081 CPU */
    write8(0x001d, read8(0x001d) & ~1U);
    unsigned char map = read8(0x010d), cr = read8(REG_CR), bcn = read8(0x0550);
    unsigned int rqpn = read32(0x022c);
    unsigned int h2c = read32(0x1330);
    unsigned int pages = read16(0x0230);
    write8(0x010d, 0xc0U); /* HIQ -> high priority */
    write8(REG_CR, 5U);
    write32(0x1330, 1U << 31);
    write16(0x0230, 0x200);
    write32(0x022c, rqpn | (1U << 31));
    write8(0x0550, (bcn & ~8U) | 16U);
    write8(0x1082, read8(0x1082) & ~1U);
    write8(0x0009, read8(0x0009) & ~0x40U);
    write8(0x1082, read8(0x1082) | 1U);
    write8(0x0009, read8(0x0009) | 0x40U);
    write16(REG_MCUFW_CTRL, (read16(REG_MCUFW_CTRL) & 0x3800U) | 1U);

    unsigned int offset = 64;
    for (unsigned int section = 0; section < 3 && !radio.error; section++) {
        unsigned int length = radio.section_size[section];
        if (!length) continue;
        radio.fw_stage = section + 1;
        write32(REG_DDMA_CTRL, read32(REG_DDMA_CTRL) | (1U << 25));
        for (unsigned int pos = 0; pos < length;) {
            unsigned int chunk = length - pos;
            if (chunk > FW_CHUNK) chunk = FW_CHUNK;
            if (upload_chunk(offset + pos, chunk,
                             radio.section_addr[section] + pos, pos == 0)) break;
            pos += chunk;
        }
        if (radio.error) break;
        if (read32(REG_DDMA_CTRL) & (1U << 27)) {
            radio.error = "firmware DDMA checksum failed"; break;
        }
        if (section == 1) write8(REG_MCUFW_CTRL, read8(REG_MCUFW_CTRL) | 0x18U);
        else if (section == 0) write8(REG_MCUFW_CTRL, read8(REG_MCUFW_CTRL) | 0x60U);
        offset += length;
    }
    write8(0x010d, map);
    write8(REG_CR, cr);
    write32(0x1330, h2c);
    write16(0x0230, pages);
    write32(0x022c, rqpn | (1U << 31));
    write8(0x0550, bcn);
    if (!radio.error) {
        write32(0x0210, 4U);
        unsigned int ctrl = read16(REG_MCUFW_CTRL);
        if ((ctrl & 0x50U) == 0x50U)
            write16(REG_MCUFW_CTRL, (ctrl | (1U << 14)) & ~1U);
        write8(0x001d, read8(0x001d) | 1U);
        write8(0x0003, read8(0x0003) | 4U);
        for (unsigned int i = 0; i < 500; i++) {
            if ((read16(REG_MCUFW_CTRL) & 0xc078U) == 0xc078U) {
                radio.upload_ok = 1; break;
            }
            usb_delay_ms(1);
        }
        if (!radio.upload_ok) radio.error = "firmware CPU did not become ready";
        else hci_setup(); /* reset descriptors and indexes, as Linux does */
    } else {
        write8(REG_MCUFW_CTRL, read8(REG_MCUFW_CTRL) & ~1U);
        write8(0x0003, read8(0x0003) | 4U);
    }
    radio.fw_ctrl = read16(REG_MCUFW_CTRL);
}

static void radio_start(void);

/* DMA blocks are permanent kernel memory, taken at boot (net_init) before
 * programs own the rest of RAM, or on the first `devices`. */
static int alloc_dma(void)
{
    if (radio.rx_bd) return 0;
    radio.packet = memory_kernel_alloc(8192);
    radio.descriptor = memory_kernel_alloc(4096);
    radio.empty_ring = memory_kernel_alloc(4096);
    for (int q = 0; q < 2; q++) {
        radio.tx_bd[q] = memory_kernel_alloc(4096);
        radio.tx_buf[q] = memory_kernel_alloc(TX_SLOTS * SLOT_BYTES);
    }
    radio.h2c_bd = memory_kernel_alloc(4096);
    radio.h2c_buf = memory_kernel_alloc(4096);
    if (!radio.h2c_bd || !radio.h2c_buf) return -1;
    unsigned char *rx_bd = memory_kernel_alloc(4096);
    radio.rx_buf = memory_kernel_alloc(RX_SLOTS * SLOT_BYTES);
    if (!radio.packet || !radio.descriptor || !radio.empty_ring || !radio.tx_bd[0] ||
        !radio.tx_bd[1] || !radio.tx_buf[0] || !radio.tx_buf[1] || !rx_bd || !radio.rx_buf)
        return -1;
    for (unsigned int i = 0; i < 4096; i++) radio.empty_ring[i] = 0;
    radio.rx_bd = rx_bd;
    return 0;
}

static void probe_firmware(void)
{
    int bytes = fs_size(FW_PATH);
    radio.fw_size_result = bytes;
    if (bytes == -13) { radio.error = "firmware read access denied"; return; }
    if (bytes < 0) { radio.error = "firmware file not found"; return; }
    if (bytes < 64) { radio.error = "firmware file too small"; return; }
    unsigned char header[64];
    if (fs_read(FW_PATH, 0, header, sizeof(header)) != (int)sizeof(header)) {
        radio.error = "cannot read firmware";
        return;
    }
    /* 8821C uses the 64-byte rtw_fw_hdr. The image on disk is not a PCI
     * option ROM: signature 0x8821, then the firmware version and three
     * section sizes. Reject unrelated or truncated images. */
    unsigned int dmem = get32(header + 0x24), imem = get32(header + 0x30), emem = get32(header + 0x34);
    if (!(header[0x18] & 0x10U)) emem = 0;
    unsigned int total = 64U + dmem + 8U + imem + 8U + (emem ? emem + 8U : 0U);
    if (get16(header) != 0x8821 || !dmem || !imem ||
        dmem > FW_CHUNK * 64U || imem > FW_CHUNK * 64U || emem > FW_CHUNK * 64U ||
        total != (unsigned int)bytes ||
        (get32(header + 0x20) & 0x7fffffffU) != 0x00200000U ||
        (get32(header + 0x3c) & 0x7fffffffU) != 0x00030000U ||
        (emem && (get32(header + 0x38) & 0x7fffffffU) != 0x00100000U)) {
        radio.error = "firmware header is invalid";
        return;
    }
    radio.fw_bytes = (unsigned int)bytes;
    radio.fw_version = get16(header + 4);
    radio.fw_subversion = header[6];
    radio.section_size[0] = dmem + 8U;
    radio.section_size[1] = imem + 8U;
    radio.section_size[2] = emem ? emem + 8U : 0U;
    radio.section_addr[0] = 0x00200000U;
    radio.section_addr[1] = 0x00030000U;
    radio.section_addr[2] = 0x00100000U;
    radio.fw_ok = 1;
}

static void probe(void)
{
    if (radio.checked) return;
    radio.checked = 1;
    for (unsigned int bus = 0; bus < 256 && !radio.found; bus++)
        for (unsigned int slot = 0; slot < 32 && !radio.found; slot++) {
            unsigned int base = bus << 16 | slot << 11;
            unsigned int first = pci_read(base, 0);
            if ((first & 0xffff) == 0xffff) continue;
            unsigned int functions = pci_read(base, 12) & 0x800000U ? 8 : 1;
            for (unsigned int fn = 0; fn < functions; fn++) {
                unsigned int pci = base | fn << 8, id = pci_read(pci, 0);
                if (id == 0xb82110ecU || id == 0xc82110ecU) {
                    radio.found = 1; radio.pci = pci; radio.id = id;
                    break;
                }
            }
        }
    if (!radio.found) return;
    probe_firmware();
    /* rtw88/pci.c maps PCI BAR2 for this family; BAR0 is often zero. */
    unsigned int bar = storage_pci_mmio_bar(radio.pci, 2);
    if (!bar || (bar & 1U) || (bar & ~15U) == 0) {
        radio.error = "PCI BAR2 is not accessible below 4 GiB";
        return;
    }
    radio.base = bar & ~15U;
    if (linux_memory_map_mmio(radio.base, 0x10000)) {
        radio.error = "cannot map PCI registers";
        return;
    }
    /* Map the registers first; bus mastering is enabled after the firmware
     * TX descriptor and packet buffers have been allocated. */
    unsigned int command = pci_read(radio.pci, 4);
    pci_command(command | 2U);
    radio.syscfg = read32(REG_SYS_CFG1);
    radio.mcu = read32(REG_MCUFW_CTRL);
    if (radio.syscfg == 0xffffffffU && radio.mcu == 0xffffffffU) {
        radio.error = "PCI registers do not answer";
        return;
    }
    radio.mmio_ok = 1;
    if (!radio.fw_ok) return;
    if (alloc_dma()) { radio.error = "no DMA memory for the card"; return; }
    /* rtw_pci_probe -> rtw_power_on: bus master, PHY config, rings, MAC. */
    enable_bridges();
    pci_command(pci_read(radio.pci, 4) | 6U);
    pci_config();
    hci_setup();
    if (!power_mac()) upload_firmware();
    if (radio.upload_ok) radio_start();
}

/* ------------------------------------------------------------------------
 * Stage 2: radio. Linux rtw88 mac.c (rtw_mac_init), efuse.c, phy.c (table
 * loading, RF access, TX power), rtw8821c.c (mac_init, phy_set_param,
 * set_channel, coex) and pci.c (packet rings). Station mode only, polled,
 * fixed TX rates, Bluetooth coexistence forced to "Wi-Fi only". */

static void write32_mask(unsigned int reg, unsigned int mask, unsigned int value)
{
    unsigned int shift = 0;
    while (!((mask >> shift) & 1U)) shift++;
    write32(reg, (read32(reg) & ~mask) | ((value << shift) & mask));
}
static void write8_mask(unsigned int reg, unsigned char mask, unsigned char value)
{
    unsigned int shift = 0;
    while (!((mask >> shift) & 1U)) shift++;
    write8(reg, (unsigned char)((read8(reg) & ~mask) | ((value << shift) & mask)));
}
static int wait32_value(unsigned int reg, unsigned int mask, unsigned int value)
{
    for (unsigned int i = 0; i < 1000; i++) {
        if ((read32(reg) & mask) == value) return 0;
        timer_delay_us(10);
    }
    return -1;
}

/* rtw_phy_read_rf / rtw_phy_write_rf_reg_sipi, path A only. */
static unsigned int read_rf(unsigned int addr, unsigned int mask)
{
    unsigned int shift = 0;
    mask &= 0xfffffU;
    while (!((mask >> shift) & 1U)) shift++;
    return (read32(0x2800U + ((addr & 0xffU) << 2)) & mask) >> shift;
}
static void write_rf(unsigned int addr, unsigned int mask, unsigned int data)
{
    addr &= 0xffU;
    mask &= 0xfffffU;
    if (mask != 0xfffffU) {
        unsigned int shift = 0;
        while (!((mask >> shift) & 1U)) shift++;
        data = (read_rf(addr, 0xfffffU) & ~mask) | ((data << shift) & mask);
    }
    write32(0x0c90, ((addr << 20) | (data & 0xfffffU)) & 0x0fffffffU);
    timer_delay_us(13);
}

/* efuse.c: physical map, then the logical map built from its blocks. */
static void read_efuse(void)
{
    static unsigned char phy[512];
    write32_mask(0x0034, 0x300U, 0);              /* Wi-Fi efuse bank */
    write8(0x0037, read8(0x0037) & ~0x80U);       /* 2.5 V LDO off */
    for (unsigned int addr = 0; addr < 512; addr++) {
        unsigned int ctl = read32(0x0030) & ~(0xffU | 0x3ff00U);
        write32(0x0030, (ctl | (addr << 8)) & ~0x80000000U);
        unsigned int i = 0;
        while (!((ctl = read32(0x0030)) & 0x80000000U) && i++ < 1000) timer_delay_us(1);
        if (!(ctl & 0x80000000U)) return;
        phy[addr] = (unsigned char)ctl;
    }
    for (unsigned int i = 0; i < 512; i++) radio.efuse[i] = 0xff;
    for (unsigned int at = 0; at < 512 - 96;) {
        unsigned int h1 = phy[at], h2 = phy[at + 1], block, words;
        if (h1 == 0xff || ((h1 & 0x1f) == 0xf && h2 == 0xff)) break;
        if ((h1 & 0x1f) == 0xf) {
            block = ((h2 & 0xf0) >> 1) | ((h1 >> 5) & 7);
            words = h2 & 0xf;
            at += 2;
        } else {
            block = (h1 & 0xf0) >> 4;
            words = h1 & 0xf;
            at += 1;
        }
        for (unsigned int i = 0; i < 4; i++) {
            if (words & (1U << i)) continue;
            unsigned int log = (block << 3) + (i << 1);
            if (at + 1 > 512 - 96 || log + 1 > 512) return;
            radio.efuse[log] = phy[at];
            radio.efuse[log + 1] = phy[at + 1];
            at += 2;
        }
    }
    const unsigned char *map = radio.efuse;
    radio.rfe = map[0xca] & 0x1fU;
    radio.pkg = map[0xca] & 0x20U ? 1 : 0;
    radio.xtal = map[0xb9] == 0xff ? 0 : map[0xb9];
    radio.board = map[0xc1] == 0xff ? 0 : map[0xc1];
    radio.bt_setting = map[0xc3];
    radio.share_ant = (radio.bt_setting & 1U) != 0;
    radio.swing_2g = map[0xc6] == 0xff ? 0 : map[0xc6];
    radio.swing_5g = map[0xc7] == 0xff ? 0 : map[0xc7];
    switch (radio.rfe) {
    case 0x2: case 0x4: case 0x7: case 0xa: case 0xc: case 0xf: radio.rfe_btg = 1; break;
    default: break;
    }
    for (int i = 0; i < 6; i++) radio.mac[i] = map[0xd0 + i];
    int valid = (radio.mac[0] & 1U) == 0;
    unsigned int any = 0;
    for (int i = 0; i < 6; i++) any |= radio.mac[i];
    if (!valid || !any) {
        /* Locally administered address from the chip's serial bytes. */
        radio.mac[0] = 0x02; radio.mac[1] = 0x88; radio.mac[2] = 0x21;
        radio.mac[3] = (unsigned char)(radio.syscfg >> 8);
        radio.mac[4] = map[0xec]; radio.mac[5] = map[0xed];
    }
    radio.efuse_ok = 1;
}

/* rtw_parse_tbl_phy_cond: tables hold if/elif/else/endif blocks keyed on
 * cut, package, interface (PCIe) and RFE type. */
enum { CFG_MAC, CFG_BB, CFG_AGC, CFG_RF };
static int cond_match(unsigned int cond)
{
    unsigned int cut = (cond >> 24) & 15U, pkg = (cond >> 12) & 15U, intf = (cond >> 8) & 15U;
    unsigned int my_cut = radio.cut ? radio.cut : 15U, my_pkg = radio.pkg ? radio.pkg : 15U;
    if (cut && cut != my_cut) return 0;
    if (pkg && pkg != my_pkg) return 0;
    if (intf && intf != 1U) return 0;
    return (cond & 0xffU) == radio.rfe;
}
static void load_table(const unsigned int *table, unsigned int words, int kind)
{
    int matched = 1, skipped = 0;
    unsigned int pos = 0;
    for (unsigned int i = 0; i + 1 < words; i += 2) {
        unsigned int addr = table[i], data = table[i + 1];
        if (addr & 0x80000000U) {
            unsigned int branch = (addr >> 28) & 3U;
            if (branch == 3) { matched = 1; skipped = 0; }
            else if (branch == 2) matched = !skipped;
            else pos = addr;
        } else if (addr & 0x40000000U) {
            if (!skipped) {
                matched = skipped = cond_match(pos);
            } else matched = 0;
        } else if (matched) {
            radio.tables++;
            if (kind == CFG_MAC) write8(addr, (unsigned char)data);
            else if (kind == CFG_AGC) write32(addr, data);
            else if (kind == CFG_BB) {
                if (addr == 0xfe) usb_delay_ms(50);
                else if (addr == 0xfd) usb_delay_ms(5);
                else if (addr == 0xfc) usb_delay_ms(1);
                else if (addr == 0xfb) timer_delay_us(60);
                else if (addr == 0xfa) timer_delay_us(5);
                else if (addr == 0xf9) timer_delay_us(1);
                else write32(addr, data);
            } else {
                if (addr == 0xffe) usb_delay_ms(50);
                else if (addr == 0xfe) timer_delay_us(110);
                else { write_rf(addr, 0xfffffU, data); timer_delay_us(1); }
            }
        }
    }
}

/* mac.c rtw_init_trx_cfg for PCIe: rqpn_table_8821c[1], page_table_8821c[1],
 * 512 TX pages of 128 bytes with 52 reserved (boundary 460, H2C queue at
 * page 500). */
static int mac_init(void)
{
    write16(0x010c, (3U << 14) | (0U << 12) | (1U << 10) | (1U << 8) | (2U << 6) | (2U << 4));
    write8(REG_CR, 0);
    write8(REG_CR, 0xff);
    write32(0x1330, 1U << 31);
    write16(0x0230, 16);   /* high */
    write16(0x0234, 16);   /* low */
    write16(0x0238, 16);   /* normal */
    write16(0x023c, 14);   /* extra */
    write16(0x0240, 460 - 16 - 16 - 16 - 14 - 1);
    write32(0x022c, read32(0x022c) | (1U << 31));
    write16(0x0204, 460);
    write8(0x0422, read8(0x0422) | 0x10U);
    write16(0x0424, 460);
    write16(0x0206, 460);
    write16(0x0456, 460);
    write32(0x011c, 16384 - 256 - 1);
    write8(0x0208, read8(0x0208) | 1U);
    if (wait32_value(0x0208, 1U, 0)) { radio.error = "TX FIFO link list init timed out"; return -1; }
    write8(REG_CR + 3, 0);
    unsigned int h2cq = 500U << 7, h2cq_size = 8U << 7;
    write32(0x0244, (read32(0x0244) & 0xfffc0000U) | h2cq);
    write32(0x024c, (read32(0x024c) & 0xfffc0000U) | h2cq);
    write32(0x0248, (read32(0x0248) & 0xfffc0000U) | (h2cq + h2cq_size));
    write8(0x0254, (read8(0x0254) & 0xfcU) | 1U);
    write8(0x0254, (read8(0x0254) & 0xfbU) | 4U);
    write8(0x020d, (read8(0x020d) & 0x7fU) | 0x80U);

    /* rtw8821c_mac_init */
    write8(0x0455, 0x70);
    write8(0x045e, read8(0x045e) | 4U);
    write8(0x04e5, 0xe4);
    write8(0x04e6, 0x09);
    write32(0x04c8, 0xffU | (8U << 8) | (0x20U << 16) | (0x20U << 24));
    write16(0x04ce, 1U | (8U << 8));
    write8(0x1448, 6); write8(0x144a, 6);
    write8(0x144c, 6); write8(0x144e, 6);
    write8(0x0480, read8(0x0480) | 0x20U);
    write8(0x05b4, read8(0x05b4) & ~0x70U);
    write16(0x0522, 0);
    write8(0x051b, 0x09);
    write8(0x0512, 0x19);
    write32(0x0514, 0x10100e0aU);
    write16(0x0502, 0x186);
    write16(0x0506, 0x3bc);
    write32(0x0544, 0x1b0005U);
    write16(0x055e, 0x3030);
    write8(0x0550, read8(0x0550) | 8U);
    write32(0x0540, 0x6404);
    write8(0x0558, 4);
    write8(0x0559, 2);
    write8(0x0521, read8(0x0521) & ~0x10U);
    write16(0x06a0, 0xffff);
    write16(0x06a2, 0x0fff);
    write16(0x06a4, 0xffff);
    write32(0x0608, 0xe400220eU);  /* FCS appended; unicast to us, multicast, broadcast */
    write8(0x060c, 0x18);
    write8(0x0606, 0x30);
    write8(0x0605, 0x30);
    write8(0x0639, 0x40);
    write8(0x066c, read8(0x066c) | 2U);
    write8(0x0718, read8(0x0718) | 0x40U);
    write32(0x07d8, 0xb0810041U);
    write8(0x07d4, 0x98);
    /* rtw_drv_info_cfg: 4 x 8 bytes of PHY status before each frame. */
    write8(0x060f, 4);
    write8(0x0115, (read8(0x0115) & 0xf0U) | 0xfU);
    write32(0x0608, read32(0x0608) | 0x10000000U);
    write32(0x07d4, read32(0x07d4) & ~0x300U);
    return 0;
}

/* rtw8821c_phy_set_param */
static void phy_init(void)
{
    unsigned char v = read8(0x0002) | 0x40U;
    write8(0x0002, v);
    v |= 3U; write8(0x0002, v);
    v &= ~3U; write8(0x0002, v);
    v |= 3U; write8(0x0002, v);
    write8(0x001f, 7);
    timer_delay_us(10);
    write8(0x00ef, 7);
    timer_delay_us(10);
    write32(0x0808, read32(0x0808) & ~0x30000000U);
    load_table(rtw8821c_mac, sizeof(rtw8821c_mac) / 4, CFG_MAC);
    load_table(rtw8821c_bb, sizeof(rtw8821c_bb) / 4, CFG_BB);
    load_table(rtw8821c_agc, sizeof(rtw8821c_agc) / 4, CFG_AGC);
    if (radio.rfe == 2 || radio.rfe == 4)
        load_table(rtw8821c_agc_btg_type2, sizeof(rtw8821c_agc_btg_type2) / 4, CFG_AGC);
    load_table(rtw8821c_rf_a, sizeof(rtw8821c_rf_a) / 4, CFG_RF);
    unsigned int xtal = radio.xtal & 0x3fU;
    write32_mask(0x0024, 0x7e000000U, xtal);
    write32_mask(0x0028, 0x7eU, xtal);
    write32_mask(0x0a2c, (1U << 18) | (1U << 22), 0);
    write32(0x0808, read32(0x0808) | 0x30000000U);
    radio.ch_param[0] = read32(0x0a24);
    radio.ch_param[1] = read32(0x0a28);
    radio.ch_param[2] = read32(0x0aac);
}

/* LTE coex indirect registers (util.c ltecoex_read_reg / ltecoex_reg_write). */
static void ltecoex_write_mask(unsigned int offset, unsigned int mask, unsigned int value)
{
    unsigned int shift = 0;
    while (!((mask >> shift) & 1U)) shift++;
    if (wait32_value(0x1700, 0x20000000U, 0x20000000U)) return;
    write32(0x1700, 0x800f0000U | offset);
    unsigned int old = read32(0x1708);
    if (wait32_value(0x1700, 0x20000000U, 0x20000000U)) return;
    write32(0x1704, (old & ~mask) | ((value << shift) & mask));
    write32(0x1700, 0xc00f0000U | offset);
}

/* rtw8821c_coex_cfg_ant_switch with BB software control. */
enum { ANT_WLG, ANT_WLA, ANT_WLG_BT };
static void antenna(int pos)
{
    int inverse = radio.rfe == 3 || radio.rfe == 11 || radio.rfe == 4 || radio.rfe == 12;
    int wlg_at_btg = radio.rfe == 2 || radio.rfe == 10 || radio.rfe == 7 ||
                     radio.rfe == 15 || radio.rfe == 4 || radio.rfe == 12;
    if (wlg_at_btg) pos = inverse ? ANT_WLA : ANT_WLG_BT;
    unsigned int value;
    if (pos == ANT_WLG_BT)
        value = radio.rfe != 4 && radio.rfe != 2 ? 3U : (inverse ? 1U : 2U);
    else if (pos == ANT_WLG) value = inverse ? 1U : 2U;
    else value = inverse ? 2U : 1U;
    write32(0x004c, read32(0x004c) & ~0x800000U);
    write32(0x004c, read32(0x004c) | 0x1000000U);
    write8(0x0cb4, 0x77);
    write32_mask(0x0cb4, 0xf0000000U, value);
    write8(0x0067, read8(0x0067) | 0x30U);
}

/* coex.c rtw_coex_power_on_setting + init_hw_config(wifi_only): Barnix has
 * no Bluetooth stack, so Wi-Fi keeps the shared antenna (GNT_WL high,
 * GNT_BT low) and BT is told Wi-Fi is on through the scoreboard. */
static void coex_wifi_only(void)
{
    write8(0x0002, read8(0x0002) | 3U);
    write32(0x006c0, radio.share_ant ? 0x55555555U : 0xffff55ffU);
    write32(0x006c4, radio.share_ant ? 0x55555555U : 0xfafafafaU);
    write32(0x006c8, 0xf0ffffffU);
    write32(0x0064, read32(0x0064) & ~(0x100000U | 0x1000000U | 0x8000U));
    write32(0x0040, read32(0x0040) & ~0x80000U);
    write32(0x0070, read32(0x0070) & ~(0x40000U | 0x8000000U));
    /* rtw8821c_coex_cfg_init */
    write8(0x0550, read8(0x0550) | 8U);
    write8_mask(0x0790, 0x3f, 5);
    write8(0x0778, 1);
    write32(0x0040, read32(0x0040) | 0x20U | 0x200U);
    write8(0x04c6, (unsigned char)((read8(0x04c6) | 0x10U) & ~0x20U));
    write16(0x0762, read16(0x0762) | 0x1000U);
    write8_mask(0x06cf, 0x08, 1);
    /* Hi-pri TX response, beacon, beacon queue */
    write8_mask(0x06cc, 1U << 3, 1);
    write8_mask(0x06cc, 1U << 4, 1);
    write8_mask(0x06cf, 1U << 3, 1);
    ltecoex_write_mask(0x38, 0xc000, 1);    /* GNT_BT software low */
    ltecoex_write_mask(0x38, 0x0c00, 1);
    ltecoex_write_mask(0x38, 0x3000, 3);    /* GNT_WL software high */
    ltecoex_write_mask(0x38, 0x0300, 3);
    write8(0x0073, read8(0x0073) | 0x04U); /* path owner: Wi-Fi */
    antenna(ANT_WLG);
    write16(0x00aa, 0x8000U | 0x2U | 0x1U | 0x2U);
}

static int channel_group(unsigned int ch)
{
    if (ch <= 14) return ch <= 2 ? 0 : ch <= 5 ? 1 : ch <= 8 ? 2 : ch <= 11 ? 3 : 4;
    if (ch <= 42) return 0;
    if (ch <= 50) return 1;
    if (ch <= 58) return 2;
    if (ch <= 64) return 3;
    if (ch <= 106) return 4;
    if (ch <= 114) return 5;
    if (ch <= 122) return 6;
    if (ch <= 130) return 7;
    if (ch <= 138) return 8;
    if (ch <= 144) return 9;
    if (ch <= 155) return 10;
    if (ch <= 161) return 11;
    if (ch <= 171) return 12;
    return 13;
}
static int nibble(unsigned int v) { v &= 15U; return v & 8U ? (int)v - 16 : (int)v; }

/* rtw_phy_get_2g/5g_tx_power_index from the efuse base values, 20 MHz,
 * one spatial stream; rtw8821c_set_tx_power_index writes 4 rates a word. */
static void set_tx_power(unsigned int ch)
{
    const unsigned char *p = radio.efuse + 0x10;
    if (radio.rfe == 2 || radio.rfe == 4) p += 42;   /* path B 2.4 GHz values */
    const unsigned char *p5 = radio.efuse + 0x10 + 18;
    int group = channel_group(ch);
    unsigned char power[0x36];
    for (unsigned int rate = 0; rate < 0x36; rate++) {
        int value;
        if (ch <= 14) {
            if (rate <= 3) value = p[ch == 14 ? 5 : group];
            else value = p[6 + group];
            if (rate >= 4 && rate <= 11) value += nibble(p[11]);
            else if (rate >= 12) value += nibble(p[11] >> 4);
        } else {
            value = p5[group];
            value += rate >= 12 ? nibble(p5[14] >> 4) : nibble(p5[14]);
        }
        if (value < 0) value = 0;
        if (value > 0x3f) value = 0x3f;
        power[rate] = (unsigned char)value;
    }
    static const unsigned char words[] = {0x00, 0x04, 0x08, 0x0c, 0x10, 0x2c, 0x30, 0x34};
    for (unsigned int i = 0; i < sizeof(words); i++) {
        unsigned int at = words[i];
        write32(0x1d00 + at, power[at] | (unsigned int)power[at + 1] << 8 |
                (unsigned int)power[at + 2] << 16 | (unsigned int)power[at + 3] << 24);
    }
}

/* rtw8821c_set_channel for 20 MHz: BB, swing, MAC, RF, RX DFIR, power. */
static void set_channel(unsigned int ch)
{
    static const unsigned int swing[4] = {0x200, 0x16a, 0x101, 0x0b6};
    int g = ch <= 14;
    if (g) {
        write32_mask(0x0808, 1U << 28, 1);
        write32_mask(0x0454, 1U << 7, 0);
        write32_mask(0x0a80, 1U << 18, 0);
        write32_mask(0x0814, 0xfc00U, 15);
        write32_mask(0x0c1c, 0xf00U, 0);
        write32_mask(0x0860, 0x1ffe0000U, 0x96a);
        if (ch == 14) {
            write32(0x0a24, 0x0000b81c);
            write32_mask(0x0a28, 0xffffU, 0);
            write32(0x0aac, 0x00003667);
        } else {
            write32(0x0a24, radio.ch_param[0]);
            write32_mask(0x0a28, 0xffffU, radio.ch_param[1] & 0xffffU);
            write32(0x0aac, radio.ch_param[2]);
        }
    } else {
        write32_mask(0x0a80, 1U << 18, 1);
        write32_mask(0x0454, 1U << 7, 1);
        write32_mask(0x0808, 1U << 28, 0);
        write32_mask(0x0814, 0xfc00U, 15);
        write32_mask(0x0c1c, 0xf00U, ch <= 64 ? 1 : ch <= 144 ? 2 : 3);
        write32_mask(0x0860, 0x1ffe0000U, ch <= 48 ? 0x494 : ch <= 64 ? 0x453 :
                     ch <= 116 ? 0x452 : 0x412);
    }
    write32(0x08ac, (read32(0x08ac) & 0xffcffc00U) | 0x10010000U);
    write32_mask(0x08c4, 1U << 30, 1);
    unsigned int s = g ? radio.swing_2g : radio.swing_5g;
    write32_mask(0x0c1c, 0xffe00000U, swing[(s > 9 ? 0 : s) / 3]);
    /* rtw_set_channel_mac */
    write8(0x0483, 0);
    write32(0x0668, read32(0x0668) & ~0x180U);
    write32(0x0024, read32(0x0024) & ~0x300000U);
    write8(0x055c, 0x50);
    write8(0x0638, 0x50);
    write8(0x0454, (unsigned char)((read8(0x0454) & ~0x80U) | (g ? 0 : 0x80U)));
    /* rtw8821c_set_channel_rf */
    unsigned int rf18 = read_rf(0x18, 0xfffffU) & ~(0x10300U | 0xffU | 0x60000U | 0xc00U);
    rf18 |= (g ? 0 : 0x10100U) | (ch & 0xffU) | 0xc00U;
    if (ch >= 100 && ch <= 140) rf18 |= 0x20000U;
    else if (ch > 140) rf18 |= 0x40000U;
    write32(0x1080, read32(0x1080) | 0x10000U);
    write32(0x0000, read32(0x0000) | 0x4000000U);
    unsigned int rfe = read32(0x0cb8);
    if (g && radio.rfe_btg) {
        rfe = (rfe | 0x10000U) & ~(0x40000U | 0x500000U | 0x200000U | 0x800000U);
        write32_mask(0x0a84, 0xff0000U, 0x0e);
        write32_mask(0x0a80, 0xffffU, 0xfc84);
    } else if (g) {
        rfe = (rfe | 0x500000U | 0x200000U) & ~(0x10000U | 0x40000U | 0x800000U);
        write32_mask(0x0a84, 0xff0000U, 0x12);
        write32_mask(0x0a80, 0xffffU, 0x7532);
    } else
        rfe = (rfe | 0x500000U | 0x800000U) & ~(0x10000U | 0x40000U | 0x200000U);
    write32(0x0cb8, rfe);
    if (g) {
        write_rf(0xdf, 1U << 6, 1);
        write_rf(0x64, 0xfU, 0xf);
    } else write_rf(0xdf, 1U << 6, 0);
    write_rf(0x18, 0xfffffU, rf18);
    write_rf(0xb8, 1U << 19, 0);
    write_rf(0xb8, 1U << 19, 1);
    /* RX DFIR for 20 MHz */
    write32_mask(0x0948, 3U << 28, 2);
    write32_mask(0x094c, 3U << 28, 2);
    write32_mask(0x0c20, 1U << 31, 1);
    write32_mask(0x08f0, 1U << 31, 0);
    /* ACK/CTS only at 1 Mbps (CCK frames) and 6 Mbps (OFDM frames): faster
     * responses are not received by the AP without IQK calibration. */
    write32_mask(0x0440, 0xfffffU, g ? 0x11U : 0x10U);
    set_tx_power(ch);
    antenna(g ? ANT_WLG : ANT_WLA);
    radio.channel = ch;
}

static void set_net_type(unsigned int type) { write32_mask(0x0100, 0x30000U, type); }
static void set_bssid(const unsigned char *bssid)
{
    for (int i = 0; i < 6; i++) write8(0x0618 + i, bssid ? bssid[i] : 0);
}

/* fw.c rtw_fw_send_h2c_packet over the PCIe H2C queue (pci.c
 * rtw_pci_write_data_h2c): a 48-byte TX descriptor with only the size and
 * the H2C queue select, then the 32-byte packet. */
static int send_h2c(unsigned int sub_id, unsigned int payload_bytes, unsigned int w2)
{
    unsigned int rp = (read32(0x132c) >> 16) & 0xfffU;
    if ((radio.h2c_wp + 1) % H2C_SLOTS == rp) return -1;
    unsigned char *pkt = radio.h2c_buf + radio.h2c_wp * 128U;
    unsigned char *bd = radio.h2c_bd + radio.h2c_wp * 16U;
    for (unsigned int i = 0; i < 128; i++) pkt[i] = 0;
    unsigned int *w = (unsigned int *)(void *)pkt;
    w[0] = 32;
    w[1] = 19U << 8;
    unsigned int *h = (unsigned int *)(void *)(pkt + 48);
    h[0] = 0x01U | (0xffU << 8) | (sub_id << 16);
    h[1] = (8U + payload_bytes) | ((radio.h2c_seq++ & 0xffffU) << 16);
    h[2] = w2;
    unsigned int dma = (unsigned int)(uintptr_t)pkt;
    *(unsigned short *)(void *)bd = 48;
    *(unsigned short *)(void *)(bd + 2) = (unsigned short)((48 + 32 - 1) / 128 + 1);
    *(unsigned int *)(void *)(bd + 4) = dma;
    *(unsigned short *)(void *)(bd + 8) = 32;
    *(unsigned short *)(void *)(bd + 10) = 0;
    *(unsigned int *)(void *)(bd + 12) = dma + 48;
    __asm__ volatile("" ::: "memory");
    radio.h2c_wp = (radio.h2c_wp + 1) % H2C_SLOTS;
    write16(0x132c, radio.h2c_wp);
    radio.h2c_sent++;
    return 0;
}

/* rtw8821c_do_iqk: the firmware calibrates TX/RX IQ imbalance and reports
 * the end with 0xabcde in RF register 0x08. Linux runs it before the
 * first frame on a new channel (mgd_prepare_tx). */
static void calibrate(void)
{
    radio.iqk_runs++;
    write_rf(0x08, 0xfffffU, 0);
    if (send_h2c(0x0e, 1, 0)) return;
    for (unsigned int i = 0; i < 300; i++) {
        if (read_rf(0x08, 0xfffffU) == 0xabcdeU) { radio.iqk_done++; break; }
        usb_delay_ms(20);
    }
    write_rf(0x08, 0xfffffU, 0);
    radio.iqk_fail = read32(0x1bf0) & 0xffU;
}

/* rtw_power_on after the firmware: MAC, PHY, coex, station port. */
static void radio_start(void)
{
    radio.cut = (radio.syscfg >> 12) & 15U;
    read_efuse();
    if (!radio.efuse_ok) { radio.error = "efuse read timed out"; return; }
    if (mac_init()) return;
    phy_init();
    coex_wifi_only();
    /* rtw_fw_send_general_info (FW TX buffer 508 - boundary 460) and
     * rtw_fw_send_phydm_info (RFE, 1T1R, cut, antenna A). */
    send_h2c(0x0d, 4, (508U - 460U) << 16);
    send_h2c(0x11, 8, radio.rfe | (4U << 8) | (radio.cut << 16) | (1U << 24) | (1U << 28));
    for (int i = 0; i < 6; i++) write8(0x0610 + i, radio.mac[i]);
    /* wifi.c does CCMP in software: the security engine stays off, also if
     * the previous OS left it on (it would re-encrypt or drop our frames). */
    write16(REG_CR, read16(REG_CR) & ~0x200U);
    write16(0x0680, 0);
    /* Hand frames to the host undecrypted, also unicast ones to us
     * (DISDECMYPKT), and accept every address for now (AAP): wifi.c checks
     * the receiver itself. */
    write32(0x0608, read32(0x0608) | (1U << 10) | 1U);
    set_bssid(0);
    set_net_type(0);
    write8(0x0550, 0x08);
    set_channel(1);
    radio.ready = 1;
}

/* ---------------------------------------------------------- packets */
/* Received 802.11 frame without FCS, or 0 when the ring is empty. */
static int rtw_rx(void *out, unsigned int capacity, int *rssi)
{
    static const signed char lna_0[8] = {22, 8, -6, -22, -31, -40, -46, -52};
    static const signed char lna_1[16] = {10, 6, 2, -2, -6, -10, -14, -17,
                                          -20, -24, -28, -31, -34, -37, -40, -44};
    while (radio.ready) {
        unsigned int hw = (read32(0x03b4) >> 16) & 0xfffU;
        if (hw == radio.rx_rp) return 0;
        unsigned int pending = (hw + RX_SLOTS - radio.rx_rp) % RX_SLOTS;
        if (pending > radio.ring_max) radio.ring_max = pending;
        if (pending >= RX_SLOTS - 2) radio.ring_full++;
        unsigned char *d = radio.rx_buf + radio.rx_rp * SLOT_BYTES;
        __asm__ volatile("" ::: "memory");
        unsigned int w0 = get32(d), w2 = get32(d + 8);
        unsigned int length = w0 & 0x3fffU, info = ((w0 >> 16) & 15U) * 8U;
        unsigned int offset = 24U + info + ((w0 >> 24) & 3U);
        int got = 0;
        if (!(w2 & (1U << 28)) && !(w0 & (1U << 14)) && length > 4 + 10 &&
            offset + length <= SLOT_BYTES) {
            unsigned char *phy = d + 24 + ((w0 >> 24) & 3U);
            int power = -100;
            if (w0 & (1U << 26)) {
                if ((phy[0] & 15U) == 0) {
                    unsigned int w3 = get32(phy + 12);
                    unsigned int lna = ((w3 >> 23) & 1U) << 3 | ((w3 >> 13) & 7U), vga = (w3 >> 8) & 31U;
                    power = radio.rfe == 0 ? (lna < 8 ? lna_0[lna] : -120) : lna_1[lna & 15U];
                    power -= 2 * (int)vga;
                } else power = (int)phy[1] - 110;
            }
            length -= 4;   /* FCS */
            if (length > capacity) length = capacity;
            const unsigned char *frame = d + offset;
            for (unsigned int i = 0; i < length; i++) ((unsigned char *)out)[i] = frame[i];
            if (rssi) *rssi = power;
            got = (int)length;
            radio.rx_frames++;
            if ((get32(d + 12) & 0x7fU) <= 3) radio.rx_cck++; else radio.rx_ofdm++;
            if (length >= 24 && (frame[0] & 0x0cU) == 0x08U) {
                radio.rx_data++;
                int to_me = 1;
                for (int k = 0; k < 6; k++) to_me &= frame[4 + k] == radio.mac[k];
                if (to_me) {
                    radio.rx_to_me++;
                    radio.to_me_rate = get32(d + 12) & 0x7fU;
                    if (frame[1] & 0x40U) radio.rx_to_me_protected++;
                } else if (!(frame[4] & 1U)) {
                    int from_ap = 1;
                    for (int k = 0; k < 6; k++) from_ap &= frame[10 + k] == radio.bssid[k];
                    if (from_ap) radio.rx_ap_to_others++;
                }
                if (w0 & (1U << 15)) radio.rx_icv++;
                int same = 1;
                for (int k = 0; k < 6; k++) same &= frame[10 + k] == radio.bssid[k];
                if (same) {
                    radio.rx_from_ap++;
                    radio.from_ap_rate = get32(d + 12) & 0x7fU;
                    if (frame[1] & 0x40U) radio.rx_from_ap_protected++;
                }
            } else if (radio.aid && length >= 36 && frame[0] == 0x80) {
                int from_ap = 1;
                for (int k = 0; k < 6; k++) from_ap &= frame[16 + k] == radio.bssid[k];
                if (from_ap) {
                    /* TIM element: is the AP holding frames for our AID? */
                    radio.ap_beacons++;
                    for (unsigned int at = 36; at + 2 <= length;) {
                        unsigned int tag = frame[at], n = frame[at + 1];
                        if (at + 2 + n > length) break;
                        if (tag == 5 && n >= 4) {
                            unsigned int first = frame[at + 4] & 0xfeU, byte = radio.aid / 8;
                            if (byte >= first && byte - first < n - 3 &&
                                (frame[at + 5 + byte - first] >> (radio.aid % 8)) & 1U) radio.tim_set++;
                            break;
                        }
                        at += 2 + n;
                    }
                }
            }
            /* Remember where beacons and probe responses were heard. */
            if (radio.scan_active && length >= 24 && (frame[0] & 0x0cU) == 0 &&
                (frame[0] >> 4 == 8 || frame[0] >> 4 == 5)) {
                unsigned int i = 0;
                while (i < radio.heard_count && (radio.heard[i].bssid[0] != frame[16] ||
                       radio.heard[i].bssid[5] != frame[21] || radio.heard[i].bssid[4] != frame[20] ||
                       radio.heard[i].bssid[3] != frame[19] || radio.heard[i].bssid[2] != frame[18] ||
                       radio.heard[i].bssid[1] != frame[17])) i++;
                if (i == radio.heard_count && i < 32) radio.heard_count++;
                if (i < 32) {
                    for (int k = 0; k < 6; k++) radio.heard[i].bssid[k] = frame[16 + k];
                    radio.heard[i].channel = (unsigned char)radio.channel;
                }
            }
        } else {
            radio.rx_dropped++;
            const unsigned char *frame = d + offset;
            if (w2 & (1U << 28)) radio.drop_c2h++;
            else if (length <= 4 + 10) radio.drop_short++;
            else if (offset + length > SLOT_BYTES) radio.drop_other++;
            else {
                radio.drop_crc++;
                int to_me = 1, from_ap = 1;
                for (int k = 0; k < 6; k++) {
                    to_me &= frame[4 + k] == radio.mac[k];
                    from_ap &= frame[10 + k] == radio.bssid[k];
                }
                if (to_me) { radio.crc_to_me++; radio.crc_rate = get32(d + 12) & 0x7fU; }
                if (from_ap) radio.crc_from_ap++;
            }
        }
        unsigned char *bd = radio.rx_bd + radio.rx_rp * 8U;
        *(unsigned short *)(void *)bd = (unsigned short)SLOT_BYTES;
        *(unsigned short *)(void *)(bd + 2) = 0;
        *(unsigned int *)(void *)(bd + 4) = (unsigned int)(uintptr_t)d;
        __asm__ volatile("" ::: "memory");
        radio.rx_rp = (radio.rx_rp + 1) % RX_SLOTS;
        write16(0x03b4, radio.rx_rp);
        if (got) return got;
    }
    return 0;
}

/* One 802.11 frame (no FCS), fixed rate, no fallback. Everything goes
 * through the management queue, whose path is proven on hardware.
 * Management frames and EAPOL (the WPA2 handshake, as Linux sends port
 * control frames) use the lowest rate: 1 Mbps, or 6 Mbps at 5 GHz. Other
 * data uses radio.data_rate, chosen from the AP's rates at join. */
static int rtw_tx(const void *frame, unsigned int length)
{
    const unsigned char *f = frame;
    if (!radio.ready || length < 24 || length + 48 > SLOT_BYTES) return -1;
    int data = (f[0] & 0x0cU) == 0x08U;
    int eapol = data && !(f[1] & 0x40U) && length >= 32 && f[24] == 0xaa && f[25] == 0xaa &&
                f[30] == 0x88 && f[31] == 0x8e;
    int q = 0;
    static const unsigned short idx_reg[2] = {0x03b0, 0x03a8};
    unsigned int rp = (read32(idx_reg[q]) >> 16) & 0xfffU;
    if ((radio.tx_wp[q] + 1) % TX_SLOTS == rp) { radio.tx_full++; return -1; }
    unsigned char *pkt = radio.tx_buf[q] + radio.tx_wp[q] * SLOT_BYTES;
    unsigned char *bd = radio.tx_bd[q] + radio.tx_wp[q] * 16U;
    for (unsigned int i = 0; i < 48; i++) pkt[i] = 0;
    for (unsigned int i = 0; i < length; i++) pkt[48 + i] = f[i];
    unsigned int bmc = f[4] & 1U;
    unsigned int rate = data && !eapol ? radio.data_rate : (radio.channel > 14 ? 0x04U : 0x00U);
    unsigned int *w = (unsigned int *)(void *)pkt;
    w[0] = length | (48U << 16) | (bmc << 24) | (1U << 26) | (1U << 31);
    w[1] = (0x12U << 8) | (6U << 16);
    w[3] = (1U << 8) | (1U << 10);
    w[4] = rate;
    w[8] = 1U << 15;   /* hardware sequence numbers */
    if (eapol) radio.tx_eapol++;
    else if (data) radio.tx_data++;
    unsigned int dma = (unsigned int)(uintptr_t)pkt;
    *(unsigned short *)(void *)bd = 48;
    *(unsigned short *)(void *)(bd + 2) = (unsigned short)((length + 48 - 1) / 128 + 1);
    *(unsigned int *)(void *)(bd + 4) = dma;
    *(unsigned short *)(void *)(bd + 8) = (unsigned short)length;
    *(unsigned short *)(void *)(bd + 10) = 0;
    *(unsigned int *)(void *)(bd + 12) = dma + 48;
    __asm__ volatile("" ::: "memory");
    radio.tx_wp[q] = (radio.tx_wp[q] + 1) % TX_SLOTS;
    write16(idx_reg[q], radio.tx_wp[q]);
    radio.tx_frames++;
    return 0;
}

/* ---------------------------------------------------------- WifiHw */
static const unsigned char scan_channels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
    36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128,
    132, 136, 140, 149, 153, 157, 161, 165};
#define SCAN_DWELL_MS 150U

/* The card starts on first use: the firmware is on disk, which is not
 * mounted yet when net_init attaches the driver. */
static int ensure_ready(void)
{
    static int mac_known;
    probe();
    if (!radio.ready) return -1;
    if (!mac_known) { wifi_card_mac(radio.mac); mac_known = 1; }
    return 0;
}

static int rtw_scan(void)
{
    if (ensure_ready()) return -1;
    radio.scan_active = 1;
    radio.scan_index = 0;
    set_bssid(0);
    set_channel(scan_channels[0]);
    radio.scan_start = net_ms();
    return 0;
}
static int rtw_scanning(void)
{
    if (!radio.scan_active) return 0;
    if (net_ms() - radio.scan_start < SCAN_DWELL_MS) return 1;
    if (++radio.scan_index >= sizeof(scan_channels)) {
        radio.scan_active = 0;
        return 0;
    }
    set_channel(scan_channels[radio.scan_index]);
    radio.scan_start = net_ms();
    return 1;
}
static int rtw_join(const WifiBss *bss)
{
    if (ensure_ready()) return -1;
    unsigned int ch = bss->channel;
    for (unsigned int i = 0; i < radio.heard_count; i++) {
        int same = 1;
        for (int k = 0; k < 6; k++) same &= radio.heard[i].bssid[k] == bss->bssid[k];
        if (same) ch = radio.heard[i].channel;
    }
    if (!ch) return -1;
    radio.scan_active = 0;
    /* Without RF calibration (IQK) the AP did not receive 11 Mbps CCK
     * frames on hardware; 1 Mbps (6 Mbps at 5 GHz) is what works so far. */
    radio.data_rate = ch <= 14 ? 0x00U : 0x04U;
    set_channel(ch);
    calibrate();
    set_bssid(bss->bssid);
    for (int k = 0; k < 6; k++) radio.bssid[k] = bss->bssid[k];
    radio.rx_from_ap = radio.rx_from_ap_protected = radio.rx_to_me = radio.tx_data = radio.tx_eapol = 0;
    radio.rx_to_me_protected = radio.rx_ap_to_others = radio.rx_icv = 0;
    radio.aid = 0;
    set_net_type(0);
    return 0;
}
/* Null data frame with the power management bit clear: tells the AP we
 * are awake, so it sends unicast frames now instead of buffering them. */
static void send_awake(void)
{
    unsigned char f[24] = {0x48, 0x01};
    for (int k = 0; k < 6; k++) {
        f[4 + k] = radio.bssid[k];
        f[10 + k] = radio.mac[k];
        f[16 + k] = radio.bssid[k];
    }
    if (!rtw_tx(f, sizeof(f))) radio.nulls++;
}

static int rtw_associated(const WifiBss *bss, unsigned int aid)
{
    (void)bss;
    set_net_type(2);
    write32_mask(0x06a8, 0x7ffU, aid & 0x7ffU);
    radio.aid = aid & 0x7ffU;
    radio.ap_beacons = radio.tim_set = 0;
    radio.drop_crc = radio.drop_c2h = radio.drop_short = radio.drop_other = 0;
    radio.crc_to_me = radio.crc_from_ap = radio.ring_max = radio.ring_full = 0;
    radio.assoc_ms = net_ms();
    send_awake();
    return 0;
}
static void rtw_leave(void)
{
    set_net_type(0);
    set_bssid(0);
}

/* net.c: the RTL8821CE was found as a network controller. */
void wifi_rtw8821ce_attach(unsigned int id)
{
    if (id != 0xb82110ecU && id != 0xc82110ecU) return;
    if (alloc_dma()) return;
    static WifiHw hw;
    const char *name = "Realtek RTL8821CE";
    unsigned int i = 0;
    for (; name[i]; i++) hw.name[i] = name[i];
    hw.name[i] = 0;
    hw.scan = rtw_scan;
    hw.scanning = rtw_scanning;
    hw.join = rtw_join;
    hw.associated = rtw_associated;
    hw.leave = rtw_leave;
    hw.tx = rtw_tx;
    hw.rx = rtw_rx;
    /* No IQK calibration yet: offer up to 11 Mbps CCK / 12 Mbps OFDM. */
    hw.max_rate = 24;
    wifi_attach(&hw);
}

/* The report goes to the screen (devices) or into text sent over the
 * network (bnm debug). */
static char *report_text;
static unsigned int report_length, report_capacity;
static void out_text(int color, const char *text)
{
    if (!report_text) { print(color, text); return; }
    while (*text && report_length + 1 < report_capacity) report_text[report_length++] = *text++;
    report_text[report_length] = 0;
}
static void out_line(int color, const char *text) { out_text(color, text); out_text(color, "\n"); }
static void out_uint(int color, unsigned int value)
{
    char digits[12]; int n = 0;
    do digits[n++] = (char)('0' + value % 10); while (value /= 10);
    char text[12]; int k = 0;
    while (n) text[k++] = digits[--n];
    text[k] = 0;
    out_text(color, text);
}
static void out_int(int color, int value)
{
    if (value < 0) { out_text(color, "-"); out_uint(color, 0U - (unsigned int)value); }
    else out_uint(color, (unsigned int)value);
}
static void hex(unsigned int value, int digits)
{
    char out[9];
    for (int i = 0; i < digits; i++) out[i] = "0123456789abcdef"[(value >> (4 * (digits - 1 - i))) & 15];
    out[digits] = 0;
    out_text(WHITE, out);
}

static void report(void)
{
    probe();
    if (!radio.found) return;
    out_text(WHITE, "rtw8821ce: 10ec:"); hex(radio.id >> 16, 4);
    out_text(WHITE, " BAR2 "); hex(radio.base, 8);
    out_text(WHITE, " SYS_CFG1 "); hex(radio.syscfg, 8);
    out_text(WHITE, " MCU "); hex(radio.mcu, 8);
    out_line(WHITE, "");
    if (radio.fw_ok) {
        out_text(WHITE, "      firmware version "); hex(radio.fw_version, 4);
        out_text(WHITE, "."); hex(radio.fw_subversion, 2);
        out_text(WHITE, " (bytes "); out_uint(WHITE, radio.fw_bytes); out_line(WHITE, ")");
    }
    if (radio.error) {
        out_text(RED, "      "); out_text(RED, radio.error);
        if (!radio.fw_ok) {
            out_text(RED, " (fs_size "); out_int(RED, radio.fw_size_result); out_text(RED, ")");
        }
        out_line(RED, "");
    }
    if (radio.power_ok) {
        out_text(WHITE, "      MAC powered, CR "); hex(radio.cr, 2);
        if (radio.ready) out_line(WHITE, "; firmware running; radio ready");
        else if (radio.upload_ok) out_line(YELLOW, "; firmware running; radio not started");
        if (radio.efuse_ok) {
            out_text(WHITE, "      MAC ");
            for (int i = 0; i < 6; i++) { if (i) out_text(WHITE, ":"); hex(radio.mac[i], 2); }
            out_text(WHITE, " RFE "); out_uint(WHITE, radio.rfe);
            out_text(WHITE, " cut "); out_uint(WHITE, radio.cut);
            out_text(WHITE, " board "); hex(radio.board, 2);
            out_text(WHITE, " tables "); out_uint(WHITE, radio.tables); out_line(WHITE, "");
        }
        if (radio.ready) {
            out_text(WHITE, "      channel "); out_uint(WHITE, radio.channel);
            out_text(WHITE, " RX "); out_uint(WHITE, radio.rx_frames);
            out_text(WHITE, " dropped "); out_uint(WHITE, radio.rx_dropped);
            out_text(WHITE, " TX "); out_uint(WHITE, radio.tx_frames);
            out_text(WHITE, " full "); out_uint(WHITE, radio.tx_full);
            out_text(WHITE, " RX idx "); hex(read32(0x03b4), 8);
            out_text(WHITE, " MGQ idx "); hex(read32(0x03b0), 8); out_line(WHITE, "");
            out_text(WHITE, "      data RX "); out_uint(WHITE, radio.rx_data);
            out_text(WHITE, " TX "); out_uint(WHITE, radio.tx_data);
            out_text(WHITE, " EAPOL TX "); out_uint(WHITE, radio.tx_eapol);
            out_text(WHITE, " from AP "); out_uint(WHITE, radio.rx_from_ap);
            out_text(WHITE, " encrypted "); out_uint(WHITE, radio.rx_from_ap_protected);
            out_text(WHITE, " to me "); out_uint(WHITE, radio.rx_to_me);
            out_text(WHITE, " (encrypted "); out_uint(WHITE, radio.rx_to_me_protected);
            out_text(WHITE, ") AP to others "); out_uint(WHITE, radio.rx_ap_to_others);
            out_text(WHITE, " ICV flag "); out_uint(WHITE, radio.rx_icv);
            out_line(WHITE, "");
            out_text(WHITE, "      AID "); out_uint(WHITE, radio.aid);
            out_text(WHITE, " AP beacons "); out_uint(WHITE, radio.ap_beacons);
            out_text(WHITE, " TIM for us "); out_uint(WHITE, radio.tim_set);
            out_text(WHITE, " awake sent "); out_uint(WHITE, radio.nulls);
            out_text(WHITE, " RX dropped "); out_uint(WHITE, radio.rx_dropped);
            out_line(WHITE, "");
            out_text(WHITE, "      seconds "); out_uint(WHITE, radio.aid ? (net_ms() - radio.assoc_ms) / 1000U : 0);
            out_text(WHITE, " drop CRC "); out_uint(WHITE, radio.drop_crc);
            out_text(WHITE, " C2H "); out_uint(WHITE, radio.drop_c2h);
            out_text(WHITE, " short "); out_uint(WHITE, radio.drop_short);
            out_text(WHITE, " other "); out_uint(WHITE, radio.drop_other);
            out_text(WHITE, " CRC to me "); out_uint(WHITE, radio.crc_to_me);
            out_text(WHITE, " rate "); hex(radio.crc_rate, 2);
            out_text(WHITE, " CRC from AP "); out_uint(WHITE, radio.crc_from_ap);
            out_line(WHITE, "");
            out_text(WHITE, "      ring max "); out_uint(WHITE, radio.ring_max);
            out_text(WHITE, " full "); out_uint(WHITE, radio.ring_full);
            out_text(WHITE, " rate to me "); hex(radio.to_me_rate, 2);
            out_text(WHITE, " from AP "); hex(radio.from_ap_rate, 2);
            out_line(WHITE, "");
            out_text(WHITE, "      IQK runs "); out_uint(WHITE, radio.iqk_runs);
            out_text(WHITE, " done "); out_uint(WHITE, radio.iqk_done);
            out_text(WHITE, " fail "); hex(radio.iqk_fail, 2);
            out_text(WHITE, " H2C "); out_uint(WHITE, radio.h2c_sent);
            out_text(WHITE, " idx "); hex(read32(0x132c), 8);
            out_text(WHITE, " RX CCK "); out_uint(WHITE, radio.rx_cck);
            out_text(WHITE, " OFDM "); out_uint(WHITE, radio.rx_ofdm);
            out_line(WHITE, "");
            unsigned int cck = read32(0x0f04), ofdm = read32(0x0f14), ht = read32(0x0f10);
            out_text(WHITE, "      PHY CRC CCK ok "); out_uint(WHITE, cck & 0xffffU);
            out_text(WHITE, " err "); out_uint(WHITE, cck >> 16);
            out_text(WHITE, " OFDM ok "); out_uint(WHITE, ofdm & 0xffffU);
            out_text(WHITE, " err "); out_uint(WHITE, ofdm >> 16);
            out_text(WHITE, " HT ok "); out_uint(WHITE, ht & 0xffffU);
            out_text(WHITE, " err "); out_uint(WHITE, ht >> 16);
            out_line(WHITE, "");
            static const char *const names[WIFI_COUNT_N] = {
                "CCMP TX ", " RX unicast ok ", " bad ", " group ok ", " bad ", " no GTK ", " replay ", " to IP "};
            out_text(WHITE, "      ");
            for (int i = 0; i < WIFI_COUNT_N; i++) {
                out_text(WHITE, names[i]);
                out_uint(WHITE, wifi_count(i));
            }
            out_text(WHITE, " rate "); hex(radio.data_rate, 2); out_line(WHITE, "");
        }
        else out_line(YELLOW, "; firmware upload incomplete");
        if (radio.fw_stage) {
            out_text(WHITE, "      firmware stage "); out_uint(WHITE, radio.fw_stage);
            out_text(WHITE, ", FW ctrl "); hex(radio.fw_ctrl, 4); out_line(WHITE, "");
        }
        if (radio.bcn_timeout) {
            out_text(WHITE, "      TXBD "); hex(radio.txbd, 8);
            out_text(WHITE, " PCI ctrl "); hex(radio.pci_ctrl, 8);
            out_text(WHITE, " PCI cmd "); hex(radio.pci_command, 4); out_line(WHITE, "");
            out_text(WHITE, "      BCN ctrl "); hex(radio.bcn_ctrl, 4);
            out_text(WHITE, " BCN work "); hex(radio.bcn_work, 2);
            out_text(WHITE, " TXDMA status "); hex(radio.txdma_status, 8); out_line(WHITE, "");
            out_text(WHITE, "      BD psb "); hex(radio.bd_psb, 4);
            out_text(WHITE, radio.bd_psb & 0x8000U ? " (not fetched)" : " (fetched)");
            out_text(WHITE, " PCIe cap "); hex(radio.pcie_cap, 2);
            out_text(WHITE, " link "); hex(radio.link_ctrl, 4);
            out_text(WHITE, " devsta "); hex(radio.dev_status, 4); out_line(WHITE, "");
            out_text(WHITE, "      PCI status "); hex(radio.pci_status, 4);
            if (radio.bridge_found) {
                out_text(WHITE, " bridge "); hex(radio.bridge >> 16, 2);
                out_text(WHITE, ":"); hex((radio.bridge >> 11) & 31U, 2);
                out_text(WHITE, "."); hex((radio.bridge >> 8) & 7U, 1);
                out_text(WHITE, " cmd was "); hex(radio.bridge_cmd, 4);
                out_text(WHITE, " sec status "); hex(radio.bridge_status, 4);
                out_text(WHITE, " chain "); out_uint(WHITE, radio.bridges);
            } else out_text(WHITE, " no bridge found");
            out_line(WHITE, "");
        }
    } else if (radio.fw_ok && radio.mmio_ok) {
        out_text(WHITE, "      power step "); out_uint(WHITE, radio.power_step);
        out_text(WHITE, ", CR "); hex(radio.cr, 2); out_line(WHITE, "");
    }
}

void wifi_rtw8821ce_report(void) { report(); }

/* Text of the devices report: its length. */
static unsigned int report_into(char *text, unsigned int capacity)
{
    if (!capacity) return 0;
    report_text = text; report_length = 0; report_capacity = capacity; text[0] = 0;
    report();
    report_text = 0;
    return report_length;
}
static const char *parse_hex(const char *p, unsigned int *value, int *ok)
{
    while (*p == ' ') p++;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    unsigned int v = 0, digits = 0;
    for (;; p++, digits++) {
        unsigned int c = (unsigned char)*p;
        if (c >= '0' && c <= '9') v = v << 4 | (c - '0');
        else if (c >= 'a' && c <= 'f') v = v << 4 | (c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v = v << 4 | (c - 'A' + 10);
        else break;
    }
    *value = v; *ok = digits > 0 && digits <= 8;
    return p;
}
static int word_is(const char **p, const char *word)
{
    const char *a = *p;
    while (*word && *a == *word) { a++; word++; }
    if (*word || (*a && *a != ' ')) return 0;
    *p = a;
    return 1;
}
/* bnm debug: a command from the developer's computer (hex numbers):
 * report, r8/r16/r32 REG, w8/w16/w32 REG VALUE, rf REG, wrf REG VALUE,
 * awake. The answer text goes into out; its length, or 0 if unknown. */
unsigned int wifi_rtw8821ce_debug(const char *command, char *out, unsigned int capacity)
{
    if (!capacity) return 0;
    const char *p = command;
    unsigned int reg = 0, value = 0;
    int ok = 1, ok2 = 1, width = 0, write = 0, rf = 0;
    if (word_is(&p, "report")) return report_into(out, capacity);
    if (!radio.found || !radio.mmio_ok) {
        static const char none[] = "no running RTL8821CE";
        unsigned int n = 0;
        while (none[n] && n + 1 < capacity) { out[n] = none[n]; n++; }
        out[n] = 0;
        return n;
    }
    if (word_is(&p, "awake")) {
        send_awake();
        report_text = out; report_length = 0; report_capacity = capacity; out[0] = 0;
        out_text(WHITE, "awake sent "); out_uint(WHITE, radio.nulls);
        report_text = 0;
        return report_length;
    }
    if (word_is(&p, "r8")) width = 8; else if (word_is(&p, "r16")) width = 16;
    else if (word_is(&p, "r32")) width = 32; else if (word_is(&p, "w8")) width = 8, write = 1;
    else if (word_is(&p, "w16")) width = 16, write = 1; else if (word_is(&p, "w32")) width = 32, write = 1;
    else if (word_is(&p, "rf")) rf = 1; else if (word_is(&p, "wrf")) rf = 1, write = 1;
    else return 0;
    p = parse_hex(p, &reg, &ok);
    if (write) p = parse_hex(p, &value, &ok2);
    report_text = out; report_length = 0; report_capacity = capacity; out[0] = 0;
    if (!ok || !ok2 || (!rf && reg >= 0x10000U - 3) || (rf && reg > 0xffU)) out_text(WHITE, "bad register or value");
    else {
        if (write) {
            if (rf) write_rf(reg, 0xfffffU, value);
            else if (width == 8) write8(reg, (unsigned char)value);
            else if (width == 16) write16(reg, (unsigned short)value);
            else write32(reg, value);
        }
        unsigned int now = rf ? read_rf(reg, 0xfffffU) : width == 8 ? read8(reg) : width == 16 ? read16(reg) : read32(reg);
        out_text(WHITE, rf ? "RF " : "reg "); hex(reg, rf ? 2 : 4);
        out_text(WHITE, " = "); hex(now, rf ? 5 : width / 4);
    }
    report_text = 0;
    return report_length;
}
