#!/usr/bin/env bash
set -euo pipefail

busybox_src="$HOME/src/busybox-1.37.0"
busybox_out="$PWD/build/busybox-1.37.0"

test -f "$busybox_out/.config"
mkdir -p build/logs

make -C "$busybox_src" \
  O="$busybox_out" \
  CROSS_COMPILE=aarch64-linux-gnu- \
  -j1 2>&1 | tee build/logs/busybox-build.log