// cmd_uptime.c - Show system uptime using GetClockCounter

#include "cmd.h"
#include <string.h>
#include "hellox.h"

int cmd_uptime(int argc, char* argv[]) {
    unsigned long high = 0;
    unsigned long low;
    int days, hours, minutes, secs;

    (void)argc; (void)argv;

    low = GetClockCounter(&high);

    // GetClockCounter returns ms ticks. 64-bit value: (high << 32) | low.
    // Compute seconds without using 64-bit division:
    //   total_ms = high * 4294967296 + low
    //   seconds = total_ms / 1000
    //
    // Using: (high * 4294967296 + low) / 1000
    //      = high * 4294967 + (high * 296 + low) / 1000
    //   (since 4294967296 / 1000 = 4294967 remainder 296)

    unsigned long sec_high = high * 4294967UL;
    unsigned long remainder = high * 296UL + low;
    unsigned long sec_low = remainder / 1000;

    // Check for overflow in sec_high + (sec_low >> 32)
    // Since we only need days/hours/minutes/seconds, we can work with
    // a 64-bit seconds value by keeping high and low parts.

    // For practical uptime display, keep the 64-bit seconds as two 32-bit halves
    // high_sec = high_part of seconds, low_sec = low_part

    // Actually this is getting complex. Let me just use a simple approach:
    // GetClockCounter returns ms. We'll compute using manual division.

    // Simple approach: convert to total seconds using manual 32-bit arithmetic
    // total_seconds = high * (4294967296 / 1000) + (high * (4294967296 % 1000) + low) / 1000
    // 4294967296 / 1000 = 4294967
    // 4294967296 % 1000 = 296

    unsigned long total_sec = high * 4294967UL;
    unsigned long extra = high * 296UL + low;
    total_sec += extra / 1000;

    // Now compute days/hours/minutes/seconds from total_sec
    days    = (int)(total_sec / 86400);   total_sec %= 86400;
    hours   = (int)(total_sec / 3600);    total_sec %= 3600;
    minutes = (int)(total_sec / 60);      total_sec %= 60;
    secs    = (int)total_sec;

    CMD_PRINTF("up %d day(s), %02d:%02d:%02d\n", days, hours, minutes, secs);
    CMD_PRINTF("clock: high=0x%08lX low=0x%08lX\n", high, low);
    return 0;
}
