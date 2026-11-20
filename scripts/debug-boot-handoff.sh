#!/usr/bin/env bash
set -euo pipefail

test -s build/linux-6.12/arch/arm64/boot/Image
test -s build/initramfs.cpio.gz

exec qemu-system-aarch64 \
  -machine virt-8.2 -cpu cortex-a53 -accel tcg \
  -m 512M -smp 1 -nographic \
  -kernel build/linux-6.12/arch/arm64/boot/Image \
  -initrd build/initramfs.cpio.gz \
  -append 'console=ttyAMA0 panic=0' \
  -netdev user,id=net0 \
  -device virtio-net-device,netdev=net0 \
  -S -gdb tcp:127.0.0.1:1234
