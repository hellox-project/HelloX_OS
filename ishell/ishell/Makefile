# Makefile for HelloX Intent Shell (ishell.exe)
#
# Combines gshell (graphic terminal) with sysbrain (DeepSeek API)
# to create an "Intent Shell" that understands natural language commands.
#
# - All gshell source files for the terminal UI
# - ishell.c + ishell_font.c for intent processing and CJK rendering
# - gshell_ishell.c (modified gshell.c that routes unknown cmds to LLM)
# - wolfSSL + cJSON for HTTPS/JSON (from sysbrain directory)
# - wolfssl_platform.c for HelloX platform adaptation
# - The C library from gshell's parent directory
#

CC      := clang
AS      := as
LD_PE   := ld -m i386pe

# Directories
GSHELL_DIR ?= ../gshell/gshell
SYSDIR    ?= ../sysbrain0.0.3

# Output
TARGET := ishell.exe

# -----------------------------------------------------------
# Include paths
# -----------------------------------------------------------
# Include order: gshell parent first (has richer hellox.h with VBE_INFO)
# Then sysbrain paths for wolfSSL/cJSON/sockets
GSHELL_PARENT := $(GSHELL_DIR)/..
INCDIRS := -I$(GSHELL_DIR)             \
           -I$(GSHELL_PARENT)          \
           -I$(GSHELL_PARENT)/sockets  \
           -I$(SYSDIR)                 \
           -I$(SYSDIR)/wolfssl         \
           -I$(SYSDIR)/cJSON           \
           -I$(SYSDIR)/sockets         \
           -I$(SYSDIR)/sys

CFLAGS  := -m32 -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-stack-protector \
           -fno-pic -fno-PIC -fno-pie \
           -D__GNUC__=4 -D__i386__ -D_POSIX_ \
           -DWOLFSSL_USER_SETTINGS \
           $(INCDIRS) \
           -Wall -Wno-implicit-function-declaration \
           -Wno-incompatible-library-redeclaration \
           -Wno-deprecated-declarations -Wno-undefined-inline \
           -Wno-typedef-redefinition -Wno-macro-redefined \
           -Wno-cpp -Wno-unknown-warning-option

# ============================================================
# Source files
# ============================================================

# --- ishell sources (this directory) ---
SRCS_ISHELL := \
    ishell.c \
    ishell_font.c \
    gshell_ishell.c \
    ishell_rt_stubs.c \
    cmd_telnet.c

# --- GShell sources (from gshell directory) ---
SRCS_GSHELL := \
    $(GSHELL_DIR)/render.c \
    $(GSHELL_DIR)/terminal.c \
    $(GSHELL_DIR)/window.c \
    $(GSHELL_DIR)/font_test.c \
    $(GSHELL_DIR)/ttf_font.c \
    $(GSHELL_DIR)/ttf_render.c \
    $(GSHELL_DIR)/font_data.c \
    $(GSHELL_DIR)/cmd.c \
    $(GSHELL_DIR)/cmd_fs.c \
    $(GSHELL_DIR)/cmd_sys.c \
    $(GSHELL_DIR)/cmd_misc.c \
    $(GSHELL_DIR)/cmd_dns.c \
    $(GSHELL_DIR)/cmd_ifconfig.c \
    $(GSHELL_DIR)/cmd_cp.c \
    $(GSHELL_DIR)/cmd_free.c \
    $(GSHELL_DIR)/cmd_head.c \
    $(GSHELL_DIR)/cmd_hexdump.c \
    $(GSHELL_DIR)/cmd_ping.c \
    $(GSHELL_DIR)/cmd_uname.c \
    $(GSHELL_DIR)/cmd_uptime.c \
    $(GSHELL_DIR)/cmd_wc.c \
    $(GSHELL_DIR)/cmd_whoami.c \
    $(GSHELL_DIR)/gshell_stubs.c

# --- HelloX C library (from gshell parent) ---
HXLIB_DIR := $(GSHELL_DIR)/..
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
    errno.c \
    stdio.c \
    log.c \
    exp.c \
    acos.c \
    asin.c \
    ceil.c \
    finite.c \
    nextafter.c \
    scanf.c \
    strtod.c \
    strftime.c \
    time.c \
    qsort.c \
    rand.c

SRCS_HELLOX_PTMALLOC := \
    $(HXLIB_DIR)/ptmalloc/malloc.c

# --- Socket library (lwIP stubs) ---
SRCS_SOCKET := \
    $(HXLIB_DIR)/sockets/socket.c \
    $(HXLIB_DIR)/sockets/hx_inet.c \
    $(HXLIB_DIR)/sockets/ip_addr.c

