## QEMU initialization baseline

QEMU 8.2.2 was tested with virt-8.2, cortex-a53 and TCG,
using one virtual CPU and 512 MiB of guest RAM.

The machine entered the QEMU monitor successfully.
`info status` reported `paused (prelaunch)`, and `info cpus`
listed CPU #0. QEMU exited with status 0 after `quit`.

The guest CPU remained paused. No Linux kernel or root filesystem
was loaded during this test.