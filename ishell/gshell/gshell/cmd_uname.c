// cmd_uname.c - System info summary (like uname -a)

#include "cmd.h"
#include <string.h>
#include "hellox.h"

int cmd_uname(int argc, char* argv[]) {
    SYSTEM_INFO info;

    (void)argc; (void)argv;

    term_puts("HelloX\n");
    // Get system info for processor details
    if (GetSystemInfo(&info)) {
        const char* arch;
        switch (info.DUMMYUNIONNAME.DUMMYSTRUCTNAME.wProcessorArchitecture) {
        case 0:  arch = "x86";     break;
        case 5:  arch = "ARM";     break;
        case 6:  arch = "IA-64";   break;
        case 9:  arch = "x64";     break;
        default: arch = "Unknown"; break;
        }
        CMD_PRINTF("Arch:     %s\n", arch);
        CMD_PRINTF("CPU:      %lu x %lu MHz (est.)\n",
                   (unsigned long)info.dwNumberOfProcessors,
                   (unsigned long)info.dwProcessorType);
        CMD_PRINTF("Pages:    %lu bytes\n", (unsigned long)info.dwPageSize);
        CMD_PRINTF("Kernel:   HelloX v190\n");
        CMD_PRINTF("Mode:     Graphic Shell (VBE %dx%dx%dbpp)\n",
                   g_display.width, g_display.height, g_display.bpp);
    } else {
        term_puts("Arch:     Unknown (GetSystemInfo failed)\n");
    }
    return 0;
}
