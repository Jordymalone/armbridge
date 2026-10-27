#!/usr/bin/env bash
set -u

printf '\n[Ubuntu release]\n'
cat /etc/os-release

printf '\n[Development VM architecture]\n'
uname -m

printf '\n[Development VM kernel — NOT the ARM64 target kernel]\n'
uname -r

printf '\n[Available CPUs]\n'
nproc

printf '\n[Memory and swap]\n'
free -h

printf '\n[Filesystem containing this project]\n'
df -h .

printf '\n[Tool availability]\n'
for tool in \
    git make gcc \
    aarch64-linux-gnu-gcc aarch64-linux-gnu-readelf \
    qemu-system-aarch64 dtc \
    flex bison bc cpio
do
    if command -v "$tool" >/dev/null 2>&1; then
        printf 'FOUND   %s\n' "$tool"
    else
        printf 'MISSING %s\n' "$tool"
    fi
done

printf '\n[Installed tool versions]\n'
for tool in git make gcc aarch64-linux-gnu-gcc qemu-system-aarch64
do
    if command -v "$tool" >/dev/null 2>&1; then
        "$tool" --version | head -n 1
    fi
done

if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
    printf '\n[Cross-compiler target]\n'
    aarch64-linux-gnu-gcc -dumpmachine
fi

if command -v qemu-system-aarch64 >/dev/null 2>&1; then
    printf '\n[Available QEMU accelerators]\n'
    qemu-system-aarch64 -accel help

    printf '\n[Available virt machine models]\n'
    qemu-system-aarch64 -machine help | grep -E '^virt([[:space:]-])'
fi

printf '\n[End of inventory — this is NOT a boot test]\n'