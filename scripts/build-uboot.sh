#!/usr/bin/env bash
set -euo pipefail

uboot_src="${ARMBRIDGE_SRC:-$HOME/src}/u-boot-2026.10"
uboot_out="$PWD/build/u-boot-2026.10"

mkdir -p "$uboot_out" build/logs

if [ ! -e "$uboot_out/.config" ]; then
  cp configs/u-boot-2026.10-qemu-arm64.config "$uboot_out/.config"
fi

test -f "$uboot_out/.config"

make -C "$uboot_src" \
  O="$uboot_out" \
  CROSS_COMPILE=aarch64-linux-gnu- \
  -j2 2>&1 | tee build/logs/uboot-build.log

test -s "$uboot_out/u-boot.bin"
