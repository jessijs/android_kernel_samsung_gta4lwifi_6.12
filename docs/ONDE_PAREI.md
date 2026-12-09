# Kernel 6.12 SM-T500: onde parei (08/12/2026, 22h53 BRT)

Repo: github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12
Branch de trabalho: claude/project-thread-ygf870 (PR #3, rascunho, CI verde)
Histórico detalhado: docs/HISTORY.md no repo (cópia: HISTORY.md nesta pasta) e C:\k612\HISTORICO_FASES.md no PC.

## Status
- 🟩 Fase 1: boot mínimo. Kernel 6.12 roda até /init, eMMC, cpufreq, watchdog, log na tela (build 7, PR #1 mergeado).
- 🟡 Fase 2: em andamento.
  - 🟩 Reguladores + USB serial (shell k612# na COM7 do PC), run17, PR #2 mergeado.
  - 🟡 Iniciar o init do Android da ROM (PR #3, run21). boot_android.img MONTADO, ainda NÃO gravado/testado.
  - ⬜ adb.
- ⬜ Fases 3 a 9 (display, toque, Wi-Fi/BT, áudio, GPU, etc., ver README).

## Exatamente onde parou
Arquivo pronto: C:\k612\run21\boot_android.img (SHA256 3C1D7F34…338F). dtbo NÃO precisa (igual ao do tablet).
Próximos passos:
1. TWRP (Volume Cima + Power).
2. adb push C:\k612\run21\boot_android.img /tmp/boot_android.img
3. TWRP: Install > Install Image > /tmp/boot_android.img > Boot.
4. Avisar o Claude antes de reiniciar (confere hash da partição).
5. Reiniciar com cabo no PC; Claude lê COM7, cache:/k612/android.log e /proc/last_kmsg.

## Como retomar
Abra uma conversa nova no projeto e diga: "continuar kernel 6.12, ler ONDE_PAREI.md".
O Remote Control usa a pasta C:\k612 do PC.

## Pontos de atenção
- ABL ainda põe androidboot.boot_devices=soc/4744000.sdhci no cmdline; o bootconfig corrige p/ soc@0/4744000.mmc. Ver no android.log se ro.boot.* ficou certo.
- /data usa fileencryption=ice: risco de não montar; não formatar sem decidir.
- Para voltar ao normal: gravar o boot/dtbo do seu kernel 4.19 (backups em C:\k612).
