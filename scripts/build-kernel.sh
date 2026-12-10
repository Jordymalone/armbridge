#!/usr/bin/env bash
set -euo pipefail

kernel_src="${ARMBRIDGE_SRC:-$HOME/src}/linux-6.12"
kernel_out="$PWD/build/linux-6.12"

mkdir -p "$kernel_out" build/logs

if [ ! -e "$kernel_out/.config" ]; then
  # Saved config plus the debug options used for driver work.
  "$kernel_src/scripts/kconfig/merge_config.sh" -m -O "$kernel_out" \
    configs/linux-6.12-arm64.config configs/linux-6.12-debug.fragment
  make -C "$kernel_src" O="$kernel_out" ARCH=arm64 \
    CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
fi

test -f "$kernel_out/.config"

make -C "$kernel_src" \
  O="$kernel_out" \
  ARCH=arm64 \
  CROSS_COMPILE=aarch64-linux-gnu- \
  -j2 Image 2>&1 | tee build/logs/kernel-image.log

# External modules check their symbols against Module.symvers, which only
# "make modules" writes. Building Image leaves vmlinux.symvers, the kernel's
# own exports, which is all the ArmBridge modules use.
cp "$kernel_out/vmlinux.symvers" "$kernel_out/Module.symvers"
