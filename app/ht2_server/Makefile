# Makefile for the HT2 tunnel server.
#
# Usage:
#   make            build a FULLY STATIC ./ht2_server (runs on servers with
#                   an older glibc than this build machine)
#   make dynamic    build a dynamically linked ./ht2_server (needs a glibc
#                   at least as new as this build machine's)
#   make clean      remove objects and the executable
#
# Run:
#   sudo ./ht2_server <key_file>
#
# If `make` fails with "cannot find -lc" the build machine lacks the static
# C library (glibc-static). In that case either install it, or build on a
# machine whose glibc is not newer than the target server, or use
# `make dynamic`.

CC       ?= gcc
CFLAGS   ?= -O2 -Wall
TARGET    = ht2_server
OBJS      = ht2_server.o aes.o

all: $(OBJS)
	$(CC) $(CFLAGS) -static -o $(TARGET) $(OBJS)

dynamic: $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS)

# Our own code: enable warnings.
ht2_server.o: ht2_server.c aes.h
	$(CC) $(CFLAGS) -c ht2_server.c -o $@

# Vendored mbedTLS AES: keep the build quiet (upstream headers may warn).
aes.o: aes.c aes.h
	$(CC) -O2 -c aes.c -o $@

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all dynamic clean
