#!/usr/bin/env bash
# Build mkmedia on Linux/macOS.
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
echo "Built: $(pwd)/build/mkmedia"
