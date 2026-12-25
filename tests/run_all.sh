#!/usr/bin/env bash
#
# Run all Linux-side test suites.
#
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

"${SCRIPT_DIR}/run_build_tests.sh"
"${SCRIPT_DIR}/host/run_sanitizer_fuzz.sh"
"${SCRIPT_DIR}/run_qemu_tests.sh"
"${SCRIPT_DIR}/run_selftest.sh"
