#!/usr/bin/env bash
set -euo pipefail

kernel_src="${ARMBRIDGE_SRC:-$HOME/src}/linux-6.12"
kernel_out="$PWD/build/linux-6.12"

mkdir -p "$kernel_out" build/logs

if [ ! -e "$kernel_out/.config" ]; then
  cp configs/linux-6.12-arm64.config "$kernel_out/.config"
fi

test -f "$kernel_out/.config"

make -C "$kernel_src" \
  O="$kernel_out" \
  ARCH=arm64 \
  CROSS_COMPILE=aarch64-linux-gnu- \
  -j2 Image 2>&1 | tee build/logs/kernel-image.log
