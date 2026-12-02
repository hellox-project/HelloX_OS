// cmd_head.c - Display first N lines of a file

#include "cmd.h"
#include <string.h>
#include <io.h>

static int make_full_path(const char* input, char* out, int out_size);

int cmd_head(int argc, char* argv[]) {
    char fullpath[256];
    char buf[513];
    int fd, n, lines = 10, count = 0;
    const char* filename;

    // Parse -n N or default 10 lines
    filename = NULL;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] == 'n' && argv[i][2] == '\0') {
            if (i + 1 < argc) {
                lines = 0;
                for (const char* p = argv[++i]; *p >= '0' && *p <= '9'; p++)
                    lines = lines * 10 + (*p - '0');
            }
        } else {
            filename = argv[i];
        }
    }
    if (!filename) {
        term_puts("head: missing operand\n");
        term_puts("  Usage: head [-n N] <file>\n");
        return -1;
    }

    if (make_full_path(filename, fullpath, sizeof(fullpath)) != 0) {
        CMD_PRINTF("head: path too long\n");
        return -1;
    }

    fd = open(fullpath, O_RDONLY);
    if (fd < 0) {
        CMD_PRINTF("head: %s: No such file\n", filename);
        return -1;
    }

    while ((n = read(fd, buf, 512)) > 0) {
        for (int i = 0; i < n; i++) {
            if (count >= lines) break;
            char c = buf[i];
            // term_putchar writes one char at a time
            // Use term_puts with simple accumulation
            // Actually, build output line by line
            // For simplicity, just output char-by-char
            term_putchar((unsigned char)c);
            if (c == '\n') count++;
        }
        if (count >= lines) break;
    }
    close(fd);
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
