# Phase 2: chain-loading the Android ramdisk and `adb`

The CI image only carries the probe init. To boot the ROM's own first-stage
init on 6.12, repack the boot image on the PC with the ROM ramdisk:

```
python pack.py boot --kernel Image.gz --dtb gta4lwifi.dtb ^
  --init init --extra bin/busybox=busybox ^
  --merge-ramdisk ramdisk.cpio --bootconfig configs/android/bootconfig.txt ^
  --cmdline "console=tty0 loglevel=4 printk.devkmsg=on clk_ignore_unused pd_ignore_unused oops=panic panic=10 fbcon=rotate:0 k612.adb androidboot.hardware=qcom bootconfig" ^
  -o boot_android_adb.img
```

* `Image.gz`, `gta4lwifi.dtb`, `init`, `busybox` come from the CI artifact.
* `ramdisk.cpio` is the ramdisk of the ROM's `boot.img` (its `/init` is renamed
  to `/init.android`).
* `scripts/apply_overlay.sh` renames `soc@0` -> `soc`, `mmc@4744000` ->
  `sdhci@4744000`, and `usb@4e00000` -> `dwc3@4e00000` in `sm6115.dtsi`, so
  `/sys/devices/platform/soc/4744000.sdhci` and `/sys/class/udc/4e00000.dwc3`
  match the Samsung ABL cmdline, ROM `fstab.emmc` and vendor `init.target.rc`.
* Use `loglevel=4` (instead of `loglevel=8 ignore_loglevel`) for Android boots:
  otherwise `LibBpfLoader` debug spam on `fbcon` stalls boot by ~50 s.
* Passing `k612.adb` leaves `4e00000.dwc3` free for Android's `adbd`
  (`/config/usb_gadget/g1`). Without `k612.adb`, the probe init binds the CDC
  ACM gadget (`COM` shell) in an isolated `tmpfs` chroot child before
  unmounting `/sys` and `/proc` and `exec`ing `/init.android`.
* On every 6.12 boot, the probe init copies `/sys/fs/pstore/*` (ECC=16) to
  `cache:/k612/pstore_*.log` so the previous 6.12 boot log can be read from
  TWRP.
* Note: while display/Framework (`MtpService`) is not up yet (Phase 3),
  `persist.sys.usb.config` must be `adb` (not `mtp,adb`), otherwise unready
  `ffs.mtp` causes `udc 4e00000.dwc3: failed to start g1: -19`.
