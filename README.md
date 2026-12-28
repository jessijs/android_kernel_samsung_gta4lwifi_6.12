# Linux 6.12 for Samsung Galaxy Tab A7 10.4 Wi-Fi (SM-T500, gta4lwifi)

Bring-up of a modern kernel (Android Common Kernel `android16-6.12`) on the
SM-T500 (Qualcomm SM6115 / Snapdragon 662 "bengal", PM6125, eMMC).
The stock and current custom kernel is 4.19 (non-GKI, downstream Qualcomm).

## Status (2026-12-27)

🟩 confirmed on the tablet · 🟨 in progress or in test · ⬜ open

Phases 1 to 12 are done: display, touch, Wi-Fi, Bluetooth, battery and charging,
audio, sensors, cameras, TrustZone, KernelSU-Next, SELinux enforcing, and the
Qualcomm GPU and camera drivers. The
[roadmap](#roadmap) has the details of each one.

The work now is **HyperOS 4 (Android 17) on this kernel**, on the branch
[`6.12-hyperos4-final`](https://github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12/tree/6.12-hyperos4-final).
The KGSL driver, the Qualcomm camera driver, the CW2017 battery gauge and the
faster boot are already in `main`. Hardware video, the sound, system call and
brightness fixes and deep sleep are still on their branches (phases 13 to 15).
There is no public package yet.

| Part | Status | Notes |
|------|--------|-------|
| GPU: Qualcomm KGSL + Adreno driver | 🟩 | Fewer late frames than Mesa in Recents and when opening apps |
| Cameras: Qualcomm Spectra driver + stock CamX | 🟩 | Photos on both, 1080p video on the rear one |
| Sound | 🟩 | Retries the clock votes that the audio DSP refuses at boot |
| Screen-lock PIN after a reboot | 🟩 | Keys kept in TrustZone |
| Brightness slider | 🟩 | From 31 to 62 frames per second |
| Hardware video decoding | 🟩 | 1080p in Firefox, H.264, H.265 and VP9 (the chip has no AV1) |
| Drain with the screen off | 🟨 | About 1.4 % per hour before the fix. The main processor now powers down in sleep; the new drain is being measured |
| Scrolling and app drawer | 🟨 | Small stutters, being tuned |
| Final package | ⬜ | |

Measurements and evidence: [docs/HYPEROS4.md](docs/HYPEROS4.md).

This repository is **not** a full kernel tree. It is an *overlay*:

```
configs/gta4lwifi.fragment      kernel config on top of gki_defconfig
configs/cmdline-phase1.txt      kernel command line written into boot.img
dts/qcom/                       device tree for gta4lwifi (on top of upstream sm6115.dtsi)
patches/                        patches applied to ACK (NT36523 LCE Panda panel + linear backlight + SPI touchscreen, PMI632 charger/fuel gauge, ADC5 battery thermistor channels)
kgsl/                           Kconfig and patches for the Qualcomm KGSL driver (fetched by CI, off by default)
camera/                         Kconfig and patches for the Qualcomm Spectra camera driver (fetched by CI, used only with the -camx device tree)
probe-init/init.c               tiny static /init used by the phase-1 boot image
scripts/apply_overlay.sh        copies the overlay into an ACK checkout
scripts/pack.py                 builds boot.img (header v2, stock layout) and dtbo.img
.github/workflows/build.yml           CI kernel build (GitHub Actions + ccache)
.github/workflows/build-gfx-phase3c.yml CI Phase 3C graphics stack (Mesa Freedreno + drm_hwcomposer + minigbm)
docs/HYPEROS4.md                HyperOS 4 on this kernel: what is confirmed, in test and open
docs/HISTORY.md                 test log of every phase
docs/PHASE1.md                  how to back up, flash, collect logs and restore
```

CI fetches ACK from `android.googlesource.com/kernel/common`, applies the
overlay, builds `Image.gz` + DTB with clang, and packs `boot.img`, `dtbo.img`
and an Odin tar. Every push to `main` (or a `6.12-*` branch) triggers a build, and it can be started by hand from the Actions tab;
artifacts are attached to the workflow run.

Reference for hardware details (read-only): the 4.19 tree
[jessijs/android_kernel_samsung_gta4l_js](https://github.com/jessijs/android_kernel_samsung_gta4l_js)
(`16.0-enforcing-oneui9`), especially the decompiled stock DTs
`arch/arm64/boot/dts/vendor/qcom/bengal.dtsi` (base, msm-id 0x1a1/0x1bc) and
`P85946-qrd-overlay.dts` (dtbo, board-id 0x1000b).

## Roadmap

| Phase | Goal | Status |
|------:|------|--------|
| 1 | Minimal boot: CPU, clocks, RPM, eMMC, splash framebuffer console, ramoops | 🟩 done (build 7), see [docs/HISTORY.md](docs/HISTORY.md) |
| 2 | Regulators (PM6125 via RPM), USB peripheral (adb), boot Android ramdisk | 🟩 done (run29): regulators + USB serial shell + Android ramdisk + `/data` + APEX + Zygote + **adb** |
| 3 | Display (MSM DRM + DSI panel driver), backlight, Adreno 610, Android graphics | 🟩 done (runs 32–34 + Phase 3C): DPU + DSI0 + NT36523 (`1200x2000@60Hz`), DCS backlight, Adreno 610 (`FD610`, `devfreq` 320–950 MHz) on `/dev/dri/card0` & `renderD128`, DMA-BUF heaps, **LineageOS 24 (Android 17) fully booted to UI on screen** with Mesa3D 26.2.3 Freedreno (GLES 3.2) + Turnip + `drm_hwcomposer` HWC3 + `minigbm_msm` Gralloc 4.0 |
| 4 | Touch, buttons, backlight polish | 🟩 done (runs 47–49): Novatek NT36523 SPI touchscreen (`spi0`, Reset GPIO 31, IRQ GPIO 80, RAM-cached FW for fast wake via `drm_panel_follower`), Volume+ (`pm6125_gpios` pin 5 `gpio-keys`) + Power/Volume- (PMIC PON), smooth linear DCS backlight (`BACKLIGHT_SCALE_LINEAR`, min clamp 45), custom `CONFIG_LOCALVERSION="-android16-4k-abT500XXS8CXG3-jersi"`, multi-reboot stability (SM-T500 Wi-Fi has no vibration motor) |
| 5 | Wi-Fi / BT (WCN3950/3990: `ath10k_snoc` + `remoteproc_mpss` + `hci_qca`) | 🟩 done (`6.12-phase5-wifi-bt`, runs `48674137208` / `48878683741`): **🟩 5A Wi-Fi 100% DONE** (`wlan0` 2.4/5 GHz 802.11ac 433 Mbps, auto-connects on every boot via `rmtfs -P -s` + `/dev/wlan` + `l8/l16/l17/l23` always-on, legacy `cnss-daemon`/`qrtr-ns` disabled); **🟩 5B Bluetooth DONE (own AIDL HAL `bt-hal-612`, real MAC, headset paired & connected)**: `hci0` + `rfkill0` probed on `uart3`, 🟩 radio + FW validated with `hci_probe` (`crbtfw21.tlv` + `crnv21.bin`, BT 5.1, real MAC from `/efs` via `0xFC14`), 🟩 own AIDL HAL `bt-hal-612`: Bluetooth ON in Settings with real MAC; merged in PR #6 (`29e3085`) |
| 6 | Battery, charging, USB-C / PD (PMI632) | 🟩 done (`6.12-phase6-battery`, merged in PR #7 `c6fe3d1`): 🟩 6A PMI632 ADC5/temp-alarm live (`vbat_sns`, `usb_in_v/i`), hardware charging confirmed on 6.12; 🟩 6B read-only SMB5 charger driver (`pmi632-usb` + `battery` power supplies, Android shows Charging, voltage-based level; DT2W also confirmed working; SMB5 watchdog petted so charging no longer stops after ~2 min); 🟩 6D health HAL reads the new supplies with proper SELinux labels; 🟩 6C fuel gauge: QG coulomb counter with the stock 7040 mAh Lishen profile (real %, `current_now`, `charge_counter`), SOC kept in the stock QG SDAM slot across reboots, 1.55 A input limit on wall chargers (no more "slow charging"); 🟩 PM6125 RTC (read-only, QTI `time_daemon` keeps the offset: correct time at boot without network); 🟩 6A-2 PMI632 Type-C (TCPM, no PD) + dwc3 dual role: device mode (adb/MTP) and OTG host with 5 V VBUS (USB pendrive mounts; vold fstab path pattern fixed in place); 🟩 battery temperature from the BAT_THERM 30k NTC (stock table, implausible readings fall back to 25 °C); 🟩 SoC thermal: TSENS on, CPU clusters throttle at 90/95 °C, GPU throttles, critical shutdown at 110 °C |
| 7 | Audio (ADSP, LPASS, codec) | 🟩 done (`6.12-phase7-audio`, merged in PR #8 `79cf61f`): 🟩 7A ADSP + APR + LPASS LPI pinctrl; 🟩 7B speakers: own `fs18xx` driver for the 4 FourSemi amps on PRI_MI2S, `gta4lwifi` sound card, `tinyplay` heard on all 4 speakers; 🟩 7C headset/mics: WCD9370 on SoundWire (lpasscc-sm6115, LPASS macros, swr0/swr1), both buses enumerate, headset jack input present, voice recording confirmed (wired headset untested); 🟩 7D own legacy audio HAL `audio_hw_612` (tools/audio_hal): Android audio plays on the speakers (music, YouTube), hardware volume keys work |
| 8 | Sensors, suspend, battery life | 🟩 done (`6.12-phase8-sensors`, merged in PR #9 `f9ebdd8`): 🟩 8A sensors: upstream FastRPC (`/dev/fastrpc-adsp`) + static `hexagonrpcd` serving the ADSP sensorspd instead of `sscrpcd` (`tools/sensors`), 30 SSC sensors in Android (32 with 8D) (bmi26x accelerometer/gyroscope, mmc5603x magnetometer, hall, grip, Qualcomm fusion), auto-rotate works; 🟩 8B SELinux: every wakeup source labelled `sysfs_wakeup` (`tools/selinux`), 0 `system_suspend`/`hal_health` denials; 🟩 8D ambient light sensor (STK3329 on the SSC needs PM6125 L21 2.4 V always on, as on 4.19): auto-brightness works, 32 sensors; 🟩 8E suspend: `hexagonrpcd` stops 30 s after boot (with it running the first suspend crashed the ADSP sensor process and froze the tablet) and patch `0011` restores the dwc3 UTMI PIPE clock and VBUS override on resume, so adb survives suspend (boot `p8e_v2`); 🟩 8F the BT UART RX wakeup (GPIO 11) is edge-falling instead of level-high, which woke the tablet ~3.6 times/s in suspend (boot `p8f_v1`); 🟩 test without cable, AOD off: 44 suspends in 2h10 with 8F (sleep figure not valid, see [the correction](docs/HYPEROS4.md#correction-sleep-figures-before-2026-12-27)). 8C cameras moves to its own phase (S5K4H7 rear, S5K5E9 front: no mainline drivers; QCM2290 CAMSS needs a backport; libcamera) |
| 9 | Cameras | 🟩 done (`6.12-phase9-camera`): 🟩 9.1 CAMSS from Linux v6.18 (first release with QCM2290/SM6115) builds on 6.12 (patches `0012`/`0013`) and probes with CCI: 2 CSIPHY, 2 CSID, 2 VFE, 8 video nodes, 2 CCI I2C buses (boot `p9a_v1`); 🟩 9.2 rear camera found: S5K4H7 answers chip ID `0x487B` on CCI master 0 at 0x10 (MCLK0 gpio20 19.2 MHz, reset gpio18, rails enabled by gpio26/83/93; the T500 has no PM8008 camera PMIC although the stock overlay lists one) with the `s5k-ident` probe (patch `0014`, boot `p9c_v1`); 🟩 9.3 S5K4H7 V4L2 driver from the stock CamX register tables streams 3264x2448 RAW10 (SGRBG) at 30 fps over 4 lanes into CAMSS RDI, sensor colour bars and a real frame captured with `yavta` (boot `p9f_v1`; patch `0015` stops the camss RCGs from reprogramming a running PLL); 🟩 9.4 front camera is a Hynix Hi-556 (not the S5K5E9 the stock overlay suggests) on CCI master 0 at 0x28, MCLK1, module enable on gpio66: mainline `hi556` driver with an OF match and a third CSIPHY added to CAMSS (patch `0016`), 2592x1944 RAW10 at 30 fps captured (boot `p9j_v1`); 🟩 9.5 both cameras in the Android camera app: libcamera (simple pipeline + software ISP) built with the NDK (`build-phase9-libcamera.yml`, patches in `libcamera/patches`) as the camera HAL of the LineageOS Samsung provider, NV12 preview, JPEG photos, a gralloc0 shim so Mesa can import NV12 buffers, installed in `/data/vendor/libcamera` and bind-mounted from the provider rc (no new files in `/vendor`). Focus, flicker and the lighter rear mode move to Phase 10 |
| 10 | Tuning and packaging | 🟩 done (`6.12-phase10`): 🟩 10.0 2 MiB kernel log, PMIC reset reason printed at boot; 🟩 10.1 suspend: CCI clock leak that rebooted the tablet in sleep fixed (patch `0018`), no reboots over a night without cable (sleep figure not valid, see [the correction](docs/HYPEROS4.md#correction-sleep-figures-before-2026-12-27)), USB survives lock/unplug/replug; 🟩 10.2 audio: no hiss on the first sound after wake, XRUN loop fixed in `audio_hw_612`; 🟩 10.3 ZRAM (lz4, 50 % of RAM) and microSD (`sdhc_2`); 🟩 CPU→DDR interconnect votes and a 465 MHz GPU floor (smoother UI, eMMC reads up to 595 MB/s); 🟨 10.4 cameras: rear 2×2 binned mode, `dw9714` VCM autofocus, lens shading and colour tuning in libcamera (patches up to `0030`), front exposure still cycles in changing light; 🟩 TrustZone: securemsm `qseecom` (SHM bridge off, `qcom_tzmem` pool) + legacy `/dev/ion` on DMA-BUF heaps (patches `0020`–`0022`), so the vendor keymaster and gatekeeper run in TrustZone; LPASS pinctrl retries when the ADSP clock vote times out (patch `0023`); 🟩 10.5 KernelSU-Next v3.4.2 built in (pinned in `build.yml`), `su` works with SELinux enforcing; 🟩 One UI 9 (Galaxy Tab A9+ firmware) boots on the 6.12 kernel; 🟩 screen-lock PIN survives reboots: the Samsung TEE keymaster needs the GuardianM eSE powered (`grdm` driver, patch `0024`, GPIO 112) plus `/dev/ion` and `/data/vendor/gatekeeper` labels in the vendor; 🟩 release: kernel named `6.12.97-sm6115-gta4lwifi-g<12 chars of the overlay commit>`, ACK pinned to `f95350d9` in `build.yml`, no `androidboot.selinux=permissive`, the phase 1 probe-init pause (5 s) removed from the ramdisk and no kernel log on the screen (`configs/cmdline-release.txt`, `tools/release/mk_release_boot.py`); 🟩 SELinux enforcing on One UI 9: every vendor HAL domain enforcing except the libcamera provider (`tools/selinux/vendor_enforcing_rules.cil`). Left for later: the camera provider in enforcing, slow video recording on the software ISP |
| 11 | KGSL + Adreno userspace as an option to Mesa, tested on HyperOS 4 | 🟩 done (merged in PR #13 `a3461dd`): 🟩 the Qualcomm KGSL driver runs on 6.12 with UBWC (off by default, `msm.skip_gpu=1 msm_kgsl.enable=1` turns it on), fewer late frames than Mesa in Recents and app opening; 🟩 cameras with the Qualcomm gralloc (libcamera patches `0031`-`0033`). Left: 🟨 the color matrix fix (patch `0030`) is in the kernel, its saturation test is missing. See [docs/HISTORY.md](docs/HISTORY.md) |
| 12 | Qualcomm camera (Spectra driver + CamX of the stock vendor) as an option to CAMSS + libcamera | 🟩 done (merged in PR #15 `773c17e`): driver built into the kernel, off by default (`sm6115-samsung-gta4lwifi-camx.dtb` turns it on); 🟩 both sensors, preview, photo, autofocus and 1080p video; 🟩 camera service in SELinux enforcing on HyperOS 4 (the rules are not in this repository yet). Left: ⬜ screen off with the camera open (`camera/patches/0006`) not tested; ⬜ both cameras on at the same time. See [docs/HISTORY.md](docs/HISTORY.md) |
| 13 | Hardware video decoding (Qualcomm `msm_vidc`) | 🟩 confirmed on the tablet, on [`6.12-hyperos4-final`](https://github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12/tree/6.12-hyperos4-final), not in `main` yet: 1080p in Firefox stays on the hardware decoder; H.264, H.265 and VP9 open. Left: ⬜ protected (DRM) video and hardware encoding |
| 14 | HyperOS 4 on this kernel | 🟨 in progress, on [`6.12-hyperos4-final`](https://github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12/tree/6.12-hyperos4-final), not in `main` yet: 🟩 sound retry at boot (patch `0033`), 🟩 cheaper system calls with the Spectre v4 mitigation always on (`0034`), 🟩 brightness slider at 62 frames per second (`0036`), 🟩 screen-lock PIN after a reboot; 🟨 scrolling, 🟨 app drawer |
| 15 | Deep sleep of the whole system | 🟨 in progress, on [`6.12-hyperos4-sono`](https://github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12/tree/6.12-hyperos4-sono), not in `main` yet: 🟩 the application processor powers down in suspend and the tablet wakes up; 🟨 battery drain being measured; ⬜ the sensor and audio DSP does not sleep yet |
| 16 | Final package | ⬜ open |

The big jump compared to devices that came with a GKI 5.4/5.10 kernel: the
OneUI vendor on this tablet was built for a 4.19 downstream kernel (KGSL,
SDE display, cnss2, audio kernel modules), so each subsystem must either be
moved to its upstream driver + matching userspace, or have the downstream
driver ported to 6.12.

## Open items

List of 2026-12-12, statuses updated later. The open items of HyperOS 4 are in [docs/HYPEROS4.md](docs/HYPEROS4.md).

| Item | Status | Notes |
|------|--------|-------|
| SELinux label for the `pmi632-usb` `wakeupN` nodes | 🟩 | Done in Phase 8B: every wakeup source labelled `sysfs_wakeup`, 0 `system_suspend` denials. |
| Battery capacity of the non-OEM pack | ⬜ | Fuel gauge uses the stock 7040 mAh Lishen profile. Measure one full cycle and set the real `charge_full` if it is lower. |
| Black screen once on the first boot of `p6c_v3` | ⬜ | Backlight on, no image; never reproduced. Logs in `C:\k612\phase6\v3_blackscreen`. |
| `android.hardware.thermal.IThermal` not in VINTF | ⬜ | Kernel thermal works (16 TSENS zones, throttling); Android's thermal API has no HAL. Userspace, low priority. |
| KernelSU-Next | 🟩 | v3.4.2 built in by CI (`b9d5c3f`), `su` works on One UI 9 with SELinux enforcing. |
| EROFS | 🟨 | `CONFIG_EROFS_FS=y` already in the kernel; `/vendor`, `/product`, `/odm` are still ext4. Moving them to EROFS is a ROM-side change (EROFS is read-only, so in-place edits would need a rebuild). |
| ZRAM | 🟩 | lz4, 50 % of RAM, set up in Phase 10.3 (`1ea59b4`). |
| WebView / Jelly `ashmem` | ⬜ | Chromium sandbox `ashmem` error (Phase 9, maybe Phase 7 for `listAudioPorts`). |

## Rules

* One phase at a time; never break what already works.
* Always keep ramoops working and keep backups of `boot` and `dtbo`.
* Report problems with real logs (pstore, dmesg, logcat), not guesses.
