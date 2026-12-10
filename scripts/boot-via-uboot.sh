#!/usr/bin/env bash
set -euo pipefail

# U-Boot v2026.10: 5508406582f6f7120dce0c4b3059819a41788db2
test -s build/u-boot-2026.10/u-boot.bin
test -s build/linux-6.12/arch/arm64/boot/Image
test -s build/initramfs.cpio.gz

exec qemu-system-aarch64 \
  -machine virt-8.2 -cpu cortex-a53 -accel tcg \
  -m 512M -smp 1 -nographic \
  -bios build/u-boot-2026.10/u-boot.bin \
  -kernel build/linux-6.12/arch/arm64/boot/Image \
  -initrd build/initramfs.cpio.gz \
  -append 'console=ttyAMA0 panic=0' \
  -netdev user,id=net0 \
  -device virtio-net-device,netdev=net0 \
  -device virtio-rng-device "$@"
