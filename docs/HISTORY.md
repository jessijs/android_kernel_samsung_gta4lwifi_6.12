# Bring-up history

**Status:** 🟩 Phase 1 · 🟩 Phase 2 (USB shell, Android init + `/data` + APEX + Zygote, **adb**) · 🟩 Phase 3 (MSM DRM display, NT36523 panel, DCS backlight, Adreno 610, DMA-BUF heaps, **LineageOS 24 / Android 17 UI rendered on screen** via Mesa3D 26.2.3 Freedreno + `drm_hwcomposer` HWC3 + `minigbm_msm`) · 🟩 Phase 4 (Novatek NT36523 SPI touchscreen, Volume+ / Volume- / Power, smooth linear DCS backlight, `6.12.97-android16-4k-abT500XXS8CXG3-jersi`, multi-reboot stability) · 🟩 Phase 5 (`6.12-phase5-wifi-bt`: 🟩 5B Bluetooth DONE (own AIDL HAL `bt-hal-612`, real MAC, headset paired & connected); **Wi-Fi 2.4/5 GHz 11ac working live**, BT `hci0` probed; todo: boot auto-start + `btlinux` HAL) · ⬜ Phases 6–9

Test log of the 6.12 port on the SM-T500, newest last. Each entry: what was
flashed, what happened, the evidence (from `/proc/last_kmsg` ABL/XBL blocks,
`/sys/fs/pstore` and `cache:/k612/boot.log`) and the fix.

Useful fact: the Samsung ABL/XBL log of every boot attempt is kept in
`/proc/last_kmsg` (blocks `** XBL(n) **`). Read it from TWRP after any
failed boot: it shows why the bootloader refused to start the kernel, and the
TZ reset reason (`collect_rr_data : TZ OEM_RESET_REASON`) of the next boot.

## 🟩 Phase 1: minimal boot

| Build | Result | Evidence | Fix in next build |
|------:|--------|----------|-------------------|
| 1 | Stuck on Samsung logo with the debug strip | ABL: `ApplyOverlay: ufdt apply overlay failed`, `Error: Dtb overlay failed`, `Launching Download Mode`. Kernel never ran. | dtbo fragment `target-path = "/"` replaced by `target = <&soc>`: the ABL's old libufdt only handles label targets (all stock overlays use them). |
| 2 | Same screen | Overlay applied (`Apply Overlay total time`), then `ERROR: Could not get splash memory region node` and `ERROR: don't find TP node name-/soc/spi@4a80000/novatek@0, Device Tree update failed`. | Base DTB: stock-named `/reserved-memory/cont_splash_region@5c000000` and a disabled `/soc/spi@4a80000` with `himax_ts@0`, `novatek@0`, `focaltech@0` (ABL deletes `status` of the panel's touch node). |
| 3 | Logo, reboot loop | ABL reaches `Exit EBS`. pstore: 6.12 log up to 0.12 s, then warm reset; next XBL: `TZBSP_ERR_FATAL_NOC_ERROR`. | Debug build: `initcall_debug`, dd.c probe debug, uncached ramoops. |
| 4 | Loop | Last line: `probing driver sm6115-tlmm with device 500000.pinctrl`. | Reserve TLMM gpio 113 (upstream-only `ufs_reset`), print every gpio read in `msm_gpio_get_direction`, stock `pil_adsp` size (fixes reserved-memory overlap). |
| 5 | Loop | Gpios 0-13 read fine, reset on reading gpio 14 ctl (`0x50e000`). | `gpio-reserved-ranges = <14 4>, <113 1>` (14-17: QUP SPI owned by TZ). |
| 6 | Logo cleared, black screen with backlight, clean reboot to TWRP | **Phase 1 boot works**: `/init` ran, eMMC (HS200, 58.2 GiB, 115 partitions), `cache:/k612/boot.log` written, normal `PS_HOLD` reboot, no TZ error. Issues: watchdog `failed to get input clock`, cpufreq-hw `Failed to add OPPs`, splash dies when dispcc probes. | `clock-frequency` for `xo_board` (19.2 MHz) and `sleep_clk` (32764 Hz); `dispcc` disabled in phase 1. |
| 7 | Kernel log on screen, report, reboot to TWRP by itself | **Phase 1 done.** Watchdog bound, cpufreq-hw bound (cluster0 614.4 MHz, cluster1 2016 MHz), deferred list empty, no Oops/WARN, full 6.12 log in pstore, `reboot recovery` at 47.6 s. Only leftover: interconnect `sync_state() pending due to 1b8e300.pmu` (no bwmon driver, harmless). | Phase 2. |

### Device facts learned

* Download Mode with the logo and the coloured debug strip = the ABL refused
  something; see the end of the XBL block in `last_kmsg`.
* ABL "Device Tree update" requirements (from strings in the `abl`
  partition): `/chosen`, `/memory`, `/reserved-memory/cont_splash_region`
  (`reg` with 2+2 cells, ABL rewrites it), `/soc/spi@4a80000/<touch>@0` for
  the panel's touch IC (`hx83102e` -> himax_ts, `nt36523` -> novatek,
  `ft8201ab` -> focaltech). Optional: `/firmware/android/fstab`,
  `/reserved-memory/demura_region_*`, `/mem-offline`.
