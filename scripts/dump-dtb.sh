#!/usr/bin/env bash
set -euo pipefail

mkdir -p build

qemu-system-aarch64 \
  -machine virt-8.2,dumpdtb=build/virt-8.2.dtb \
  -cpu cortex-a53 -accel tcg \
  -m 512M -smp 1 -nic none -nographic

dtc -I dtb -O dts \
  -o build/virt-8.2.dts build/virt-8.2.dtb