#!/usr/bin/env bash
set -euo pipefail

kernel_image="$PWD/build/linux-6.12/arch/arm64/boot/Image"

if [ ! -s "$kernel_image" ]; then
    printf 'Missing kernel Image: %s\n' "$kernel_image" >&2
    exit 1
fi

mkdir -p build/logs

qemu-system-aarch64 \
  -machine virt-8.2 \
  -cpu cortex-a53 \
  -accel tcg \
  -m 512M \
  -smp 1 \
  -nic none \
  -nographic \
  -kernel "$kernel_image" \
  -append "console=ttyAMA0 panic=0" \
  2>&1 | tee build/logs/boot-kernel-only.log