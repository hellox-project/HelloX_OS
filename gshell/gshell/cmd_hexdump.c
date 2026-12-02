// cmd_hexdump.c - Hex + ASCII dump of a file

#include "cmd.h"
#include <string.h>
#include <io.h>

static int make_full_path(const char* input, char* out, int out_size);

int cmd_hexdump(int argc, char* argv[]) {
    char fullpath[256];
    unsigned char buf[16];
    int fd, n, offset = 0;

    if (argc < 2) {
        term_puts("hexdump: missing operand\n  Usage: hexdump <file>\n");
        return -1;
    }

    if (make_full_path(argv[1], fullpath, sizeof(fullpath)) != 0) {
        CMD_PRINTF("hexdump: path too long\n");
        return -1;
    }

    fd = open(fullpath, O_RDONLY);
    if (fd < 0) {
        CMD_PRINTF("hexdump: %s: No such file\n", argv[1]);
        return -1;
    }

    while ((n = read(fd, buf, 16)) > 0) {
        // Address
        char line[80];
        int pos = 0;
        pos += cmd_sprintf(line + pos, "%08X  ", offset);

        // Hex bytes
        for (int i = 0; i < 16; i++) {
            if (i >= n)
                pos += cmd_sprintf(line + pos, "   ");
            else
                pos += cmd_sprintf(line + pos, "%02X ", buf[i]);
            if (i == 7) pos += cmd_sprintf(line + pos, " ");
        }

        // ASCII
        pos += cmd_sprintf(line + pos, " |");
        for (int i = 0; i < n; i++) {
            unsigned char c = buf[i];
            if (c >= 32 && c <= 126)
                line[pos++] = (char)c;
            else
                line[pos++] = '.';
        }
        for (int i = n; i < 16; i++) line[pos++] = ' ';
        line[pos++] = '|';
        line[pos] = '\0';

        term_puts(line);
        term_puts("\n");
        offset += n;
    }
    close(fd);
    CMD_PRINTF("%08X\n", offset);
    return 0;
}

static int make_full_path(const char* input, char* out, int out_size) {
    int has_sep = 0;
    for (const char* p = input; *p; p++) {
        if (*p == '\\' || *p == '/') { has_sep = 1; break; }
    }
    if (has_sep) {
        int i;
        for (i = 0; input[i] && i < out_size - 1; i++) out[i] = input[i];
        out[i] = '\0';
        return 0;
    }
    char cwd[256];
    if (!getcwd(cwd, sizeof(cwd)) || cwd[0] == '\0') {
        int i;
        out[0] = '\\';
        for (i = 1; input[i-1] && i < out_size - 1; i++) out[i] = input[i-1];
        out[i] = '\0';
        return 0;
    }
    int clen = (int)strlen(cwd);
    int ilen = (int)strlen(input);
    if (clen + 1 + ilen + 1 > out_size) return -1;
    int i;
    for (i = 0; i < clen; i++) out[i] = cwd[i];
    if (cwd[clen - 1] != '\\') out[clen++] = '\\';
    for (i = 0; i < ilen; i++) out[clen + i] = input[i];
    out[clen + ilen] = '\0';
    return 0;
}
