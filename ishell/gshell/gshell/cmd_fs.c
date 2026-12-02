// cmd_fs.c - Filesystem commands for HelloX Graphic Shell
// Uses C library <io.h> for file ops and hellox.h for directory traversal.

#include "cmd.h"
#include <string.h>
#include <io.h>
#include "hellox.h"

// ---- ls : list directory contents ----
// Uses FindFirstFile / FindNextFile directly (no C lib wrapper for dir listing).
// API expects path ending with '\', no wildcard.
int cmd_ls(int argc, char* argv[]) {
    char path[256];
    FS_FIND_DATA fdata;
    HANDLE hFind;
    int total = 0;

    if (argc > 1) {
        // Use user-specified path, ensure it ends with '\'
        int plen = (int)strlen(argv[1]);
        if (plen + 2 > (int)sizeof(path)) {
            CMD_PRINTF("ls: path too long\n");
            return -1;
        }
        // Copy and ensure trailing backslash
        int j;
        for (j = 0; argv[1][j] && j < (int)sizeof(path) - 2; j++)
            path[j] = argv[1][j];
        if (j > 0 && path[j-1] != '\\' && path[j-1] != '/')
            path[j++] = '\\';
        path[j] = '\0';
    } else {
        // Use current directory (getcwd)
        char cwd[256];
        char* p = getcwd(cwd, (int)sizeof(cwd));
        if (!p || cwd[0] == '\0') {
            // Fallback to root
            path[0] = '\\';
            path[1] = '\0';
        } else {
            int len = (int)strlen(cwd);
            if (len + 2 > (int)sizeof(path)) len = (int)sizeof(path) - 2;
            int j;
            for (j = 0; j < len; j++) path[j] = cwd[j];
            if (path[len-1] != '\\')
                path[len++] = '\\';
            path[len] = '\0';
        }
    }

    hFind = FindFirstFile(path, &fdata);
    if (hFind == INVALID_HANDLE_VALUE) {
        CMD_PRINTF("ls: cannot access '%s'\n", path);
        return -1;
    }

    do {
        // HelloX does not return . or .. entries, but skip them if present
        if (strcmp(fdata.cFileName, ".") == 0 ||
            strcmp(fdata.cFileName, "..") == 0)
            continue;

        total++;
        if (fdata.dwFileAttribute & FILE_ATTR_DIRECTORY) {
            CMD_PRINTF("  <DIR>  %s\n", fdata.cFileName);
        } else {
            CMD_PRINTF("  <FILE> %-20s %lu bytes\n",
                       fdata.cFileName,
                       (unsigned long)fdata.nFileSizeLow);
        }
    } while (FindNextFile(path, hFind, &fdata));

    FindClose(path, hFind);
    CMD_PRINTF("  %d item(s)\n", total);
    return 0;
}

// ---- cd : change directory ----
int cmd_cd(int argc, char* argv[]) {
    const char* target;
    if (argc < 2) {
        // No arg: go to root
        target = "\\";
    } else {
        target = argv[1];
    }

    if (chdir(target) != 0) {
        CMD_PRINTF("cd: %s: No such directory\n", target);
        return -1;
    }
    return 0;
}

// ---- pwd : print working directory ----
int cmd_pwd(int argc, char* argv[]) {
    char cwd[256];
    (void)argc; (void)argv;

    if (getcwd(cwd, (int)sizeof(cwd))) {
        CMD_PRINTF("%s\n", cwd);
    } else {
        term_puts("(unknown)\n");
    }
    return 0;
}

// Build full path: if input has a separator, use as-is; otherwise prepend cwd.
static int make_full_path(const char* input, char* out, int out_size);

