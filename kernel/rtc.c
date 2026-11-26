/* The CMOS real-time clock: see rtc.h. */
#include "rtc.h"
#include "irq.h"

static unsigned char cmos(unsigned char reg)
{
    unsigned char value;
    __asm__ volatile("outb %0, $0x70" : : "a"(reg));
    __asm__ volatile("inb $0x71, %0" : "=a"(value));
    return value;
}
static int number(int value, int binary) { return binary ? value : (value >> 4) * 10 + (value & 15); }
/* Days from 1970-01-01 to year-month-day (proleptic Gregorian). */
static unsigned int days_from_civil(int year, int month, int day)
{
    year -= month <= 2;
    int era = year / 400, of_era = year - era * 400;
    int of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int of_cycle = of_era * 365 + of_era / 4 - of_era / 100 + of_year;
    return (unsigned int)(era * 146097 + of_cycle - 719468);
}
static unsigned int read_clock(void)
{
    unsigned char a[6], b[6];
    for (int tries = 0; tries < 5; tries++) {   /* twice the same: no update in between */
        for (int i = 0; i < 100000 && (cmos(0x0a) & 0x80); i++) {}
        a[0] = cmos(0); a[1] = cmos(2); a[2] = cmos(4); a[3] = cmos(7); a[4] = cmos(8); a[5] = cmos(9);
        for (int i = 0; i < 100000 && (cmos(0x0a) & 0x80); i++) {}
        b[0] = cmos(0); b[1] = cmos(2); b[2] = cmos(4); b[3] = cmos(7); b[4] = cmos(8); b[5] = cmos(9);
        int same = 1;
        for (int i = 0; i < 6; i++) if (a[i] != b[i]) same = 0;
        if (same) break;
    }
    unsigned char status = cmos(0x0b);
    int binary = status & 4;
    int second = number(b[0], binary), minute = number(b[1], binary), hour = number(b[2] & 0x7f, binary);
    if (!(status & 2)) hour = hour % 12 + (b[2] & 0x80 ? 12 : 0);   /* 12-hour clock */
    int day = number(b[3], binary), month = number(b[4], binary), year = 2000 + number(b[5], binary);
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60 || year < 2020)
        return 0;
    return days_from_civil(year, month, day) * 86400U + hour * 3600U + minute * 60U + second;
}

static unsigned int base_seconds, base_ticks;
static int read_once;
void rtc_unix_time_ms(unsigned int *seconds, unsigned int *milliseconds)
{
    if (!read_once) { read_once = 1; base_seconds = read_clock(); base_ticks = irq_ticks(); }
    unsigned int elapsed = irq_ticks() - base_ticks;
    *seconds = base_seconds ? base_seconds + elapsed / 1000 : 0;
    *milliseconds = elapsed % 1000;
}
unsigned int rtc_unix_time(void)
{
    unsigned int seconds, milliseconds;
    rtc_unix_time_ms(&seconds, &milliseconds);
    return seconds;
}
