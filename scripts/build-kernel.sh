#!/usr/bin/env bash
set -euo pipefail

kernel_src="$HOME/src/linux-6.12"
kernel_out="$PWD/build/linux-6.12"

test -f "$kernel_out/.config"
mkdir -p build/logs

make -C "$kernel_src" \
  O="$kernel_out" \
  ARCH=arm64 \
  CROSS_COMPILE=aarch64-linux-gnu- \
  -j2 Image 2>&1 | tee build/logs/kernel-image.log
