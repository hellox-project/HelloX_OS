// cmd_misc.c - Miscellaneous commands for HelloX Graphic Shell

#include "cmd.h"
#include <string.h>
#include <stdio.h>

// ---- clear : clear terminal ----
// Resets the terminal buffer. The caller prints the prompt, so we don't.
int cmd_clear(int argc, char* argv[]) {
    (void)argc; (void)argv;
    term_clear();
    return 0;
}

// ---- echo : echo text ----
int cmd_echo(int argc, char* argv[]) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) term_puts(" ");
        term_puts(argv[i]);
    }
    term_puts("\n");
    return 0;
}
