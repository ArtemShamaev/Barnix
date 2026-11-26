#ifndef WIFI_RTW8821CE_H
#define WIFI_RTW8821CE_H

/* Realtek RTL8821CE (PCI 10ec:b821/c821), ported from Linux rtw88. */
void wifi_rtw8821ce_report(void);           /* lines for `devices` */
/* net_init: reserves DMA memory and attaches the card to wifi.c; the card
 * itself starts (firmware, radio) on the first scan or join. */
void wifi_rtw8821ce_attach(unsigned int id);
/* bnm debug: answers a command from the developer's computer ("report",
 * register reads and writes); the answer's length, 0 for unknown ones. */
unsigned int wifi_rtw8821ce_debug(const char *command, char *out, unsigned int capacity);

#endif
