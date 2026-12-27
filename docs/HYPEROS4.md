# HyperOS 4 on the 6.12 kernel: state on 2026-12-27

HyperOS 4 (Android 17, port for the SM-T500) is the ROM this kernel is being finished on. The code is on the branch [`6.12-hyperos4-final`](https://github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12/tree/6.12-hyperos4-final) and is **not in `main` yet**. There is no public package yet.

🟩 confirmed on the tablet · 🟨 in progress or in test · ⬜ open

## 🟩 Confirmed on the tablet

| What | Evidence |
|------|----------|
| GPU: Qualcomm KGSL driver with the Adreno userspace | HyperOS 4 runs on it. Fewer late frames than Mesa in Recents and when opening apps, see Phase 11 in [HISTORY.md](HISTORY.md). |
| Cameras: Qualcomm Spectra driver with the stock CamX | Photos on both cameras, and rear 1080p video. On HyperOS 4 they were approved with the camera service in SELinux enforcing, on the build before the video driver was added (CI run 235). |
| Sound | Approved on HyperOS 4. Patch `0033` retries the LPASS clock votes that the ADSP refuses at boot. |
| Screen-lock PIN | Unlocks after a reboot. |
| Brightness slider | 31 to 62 frames per second while dragging, late frames 94 % to 0.3 %. One write takes about 34 ms, so patch `0036` sends it from a worker (`b2b9071`, CI run 237). |
| Hardware video decoding (`msm_vidc`) | A 1080p video in Firefox stayed on the hardware decoder for the more than 2 minutes it was watched, with no video error. CPU of the tab: 135 % in software, 39 % in hardware. H.264, H.265 and VP9 open; the chip has no AV1 decoder. |
| System calls (measured with One UI 9) | `getpid()` on the fast cores: 25.8 us to 0.28 us, with the Spectre v4 mitigation always on (patch `0034`). |
| Battery level | Read from the CW2017 gauge of the tablet (patch `0031`), the same in recovery and in Android. |

When memory runs out as a video starts, Firefox falls back to software decoding. This was seen once.

## 🟨 In test

- **Drain with the screen off.** The first night with a real gauge measured about 1.4 % per hour (about 104 mA), 99 % of the time suspended and no app holding the tablet awake. The likely cause is that the device tree stops at the CPU clusters, so the rest of the chip never powers down. The fix is on the branch `6.12-hyperos4-sono` (CI run 238). It has not been proven on the tablet.
- **Scrolling and the app drawer.** Small stutters. In Settings, letting the GPU review its clock every 10 ms instead of 50 ms cut the slowest 1 % of frames from 61-69 ms to 28-36 ms, in two runs of each. It is not in the kernel yet. The cause in the drawer is still open.

## ⬜ Open

- Hardware decoding of protected (DRM) video, and hardware video encoding.
- The final package.

## Correction: sleep figures before 2026-12-27

The older figures of 0.2 to 0.5 % per hour (Phases 8, 10, 11 and 12) and of about 15 mA are **not valid**. The coulomb counter does not run in suspend, and the driver of patch `0004` filled that time with an assumed 15 mA (`SLEEP_UA`), so a night in suspend always came out near 0.2 % per hour. What those tests do show is the time in suspend, the wakeups and the absence of reboots.
