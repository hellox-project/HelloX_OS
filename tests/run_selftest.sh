#!/usr/bin/env bash
#
# In-kernel self-test suite (debugcon + isa-debug-exit).
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
cd "${ROOT_DIR}"

if [ ! -f kernel/Makefile ] || ! grep -q 'config/config.h' kernel/config.h 2>/dev/null; then
    echo "[selftest] kernel/Makefile missing, running amake.sh x86..."
    bash amake.sh x86
fi

PYTHONDONTWRITEBYTECODE=1 python3 "${SCRIPT_DIR}/qemu/test_kernel_selftest.py"
