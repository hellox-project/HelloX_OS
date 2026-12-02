// cmd_wc.c - Line/word/byte count of a file (like Unix wc)

#include "cmd.h"
#include <string.h>
#include <io.h>

static int make_full_path(const char* input, char* out, int out_size);

int cmd_wc(int argc, char* argv[]) {
    char fullpath[256];
    char buf[513];
    int fd, n;
    long lines = 0, words = 0, bytes = 0;
    int in_word = 0;

    if (argc < 2) {
        term_puts("wc: missing operand\n  Usage: wc <file>\n");
        return -1;
    }

    if (make_full_path(argv[1], fullpath, sizeof(fullpath)) != 0) {
        CMD_PRINTF("wc: path too long\n");
        return -1;
    }

    fd = open(fullpath, O_RDONLY);
    if (fd < 0) {
        CMD_PRINTF("wc: %s: No such file\n", argv[1]);
        return -1;
    }

    while ((n = read(fd, buf, 512)) > 0) {
        bytes += n;
        for (int i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n') lines++;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                in_word = 0;
            } else {
                if (!in_word) { words++; in_word = 1; }
            }
        }
    }
    close(fd);

    CMD_PRINTF("%5ld %5ld %5ld %s\n", lines, words, bytes, argv[1]);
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
