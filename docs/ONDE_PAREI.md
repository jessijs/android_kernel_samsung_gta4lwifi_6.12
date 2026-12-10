# Kernel 6.12 SM-T500: onde parei (10/12/2026, 02h25 BRT)

Repo: github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12
Branch atual: `6.12-phase3-display` (Fase 3 100% CONCLUÍDA — pronta para merge em `main`!)
Histórico detalhado: `docs/HISTORY.md` no repo e `C:\k612\HISTORICO_FASES.md` no PC.

## Status
- 🟩 Fase 1: boot mínimo. Kernel 6.12 roda até `/init`, eMMC, cpufreq, watchdog, log na tela (build 7, PR #1).
- 🟩 Fase 2: reguladores + USB/adb + ramdisk Android (PR #2 e PR #3, run29).
  - 🟩 Reguladores do USB (L4 925 mV, L12 1,8 V, L15 3,0 V) + COM7 / shell `k612#` (run17).
  - 🟩 Caminho do eMMC `/sys/devices/platform/soc/4744000.sdhci` + UDC `4e00000.dwc3`.
  - 🟩 Android first stage + `super` (`dm-0..dm-3`) + SELinux + `/data` (`f2fs` + FsCrypt) + APEXes + `Zygote` + HALs.
  - 🟩 **`adb` funcionando no Android 6.12** (`R9XNA0F4FTL device`, `Linux localhost 6.12.97-gta4lwifi+`, 6,4 MB de `logcat` coletados).
- 🟩 Fase 3A/3B (kernel): Display nativo MSM DRM (`/dev/dri/card0`), painel `nt36523_lce_panda` (`1200x2000@60Hz`), backlight DCS (`512` → `3500`), GPU Adreno 610 (`gpu-initialized: 1`, `a630_sqe.fw` + `a610_zap.mdt` autenticados, `devfreq` 320–950 MHz, `/dev/dri/renderD128`) e DMA-BUF heaps (`/dev/dma_heap/{system,system-uncached,reserved}`) — runs 32, 33 e 34.
- 🟩 Fase 3C (userspace gráfico Android no LineageOS 24 / Android 17 — **CONCLUÍDA!**):
  - 🟩 LineageOS 24.0 (Android 17) **bootando até a tela inicial na tela física do tablet** sobre Linux 6.12.97!
  - 🟩 **Mesa3D 26.2.3 Freedreno (`FD610`, OpenGL ES 3.2) + Turnip Vulkan**, **`drm_hwcomposer` (HWC3)** com 0 falhas de commit atômico e **`minigbm_msm` (Gralloc 4.0)** instalados em `/vendor`.
  - 🟩 Correções aplicadas: `vendor.minigbm.avoid_ubwc=true`, `ro.vendor.hwc.use_overlay_planes=0`, `ro.vendor.hwc.drm.avoid_using_alpha_bits_for_framebuffer=1`, `vendor.hwc.drm.DSI-1.backlight=5e94000.dsi.0`, `sys.use_memfd=true`, modo 64-bit puro (`ro.zygote=zygote64`, `abilist=arm64-v8a`), shim Keymaster 4.0 em software e Format Data limpo.
- ⬜ Fases 4 a 9 (toque/botões, Wi-Fi/BT, bateria, áudio, câmeras/sensores, polimento).

## Próximo passo
1. Iniciar a **Fase 4** em nova branch (`6.12-phase4-input`): habilitar touchscreen Novatek (`spi@4a80000`, `novatek@0`), botões físicos (Volume +/-) e vibrador PMI632.
2. Após o touch funcionar, completar o Setup Wizard do LineageOS 24 e reativar Depuração USB + ADB root.

## Pontos de atenção
- `ramoops@71300000` usa `ecc-size = <16>` e `mem-type = <0>` (write-combine, evitando Alignment Fault em `/dev/pmsg0`). O `probe-init` copia `/sys/fs/pstore/*` para `cache:/k612/pstore_*.log` a cada boot 6.12.
- `persist.sys.usb.config` no tablet está em `adb` puro (backup `mtp,adb` em `C:\k612\run29\persistent_properties.bak`) até o display/MTP subir na Fase 3.
- Para voltar ao normal: gravar `boot_backup.img` e `dtbo_backup.img` (backups em `C:\k612`).