* TZ-protected TLMM pins: 14-17. The downstream 4.19 driver has 113 gpios
  and never reads their registers at probe; upstream reads all of them.
* `boot_backup.img` taken on 08/12 is the 5.10.237 port kernel, not stock.

## 🟩 Phase 2: regulators, USB, Android ramdisk, adb (DONE)

🟩 Step 1: USB peripheral with a serial shell (CDC ACM gadget + busybox).
🟩 Step 2: Android first/second stage, `/data` (FsCrypt), APEX, Zygote and **`adb`** (`4e00000.dwc3`).

| Build (run) | Result | Evidence | Fix in next build |
|------:|--------|----------|-------------------|
| 8 (12) | No COM port | boot.log written before the USB step; no record. | Save `usb.log` with UDC/dwc3 state every 15 s. |
| 9 (14) | No COM port, clean reboot | `link acm: No such file or directory`, `failed to start k612: -22`. configfs resolves symlink targets from the cwd. | Absolute symlink target. |
| 10 (16) | Gadget bound, no COM port | `dwc3 4e00000.usb: failed to enable ep0out`, UDC `not attached`. | `qcom,select-utmi-as-pipe-clk` (USB2-only PIPE clock), regdump + dwc3 trace in usb.log. |
| 11 (17) | ✅ **COM port on Windows, `k612#` shell over USB** | UDC `configured`, `high-speed`; trace: `Set Endpoint Configuration --> Successful`, Get Device Descriptor answered; L4 925 mV, L12 1.8 V, L15 3.0 V supplying the qusb2 phy. | - |
| 12 (21) | Stopped at `android: exec /init.android`; Windows USB unknown device | Live test via `unshare -m` on COM7 showed two causes: (1) `mount("sysfs", "/sys", ...)` failed with `EBUSY`; (2) ROM's `/init` is Android 11 (API 30) and ignores `/proc/bootconfig`, so it looked for `soc/4744000.sdhci` from ABL cmdline instead of `soc@0/4744000.mmc`. | Sync child `unshare` + unmount `/sys` & `/proc` before `exec /init.android`; rename `soc@0` → `soc` and `mmc@4744000` → `sdhci@4744000` in `sm6115.dtsi`. |
| 13 (25) | ✅ **First stage + `super` + SELinux + second stage reached**; kernel Oops at 26.27 s (`T265`) | `/sys/devices/platform/soc/4744000.sdhci` confirmed; `metadata`, `system` (`dm-0`), `vendor` (`dm-1`), `product` (`dm-2`), `odm` (`dm-3`) mounted; `SwitchRoot` to `/system`; SELinux loaded; `servicemanager`, `hwservicemanager`, `vndservicemanager`, `boringssl_self_test`, `init.*.rc`, `/cache` mounted; Oops `Unable to handle kernel paging request at virtual address ffffffc082bc0013` froze on line 1; `pstore` lost to PS_HOLD DRAM bit-flips (`ecc=0`) and `FreeRamdisk()` detached child `/proc`. | Isolate helper child in a `tmpfs` chroot in `probe-init/init.c` and enable `ecc-size = <16>` in `ramoops@71300000` to capture the full Oops Call trace. |
| 14 (26) | ✅ **Oops root cause captured** via `pstore` (`ecc-size = 16`) + `tmpfs` chroot on COM7 | `console-ramoops-0` (3,160 ECC-corrected bytes) showed ARM64 Alignment Fault (`ISS=0x61`) at `0x71380013` (`ramoops` pmsg region) in `write_pmsg` → `ramoops_pstore_write_user` → `__arch_copy_from_user`: `mem-type = <1>` (Device memory) forbids unaligned writes when Android writes `/dev/pmsg0`. | Change `mem-type = <1>` to `mem-type = <0>` (write-combine / Normal NC) while keeping `ecc-size = <16>`. |
| 15 (27) | ✅ **Android booted past 26 s: `/data` (`f2fs`), APEXes and HALs up**; clean reboot to TWRP after ~1 min | No kernel Oops. `/data/tombstones` recorded crashes only in `display.composer-service` (Phase 3) and `camera.provider@2.4` (Phase 8), with `/apex/com.android.runtime` and `vndk.v30` loaded. `adbd` did not bind because `/vendor/etc/init/hw/init.target.rc` sets `sys.usb.controller=4e00000.dwc3` (while 6.12 exposed `4e00000.usb`) and `probe-init` held the UDC with the ACM gadget. | Rename `usb@4e00000` → `dwc3@4e00000` in `sm6115.dtsi`, ensure `CONFIG_USB_CONFIGFS_F_FS=y` in fragment, and add `k612.adb` cmdline flag in `probe-init` to leave UDC free for `adbd` (Plan B: `androidboot.usbcontroller=4e00000.usb`). |
| 16 (28) | `dwc3 4e00000.dwc3` probed cleanly; `adb` did not enumerate yet | `boot.log` confirmed `4e00000.dwc3` and empty deferred list. | Add `save_pstore_to_cache()` in `probe-init` to persist `/sys/fs/pstore/*` (ECC=16) to `cache:/k612/` on the next 6.12 boot. |
| 17 (29) | ✅ **Phase 2 done: `adb` working on Android 6.12** (`R9XNA0F4FTL device`, `Linux localhost 6.12.97-gta4lwifi+`, 6.4 MB `logcat`) | `pstore_console-ramoops-0.log` revealed: (1) `loglevel=8 ignore_loglevel` stalled boot ~50 s printing `LibBpfLoader` on `fbcon` (switched to `loglevel=4`); (2) `udc 4e00000.dwc3: failed to start g1: -19` (`-ENODEV`) because `persist.sys.usb.config=mtp,adb` linked `ffs.mtp` without Java `MtpService` (no display yet). Switching `persist.sys.usb.config` to `adb` brought `adbd` online in ~31 s with `/data` (FsCrypt), `/vendor/firmware_mnt`, `/vendor/dsp`, `/vendor/bt_firmware`, APEXes and `Zygote` running. | Phase 3 (Display / backlight / Adreno 610). |

