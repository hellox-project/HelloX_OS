# Makefile for HelloX SSH2 client application.
#
# Builds a freestanding 32-bit PE/EXE (sshclient.exe) loadable by the
# HelloX OS, using clang in GNU mode (no external libraries/headers).
# Entry point: _hx_main (defined in main.c).
#
# The build reuses the HelloX C runtime (hxlib) and the SSH2 cipher
# library, and adds:
#   - main.c   : command-line front end and interactive keyboard loop;
#   - ssh.c    : user-space session wrapper over the protocol core;
#   - hxos.c   : minimal int 0x7F system-call shim (replaces the MSVC
#                dependent hellox.c, which cannot be built with clang).
#
# The MSVC alternative is to add these files to hxlib.vcxproj in the
# same way the FTP server (ftp_srv) is built; the code is compiler
# agnostic, only hxos.c uses the GNU-style inline assembly.

CC      := clang

# Link with GNU ld in i386pe emulation to produce a PE32 image carrying
# a proper SectionAlignment/FileAlignment in the optional header, which
# the HelloX PE loader requires (clang's default PE output leaves these
# fields 0 and is rejected as "Invalid PE format").
LD      := ld

HX      := ../../hxlib

TARGET  := sshclient.exe

# --- Object file directory -------------------------------------------
BUILD   := build

# --- Compiler flags --------------------------------------------------
CFLAGS  := -m32 -ffreestanding -nostdlib -nostdinc -fno-builtin \
           -fno-stack-protector -fno-pic -fno-PIC -fno-pie \
           -D__GNUC__=4 -D__i386__ -D_POSIX_ \
           -I. -I./cipher \
           -I$(HX) -I$(HX)/sys -I$(HX)/ptmalloc -I$(HX)/sockets \
           -Wall -Wno-implicit-function-declaration \
           -Wno-incompatible-library-redeclaration \
           -Wno-deprecated-declarations -Wno-undefined-inline \
           -Wno-unused-but-set-variable

# --- Linker flags ----------------------------------------------------
LDFLAGS := -m i386pe --subsystem native:0 --entry _hx_main \
           --image-base 0x00400000 --section-alignment 4096 \
           --file-alignment 512 -T hellox.ld \
           -o $(TARGET)

# --- Application sources ---------------------------------------------
APP_SRCS := main.c ssh.c hxos.c

# --- SSH2 protocol / cipher library sources --------------------------
CIPHER_SRCS := cipher/sshbn.c \
               cipher/sshrsa.c \
               cipher/sshdss.c \
               cipher/sshdh.c \
               cipher/sshdes.c \
               cipher/sshmd5.c \
               cipher/sshsha.c \
               cipher/sshsh256.c \
               cipher/sshsh512.c \
               cipher/ssh_pkt.c \
               cipher/ssh_msg.c \
               cipher/ssh_text.c

# --- HelloX C runtime sources ----------------------------------------
RUNTIME_SRCS := $(HX)/stdio.c \
                $(HX)/string.c \
                $(HX)/memory.c \
                $(HX)/atox.c \
                $(HX)/rand.c \
                $(HX)/ctype.c \
                $(HX)/ptmalloc/malloc.c \
                $(HX)/sockets/socket.c \
                $(HX)/sockets/hx_inet.c \
                $(HX)/sockets/ip_addr.c

SRCS := $(APP_SRCS) $(CIPHER_SRCS) $(RUNTIME_SRCS)

# Object files, mirrored into build/ with unique basenames.
OBJS := $(addprefix $(BUILD)/,$(notdir $(SRCS:.c=.o)))

# --- Linker script for PE/EXE output ----------------------------------
# hellox.ld arranges .text/.rdata/.data/.bss/.reloc and declares
# _hx_main as the entry point. The `all` target (clang) produces the
# loadable PE32 image.

.PHONY: all clean

all: $(TARGET)

$(BUILD):
	mkdir -p $(BUILD)

# Generic rule: any .c -> build/<basename>.o.
$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

# hxlib sources are outside the tree; map them by basename too.
$(BUILD)/%.o: $(HX)/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: $(HX)/sockets/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: $(HX)/ptmalloc/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: cipher/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS) hellox.ld
	$(LD) $(LDFLAGS) $(OBJS)

clean:
	rm -rf $(BUILD) $(TARGET)
