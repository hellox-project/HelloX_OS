#!/usr/bin/env bash
# Smoke test: build a 256MB VHD from v191/bin/import and verify it.
set -e
cd "$(dirname "$0")/../../.."   # v191/
BIN=tools/mkmedia/build/mkmedia
OUT=/tmp/mkmedia_smoke.vhd
rm -f "$OUT"
"$BIN" vhd --out "$OUT" --size 256M --src bin/import --bootsect bin/bootsect \
       --reproducible --verify
"$BIN" ls "$OUT" | head -20
echo "Smoke test OK: $OUT"