## 🟩 Phase 3: native display, backlight, Adreno 610 & Android 17 UI (DONE)

🟩 Step 3A: Native MSM DRM (DPU `0x60030000` + DSI0 14nm PHY) + Novatek NT36523 LCE Panda panel (`1200x2000@60Hz`, 405 DCS init commands verified against stock `dtbo_backup.img`) + DCS backlight (`512` → `3500` verified visually).
🟩 Step 3B: Adreno 610 GPU (`5900000.gpu`, `a630_sqe.fw` + `a610_zap.mdt` authenticated by TZ, `gpu-initialized: 1`, `revision: 610 (6.1.0.0)`, `rptr=17/wptr=17`, `devfreq` 320–950 MHz) + `/dev/dri/card0` & `/dev/dri/renderD128` + DMA-BUF heaps (`/dev/dma_heap/{system,system-uncached,reserved}`).
🟩 Step 3C: Mainline Android graphics stack on LineageOS 24.0 (Android 17 `userdebug`) rendered live on screen: **Mesa3D 26.2.3 Freedreno (`FD610`, OpenGL ES 3.2) + Turnip Vulkan**, **`drm_hwcomposer` HWC3** (`0` failed atomic commits), and **`minigbm_msm` Gralloc 4.0** (`mapper@4.0` + `allocator@4.0`).

