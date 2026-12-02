# Makefile for HelloX Graphic Shell (gshell)
# Links gshell sources together with C library lib into a PE32 executable.
# Entry point: _hx_main (C lib calls main())
# Toolchain: clang + i386pe ld
#
# Source files are in this directory.
# HelloX API headers are in the parent directory.
# C library sources are also in the parent directory.

CC      := clang
AS      := as
LD_PE   := ld -m i386pe

# Include paths: this dir for gshell headers, parent for hellox.h
INCDIRS := -I. -I.. -I../sys

CFLAGS  := -m32 -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-stack-protector \
           -fno-pic -fno-PIC -fno-pie \
           -D__GNUC__=4 -D__i386__ -D_POSIX_ \
           $(INCDIRS) \
           -Wall -Wno-implicit-function-declaration \
           -Wno-incompatible-library-redeclaration \
           -Wno-deprecated-declarations -Wno-undefined-inline \
           -Wno-typedef-redefinition -Wno-macro-redefined \
           -Wno-cpp -Wno-unknown-warning-option

# Target
TARGET := gshell.exe

# -----------------------------------------------------------
# GShell source files (this directory)
# -----------------------------------------------------------
SRCS_GSHELL := gshell.c gshell_stubs.c render.c terminal.c window.c font_test.c ttf_font.c ttf_render.c font_data.c cmd.c cmd_fs.c cmd_sys.c cmd_misc.c cmd_dns.c cmd_ifconfig.c cmd_cp.c cmd_free.c cmd_head.c cmd_hexdump.c cmd_ping.c cmd_uname.c cmd_uptime.c cmd_wc.c cmd_whoami.c
OBJS_GSHELL := $(SRCS_GSHELL:.c=.o)

# No HZK16 assembly - replaced by TTF font system
SRCS_ASM    :=
OBJS_ASM    :=

# -----------------------------------------------------------
# HelloX C library sources (parent directory)
# -----------------------------------------------------------
SRCS_HELLOX_C := \
    hellox.c \
    main.c \
    sched.c \
    string.c \
    memory.c \
    ctype.c \
    atox.c \
    sqrt.c \
    fabs.c \
    math.c \
    pow.c \
    trig.c \
    atan.c \
    atan2.c \
    scalbn.c \
    copysign.c \
    io.c \
    errno.c

SRCS_HELLOX_PTMALLOC := \
    ptmalloc/malloc.c

HXLIB_DIR := ..

# Build obj file list with paths
OBJS_HELLOX      := $(addprefix obj/,$(SRCS_HELLOX_C:.c=.o))
OBJS_HELLOX      := $(OBJS_HELLOX:.c=.o)
OBJS_HELLOX_PTM  := $(addprefix obj/,$(SRCS_HELLOX_PTMALLOC:.c=.o))
OBJS_HELLOX_PTM  := $(OBJS_HELLOX_PTM:.c=.o)
OBJS_HXLIB       := $(OBJS_HELLOX) $(OBJS_HELLOX_PTM)

# Stub for ptmalloc's malloc_stats -> hx_printf
STUB_DIR := obj/stubs
STUB_SRC := $(STUB_DIR)/stubs.c
OBJS_STUB  := $(STUB_SRC:.c=.o)

# Socket library files (lwIP) in ../sockets/ directory
SRCS_SOCKET := ../sockets/socket.c ../sockets/hx_inet.c ../sockets/ip_addr.c
OBJS_SOCKET := $(SRCS_SOCKET:../sockets/%.c=obj/sockets/%.o)

# All objects
OBJS_ALL   := $(OBJS_GSHELL) $(OBJS_HXLIB) $(OBJS_SOCKET) $(OBJS_STUB) $(OBJS_ASM)

# -----------------------------------------------------------
# Linker
# -----------------------------------------------------------
COMPILER_RT := /usr/lib/llvm-18/lib/clang/18/lib/linux/libclang_rt.builtins-i386.a
LDFLAGS := --enable-reloc-section \
           --entry=_hx_main \
           -T hellox.ld \
           -o $(TARGET)

.PHONY: all clean

all: $(TARGET)

# -----------------------------------------------------------
# Compilation rules
# -----------------------------------------------------------

# gshell .c files in current directory
%.o: %.c gshell.h render.h terminal.h window.h font.h
	$(CC) $(CFLAGS) -c $< -o $@

# HXLIB .c files in parent directory -> obj/ output
obj/%.o: $(HXLIB_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# ptmalloc subdirectory
obj/ptmalloc/%.o: $(HXLIB_DIR)/ptmalloc/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# Socket library in ../sockets/ directory
obj/sockets/%.o: ../sockets/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -I../sockets -c $< -o $@

# Stub file creation and compilation
$(STUB_SRC):
	@mkdir -p $(STUB_DIR)
	@echo 'void _hx_printf(const char* fmt, ...) {(void)fmt;}' > $(STUB_SRC)

$(OBJS_STUB): $(STUB_SRC)
	$(CC) $(CFLAGS) -c $(STUB_SRC) -o $(OBJS_STUB)

# Assembly files
%.o: %.s
	$(AS) --32 -o $@ $<

# -----------------------------------------------------------
# Link step
# -----------------------------------------------------------
$(TARGET): $(OBJS_ALL) hellox.ld
	$(LD_PE) $(LDFLAGS) $(OBJS_ALL) $(COMPILER_RT)
	@echo "=== Build complete: $(TARGET) ==="

# -----------------------------------------------------------
# Clean
# -----------------------------------------------------------
clean:
	rm -f $(OBJS_GSHELL) $(OBJS_STUB) $(TARGET)
	rm -rf obj/
	rm -f $(TARGET)
