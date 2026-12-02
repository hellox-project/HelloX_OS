// cmd_uptime.c - Show system uptime using GetClockCounter
// GetClockCounter returns system ticks (5ms per tick: SYSTEM_TIME_SLICE=5).
// 200 ticks = 1 second.

#include "cmd.h"
#include <string.h>
#include "hellox.h"

int cmd_uptime(int argc, char* argv[]) {
    unsigned long high = 0;
    unsigned long ticks;
    int days, hours, minutes, secs;

    (void)argc; (void)argv;

    ticks = GetClockCounter(&high);

    // GetClockCounter returns ticks, each tick = 5ms (SYSTEM_TIME_SLICE).
    // high is always 0 (kernel only tracks 32-bit tick counter).
    // Convert ticks to seconds: seconds = ticks / 200
    unsigned long total_sec = ticks / 200;

    days    = (int)(total_sec / 86400);   total_sec %= 86400;
    hours   = (int)(total_sec / 3600);    total_sec %= 3600;
    minutes = (int)(total_sec / 60);      total_sec %= 60;
    secs    = (int)total_sec;

    CMD_PRINTF("up %d day(s), %02d:%02d:%02d\n", days, hours, minutes, secs);
    return 0;
}
