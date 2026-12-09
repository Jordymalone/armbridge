#!/usr/bin/env bash
set -euo pipefail

archive=${1:-build/initramfs.cpio.gz}
busybox_out="$PWD/build/busybox-1.37.0"
kernel_usr="$PWD/build/linux-6.12/usr"

if (( $# > 1 )); then
  printf 'Usage: %s [output.cpio.gz]\n' "$0" >&2
  exit 1
fi
if [[ ! -x "$busybox_out/busybox" || ! -x "$kernel_usr/gen_init_cpio" ]]; then
  printf 'Build BusyBox and Linux first with scripts/build-busybox.sh and scripts/build-kernel.sh.\n' >&2
  exit 1
fi

# Assemble the guest root filesystem.
archive_dir=$(cd -- "$(dirname -- "$archive")" && pwd)
stage=$(mktemp -d "$archive_dir/.armbridge-initramfs.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
rootfs="$stage/rootfs"
mkdir -p "$rootfs"/{dev,proc,sys}

make -C "${ARMBRIDGE_SRC:-$HOME/src}/busybox-1.37.0" O="$busybox_out" \
  CROSS_COMPILE=aarch64-linux-gnu- CONFIG_PREFIX="$rootfs" install
install -D -m 0644 rootfs/etc/inittab "$rootfs/etc/inittab"
install -D -m 0755 rootfs/etc/init.d/rcS "$rootfs/etc/init.d/rcS"

# Ship the ArmBridge modules; load them in the guest with insmod.
for ko in modules/*/*.ko; do
  if [[ -e "$ko" ]]; then
    install -D -m 0644 "$ko" "$rootfs/lib/modules/${ko##*/}"
  fi
done
ln -s bin/busybox "$rootfs/init"

# The kernel helper uses usr/gen_init_cpio and adds the console without mknod.
ln -s "$kernel_usr" "$stage/usr"
printf '%s\n' 'nod /dev/console 0600 0 0 c 5 1' > "$stage/console.list"
(
  cd "$stage"
  bash "${ARMBRIDGE_SRC:-$HOME/src}/linux-6.12/usr/gen_initramfs.sh" -u squash -g squash rootfs console.list
) | gzip -n > "$stage/initramfs.cpio.gz"
mv -fT -- "$stage/initramfs.cpio.gz" "$archive"
printf 'Built %s\n' "$archive"
