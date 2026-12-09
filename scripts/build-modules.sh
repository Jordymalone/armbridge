#!/usr/bin/env bash
set -euo pipefail

kernel_src="${ARMBRIDGE_SRC:-$HOME/src}/linux-6.12"
kernel_out="$PWD/build/linux-6.12"

if [[ ! -s "$kernel_out/Module.symvers" ]]; then
  printf 'Build Linux first with scripts/build-kernel.sh.\n' >&2
  exit 1
fi

mkdir -p build/logs

for dir in modules/*/; do
  make -C "$kernel_src" \
    O="$kernel_out" \
    M="$PWD/${dir%/}" \
    ARCH=arm64 \
    CROSS_COMPILE=aarch64-linux-gnu- \
    modules
done 2>&1 | tee build/logs/modules-build.log
