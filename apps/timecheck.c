/* timecheck: does Barnix's clock run at the right speed? It counts real seconds on the CMOS clock
 * and compares them with the time stamp counter the games use. A game that feels like slow motion
 * on a computer usually has a wrong value here. */
#include "command.h"

static inline unsigned char cmos(unsigned char reg)
{
    unsigned char v;
    __asm__ volatile("outb %0,$0x70" :: "a"(reg));
    __asm__ volatile("inb $0x71,%0" : "=a"(v));
    return v;
}
static inline unsigned long long tsc(void) { unsigned int lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return (unsigned long long)hi << 32 | lo; }
static int second(void) { while (cmos(0x0a) & 0x80) {} return cmos(0); }
static void number(char *out, unsigned long long value) { unsigned int v = (unsigned int)value; char t[24]; int n = 0, k = 0; do t[n++] = (char)('0' + v % 10); while (v /= 10); while (n) out[k++] = t[--n]; out[k] = 0; }
static void say(const char *label, unsigned long long v, const char *unit)
{
    char line[96], digits[24]; int n = 0;
    for (const char *p = label; *p; p++) line[n++] = *p;
    number(digits, v);
    for (const char *p = digits; *p; p++) line[n++] = *p;
    for (const char *p = unit; *p; p++) line[n++] = *p;
    line[n] = 0;
    barnix->println(15, line);
}
int main(int argc, const char *const *argv)
{
    (void)argc; (void)argv;
    barnix->println(15, "timecheck: measuring 5 real seconds on the CMOS clock...");
    int s0 = second(), s1;
    while ((s1 = second()) == s0) {}
    unsigned long long t0 = tsc();
    int last = s1, edges = 0;
    while (edges < 5) { int s = second(); if (s != last) { last = s; edges++; } }
    unsigned long long t1 = tsc();
    unsigned long long real_khz = (unsigned long long)((double)(t1 - t0) / 5000.0);   /* TSC ticks per millisecond measured by the CMOS clock */
    /* what the kernel believes: it times sleep_ms with its own calibration */
    unsigned long long a = tsc();
    barnix->sleep_ms(200);
    unsigned long long b = tsc();
    unsigned long long believed_khz = (unsigned long long)((double)(b - a) / 200.0);
    say("real TSC speed:      ", (unsigned long long)((double)real_khz / 1000.0), " MHz");
    say("kernel assumes:      ", (unsigned long long)((double)believed_khz / 1000.0), " MHz");
    unsigned long long pct = believed_khz ? (unsigned long long)((double)real_khz * 100.0 / (double)believed_khz) : 0;
    say("game clock runs at:  ", pct, " % of real time");
    if (pct > 108) barnix->println(14, "the game clock is FAST: the kernel underestimates the processor frequency");
    else if (pct < 92) barnix->println(14, "the game clock is SLOW: games run in slow motion (the kernel overestimates the frequency)");
    else barnix->println(10, "the clock is right: slow games are slow because of the frame rate, not the clock");
    return 0;
}