| Build (run) | Result | Evidence | Fix in next build |
|------:|--------|----------|-------------------|
| 18 (32) | ✅ **Native MSM DRM display + NT36523 panel + DCS backlight working on first try** | `dpu hardware revision:0x60030000`, `DSI-1 connected 1200x2000`, `fb0: msmdrmfb`, `/sys/class/backlight/5e94000.dsi.0` (`512` → `3500` visually confirmed), `deferred: (empty)`. `pm6125_l9` (1.8 V) + `pm6125_l18` (1.232 V), TLMM GPIO 81 (reset) + GPIO 71 (`vcc-gpios`). | Enable `&gpu` and drop `chosen/framebuffer@5c000000` so `msm` registers as `/dev/dri/card0`. |
| 19 (33) | ✅ **Adreno 610 GPU initialized + `/dev/dri/card0` & `renderD128` active** | `bound 5900000.gpu`, `loaded qcom/a630_sqe.fw`, `loaded qcom/a610_zap.mdt`, debugfs `gpu-initialized: 1`, `revision: 610 (6.1.0.0)`, `rptr: 17 / wptr: 17`, `devfreq` 320–950 MHz (7 OPPs, speed bin 2), `deferred: (empty)`. | Enable `CONFIG_DMABUF_HEAPS_SYSTEM=y` and `CONFIG_DMABUF_HEAPS_CMA=y` for Android gralloc/minigbm. |
| 20 (34) | ✅ **DMA-BUF heaps active + LineageOS 24 (Android 17) booted stably on 6.12 with native `adb`** | `/dev/dma_heap/{system,system-uncached,reserved}` active. Fixed 4 legacy 4.19 ROM blockers: `/vendor/etc/cgroups.json` (`schedtune` optional), `fstab` without ICE, 4 KB software Keymaster 4.0 shim (`libskeymaster4device.so` → `libkeymaster4.so`), and removed `ro.bpf.kver_override=5.10.239` in `/product/etc/build.prop` (`netd1shot` `getsockoptTest()` abort). All 38 APEXes, `keystore2`, `netd`, `zygote`, `adbd` running stably. | Build & deploy Mesa3D 26.2.3 Freedreno/Turnip + `drm_hwcomposer` HWC3 + `minigbm_msm` Gralloc 4.0 in `/vendor`. |
| 21 (3C) | ✅ **Phase 3 DONE: LineageOS 24 (Android 17) UI rendered live on screen on Linux 6.12.97** | Built Mesa3D 26.2.3 Freedreno/Turnip + `drm_hwcomposer` HWC3 + `minigbm_msm` Gralloc 4.0 via CI (`build-gfx-phase3c.yml`, adding `backend_mock.c` + `virtgpu*.c` to `libminigbm_gralloc_msm.so`). Verified `GLES: freedreno, FD610, OpenGL ES 3.2 Mesa 26.2.3`, `1200x2000 @ 60 Hz`, `0` failed HWC atomic commits. Key Android 17 + 6.12 fixes: `vendor.minigbm.avoid_ubwc=true` + `ro.vendor.hwc.use_overlay_planes=0` + `ro.vendor.hwc.drm.avoid_using_alpha_bits_for_framebuffer=1` (resolved black physical panel), `sys.use_memfd=true` (replaced removed `/dev/ashmem`), 64-bit-only `ro.zygote=zygote64` + `abilist=arm64-v8a` (matching 64-bit Mesa build), and clean `/data` Format Data (resolved 4.19 QSEECOM `INVALID_KEY_BLOB` in `LockSettingsService`). | Phase 4 (Novatek touchscreen `spi@4a80000`, buttons, PMI632 vibrator). |

