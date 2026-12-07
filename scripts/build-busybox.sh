#!/usr/bin/env bash
set -euo pipefail

busybox_src="${ARMBRIDGE_SRC:-$HOME/src}/busybox-1.37.0"
busybox_out="$PWD/build/busybox-1.37.0"

mkdir -p "$busybox_out" build/logs

if [ ! -e "$busybox_out/.config" ]; then
  cp configs/busybox-1.37.0-arm64.config "$busybox_out/.config"
fi

test -f "$busybox_out/.config"

make -C "$busybox_src" \
  O="$busybox_out" \
  CROSS_COMPILE=aarch64-linux-gnu- \
  -j1 2>&1 | tee build/logs/busybox-build.log