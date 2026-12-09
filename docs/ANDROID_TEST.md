# Phase 2: chain-loading the Android ramdisk

The CI image only carries the probe init. To try the ROM's own first-stage
init on 6.12, repack the boot image on the PC with the ROM ramdisk:

```
python pack.py boot --kernel Image.gz --dtb gta4lwifi.dtb ^
  --init init --extra bin/busybox=busybox ^
  --merge-ramdisk ramdisk.cpio --bootconfig bootconfig.txt ^
  --cmdline "<configs/cmdline-phase1.txt> bootconfig" -o boot_android.img
```

* `Image.gz`, `gta4lwifi.dtb`, `init`, `busybox` come from the CI artifact.
* `ramdisk.cpio` is the ramdisk of the ROM's boot.img (its `/init` is renamed
  to `/init.android`).
* `bootconfig.txt` is `configs/android/bootconfig.txt`. The ABL appends the
  downstream `androidboot.boot_devices=soc/4744000.sdhci`; first-stage
  init reads bootconfig before the command line, so the mainline path
  `soc@0/4744000.mmc` wins there.

What the probe init does when `/init.android` exists: starts the USB ACM
gadget, keeps a shell on it in a child (own mount namespace, busybox with
standalone applets so it survives the ramdisk being freed), saves dmesg to
`cache:/k612/android.log` every 15 s for 10 min, then `exec`s the Android
init as PID 1.
