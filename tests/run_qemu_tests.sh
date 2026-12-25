#!/usr/bin/env bash
#
# QEMU integration tests: boot smoke, FAT32/newldr boot, storage, fallback,
# USB device and network scenarios.
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
cd "${ROOT_DIR}"

if [ ! -f kernel/kernel.elf ]; then
    echo "[qemu] kernel.elf missing, running build tests first..."
    "${SCRIPT_DIR}/run_build_tests.sh"
fi

TESTS=(
    test_boot_smoke.py
    test_newldr_boot.py
    test_fat32_storage.py
    test_no_disk_boot.py
    test_usb_device.py
    test_network_stack.py
    test_deterministic_boot.py
    test_fault_injection.py
    test_timing_perf.py
    test_smp.py
)

for t in "${TESTS[@]}"; do
    PYTHONDONTWRITEBYTECODE=1 python3 "${SCRIPT_DIR}/qemu/${t}"
done

echo "[qemu-tests] PASS"
