#!/usr/bin/env bash
#
# Host tests under ASan/UBSan plus deterministic parser fuzz and
# allocator-failure injection.
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
cd "${ROOT_DIR}"

CC="${CC:-gcc}"
FUZZ_ITERS="${HX_FUZZ_ITERS:-20000}"
BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/hx-host-san.XXXXXX")"
trap 'rm -rf "${BUILD_DIR}"' EXIT

SAN_FLAGS=(-fsanitize=address,undefined -fno-omit-frame-pointer -g -O1)
KERNEL_CFLAGS=(
    -m32 -std=gnu99 -fno-builtin -fno-stack-protector -fno-pie
    -D__GCC__ -D_M_IX86
    -I"${ROOT_DIR}/kernel/include"
    -I"${ROOT_DIR}/kernel/config"
    -I"${ROOT_DIR}/kernel/lib"
    -I"${ROOT_DIR}/kernel/lib/sys"
    -Wno-endif-labels -Wno-shift-overflow -Wno-unused-but-set-variable
)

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
    "${CC}" "${KERNEL_CFLAGS[@]}" "${SAN_FLAGS[@]}" -c "${src}" -o "${obj}"
    OBJS+=("${obj}")
done

"${CC}" -m32 -std=gnu99 -fno-pie -fno-builtin "${SAN_FLAGS[@]}" \
    -I"${SCRIPT_DIR}" -c "${SCRIPT_DIR}/host_shim.c" -o "${BUILD_DIR}/host_shim.o"
OBJS+=("${BUILD_DIR}/host_shim.o")

TEST_OBJS=()
for src in test_main.c test_types.c test_libc.c test_cjson.c test_utils.c; do
    obj="${BUILD_DIR}/${src%.c}.o"
    "${CC}" "${KERNEL_CFLAGS[@]}" -I"${SCRIPT_DIR}" "${SAN_FLAGS[@]}" \
        -c "${SCRIPT_DIR}/${src}" -o "${obj}"
    TEST_OBJS+=("${obj}")
done

"${CC}" -m32 -no-pie "${SAN_FLAGS[@]}" "${OBJS[@]}" "${TEST_OBJS[@]}" \
    -lm -o "${BUILD_DIR}/host_tests"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
    "${BUILD_DIR}/host_tests"

# Standalone fuzz/injection harness (links the same sanitizer runtime).
FUZZ_OBJS=(
    "${BUILD_DIR}/host_shim.o"
    "${BUILD_DIR}/kernel_lib_cjson_cjson_c.o"
    "${BUILD_DIR}/kernel_lib_wildcard_c.o"
    "${BUILD_DIR}/kernel_lib_regexp_c.o"
    "${BUILD_DIR}/kernel_lib_string_c.o"
    "${BUILD_DIR}/kernel_lib_ctype_c.o"
    "${BUILD_DIR}/kernel_kernel_types_c.o"
)
"${CC}" "${KERNEL_CFLAGS[@]}" -I"${SCRIPT_DIR}" "${SAN_FLAGS[@]}" \
    -c "${SCRIPT_DIR}/test_fuzz.c" -o "${BUILD_DIR}/test_fuzz.o"
"${CC}" -m32 -no-pie "${SAN_FLAGS[@]}" "${FUZZ_OBJS[@]}" \
    "${BUILD_DIR}/test_fuzz.o" -lm -o "${BUILD_DIR}/fuzz_tests"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
    "${BUILD_DIR}/fuzz_tests" "${FUZZ_ITERS}"

echo "[host-sanitizer-fuzz] PASS"