# --- Sysbrain components (wolfSSL, cJSON, platform) ---
SRCS_WOLFSSL    := $(wildcard $(SYSDIR)/wolfssl/src/*.c)
SRCS_WOLFCRYPT  := $(wildcard $(SYSDIR)/wolfssl/wolfcrypt/src/*.c)
SRCS_cJSON      := $(SYSDIR)/cJSON/cJSON.c
SRCS_PLATFORM   := $(SYSDIR)/wolfssl_platform.c

# ============================================================
# Object files
# ============================================================

OBJS_ISHELL  := $(addprefix obj/,$(SRCS_ISHELL:.c=.o))
OBJS_GSHELL  := $(addprefix obj/,$(notdir $(SRCS_GSHELL:.c=.o)))
OBJS_HXLIB   := $(addprefix obj/,$(SRCS_HELLOX_C:.c=.o))
OBJS_HXLIB   += obj/ptmalloc/malloc.o
OBJS_SOCKET  := $(addprefix obj/sockets/,socket.o hx_inet.o ip_addr.o)
OBJS_WOLFSSL_NAMES   := $(notdir $(SRCS_WOLFSSL:.c=.o))
OBJS_WOLFCRYPT_NAMES := $(notdir $(SRCS_WOLFCRYPT:.c=.o))
OBJS_WOLFSSL := $(addprefix obj/wolfssl/,$(OBJS_WOLFSSL_NAMES))
OBJS_WOLFSSL += $(addprefix obj/wolfssl/,$(OBJS_WOLFCRYPT_NAMES))
OBJS_cJSON   := obj/cJSON/cJSON.o
OBJS_PLATFORM := obj/wolfssl/wolfssl_platform.o

# Stubs for ptmalloc's malloc_stats -> hx_printf
STUB_DIR := obj/stubs
STUB_SRC := $(STUB_DIR)/stubs.c
OBJS_STUB  := $(STUB_SRC:.c=.o)

OBJS_ALL := $(OBJS_ISHELL) $(OBJS_GSHELL) $(OBJS_HXLIB) $(OBJS_SOCKET) \
            $(OBJS_WOLFSSL) $(OBJS_cJSON) $(OBJS_PLATFORM)

# ============================================================
# Linker
# ============================================================

COMPILER_RT := /usr/lib/llvm-18/lib/clang/18/lib/linux/libclang_rt.builtins-i386.a

LDFLAGS := --enable-reloc-section \
           --entry=_hx_main \
           -T $(GSHELL_DIR)/hellox.ld \
           -o $(TARGET)

.PHONY: all clean

all: $(TARGET)

# ============================================================
# Compilation rules
# ============================================================

# ishell sources (in this directory, output to obj/)
obj/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# gshell sources (in gshell directory, output to obj/)
obj/%.o: $(GSHELL_DIR)/%.c
	@mkdir -p obj
	$(CC) $(CFLAGS) -c $< -o $@

# HelloX C library (in gshell parent + subdirectories)
obj/%.o: $(HXLIB_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# ptmalloc
obj/ptmalloc/%.o: $(HXLIB_DIR)/ptmalloc/%.c
	@mkdir -p obj/ptmalloc
	$(CC) $(CFLAGS) -c $< -o $@

# Socket library
obj/sockets/%.o: $(HXLIB_DIR)/sockets/%.c
	@mkdir -p obj/sockets
	$(CC) $(CFLAGS) -I$(HXLIB_DIR)/sockets -c $< -o $@

# wolfSSL src
obj/wolfssl/%.o: $(SYSDIR)/wolfssl/src/%.c
	@mkdir -p obj/wolfssl
	$(CC) $(CFLAGS) -c $< -o $@

# wolfSSL wolfcrypt
obj/wolfssl/%.o: $(SYSDIR)/wolfssl/wolfcrypt/src/%.c
	@mkdir -p obj/wolfssl
	$(CC) $(CFLAGS) -c $< -o $@

# cJSON
obj/cJSON/%.o: $(SYSDIR)/cJSON/%.c
	@mkdir -p obj/cJSON
	$(CC) $(CFLAGS) -c $< -o $@

# wolfssl_platform.c
obj/wolfssl/wolfssl_platform.o: $(SYSDIR)/wolfssl_platform.c
	@mkdir -p obj/wolfssl
	$(CC) $(CFLAGS) -c $(SYSDIR)/wolfssl_platform.c -o $@

# Stub file creation and compilation
$(STUB_SRC):
	@mkdir -p $(STUB_DIR)
	@echo 'void _hx_printf(const char* fmt, ...) {(void)fmt;}' > $(STUB_SRC)

$(OBJS_STUB): $(STUB_SRC)
	$(CC) $(CFLAGS) -c $(STUB_SRC) -o $(OBJS_STUB)

# ============================================================
# Link step
# ============================================================

$(TARGET): $(OBJS_ALL) $(GSHELL_DIR)/hellox.ld
	$(LD_PE) $(LDFLAGS) $(OBJS_ALL)
	@echo "=== Build complete: $(TARGET) ==="

# ============================================================
# Clean
# ============================================================

clean:
	rm -rf obj/
	rm -f $(TARGET)
