// cmd.h - Command subsystem for HelloX Graphic Shell

#ifndef __CMD_H__
#define __CMD_H__

#include "terminal.h"

// Maximum arguments per command line
#define CMD_MAX_ARGS    16
#define CMD_LINE_BUF    256

// Command handler: returns 0 on success, -1 on error
typedef int (*cmd_handler_t)(int argc, char* argv[]);

// Command table entry
typedef struct {
    const char* name;          // command name (as typed by user)
    cmd_handler_t handler;     // handler function
    const char* help;          // one-line help string
} cmd_entry_t;

// Dispatch a raw input line (no leading/trailing newline).
// Parses args, looks up command, calls handler.
// Output is sent to terminal via term_puts.
// Returns 0 if command was found, -1 otherwise.
int cmd_dispatch(const char* input);

// Command table (defined in cmd.c)
extern const cmd_entry_t g_cmd_table[];
extern const int g_cmd_count;

// Formatted output helper: cmd_sprintf + term_puts in one step.
// Buffer is 256 bytes; output longer than that will be truncated.
int cmd_sprintf(char* buf, const char* fmt, ...);

#define CMD_PRINTF(fmt, ...) do {                         \
    char _buf[256];                                       \
    cmd_sprintf(_buf, fmt, ##__VA_ARGS__);                \
    term_puts(_buf);                                      \
} while(0)

// Individual command handlers (declared for the table)
int cmd_help(int argc, char* argv[]);      // cmd.c
int cmd_ifconfig(int argc, char* argv[]);  // cmd_ifconfig.c
int cmd_ls(int argc, char* argv[]);        // cmd_fs.c
int cmd_cd(int argc, char* argv[]);        // cmd_fs.c
int cmd_pwd(int argc, char* argv[]);       // cmd_fs.c
int cmd_mkdir(int argc, char* argv[]);     // cmd_fs.c
int cmd_rm(int argc, char* argv[]);        // cmd_fs.c
int cmd_cat(int argc, char* argv[]);       // cmd_fs.c
int cmd_touch(int argc, char* argv[]);     // cmd_fs.c
int cmd_version(int argc, char* argv[]);   // cmd_sys.c
int cmd_sysinfo(int argc, char* argv[]);   // cmd_sys.c
int cmd_date(int argc, char* argv[]);      // cmd_sys.c
int cmd_clear(int argc, char* argv[]);     // cmd_misc.c
int cmd_cp(int argc, char* argv[]);         // cmd_cp.c
int cmd_echo(int argc, char* argv[]);      // cmd_misc.c
int cmd_free(int argc, char* argv[]);      // cmd_free.c
int cmd_head(int argc, char* argv[]);      // cmd_head.c
int cmd_hexdump(int argc, char* argv[]);   // cmd_hexdump.c
int cmd_nslookup(int argc, char* argv[]);  // cmd_dns.c
int cmd_ping(int argc, char* argv[]);      // cmd_ping.c
int cmd_uname(int argc, char* argv[]);     // cmd_uname.c
int cmd_uptime(int argc, char* argv[]);    // cmd_uptime.c
int cmd_wc(int argc, char* argv[]);        // cmd_wc.c
int cmd_whoami(int argc, char* argv[]);    // cmd_whoami.c
int cmd_telnet(int argc, char* argv[]);   // cmd_telnet.c

#endif // __CMD_H__
