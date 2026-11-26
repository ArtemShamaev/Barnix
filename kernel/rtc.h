#ifndef BARNIX_RTC_H
#define BARNIX_RTC_H
/* Seconds since 1970 (UTC, as the CMOS clock keeps it on Linux machines and
 * in QEMU): the clock is read once, then the timer counts on. 0 when the
 * CMOS clock holds no plausible date. */
unsigned int rtc_unix_time(void);
/* The same with milliseconds, for Linux programs' clocks. */
void rtc_unix_time_ms(unsigned int *seconds, unsigned int *milliseconds);
#endif
