// cmd_cp.c - Copy file using C library open/read/write

#include "cmd.h"
#include <string.h>
#include <io.h>
#include <stdlib.h>

static int make_full_path(const char* input, char* out, int out_size);

int cmd_cp(int argc, char* argv[]) {
    char src[256], dst[256];
    char buf[512];
    int fd_src, fd_dst, n;

    if (argc < 3) {
        term_puts("cp: missing operand\n  Usage: cp <source> <dest>\n");
        return -1;
    }

    if (make_full_path(argv[1], src, sizeof(src)) != 0 ||
        make_full_path(argv[2], dst, sizeof(dst)) != 0) {
        CMD_PRINTF("cp: path too long\n");
        return -1;
    }

    fd_src = open(src, O_RDONLY);
    if (fd_src < 0) {
        CMD_PRINTF("cp: cannot open '%s'\n", argv[1]);
        return -1;
    }

    fd_dst = creat(dst, 0644);
    if (fd_dst < 0) {
        CMD_PRINTF("cp: cannot create '%s'\n", argv[2]);
        close(fd_src);
        return -1;
    }

    while ((n = read(fd_src, buf, sizeof(buf))) > 0) {
        int w = write(fd_dst, buf, n);
        if (w < n) {
            term_puts("cp: write error\n");
            break;
        }
    }

    close(fd_src);
    close(fd_dst);
    return 0;
}

// Full path helper: if input has '/' or '\\', use as-is; else prepend cwd.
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