## 🟩 Phase 4: touchscreen, hardware buttons & backlight/stability polish (DONE)

🟩 Touchscreen: Novatek NT36523 SPI (`qupv3_id_0` / `spi0`, 9.6 MHz, Reset GPIO 31, IRQ GPIO 80, `novatek_ts_fw_lce_panda.bin` cached in RAM for fast screen wake via mainline `drm_panel_follower`).
🟩 Hardware buttons: Power & Volume- (PMIC PON) + Volume+ (`gpio-keys` on `pm6125_gpios` pin 5 `GPIO_ACTIVE_LOW`). *(Hardware note: SM-T500 Wi-Fi has no vibration motor.)*
🟩 Backlight & stability polish: smooth flicker-free linear DCS backlight (`scale=linear`, min clamp 45, `vendor.hwc.drm.min_display_brightness=0.012`), instant Power wake, ~94% idle CPU, persistent multi-reboot stability (`z_softkm_clean.rc` resetting Keystore + `spblob` cleanly), custom kernel name `6.12.97-android16-4k-abT500XXS8CXG3-jersi`.

| Build (run) | Result | Evidence | Fix in next build |
|------:|--------|----------|-------------------|
| 22 (47 / `48483615202`) | ✅ **NT36523 SPI touchscreen & Volume+ working on first try** | Adapted `map220v/sm8150-mainline` NT36523 SPI driver for Linux 6.12 (`drm_panel_follower` `.panel_prepared`/`.panel_unpreparing`, OF IRQ, `devm_gpiod_get_optional`, `novatek_ts_fw_lce_panda.bin` packed in ramdisk `lib/firmware/`). Touch, Power, Volume+ and Volume- verified live on LineageOS 24. | Cache 192 KB FW in RAM for fast wake, add custom `CONFIG_LOCALVERSION`, clamp min backlight 45 + restore `MIPI_DSI_MODE_LPM` on error. |
| 23 (48 / `48612421733`) | ✅ **`6.12.97-android16-4k-abT500XXS8CXG3-jersi+` booted; 2nd-reboot & 150% CPU bugs fixed** | Fixed 2nd-boot Keystore loop (`stop keystore2` + wipe `/data/misc/keystore/*`, `spblob`, `locksettings.db*` + `start keystore2` in `z_softkm_clean.rc`, verified `sys.boot_completed=1` across consecutive reboots). Disabled unbrought-up Phases 7/8 loops (`adsprpcd`, `sscrpcd`, `cdsprpcd` — keeping `sensors@2.0-service-multihal` active for `SystemServer`), dropping CPU from ~150% burn to 94% idle. Root-caused non-linear slider compression (`1% -> 1610/4095`): upstream `nt36523` reported `scale=non-linear`, causing `drm_hwcomposer` to stack `HlgOetf()` on top of Android's slider curve. | Switch `nt36523_create_backlight()` to `BACKLIGHT_SCALE_LINEAR` + tune `/vendor/build.prop` (`min_display_brightness=0.012`, `supports_background_blur=0`, `latch_unsignaled=1`). |
| 24 (49 / `48639901765`) | ✅ **Phase 4 DONE: smooth linear backlight, responsive touch/Power/Volume+/-** | Verified `uname -r` = `6.12.97-android16-4k-abT500XXS8CXG3-jersi+`, `scale=linear`, `brightness=50` at minimum (`50..4095` smooth with zero flicker/blackout), instant Power wake without ghost backlight delay, Volume+ and Volume- working. Fine animation/ZRAM tuning deferred to Phase 9. | Phase 5 (Wi-Fi / Bluetooth WCN3950/3990). |

## 🟩 Phase 5: Wi-Fi & Bluetooth — WCN3950/WCN3990 (DONE 2026-12-11, branch `6.12-phase5-wifi-bt`)

