// cmd_free.c - Display memory usage via VirtualQuery and system info

#include "cmd.h"
#include <string.h>
#include <stdlib.h>
#include "hellox.h"

int cmd_free(int argc, char* argv[]) {
    SYSTEM_INFO sysinfo;
    MEMORY_BASIC_INFORMATION mem;
    unsigned long total = 0, used = 0, free_pages = 0;
    unsigned long page_size;
    void* addr;

    (void)argc; (void)argv;

    if (!GetSystemInfo(&sysinfo)) {
        term_puts("free: failed to get system info\n");
        return -1;
    }
    page_size = sysinfo.dwPageSize;

    // Scan virtual address range to count allocated pages
    addr = sysinfo.lpMinimumApplicationAddress;
    while ((unsigned long)addr < (unsigned long)sysinfo.lpMaximumApplicationAddress) {
        unsigned long ret = VirtualQuery(addr, &mem, sizeof(mem));
        if (ret == 0) break;

        if (mem.State == 0x1000) {  // MEM_COMMIT
            used += mem.RegionSize;
        } else {
            free_pages += mem.RegionSize;
        }
        total += mem.RegionSize;
        addr = (void*)((unsigned long)addr + mem.RegionSize);
    }

    CMD_PRINTF("              total        used        free\n");
    CMD_PRINTF("Mem:    %10lu %10lu %10lu\n",
               total, used, total > used ? total - used : 0);
    CMD_PRINTF("Page size: %lu bytes\n", page_size);
    CMD_PRINTF("Processors: %lu\n", (unsigned long)sysinfo.dwNumberOfProcessors);

    // Try to query kernel heap info (ptmalloc)
    // Use malloc_stats or similar? Not available.
    // Just print the virtual address range
    CMD_PRINTF("VM range: 0x%08lX - 0x%08lX\n",
               (unsigned long)sysinfo.lpMinimumApplicationAddress,
               (unsigned long)sysinfo.lpMaximumApplicationAddress);
    return 0;
}
