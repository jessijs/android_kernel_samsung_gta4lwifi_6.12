# Kernel 6.12 SM-T500: onde parei (09/12/2026, 19h28 BRT)

Repo: github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12
Branch atual: `6.12-phase3-display` (Fase 3 concluída no kernel, CI verde nos runs 32 e 33)
Histórico detalhado: `docs/HISTORY.md` no repo e `C:\k612\HISTORICO_FASES.md` no PC.

## Status
- 🟩 Fase 1: boot mínimo. Kernel 6.12 roda até `/init`, eMMC, cpufreq, watchdog, log na tela (build 7, PR #1).
- 🟩 Fase 2: reguladores + USB/adb + ramdisk Android (PR #2 e PR #3, run29).
  - 🟩 Reguladores do USB (L4 925 mV, L12 1,8 V, L15 3,0 V) + COM7 / shell `k612#` (run17).
  - 🟩 Caminho do eMMC `/sys/devices/platform/soc/4744000.sdhci` + UDC `4e00000.dwc3`.
  - 🟩 Android first stage + `super` (`dm-0..dm-3`) + SELinux + `/data` (`f2fs` + FsCrypt) + APEXes + `Zygote` + HALs.
  - 🟩 **`adb` funcionando no Android 6.12** (`R9XNA0F4FTL device`, `Linux localhost 6.12.97-gta4lwifi+`, 6,4 MB de `logcat` coletados).
- 🟩 Fase 3 (kernel): Display nativo MSM DRM (`/dev/dri/card0`), painel `nt36523_lce_panda` (`1200x2000@60Hz`), backlight DCS (`512` → `3500`) e GPU Adreno 610 (`gpu-initialized: 1`, `a630_sqe.fw` + `a610_zap.mdt` autenticados, `devfreq` 320–950 MHz, `/dev/dri/renderD128`) — runs 32 e 33.
  - 🟨 Etapa 3C (userspace gráfico Android): `drm_hwcomposer` + `minigbm` + Mesa Freedreno/Turnip (na OneUI 5 / Android 13 ou em base AOSP).
- ⬜ Fases 4 a 9 (toque/botões, Wi-Fi/BT, bateria, áudio, câmeras/sensores, polimento).

## Próximo passo
1. Fazer merge da branch `6.12-phase3-display` em `main` (PR da Fase 3 no kernel).
2. Decidir entre: **Etapa 3C** (subir interface gráfica Android na tela com `drm_hwcomposer` + `minigbm` + Mesa Freedreno) ou já avançar para a **Fase 4** (touchscreen Novatek `spi@4a80000`, botões e vibração).

## Pontos de atenção
- `ramoops@71300000` usa `ecc-size = <16>` e `mem-type = <0>` (write-combine, evitando Alignment Fault em `/dev/pmsg0`). O `probe-init` copia `/sys/fs/pstore/*` para `cache:/k612/pstore_*.log` a cada boot 6.12.
- `persist.sys.usb.config` no tablet está em `adb` puro (backup `mtp,adb` em `C:\k612\run29\persistent_properties.bak`) até o display/MTP subir na Fase 3.
- Para voltar ao normal: gravar `boot_backup.img` e `dtbo_backup.img` (backups em `C:\k612`).
