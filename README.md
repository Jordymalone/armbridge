# ArmBridge

ArmBridge is a reproducible ARM64 embedded Linux lab on QEMU. It cross-compiles
U-Boot, Linux 6.12 and a BusyBox initramfs on an x86-64 Ubuntu host, boots the
result through U-Boot, and uses it to study how the kernel learns about
hardware from the Device Tree, how drivers take over devices, and how to locate
faults with logs, sysfs, GDB and ftrace.

No real hardware is needed. Each item under
[What has been verified](#what-has-been-verified) comes from an observed run.

## What has been verified

- **Reproducible build.** From a fresh clone and an empty source directory,
  `fetch-sources.sh` fetched the pinned upstream commits and applied the patch
  series; the build scripts produced U-Boot, the kernel `Image` and the
  initramfs; the guest booted through U-Boot to a BusyBox shell
  (`uname -r` = `6.12.0-dirty`, PID 1 = `/bin/busybox`).
- **Fault injection and recovery.** A
  [kernel patch](patches/linux-6.12/0002-virtio-mmio-add-probe-fault-injection.patch)
  makes `virtio_mmio` probe fail on demand. With it enabled, rebinding the
  network device fails with `-EIO`; after disabling it, the device rebinds and
  `ping` works again. See [Fault injection demo](#fault-injection-demo).
- **Device Tree platform driver.**
  [`armbridge_platform`](modules/armbridge_platform/) matches a node added by
  U-Boot, reads its `label` and optional `armbridge,initial-value`, and keeps
  per-device state behind a read/write sysfs attribute. Two devices kept
  independent values (10 and 20).
- **MMIO register access.** [`armbridge_mmio_lab`](modules/armbridge_mmio_lab/)
  binds to a virtio-mmio node by DT `compatible` and reads
  `MagicValue=0x74726976` and `DeviceID=0`.
- **Boot handoff and interrupts.** GDB showed the DTB address handed over in
  `x0`; a PL031 RTC interrupt was followed from the device registers to the
  Linux IRQ handler with GDB breakpoints and ftrace events.

## Repository layout

```text
configs/   saved .config files for Linux, U-Boot and BusyBox,
           plus U-Boot command files that edit the Device Tree (*.uboot.txt)
modules/   out-of-tree kernel modules (smoke test, DT platform driver, MMIO reader)
patches/   Linux 6.12 diagnostic patches and their apply order (series)
rootfs/    files copied into the initramfs (inittab, rcS)
scripts/   fetch, build, boot and debug scripts
docs/      environment notes
build/     all build output and logs (not tracked)
```

## Quick start

Tested on Ubuntu 24.04 x86-64 with `aarch64-linux-gnu-gcc` 13.3 and QEMU 8.2.2.
The guest is `virt-8.2` with one Cortex-A53 CPU (TCG) and 512 MiB of RAM.

### 1. Install host packages

```sh
sudo apt-get update
sudo apt-get install --no-install-recommends \
  build-essential git ca-certificates curl bzip2 file \
  gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu libc6-dev-arm64-cross \
  qemu-system-arm device-tree-compiler bc bison flex cpio \
  libssl-dev libelf-dev libgnutls28-dev uuid-dev pkg-config \
  python3-dev python3-setuptools python3-pyelftools swig
```

`bash scripts/check-env.sh` lists the tools it finds and their versions.

### 2. Get the sources

```sh
git clone https://github.com/Jordymalone/armbridge.git ~/projects/armbridge
cd ~/projects/armbridge
bash scripts/fetch-sources.sh
```

`fetch-sources.sh` shallow-clones each upstream, stops if the checked-out
commit is not the pinned one, and applies
[`patches/linux-6.12/series`](patches/linux-6.12/series) to a clean Linux tree.
Running it again only re-checks the commits.

| Component | Tag | Pinned commit | Upstream |
| --- | --- | --- | --- |
| Linux | `v6.12` | `adc218676eef25575469234709c2d87185ca223a` | git.kernel.org torvalds/linux |
| U-Boot | `v2026.10` | `5508406582f6f7120dce0c4b3059819a41788db2` | github.com/u-boot/u-boot |
| BusyBox | `1_37_0` | `be7d1b7b1701d225379bc1665487ed0871b592a5` | github.com/vda-linux/busybox_mirror |

Sources go to `~/src` by default. Set `ARMBRIDGE_SRC` to use another
directory, for example to test a clean build without touching existing trees;
the build scripts read the same variable.

```sh
export ARMBRIDGE_SRC=$HOME/armbridge-src-check
```

### 3. Build

```sh
bash scripts/build-uboot.sh
bash scripts/build-kernel.sh
bash scripts/build-busybox.sh
bash scripts/build-initramfs.sh
```

Each build script copies the saved config from `configs/` when its output
directory has no `.config`, and keeps an existing one. Outputs and logs go
under `build/`. The kernel build takes about 20 minutes with two jobs.

### 4. Boot

```sh
bash scripts/boot-via-uboot.sh
```

Extra arguments are passed to QEMU, for example
`bash scripts/boot-via-uboot.sh -trace 'virtio_rng_*'`.

Let the U-Boot countdown finish. After `[armbridge] rcS complete`, press Enter
for the BusyBox shell, then check:

```text
~ # uname -r
6.12.0-dirty
~ # uname -m
aarch64
~ # readlink /proc/1/exe
/bin/busybox
~ # dmesg | grep ArmBridge
virtio-mmio a003c00.virtio_mmio: ArmBridge: magic=0x74726976
virtio-mmio a003e00.virtio_mmio: ArmBridge: magic=0x74726976
virtio-mmio a003c00.virtio_mmio: ArmBridge: registered IRQ 14 for virtio0
virtio-mmio a003c00.virtio_mmio: ArmBridge: first nonzero IRQ 14 status=0x1
virtio-mmio a003e00.virtio_mmio: ArmBridge: registered IRQ 15 for virtio1
```

The `ArmBridge:` lines come from the kernel patches. `-dirty` is expected:
the patches are applied to the tree but not committed. Exit QEMU with
`Ctrl+A`, then `x`.

## Scripts

| Script | Purpose |
| --- | --- |
| `fetch-sources.sh` | Fetch pinned upstream sources and apply the Linux patches |
| `check-env.sh` | Report host tools and versions (not a boot test) |
| `build-uboot.sh` | Build `u-boot.bin` for QEMU |
| `build-kernel.sh` | Build the ARM64 kernel `Image` |
| `build-busybox.sh` | Build a static ARM64 BusyBox |
| `build-initramfs.sh` | Pack BusyBox and `rootfs/` into `build/initramfs.cpio.gz` |
| `boot-via-uboot.sh` | Boot U-Boot, the kernel and the initramfs in QEMU |
| `debug-boot-handoff.sh` | Start the guest paused with a GDB server on `127.0.0.1:1234` |
| `dump-dtb.sh` | Dump QEMU's generated Device Tree to `build/virt-8.2.dts` |
| `check-machine.sh` | Open the QEMU monitor on a paused machine, without a kernel |
| `boot-kernel-only.sh` | Boot the kernel with no root filesystem; stops at a VFS panic by design |

## Fault injection demo

In the guest booted above, the virtio network device is
`a003e00.virtio_mmio`. Turn the fault on and rebind the device:

```sh
echo 1 > /sys/module/virtio_mmio/parameters/armbridge_fail_probe
echo a003e00.virtio_mmio > /sys/bus/platform/drivers/virtio-mmio/unbind
echo a003e00.virtio_mmio > /sys/bus/platform/drivers/virtio-mmio/bind
```

The bind fails:

```text
virtio-mmio a003e00.virtio_mmio: ArmBridge: injecting probe failure after MMIO mapping
virtio-mmio a003e00.virtio_mmio: probe with driver virtio-mmio failed with error -5
sh: write error: Input/output error
```

Turn it off, rebind, and confirm the network works again:

```sh
echo 0 > /sys/module/virtio_mmio/parameters/armbridge_fail_probe
echo a003e00.virtio_mmio > /sys/bus/platform/drivers/virtio-mmio/bind
ip link set dev eth0 up
ip addr replace 10.0.2.15/24 dev eth0
ping -c 3 10.0.2.2
```

## Driver demos

The two driver demos need a Device Tree change that is made at the U-Boot
prompt. Interrupt the countdown, then type the commands from one of these
files:

- [`configs/armbridge-platform-demo.uboot.txt`](configs/armbridge-platform-demo.uboot.txt)
  adds an `armbridge,platform-demo` node for `armbridge_platform`.
- [`configs/armbridge-virtio-mmio.uboot.txt`](configs/armbridge-virtio-mmio.uboot.txt)
  changes the `compatible` of `virtio_mmio@a000000` so `armbridge_mmio_lab`
  matches it.

Build a module against the kernel output directory, for example:

```sh
make -C "${ARMBRIDGE_SRC:-$HOME/src}/linux-6.12" O="$PWD/build/linux-6.12" \
  M="$PWD/modules/armbridge_platform" \
  ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- modules
```

Then copy the `.ko` into the guest (the earlier runs served it with
`python3 -m http.server` on the host and fetched it with `wget` from
`10.0.2.2` in the guest) and load it with `insmod`.

## Known limitations

- Module builds and DT edits are manual: there is no module build script, the
  `.ko` files are not packed into the initramfs, and the U-Boot commands are
  typed by hand.
- `build-kernel.sh` builds only `Image`. External module builds against a
  fresh output directory have not been checked from a clean checkout.
- The missing and malformed `armbridge,initial-value` paths in
  `armbridge_platform` have not been tested.