🟩 Step 5A (Wi-Fi — DONE & persistent across reboots): `wlan0` (`ath10k_snoc` + `remoteproc_mpss` `modem.mdt` + static `rmtfs -P -s` on `/dev/qcom_rmtfs_mem1` + `/dev/wlan` auto-created at boot, legacy `cnss-daemon`/`vendor.qrtr-ns` disabled in `init.qcom.rc`) auto-connects on every boot to **2.4 GHz + 5 GHz (802.11ac, 433 Mbps)**, Android `IS_VALIDATED`, `ping 1.1.1.1` 44 ms / `curl https://www.google.com` 200 OK, LineageOS Updater verified.
🟩 Step 5B (Bluetooth — DONE: own AIDL HAL `bt-hal-612`, headset paired & connected): `uart3` (`4a8c000.serial`, `gpio8..11`, `swctrl-gpios` GPIO 87, `qcom,wcn3990-bt`) probed cleanly creating `/sys/class/bluetooth/hci0` + `rfkill0`. Todo: validate `hci0` FW load (`qca/crbtfw21.tlv` + `crnv21.bin`) and build/deploy mainline `btlinux` HAL (`android.hardware.bluetooth@1.0::IBluetoothHci/default` via `HCI_CHANNEL_USER`).

| Build (run) | Result | Evidence | Fix in next build |
|------:|--------|----------|-------------------|
| 25 (52 / `48657587562`) | MPSS `modem.mdt` booted, `hci0` created on `uart3`, `ath10k_snoc` bound; MPSS hit 40 s watchdog (`DOG detects stalled initialization`) | `qcom_smd_qrtr` bound on `IPCRTR`; `pd-mapper` (64) and `tftp_server` (4096) worked natively over QRTR; `/dev/uio*` empty because vendor `rmt_storage` expects 4.19 UIO while 6.12 uses `qcom_rmtfs_mem` (`/dev/qcom_rmtfs_mem1`). Fixed `BT_HCIUART`/`BT_QCA` built-in via `CONFIG_POWER_SEQUENCING=y` + busybox download mirror fallback. | Enable `CONFIG_QCOM_RMTFS_MEM=y` and build static ARM64 `rmtfs` + `qrtr-lookup` (`build-phase5-daemons.yml`, run `48662666476`). |
| 26 (53 / `48661544759`) | `rmtfs` served `modemst1/2/fsg` via `0x89b01000`; WCN3950 (`chip_id 0x150`, `soc_id 0x40670000`) answered QMI (`WLAN.HL.3.2.4-00921`); crashed in `whal_main.c:whalAttach:176` | `regulator_summary` showed `l8=400 mV` (`use=0`), `l16=1704 mV` (`use=0`), `l17=1152 mV` (`use=0`) — `ath10k_snoc` only enables vregs after `FW_READY_IND`, leaving RF unpowered during `whalAttach()`. | Fix stock RF voltages (`l8=640 mV`, `l16=1800 mV`, `l17=1304 mV`, `l23=3312 mV`) with `regulator-always-on;` in DTS. |
| 27 (54 / `48674137208`) | ✅ **Wi-Fi 2.4 & 5 GHz (802.11ac, 433 Mbps) WORKING LIVE!** | Stopping legacy `cnss-daemon` (which was also sending duplicate `bdwlan.bin` over QMI `WLFW`) stopped `whalAttach:176` completely; `wlan0` registered (`htt-ver 3.94`). Creating char device `/dev/wlan` (`mknod -m 0666 /dev/wlan c 1 3`) satisfied LineageOS `android.hardware.wifi-service` (`WIFI_DRIVER_STATE_CTRL_PARAM`). Connected to 5 GHz 802.11ac (`IS_VALIDATED`, `curl https://google.com` 200 OK). | Automate Wi-Fi on boot (`/vendor` `.rc`), test `hci0` FW + deploy `btlinux` HAL, merge Phase 5 PR. |

