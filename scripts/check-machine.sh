#!/usr/bin/env bash

qemu-system-aarch64 \
  -machine virt-8.2 \
  -cpu cortex-a53 \
  -accel tcg \
  -m 512M \
  -smp 1 \
  -display none \
  -serial none \
  -monitor stdio \
  -nic none \
  -S