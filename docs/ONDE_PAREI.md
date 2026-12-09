# Kernel 6.12 SM-T500: onde parei (09/12/2026, 18h10 BRT)

Repo: github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12
Branch principal: `main` (PR #3 da Fase 2 concluído e mergeado, CI verde no run29)
Histórico detalhado: `docs/HISTORY.md` no repo e `C:\k612\HISTORICO_FASES.md` no PC.

## Status
- 🟩 Fase 1: boot mínimo. Kernel 6.12 roda até `/init`, eMMC, cpufreq, watchdog, log na tela (build 7, PR #1).
- 🟩 Fase 2: reguladores + USB/adb + ramdisk Android (PR #2 e PR #3, run29).
  - 🟩 Reguladores do USB (L4 925 mV, L12 1,8 V, L15 3,0 V) + COM7 / shell `k612#` (run17).
  - 🟩 Caminho do eMMC `/sys/devices/platform/soc/4744000.sdhci` + UDC `4e00000.dwc3`.
  - 🟩 Android first stage + `super` (`dm-0..dm-3`) + SELinux + `/data` (`f2fs` + FsCrypt) + APEXes + `Zygote` + HALs.
  - 🟩 **`adb` funcionando no Android 6.12** (`R9XNA0F4FTL device`, `Linux localhost 6.12.97-gta4lwifi+`, 6,4 MB de `logcat` coletados).
- ⬜ Fase 3: Display (MSM DRM + painel DSI `nt36523_lce_panda_video`), backlight e Adreno 610 ← **próximo passo**.
- ⬜ Fases 4 a 9 (toque/botões, Wi-Fi/BT, bateria, áudio, câmeras/sensores, polimento).

## Próximo passo (início da Fase 3)
1. Criar branch nova a partir de `main` para a Fase 3 (ex.: `phase3-display`).
2. Analisar `C:\k612\run29\logcat_android.txt` e o DT downstream 4.19 (`bengal.dtsi` + `P85946-qrd-overlay.dts`) para mapear o painel `nt36523_lce_panda_video`, reguladores/GPIOs do painel e backlight, `dispcc`, `mdss`/`dsi` e GPU Adreno 610.

## Pontos de atenção
- `ramoops@71300000` usa `ecc-size = <16>` e `mem-type = <0>` (write-combine, evitando Alignment Fault em `/dev/pmsg0`). O `probe-init` copia `/sys/fs/pstore/*` para `cache:/k612/pstore_*.log` a cada boot 6.12.
- `persist.sys.usb.config` no tablet está em `adb` puro (backup `mtp,adb` em `C:\k612\run29\persistent_properties.bak`) até o display/MTP subir na Fase 3.
- Para voltar ao normal: gravar `boot_backup.img` e `dtbo_backup.img` (backups em `C:\k612`).
