#!/bin/bash
# Build email_test.exe — libcurl-based SMTP client for HelloX
# Uses email_main.c (libcurl SMTP API) + libcurl 8.12.0 engine + sysbrain

set -e
cd "$(dirname "$0")"

# Clang CFLAGS for HelloX freestanding
CFLAGS="-m32 -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-stack-protector"
CFLAGS="$CFLAGS -fno-pic -fno-PIE -fno-pie"
CFLAGS="$CFLAGS -D__GNUC__=4 -D__i386__ -D_POSIX_"
CFLAGS="$CFLAGS -DWOLFSSL_USER_SETTINGS -D__helloX__ -DUSE_WOLFSSL -DNDEBUG"
CFLAGS="$CFLAGS -DHAVE_CONFIG_H=1 -DBUILDING_LIBCURL"
CFLAGS="$CFLAGS -I. -I./sys -I./ptmalloc -I./cJSON -I./sockets"
CFLAGS="$CFLAGS -I./regexp -I./wildcard -I./gnutls -I./wolfssl"
CFLAGS="$CFLAGS -I./libcurl/include -I./libcurl/lib/arpa -I./libcurl/lib"
CFLAGS="$CFLAGS -I/usr/lib/llvm-19/lib/clang/19/include"

# Compile sources
echo "=== Compiling email_stubs.c ==="
clang $CFLAGS -c email_stubs.c -o email_stubs.o

echo "=== Compiling email_main.c ==="
clang $CFLAGS -c email_main.c -o email_main.o

# Recompile libcurl vtls.c with CURL_WITH_MULTI_SSL
echo "=== Recompiling libcurl vtls.c ==="
clang $CFLAGS -c libcurl/lib/vtls/vtls.c -o libcurl/lib/vtls/vtls.o

# Link everything into PE32 EXE
echo "=== Linking email_test.exe ==="
ld -m i386pe --subsystem native:0 --entry _hx_main \
  --enable-reloc-section -T hellox.ld \
  -o email_test.exe \
  --start-group \
  email_stubs.o \
  email_main.o \
  $(ls *.o | grep -v -e email_main.o -e email_stubs.o -e curl_link_stubs.o \
                      -e curl_test.o -e main.o -e minimal_test.o \
                      -e smtp_mini.o -e smtp_stubs.o -e smtp_test.o \
                      -e smtp_test_new.o -e tcp_test.o -e hx_timeval.o \
                      -e hx_clock.o -e io.o -e sched.o -e wchar.o \
                      -e wechat_api.o | tr '\n' ' ') \
  $(find sockets/ -name "*.o" | tr '\n' ' ') \
  $(find ptmalloc/ -name "*.o" | tr '\n' ' ') \
  $(find libcurl/ -name "*.o" | tr '\n' ' ') \
  --end-group

echo "=== BUILD OK ==="
ls -lh email_test.exe
file email_test.exe

echo ""
echo "To send email from HelloX VM:"
echo " 1. Mount this directory as a drive in VM"
echo " 2. Run: EMAIL smtp.163.com 25 user pass from@163.com to@qq.com \"\" \"AI News\" -b c:\\ai_news_body.txt"
echo ""
echo "Or for a quick test without news:"
echo "  EMAIL smtp.163.com 25 user pass from@163.com to@qq.com"
