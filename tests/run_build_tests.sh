#!/usr/bin/env bash
#
# Build/artifact checks + host-side unit tests.
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
cd "${ROOT_DIR}"

if [ ! -f kernel/Makefile ] || ! grep -q 'config/config.h' kernel/config.h 2>/dev/null; then
    echo "[build] kernel/Makefile missing, running amake.sh x86..."
    bash amake.sh x86
fi

echo "[build] Building Linux kernel..."
make -C "${ROOT_DIR}/kernel" -j"$(nproc)"

echo "[build] Running build/artifact/path checks..."
PYTHONDONTWRITEBYTECODE=1 python3 "${SCRIPT_DIR}/build/check_build.py"

echo "[host] Running host unit tests..."
"${SCRIPT_DIR}/host/run_host_tests.sh"

echo "[build-tests] PASS"
