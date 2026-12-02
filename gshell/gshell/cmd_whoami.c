// cmd_whoami.c - Show current thread/user identity

#include "cmd.h"
#include <string.h>
#include "hellox.h"

int cmd_whoami(int argc, char* argv[]) {
    unsigned long tid;
    HANDLE hThread;

    (void)argc; (void)argv;

    tid = GetCurrentThreadID();
    hThread = GetCurrentThread();

    CMD_PRINTF("Thread ID:   %lu (0x%08lX)\n", tid, tid);
    CMD_PRINTF("Thread hdl:  0x%08lX\n", (unsigned long)(unsigned int)hThread);
    CMD_PRINTF("User:        system (HelloX single-user)\n");
    CMD_PRINTF("Shell:       gshell (Graphic Shell)\n");
    return 0;
}