| 28 (`48877210009`, daemons) | ✅ **BT radio validated over `HCI_CHANNEL_USER`** | `hci_probe` (commit `5274f81`): `QCA SOC Version 0x40020150`, ROM `0x0201`, `Downloading qca/crbtfw21.tlv` + `qca/crnv21.bin`, `QCA setup on UART is completed`, `HCI_Reset` ok, HCI/LMP ver 10 (BT 5.1), manufacturer 29. NVM BD_ADDR is a placeholder; writing the real one from `/efs/bluetooth/bt_addr` with QCA vendor `0xFC14` works. Android 17 asks for AIDL `IBluetoothHci/default` first, then HIDL 1.0; vendor `qti` HAL is disabled and needs `/dev/ttyHS0`. | Build AOSP default AIDL Bluetooth HAL (NDK) with `0xFC14` BD_ADDR write, install via in-place `.rc` + `manifest.xml` edits. |
| 29 (`48878683741`, bt-hal) | ✅ **Bluetooth ON in LineageOS 24 Settings with the real MAC** | Own minimal AIDL `android.hardware.bluetooth.IBluetoothHci/default` (`tools/bt_hal/bt_hal_612.cpp`, commits `23d807a`..`821604d`, NDK + AOSP v1 frozen stubs, VINTF stability) at `/data/vendor/firmware_612/bt-hal-612`. Installed with 0 new inodes: `android.hardware.bluetooth@1.0-service-qti.rc` and `vendor/etc/vintf/manifest.xml` (HIDL entry → AIDL) rewritten in place through a temporary rw dm-linear mapping of `vendor`. After reboot: `BD address set to 8C:E5:..:D3:19`, `hci0 ready`, `bluetooth_manager State: ON`, off/on cycle OK. | Pairing/audio test; SELinux denials are only tolerated because the kernel is permissive. |

Headset test (2026-12-11): DAPON H02D bonded (BR/EDR, 16-byte encryption), ACL up, A2DP/HFP profiles connected. Audio routing itself depends on Phase 7 (ADSP/LPASS).

Phase 5 merged in PR #6 (`29e3085`).

## 🟨 Phase 6: battery, charging & USB-C — PMI632 (IN PROGRESS, branch `6.12-phase6-battery`)

| Build (run) | Result | Evidence | Fix in next build |
|------:|--------|----------|-------------------|
| 30 (`48882825907`) | ✅ **PMI632 probed, ADC5 readings live, hardware charging confirmed** | `pmi632.dtsi` (SID 2/3) + `QCOM_SPMI_ADC5`, `QCOM_SPMI_TEMP_ALARM`, `NVMEM_SPMI_SDAM`. `vbat_sns` 4.276 V and `usb_in_v` 4.93 V on PC USB; unplugging drops VBAT to ~4.195 V, replugging brings it back to 4.255 V. Type-C/VBUS kept disabled, `dwc3` stays peripheral. | 6A-2 `qcom,pmi632-typec` + role switch, 6B SMB5 charger (stock `fv-max` 4.40 V, `fcc-max` 3.0 A), 6C QG fuel gauge (no mainline driver), 6D health HAL. |
| 31 (`48887909925`) | 🟡 **SMB5 charger driver probed, Android shows Charging, level stuck at 50%** | New `pmi632_chg_lite` (patch 0004): read-only power_supply over the PMI632 SMB5 block (`charger@1000`, IRQ usbin-plugin, ADC `vbat_sns`/`usb_in_v`). Never writes charger registers, charging stays on ABL settings. `pmi632-usb` online=1 SDP 4.96 V; `battery` Charging/Good. Capacity stuck at 50: `iio_read_channel_processed()` returns `IIO_VAL_INT` (1) on success and was treated as an error. | Treat rc < 0 as error; add USB `current_max`/`voltage_max`. |
| 32 (`48891762928`) | ✅ **6B done: Charging + real level** | `battery` capacity 83%, `dumpsys battery`: USB powered, status 2, level 84, max charging current 500 mA / 5 V. Level is an OCV estimate (fixed 25 °C temp) until 6C. Side note: double-tap-to-wake (DT2W) confirmed working on 6.12 (NT36523 wakeup gesture, patch 0002). | 6C QG fuel gauge, 6D health HAL, 6A-2 Type-C. |