// ---- mkdir : create directory ----
int cmd_mkdir(int argc, char* argv[]) {
    char fullpath[256];
    if (argc < 2) {
        term_puts("mkdir: missing operand\n");
        return -1;
    }
    if (make_full_path(argv[1], fullpath, (int)sizeof(fullpath)) != 0) {
        CMD_PRINTF("mkdir: path too long\n");
        return -1;
    }
    if (mkdir(fullpath, 0755) != 0) {
        CMD_PRINTF("mkdir: cannot create '%s'\n", fullpath);
        return -1;
    }
    return 0;
}

// ---- rm : remove file or directory ----
int cmd_rm(int argc, char* argv[]) {
    char fullpath[256];
    if (argc < 2) {
        term_puts("rm: missing operand\n");
        return -1;
    }
    for (int i = 1; i < argc; i++) {
        if (make_full_path(argv[i], fullpath, (int)sizeof(fullpath)) != 0) {
            CMD_PRINTF("rm: path too long: %s\n", argv[i]);
            continue;
        }
        // Try as directory first, then as file
        if (rmdir(fullpath) == 0)
            continue;
        if (unlink(fullpath) == 0)
            continue;
        CMD_PRINTF("rm: cannot remove '%s'\n", fullpath);
    }
    return 0;
}

// Build a full path from user input.
// If path already contains '\\' or '/', use it as-is.
// Otherwise prepend current directory from getcwd().
// Returns 0 on success, -1 if path too long.
static int make_full_path(const char* input, char* out, int out_size) {
    int has_sep = 0;
    for (const char* p = input; *p; p++) {
        if (*p == '\\' || *p == '/') { has_sep = 1; break; }
    }
    if (has_sep) {
        // Full path already — copy directly
        int i;
        for (i = 0; input[i] && i < out_size - 1; i++)
            out[i] = input[i];
        out[i] = '\0';
        return 0;
    }
    // Relative filename: prepend current directory
    char cwd[256];
    if (!getcwd(cwd, (int)sizeof(cwd)) || cwd[0] == '\0') {
        // No cwd: use root
        int i;
        out[0] = '\\';
        for (i = 1; input[i-1] && i < out_size - 1; i++)
            out[i] = input[i-1];
        out[i] = '\0';
        return 0;
    }
    int clen = (int)strlen(cwd);
    int ilen = (int)strlen(input);
    if (clen + 1 + ilen + 1 > out_size) return -1;
    int i;
    for (i = 0; i < clen; i++) out[i] = cwd[i];
    if (cwd[clen-1] != '\\') out[clen++] = '\\';
    for (i = 0; i < ilen; i++) out[clen + i] = input[i];
    out[clen + ilen] = '\0';
    return 0;
}

// ---- cat : display file contents ----
int cmd_cat(int argc, char* argv[]) {
    char fullpath[256];
    char buf[513];
    int fd, n;

    if (argc < 2) {
        term_puts("cat: missing operand\n");
        return -1;
    }

    if (make_full_path(argv[1], fullpath, (int)sizeof(fullpath)) != 0) {
        CMD_PRINTF("cat: path too long\n");
        return -1;
    }

    fd = open(fullpath, O_RDONLY);
    if (fd < 0) {
        CMD_PRINTF("cat: %s: No such file\n", fullpath);
        return -1;
    }

    while ((n = read(fd, buf, 512)) > 0) {
        buf[n] = '\0';
        term_puts(buf);
    }
    term_puts("\n");
    close(fd);
    return 0;
}

// ---- touch : create empty file ----
int cmd_touch(int argc, char* argv[]) {
    char fullpath[256];
    int fd;

    if (argc < 2) {
        term_puts("touch: missing operand\n");
        return -1;
    }

    if (make_full_path(argv[1], fullpath, (int)sizeof(fullpath)) != 0) {
        CMD_PRINTF("touch: path too long\n");
        return -1;
    }

    fd = creat(fullpath, 0644);
    if (fd < 0) {
        CMD_PRINTF("touch: cannot create '%s'\n", fullpath);
        return -1;
    }
    close(fd);
    return 0;
}
