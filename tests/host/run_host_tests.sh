#!/usr/bin/env bash
#
# Host-side unit tests: compile selected kernel library sources for
# 32-bit Linux user-space and run assertions against them.
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
cd "${ROOT_DIR}"

CC="${CC:-gcc}"
BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/hx-host-tests.XXXXXX")"
trap 'rm -rf "${BUILD_DIR}"' EXIT

KERNEL_CFLAGS=(
    -m32 -std=gnu99 -O1 -fno-builtin -fno-stack-protector -fno-pie
    -D__GCC__ -D_M_IX86
    -I"${ROOT_DIR}/kernel/include"
    -I"${ROOT_DIR}/kernel/config"
    -I"${ROOT_DIR}/kernel/lib"
    -I"${ROOT_DIR}/kernel/lib/sys"
    -Wno-endif-labels -Wno-shift-overflow -Wno-unused-but-set-variable
)

# Kernel sources under test.
KERNEL_SOURCES=(
    kernel/kernel/types.c
    kernel/lib/memory.c
    kernel/lib/string.c
    kernel/lib/ctype.c
    kernel/lib/atox.c
    kernel/lib/rand.c
    kernel/lib/wildcard.c
    kernel/lib/regexp.c
    kernel/lib/cjson/cjson.c
    kernel/lib/rdxtree.c
)

OBJS=()
for src in "${KERNEL_SOURCES[@]}"; do
    obj="${BUILD_DIR}/$(echo "${src}" | tr '/.' '__').o"
    "${CC}" "${KERNEL_CFLAGS[@]}" -c "${src}" -o "${obj}"
    OBJS+=("${obj}")
done

# Host shim (uses host libc) and test files (use kernel headers).
"${CC}" -m32 -std=gnu99 -O1 -fno-pie -fno-builtin \
    -I"${SCRIPT_DIR}" -c "${SCRIPT_DIR}/host_shim.c" -o "${BUILD_DIR}/host_shim.o"
OBJS+=("${BUILD_DIR}/host_shim.o")

for src in test_main.c test_types.c test_libc.c test_cjson.c test_utils.c; do
    obj="${BUILD_DIR}/${src%.c}.o"
    "${CC}" "${KERNEL_CFLAGS[@]}" -I"${SCRIPT_DIR}" -c "${SCRIPT_DIR}/${src}" -o "${obj}"
    OBJS+=("${obj}")
done

"${CC}" -m32 -no-pie "${OBJS[@]}" -lm -o "${BUILD_DIR}/host_tests"
"${BUILD_DIR}/host_tests"
