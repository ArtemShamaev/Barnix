#ifndef ACPI_H
#define ACPI_H
#include "multiboot.h"
/* ACPI for both kernels: the tables (RSDP -> RSDT/XSDT), power off and restart.
 * Tables above 4 GiB are ignored (only the first 4 GiB are mapped everywhere). */
void acpi_init(const MultibootInfo *info);   /* once at boot, memory map known */
int acpi_available(void);                    /* a valid RSDP and root table were found */
int acpi_table(const char *signature, unsigned int index, unsigned int *address, unsigned int *length);
void acpi_report(void);                      /* the `acpi` command */
int acpi_poweroff(void);                     /* syncs the disks; returns only on failure (-1: no ACPI, -2: no \_S5_) */
void acpi_reboot(void);                      /* ACPI reset register, port 0xCF9, keyboard controller; never returns */
#endif
