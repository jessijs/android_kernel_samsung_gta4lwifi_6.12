# Phase 1: minimal boot

## What the phase-1 image does

`boot.img` contains the 6.12 kernel, the gta4lwifi DTB and a tiny ramdisk
whose `/init` is `probe-init/init.c`. It **does not start Android**: it never
touches `/data`, `system` or `vendor`, so it cannot trigger a wipe prompt.

1. The kernel log is shown on the screen (simple framebuffer on the
   bootloader splash memory) and mirrored to ramoops.
2. After ~25 s the probe init prints a report: kernel version, cmdline,
   online CPUs, cpufreq, memory, eMMC partitions found and the list of
   devices whose driver probe was deferred.
3. If the eMMC works, it saves the whole kernel log to the `cache`
   partition as `k612/boot.log` (previous run in `k612/boot.prev.log`).
4. After 20 more seconds it reboots to recovery (TWRP).

If the kernel panics, the screen stops on the panic (`panic=0`): take a
photo, then hold **Vol Up + Power** until TWRP opens.

`dtbo.img` is a minimal overlay with the stock board-id (0x1000b). The stock
dtbo only applies to the stock 4.19 base DTB, so it must be swapped together
with `boot.img`.

## Requirements

* Unlocked bootloader, TWRP in `recovery`, verification-disabled `vbmeta`
  (the one already used for the OneUI 9 port).
* `adb` on the PC.

All commands below are for Windows `cmd`, run with the tablet in TWRP.

## 1. Backup (once)

```
mkdir C:\k612
adb shell dd if=/dev/block/bootdevice/by-name/boot of=/tmp/boot_backup.img
adb shell dd if=/dev/block/bootdevice/by-name/dtbo of=/tmp/dtbo_backup.img
adb pull /tmp/boot_backup.img C:\k612\boot_backup.img
adb pull /tmp/dtbo_backup.img C:\k612\dtbo_backup.img
```

Keep these two files. They are the way back.

## 2. Flash the 6.12 test images

Download the artifact of the latest successful workflow run and extract
`boot.img` and `dtbo.img` into `C:\k612`.

```
adb push C:\k612\boot.img /tmp/boot612.img
adb push C:\k612\dtbo.img /tmp/dtbo612.img
adb shell dd if=/tmp/boot612.img of=/dev/block/bootdevice/by-name/boot
adb shell dd if=/tmp/dtbo612.img of=/dev/block/bootdevice/by-name/dtbo
adb reboot
```

(Alternative: TWRP > Install > Install Image > `boot.img` > Boot, then
`dtbo.img` > DTBO. Or Odin AP with `gta4lwifi-6.12-phase1-odin.tar`.)

## 3. Watch and collect logs

Watch the screen. Possible outcomes:

| What you see | Meaning |
|---|---|
| Samsung logo and nothing else, then reboot loop | the bootloader rejected the image or the kernel died before the console; check pstore |
| Black screen / frozen logo | kernel died very early or framebuffer format wrong; check pstore |
| Scrolling text, `k612:` report, then reboot to TWRP | phase 1 works |
| Text stops on `Kernel panic` | take a photo, Vol Up + Power to TWRP |

Back in TWRP:

```
mkdir C:\k612\run1
adb pull /sys/fs/pstore C:\k612\run1\pstore
adb shell mount /cache
adb pull /cache/k612 C:\k612\run1\cache
```

`pstore` holds `console-ramoops-0` (kernel log of the 6.12 boot) and, after a
panic, `dmesg-ramoops-0`. If TWRP shows an empty `/sys/fs/pstore`, its kernel
may not expose ramoops; boot the restored 4.19 kernel with root and pull
`/sys/fs/pstore` from there instead (do it on the first boot after the test).

Send the whole `C:\k612\run1` folder (plus photos) for analysis.

## 4. Restore the 4.19 kernel

```
adb push C:\k612\boot_backup.img /tmp/boot_backup.img
adb push C:\k612\dtbo_backup.img /tmp/dtbo_backup.img
adb shell dd if=/tmp/boot_backup.img of=/dev/block/bootdevice/by-name/boot
adb shell dd if=/tmp/dtbo_backup.img of=/dev/block/bootdevice/by-name/dtbo
adb reboot
```

## Phase 1 is done when

* the 6.12 kernel log appears on screen,
* the report lists `mmcblk0` with its partitions,
* the log is saved in `cache:/k612/boot.log`,
* the device reboots to TWRP by itself.
