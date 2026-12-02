// cmd_sys.c - System commands for HelloX Graphic Shell
// Uses hellox.h API for system info and time.

#include "cmd.h"
#include <string.h>
#include "hellox.h"

// ---- version : show HelloX version ----
int cmd_version(int argc, char* argv[]) {
    (void)argc; (void)argv;
    term_puts("  HelloX Operating System\n");
    term_puts("  Version: 190 (Graphic Shell)\n");
    term_puts("  Architecture: x86 (32-bit)\n");
    CMD_PRINTF("  %s\n", HELLOX_GSHELL_TITLE);
    CMD_PRINTF("  Graphic Mode: VBE %dx%dx%dbpp\n",
        g_display.width, g_display.height, g_display.bpp);
    return 0;
}

// ---- sysinfo : show system information ----
int cmd_sysinfo(int argc, char* argv[]) {
    SYSTEM_INFO info;
    (void)argc; (void)argv;

    if (!GetSystemInfo(&info)) {
        term_puts("sysinfo: failed to get system information\n");
        return -1;
    }

    term_puts("  === System Information ===\n");

    // Processor architecture (from the dwOemId union)
    WORD arch_id = info.DUMMYUNIONNAME.DUMMYSTRUCTNAME.wProcessorArchitecture;
    const char* arch;
    switch (arch_id) {
    case 0:  arch = "x86";     break;
    case 5:  arch = "ARM";     break;
    case 6:  arch = "IA-64";   break;
    case 9:  arch = "x64";     break;
    default: arch = "Unknown"; break;
    }
    CMD_PRINTF("  Processor Architecture : %s\n", arch);

    CMD_PRINTF("  Number of Processors  : %lu\n",
               (unsigned long)info.dwNumberOfProcessors);
    CMD_PRINTF("  Page Size             : %lu bytes\n",
               (unsigned long)info.dwPageSize);
    CMD_PRINTF("  Allocation Granularity: %lu bytes\n",
               (unsigned long)info.dwAllocationGranularity);
    CMD_PRINTF("  Min App Address       : 0x%08lX\n",
               (unsigned long)(unsigned long)info.lpMinimumApplicationAddress);
    CMD_PRINTF("  Max App Address       : 0x%08lX\n",
               (unsigned long)(unsigned long)info.lpMaximumApplicationAddress);
    CMD_PRINTF("  Active Processor Mask : 0x%08lX\n",
               (unsigned long)info.dwActiveProcessorMask);
    CMD_PRINTF("  Processor Type        : %lu\n",
               (unsigned long)info.dwProcessorType);
    return 0;
}

// ---- date : show current date/time ----
int cmd_date(int argc, char* argv[]) {
    unsigned char time_info[8];  // per HelloX API: [year, month, day, hour, minute, second, ?]
    (void)argc; (void)argv;

    GetSystemTime(time_info);

    static const char* day_names[] = {
        "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
    };

    int year  = time_info[0];
    int month = time_info[1];
    int day   = time_info[2];
    int hour  = time_info[3];
    int min   = time_info[4];
    int sec   = time_info[5];

    CMD_PRINTF("  Date[%02d-%02d-%02d] Time[%02d:%02d:%02d]\n",
               year, month, day,
               hour, min, sec);
    return 0;
}
