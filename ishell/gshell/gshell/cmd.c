// cmd.c - Command table and dispatcher for HelloX Graphic Shell

#include "cmd.h"
#include <string.h>

// Manual va_list for i386 cdecl (stdarg.h uses __builtin_next_arg which clang -pe
// doesn't support). On i386 cdecl, variadic args follow the last named param
// on the stack.
typedef char* va_list;
#define va_start(ap, last)  ((ap) = (va_list)(&(last) + 1))
#define va_arg(ap, t)       (*(t*)((ap) += sizeof(t), (ap) - sizeof(t)))
#define va_end(ap)          ((void)0)

// ---- Command table -----
const cmd_entry_t g_cmd_table[] = {
    {"cat",     cmd_cat,     "Display file contents"},
    {"cd",      cmd_cd,      "Change current directory"},
    {"clear",   cmd_clear,   "Clear the terminal screen"},
    {"cls",     cmd_clear,   "Clear the terminal screen"},
    {"cp",      cmd_cp,      "Copy a file"},
    {"date",    cmd_date,    "Show current date and time"},
    {"del",     cmd_rm,      "Remove file or directory"},
    {"dir",     cmd_ls,      "List directory contents"},
    {"echo",    cmd_echo,    "Echo text to terminal"},
    {"free",    cmd_free,    "Show memory usage"},
    {"head",    cmd_head,    "Display first lines of a file"},
    {"help",    cmd_help,    "Show this help message"},
    {"hexdump", cmd_hexdump, "Hex dump of a file"},
    {"ifconfig", cmd_ifconfig, "Show network interface configuration"},
    {"ls",      cmd_ls,      "List directory contents"},
    {"md",      cmd_mkdir,   "Create a directory"},
    {"mkdir",   cmd_mkdir,   "Create a directory"},
    {"nslookup", cmd_nslookup, "DNS lookup (domain <-> IP)"},
    {"ping",    cmd_ping,    "ICMP ping a host"},
    {"pwd",     cmd_pwd,     "Print working directory"},
    {"rd",      cmd_rm,      "Remove file or directory"},
    {"rm",      cmd_rm,      "Remove file or directory"},
    {"sysinfo", cmd_sysinfo, "Show system information"},
    {"touch",   cmd_touch,   "Create an empty file"},
    {"type",    cmd_cat,     "Display file contents"},
    {"uname",   cmd_uname,   "Show system information summary"},
    {"uptime",  cmd_uptime,  "Show system uptime"},
    {"version", cmd_version, "Show HelloX version"},
    {"wc",      cmd_wc,      "Line/word/byte count of a file"},
    {"whoami",  cmd_whoami,  "Show current user identity"},
    {"telnet",  cmd_telnet,  "Telnet client (telnet <host> [port])"},
};
const int g_cmd_count = sizeof(g_cmd_table) / sizeof(g_cmd_table[0]);

// ---- Minimal sprintf (handles %s, %d, %lu, %lX, %c, %%) ----
// Write unsigned long as decimal/hex to **pp, advances *pp.
static void put_ulong(char** pp, unsigned long val, int base, int width, int pad_zero) {
    char tmp[32];
    const char* digits = "0123456789ABCDEF";
    int i = 0, j;
    if (val == 0) {
        tmp[i++] = '0';
    } else {
        while (val > 0 && i < 32) {
            tmp[i++] = digits[val % base];
            val /= base;
        }
    }
    // Pad to width
    while (i < width) tmp[i++] = pad_zero ? '0' : ' ';
    // Write in reverse
    for (j = i - 1; j >= 0; j--)
        *(*pp)++ = tmp[j];
}

int cmd_sprintf(char* buf, const char* fmt, ...) {
    char* p = buf;
    const char* s;
    int ival, width, pad_zero;
    unsigned long luval;

    va_list args;
    va_start(args, fmt);

    for (int i = 0; fmt[i]; i++) {
        if (fmt[i] != '%') {
            *p++ = fmt[i];
            continue;
        }
        i++;
        if (!fmt[i]) break;

        // Parse flags and width
        width = 0;
        pad_zero = 0;
        if (fmt[i] == '-') { i++; }
        if (fmt[i] == '0') { pad_zero = 1; i++; }
        while (fmt[i] >= '0' && fmt[i] <= '9') {
            width = width * 10 + (fmt[i] - '0');
            i++;
        }
        if (!fmt[i]) break;

        switch (fmt[i]) {
        case 's':
            s = va_arg(args, char*);
            if (!s) s = "(null)";
            while (*s) *p++ = *s++;
            break;
        case 'd':
            ival = va_arg(args, int);
            if (ival < 0) { *p++ = '-'; ival = -ival; }
            put_ulong(&p, (unsigned long)(unsigned int)ival, 10, width, pad_zero);
            break;
        case 'u':
            ival = va_arg(args, int);
            put_ulong(&p, (unsigned long)(unsigned int)ival, 10, width, pad_zero);
            break;
        case 'l': {
            i++;
            if (!fmt[i]) break;
            if (fmt[i] == 'u' || fmt[i] == 'X' || fmt[i] == 'x') {
                luval = va_arg(args, unsigned long);
                put_ulong(&p, luval, (fmt[i] == 'u') ? 10 : 16, width, pad_zero);
            }
            break;
        }
        case 'c':
            *p++ = (char)va_arg(args, int);
            break;
        default:
            if (fmt[i] == '%') *p++ = '%';
            break;
        }
    }
    *p = '\0';
    va_end(args);
    return (int)(p - buf);
}

// ---- help command ----
int cmd_help(int argc, char* argv[]) {
    (void)argc; (void)argv;
    term_puts("Available commands:\n");
    for (int i = 0; i < g_cmd_count; i++) {
        CMD_PRINTF("  %-12s  %s\n", g_cmd_table[i].name, g_cmd_table[i].help);
    }
    return 0;
}

// ---- Dispatcher ----
int cmd_dispatch(const char* input) {
    char buf[CMD_LINE_BUF];
    char* argv[CMD_MAX_ARGS];
    int argc = 0;
    int i;

    // Skip leading whitespace
    while (*input == ' ' || *input == '\t') input++;
    if (*input == '\0') return 0;

    // Copy to mutable buffer
    for (i = 0; i < CMD_LINE_BUF - 1 && input[i]; i++) {
        buf[i] = input[i];
    }
    buf[i] = '\0';

    // Tokenize into argv
    char* token = strtok(buf, " \t");
    while (token && argc < CMD_MAX_ARGS) {
        argv[argc++] = token;
        token = strtok(NULL, " \t");
    }

    if (argc == 0) return 0;

    // Look up command (linear scan)
    for (i = 0; i < g_cmd_count; i++) {
        if (strcmp(argv[0], g_cmd_table[i].name) == 0) {
            return g_cmd_table[i].handler(argc, argv);
        }
    }

    CMD_PRINTF("gshell: unknown command: %s\n", argv[0]);
    return -1;
}
