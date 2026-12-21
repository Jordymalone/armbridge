# ArmBridge

ARM64 Linux driver development and debugging on QEMU.

ArmBridge builds an ARM64 Linux system from pinned U-Boot, Linux 6.12 and
BusyBox sources and boots it on QEMU, so no hardware is needed. Its main
component is [`armbridge_vrng`](modules/armbridge_vrng/), a virtio-rng driver
with multi-buffer virtqueue handling, IRQ-safe locking and reference-counted
lifetime. Smaller drivers cover Device Tree matching and MMIO register access,
and GDB and ftrace traces follow the boot handoff, early memory setup and
interrupts. Each highlight below comes from an observed run.

## Highlights

- **virtio-rng driver.** Keeps four buffers lent to the device and serves
  reads from a 1 KiB kfifo. Readers are serialised by a mutex; the interrupt
  path takes an irqsave spinlock. See [virtio-rng driver](#virtio-rng-driver).
- **Performance.** Against its own single-buffer version, 20,000 reads of
  32 bytes took 2.44 s instead of 6.06 s (median of 5) and raised 5,399
  interrupts instead of 20,000 (QEMU TCG, lockdep on, KASAN off).
- **Memory safety.** KASAN reported a use-after-free when the device was
  unbound during a read; it is fixed with a kref. After the fix, 1,000
  unbind/bind cycles left KASAN silent and kmemleak with no unreferenced
  objects, also with 4 vCPUs.
- **Fault injection.** A `fault` module parameter has six modes: probe
  failure, missing notification, lock without irqsave, sleeping in the IRQ
  callback, a leaked reference and skipped virtqueue cleanup. Each was run
  and caught by lockdep, the might-sleep check, kmemleak, a read timeout or
  `/proc/interrupts`.
- **Reproducible bring-up.** Scripts fetch pinned sources, apply a kernel
  patch series, cross-compile, and boot through U-Boot into a BusyBox
  initramfs. Rebuilt and booted from a fresh clone.
- **Kernel debugging.** GDB showed the DTB address handed over in `x0`, then
  followed early memory setup: memblock registering RAM from the Device Tree
  and reserving the initramfs, `struct page` setup (64 bytes per page) and
  the hand-off to the buddy and slab allocators. A PL031 RTC interrupt was
  followed from the device registers to the Linux IRQ handler with ftrace.
  A [probe fault patch](patches/linux-6.12/0002-virtio-mmio-add-probe-fault-injection.patch)
  for `virtio_mmio` shows the network device failing to bind and recovering
  ([demo](#fault-injection-demo)).
- **Device Tree drivers.** [`armbridge_platform`](modules/armbridge_platform/)
  matches a node added by U-Boot and keeps per-device state in sysfs;
  [`armbridge_mmio_lab`](modules/armbridge_mmio_lab/) binds to a virtio-mmio
  node and reads its registers (`MagicValue=0x74726976`).

## Repository layout

```text
configs/   saved .config files for Linux, U-Boot and BusyBox,
           plus U-Boot command files that edit the Device Tree (*.uboot.txt)
modules/   out-of-tree kernel modules (smoke test, DT platform driver,
           MMIO reader, virtio-rng driver)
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
git clone https://github.com/Jordymalone/armbridge.git
cd armbridge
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
bash scripts/build-modules.sh
bash scripts/build-initramfs.sh
```

Each build script copies the saved config from `configs/` when its output
directory has no `.config`, and keeps an existing one. Outputs and logs go
under `build/`. Build the modules before the initramfs: `build-initramfs.sh`
copies every `modules/*/*.ko` into the guest's `/lib/modules/`.

The kernel is a debug build: `build-kernel.sh` merges
[`configs/linux-6.12-debug.fragment`](configs/linux-6.12-debug.fragment)
(lockdep, KASAN, kmemleak, ftrace) into the saved config. These checks make
the boot slower, and the larger image is why the U-Boot config moves
`ramdisk_addr_r` to `0x50000000`.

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
virtio-mmio a003e00.virtio_mmio: ArmBridge: registered IRQ 14 for virtio1
```

The debug fragment turns off the kernel's own virtio-rng driver
(`# CONFIG_HW_RANDOM_VIRTIO is not set`), so that `armbridge_vrng` can take
the rng device. At boot only the network device registers an IRQ.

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
| `build-modules.sh` | Build every module under `modules/` against the kernel output |
| `build-initramfs.sh` | Pack BusyBox, `rootfs/` and the module `.ko` files into `build/initramfs.cpio.gz` |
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

## virtio-rng driver

In the guest, load the driver and read from it:

```sh
insmod /lib/modules/armbridge_vrng.ko
dd if=/dev/armbridge_vrng bs=32 count=1 | hexdump -C
```

`dmesg` shows `probe: device id 4, vq size ...` from `virtio0`. The 4-vCPU
runs booted with `bash scripts/boot-via-uboot.sh -smp 4`.

The `fault` parameter breaks the driver on purpose, one bug at a time.
Load it with, for example, `insmod /lib/modules/armbridge_vrng.ko
fault=no_kick`. Each value below was run and gave the result shown.

| `fault=` | What the driver does wrong | What shows it |
| --- | --- | --- |
| `probe_fail` | Fails probe after setup | `probe ... failed with error -5` |
| `no_kick` | Never notifies the device | `read` fails after 1 s with `Connection timed out` |
| `lock_no_irqsave` | Takes the queue lock without disabling interrupts | lockdep: `inconsistent {IN-HARDIRQ-W} -> {HARDIRQ-ON-W} usage` on the first read |
| `sleep_in_cb` | Takes a mutex in the interrupt callback | `BUG: sleeping function called from invalid context` |
| `leak_on_remove` | Keeps a reference on remove | kmemleak: one 2048-byte object per unbind, allocated in probe |
| `skip_del_vqs` | Skips `del_vqs()` on remove | after unbind and bind, `/proc/interrupts` shows `virtio0, virtio0` |

Unbind and bind with
`echo virtio0 > /sys/bus/virtio/drivers/armbridge_vrng/unbind` and
`echo virtio0 > /sys/bus/virtio/drivers/armbridge_vrng/bind`. kmemleak
needs debugfs: `mount -t debugfs none /sys/kernel/debug`, then
`echo scan > /sys/kernel/debug/kmemleak` twice and
`cat /sys/kernel/debug/kmemleak`.

## Driver demos

The two driver demos need a Device Tree change that is made at the U-Boot
prompt. Interrupt the countdown, then type the commands from one of these
files:

- [`configs/armbridge-platform-demo.uboot.txt`](configs/armbridge-platform-demo.uboot.txt)
  adds an `armbridge,platform-demo` node for `armbridge_platform`.
- [`configs/armbridge-virtio-mmio.uboot.txt`](configs/armbridge-virtio-mmio.uboot.txt)
  changes the `compatible` of `virtio_mmio@a000000` so `armbridge_mmio_lab`
  matches it.

After boot, load the module from the initramfs, for example
`insmod /lib/modules/armbridge_platform.ko`.

## Known limitations

- The Device Tree edits for the driver demos are typed at the U-Boot prompt
  by hand.
- All timings come from QEMU TCG on a VM; only the ratios between runs mean
  anything.
