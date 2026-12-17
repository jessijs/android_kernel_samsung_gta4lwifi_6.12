# Kernel 6.12 SM-T500: onde parei (16/12/2026, Fase 10 em andamento)

Repo: github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12
Branch atual: `6.12-phase10` (último commit de código `1037faa`). Fases 1 a 9 concluídas e mergeadas na `main` (PRs #1 a #10).
Kernel gravado no tablet: `C:\k612\phase10\boot_los24_612_p10c_v1.img` (SHA-256 `a2a524c2…733f7f`), no LineageOS 24. É a `p10b_v1` (CI `49681299759`) com 4 valores trocados no DTB.
Se a `p10c_v1` der problema: `C:\k612\phase10\boot_los24_612_p10b_v1.img` (SHA-256 `0213f13a…d29e4b`).
Para voltar à imagem anterior: `C:\k612\phase9\boot_los24_612_p9j_nmi.img` (SHA-256 `6A364960…8E0725`). Ela tem câmera, mas reinicia sozinha dormindo. A `C:\k612\phase8\boot_los24_612_p8f_v1.img` não tem câmera e ficou 11h34 sem reiniciar.
Histórico detalhado: `docs/HISTORY.md` no repo e `C:\k612\HISTORICO_FASES.md` no PC.

## Fase 10: onde parou 🟨

- 🟩 10.0: log do kernel de 2 MiB, motivo do reset do PMIC impresso no boot (patch `0017`) e tablet acordado enquanto estiver ligado a uma porta de PC (patch `0004`). Commit `6958a28`.
- 🟨 10.1 sono e energia:
  - 🟩 **Reinício dormindo, causa achada:** o driver `i2c-qcom-cci` (barramento das câmeras) deixava um clock ligado a cada despertar. Na `p9a_v1`, o teste acelerado reiniciou na 4ª suspensão com o driver ligado (uma rodada só) e fez 285 suspensões sem reiniciar com ele desligado.
  - 🟩 **Correção:** patch `0018` (commit `1037faa`, igual ao mainline). A `p10b_v1` fez 282 suspensões no teste acelerado sem reiniciar.
  - 🟩 **Queda do Android às 00h33 de 16/12 (não foi reinício do kernel):** o watchdog do Android disparou com o `ActivityManager` ocioso. No sono, os processadores entravam e saíam do modo de economia sem parar (366 mil vezes em 30 s) e o relógio monotônico continuava andando. Causa: os códigos PSCI dos clusters no `sm6115.dtsi` não batem com os do stock. Corrigidos no DTS do tablet (`0x41000023` e `0x41000043`). Na `p10c_v1`, o mesmo teste deu 1 sono contínuo, e o teste acelerado fez 296 suspensões sem reiniciar.
  - 🟩 **Noite sem cabo (`p10c_v1`, LOS 24):** PASSOU (17/12, 11h00 sem reiniciar, 0 eventos novos no dropbox, +115 suspensões `296 → 411`, bateria `34% → 32%` em ~10 h fora do cabo).
  - ⬜ A porcentagem da bateria pulou de 49% para 31% num reinício, com o cabo ligado (estimativa refeita pela tensão do boot). Rever a regra de usar o valor salvo.
  - 🟩 **Temperatura da bateria parada em 26,2 °C (causa confirmada em 17/12):** teste de aquecimento de 14 min na LineageOS 23.2 (`p10c_v1`, tela no brilho máximo + 6 workers de CPU no cabo) elevou o SoC de `45,0 → 76,5 °C`, `pm6125_die` de `39,8 → 49,2 °C` e `chg_temp` de `34,7 → 39,9 °C`, enquanto `bat_therm_30k` (`0x2a`) ficou travado em `469,72–469,92 mV` (10,03 kΩ) e `bat_therm_100k` (`0x4a`) em `170,18–170,44 mV` (10,00 kΩ). Confirmado **resistor fixo de 10 kΩ** na bateria paralela deste tablet — driver ADC e tabela NTC stock estão corretos (mas **não** servem como proteção térmica neste aparelho específico).
  - ⬜ Conferir se o USB para de cair com o tablet dormindo ligado ao PC (a mudança já está na `p10b_v1`, falta testar).
  - ⬜ "Carregando" com corrente negativa na porta do PC.
- ⬜ 10.2 áudio: chiado no primeiro som ao acordar; `va_macro` que falhou uma vez no boot (sem placa de som).
- 🟨 10.3 ZRAM e cartão SD:
  - 🟩 **ZRAM (`lz4`, 50% da RAM):** configurado e verificado na LineageOS 23.2 (`1315 MB` = 50% dos `2631 MB`, `/sys/block/zram0/comp_algorithm = [lz4]`, `page-cluster = 0`, `init.ramplus.rc` + `fstab.ramplus` editados in-place); `CONFIG_ZRAM_BACKEND_LZ4=y` e `CONFIG_ZRAM_DEF_COMP_LZ4=y` adicionados em `configs/gta4lwifi.fragment` (pendente commit/build).
  - ⬜ Cartão SD (`sdhci@4784000`) e `fstab`.
- ⬜ 10.4 câmera: rotação e fotos invertidas, preview piscando, pouca luz, modo 2x2, foco da traseira, detecção da frontal (Hi-556 ou S5K5E9). Na `p10b_v1` a câmera foi detectada, mas nenhuma foto foi testada. O Joao ainda vai decidir o quanto fazer aqui.
- ⬜ 10.5 KernelSU-Next e depois SELinux enforcing.
- ⬜ 10.6 pacote portável (boot + dtbo + script com as mudanças do vendor), que sirva também no vendor da LineageOS 23.2. Fixar o commit do kernel base: hoje o CI sempre pega o mais novo do `android16-6.12`.

### Próximo passo, na ordem
1. Noite sem cabo na `p10c_v1` (o registro já está ligado, `soak_p10c`). De manhã: `C:\k612\phase10\collect_soak.ps1 -Tag p10c -Hours 16`.
2. Conferir: mesmo boot, nenhum `system_server_watchdog` novo no dropbox, suspensões subindo e o gasto de bateria.
3. Compilar no CI com a correção do DTS e gravar a imagem do CI no lugar da `p10c_v1`.
4. Se passar, seguir para o resto do 10.1 e depois 10.2 a 10.6.

Ferramentas em `C:\k612\phase10`: `flashtest.ps1` (grava e confere o boot), `stress_run.ps1 -Tag <tag> -Cycles 300` (teste acelerado de sono), `start_soak.sh` e `collect_soak.ps1` (teste longo).

### Outras ROMs no 6.12 (só no PC, nada gravado nem testado)
- LineageOS 23.2: imagens em `C:\k612\los232\out` (boot, vendor, odm e product), instruções em `C:\k612\los232\LEIA_ME.md`. Testar esta primeiro.
- OneUI 9: vendor em `C:\k612\oneui612\out\vendor_oneui_612.img`, instruções em `C:\k612\oneui612\LEIA_ME.md`, plano em `C:\k612\PLANO_VENDOR_ONEUI.md`. A cópia do system só 64-bit ainda falta.
- As duas têm `ro.adb.secure=0` e adb ligado desde o boot: tirar antes de qualquer versão pública.

### Regras
- Nada de gravar, commit, push, PR ou merge sem o ok do Joao. Avisar no chat antes de cada reinício.
- Não apagar os backups em `C:\k612`.

## Status das fases anteriores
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
- 🟩 Fase 4 (touchscreen, botões físicos, brilho e estabilidade — **CONCLUÍDA!**):
  - 🟩 **Touchscreen Novatek NT36523 SPI** (`spi0`, Reset GPIO 31, IRQ GPIO 80, `novatek_ts_fw_lce_panda.bin` em RAM para acordar rápido via `drm_panel_follower`) funcionando no LineageOS 24 (Android 17).
  - 🟩 **Botões físicos 100%:** Power, Volume- (PMIC PON) e Volume+ (`gpio-keys` em `pm6125_gpios` pino 5). *(O SM-T500 Wi-Fi não possui motor de vibração.)*
  - 🟩 **Brilho DCS suave e linear:** `BACKLIGHT_SCALE_LINEAR` (`scale=linear`, clamp mínimo `45`, `vendor.hwc.drm.min_display_brightness=0.012`), regulando suavemente de `50` a `4095` sem pisca-pisca e sem apagar.
  - 🟩 **Estabilidade & desempenho base:** kernel renomeado para `6.12.97-android16-4k-abT500XXS8CXG3-jersi+`, 2º boot consecutivo estável (`z_softkm_clean.rc` reiniciando `keystore2`), CPU 94% livre (desativados loops de `adsprpcd`/`sscrpcd`/`cdsprpcd` das Fases 7/8), `supports_background_blur=0` + `latch_unsignaled=1`, `adb` nativo ativo.
- 🟩 Fase 5 CONCLUÍDA em 11/12 (Wi-Fi / Bluetooth WCN3950/3990 — branch `6.12-phase5-wifi-bt`, run `48674137208`):
  - 🟩 **Passo 5A — Wi-Fi 100% CONCLUÍDO e AUTOMÁTICO EM TODO BOOT (2.4 GHz e 5 GHz, 802.11ac, 433 Mbps)!**
    - `boot_los24_612_p5_v4.img` gravado e verificado (SHA-256 `dba18fbb...3972`) com `CONFIG_QCOM_Q6V5_PAS=y`, `CONFIG_QCOM_RMTFS_MEM=y`, `CONFIG_ATH10K_SNOC=y`, `CONFIG_POWER_SEQUENCING=y`, `CONFIG_BT_HCIUART_QCA=y` e `l8=640 mV`, `l16=1800 mV`, `l17=1304 mV`, `l23=3312 mV` `always-on`.
    - Firmwares + `rmtfs`/`qrtr-lookup` estáticos instalados em `/data/vendor/firmware_612/` (`firmware_class.path=/data/vendor/firmware_612`).
    - Automação aplicada em `/vendor` (backups em `C:\k612\lineage24\rc_baks\`, 0 inodes gastos): `vendor.qrtr-ns` e `cnss-daemon` desativados em `init.qcom.rc`, `vendor.qti.rmt_storage.rc` rodando `/data/vendor/firmware_612/rmtfs -P -s` (`class late_start`) e `/dev/wlan` criado em todo boot no `z_softkm_clean.sh`.
    - **Validado após reboot frio:** tablet conecta **sozinho** na rede Wi-Fi 5 GHz (`IS_VALIDATED`, 433 Mbps, `curl https://google.com` 200 OK, Atualizador LineageOS ok)!
  - 🟩 **Passo 5B — Bluetooth CONCLUÍDO (fone DAPON H02D pareado e conectado):**
    - `/sys/class/bluetooth/hci0` + `rfkill0` já subiram no kernel (`uart3`, `qcom,wcn3990-bt`).
    - 🟩 `hci_probe` (commit `5274f81`): `HCI_CHANNEL_USER` ok, `qca/crbtfw21.tlv` + `crnv21.bin` carregados, BT 5.1, MAC real de `/efs/bluetooth/bt_addr` gravado via vendor `0xFC14` (NVM traz MAC falso).
    - 🟩 **HAL AIDL próprio `bt-hal-612` instalado (11/12, CI `48878683741`):** Bluetooth LIGADO nas Configurações com o MAC real, ciclo desliga/liga ok. Binário em `/data/vendor/firmware_612/bt-hal-612`; `.rc` do BT e `manifest.xml` editados in-place (0 inodes, via mapeamento dm rw temporário do `vendor`; backups em `C:\k612\lineage24\rc_baks\bt_5b\`). Pareamento testado: fone DAPON H02D pareado e conectado (o som depende da Fase 7). PR #6 `29e3085`.
    - (histórico) Faltava o HAL AIDL padrão (`android.hardware.bluetooth.IBluetoothHci/default`; o Android 17 tenta AIDL antes do HIDL 1.0). Texto anterior: falta testar o rádio `hci0` (`HCI_CHANNEL_USER` carregando `qca/crbtfw21.tlv` + `crnv21.bin`) e compilar/instalar HAL Bluetooth mainline `btlinux` (`android.hardware.bluetooth@1.0::IBluetoothHci/default`, já no `/vendor/etc/vintf/manifest.xml`).
- 🟩 Fase 6 CONCLUÍDA em 12/12 e mergeada na `main` (PR #7 `c6fe3d1`, branch `6.12-phase6-battery`): 🟩 6A PMI632 no DT (`a0e9a9f`, CI `48882825907`): ADC lendo `vbat_sns`/`usb_in_v`/`usb_in_i`, hardware carrega no 6.12 (VBAT cai sem cabo e sobe com cabo). 🟩 6B carregador SMB5 só leitura (`pmi632_chg_lite`, patch 0004, CI `48891762928`): Android mostra Carregando e nível estimado pela tensão. Toque duplo para acordar (DT2W) confirmado funcionando no 6.12. Correção: o driver alimenta o watchdog do SMB5 (sem isso a carga parava em ~2 min), commit `566829b`, CI `48914774858`. 🟩 6D: rótulos SELinux do `battery`/`pmi632-usb` no `vendor_sepolicy.cil` + `precompiled_sepolicy` recompilado no tablet, 0 negações do health HAL. 🟩 6C medidor de bateria (contador de carga do QG com o perfil stock Lishen 7040 mAh, commit `edcec6b`, CI `48917467170`): % real, `current_now`, `charge_counter`. Carga rápida na tomada: limite de entrada 1,55 A quando o carregador é DCP, 500 mA no PC (commit `702a0f7`, CI `48920539542`). % guardada na SDAM do QG entre reboots (commit `9e71921`, CI `48921875690`, boot `p6c_v3` gravado). 🟩 RTC do PM6125 (commit `2ba7076`, CI `48926475277`, boot `p6r_v1` gravado): `/dev/rtc0` ativo, `time_daemon` guarda a diferença, hora certa no boot mesmo sem Wi-Fi. 🟩 6A-2 Type-C + OTG (commit `ae12feb`, CI `48928963769`, boot `p6t_v1` gravado): porta Type-C em modo duplo, adb/MTP no PC, pendrive monta pelo OTG (regra do vold no `/vendor/etc/fstab.emmc` trocada de `*.ssusb/*.dwc3` para `*/*.dwc3`). 🟩 Temperatura da bateria pelo termistor (patch 0005 + tabela do stock, commit `9655595`) e proteção térmica do SoC (TSENS + redução de frequência da CPU/GPU, desligamento a 110 °C, commit `8bf604c`), boot `p6th_v1` gravado: bateria 26,2 °C, CPU 44–46 °C. Fica para depois: rótulo SELinux dos nós `wakeupN` do `pmi632-usb`.
- 🟩 Fase 7: áudio, concluída (branch `6.12-phase7-audio`): 🟩 7A ADSP + APR (q6core/q6afe/q6asm/q6adm) + pinos LPASS LPI no DT (patch 0006, CI `49024992625`); 🟩 7B alto-falantes: driver próprio `fs18xx` para os 4 amplificadores FourSemi (patch 0007, CI `49025763849`), placa `gta4lwifi` (sm8250.c) no PRI_MI2S, boot `C:\k612\phase7\boot_los24_612_p7b_v1.img` SHA-256 `309cf656…2d2a` gravado; ADSP ligado no `post-fs-data` pelo `vendor.qti.rmt_storage.rc` (in-place, backup `rc_baks\vendor.qti.rmt_storage.rc.pre7b.bak`); teste `tinyplay` ouvido pelo Joao nos 4 alto-falantes (esquerda/direita, sem chiado; volume baixo no teste); 🟩 7C fone/microfones: WCD9370 em SoundWire (patches 0008 lpasscc-sm6115, 0009 rx-macro sm6115, 0010 nós LPASS rx/tx/va-macro + swr0/swr1; DT do tablet com reset gpio92, L9/L14, micbias 2,4 V, portas TX `<1 2 3 3>` como no stock), boot `C:\k612\phase7\boot_los24_612_p7c_v3.img` SHA-256 `3385a12f…bff1` gravado; os dois SoundWire enumeram, entrada "gta4lwifi Headset Jack" existe, alto-falantes continuam ok; HAL v3 (commit `57c2b50`) grava pelo microfone principal AMIC3 com ganhos do stock +12 dB e manda o som para o fone quando ligado; gravação de voz no Gravador confirmada "normal" pelo Joao; fone P2 sem teste físico (Joao não tem fone com fio); 🟩 7D HAL de áudio próprio `audio_hw_612` (commit `8421162`, CI `49046564751`; legacy audio.primary ARMv7 com tinyalsa, carregado pelo serviço HIDL 6.0 32-bit; instalado in-place em `/vendor/lib/hw/audio.primary.bengal.so`, backup `rc_baks\audio.primary.bengal.so.orig32`): som do Android nos alto-falantes confirmado pelo Joao (Twelve e YouTube no Jelly), volume pelos botões, loop `listAudioPorts failed` sumiu, persiste após reboot.
- 🟩 Fase 8: sensores, concluída (branch `6.12-phase8-sensors`, 13/12): 🟩 8A sensores: `CONFIG_QCOM_FASTRPC=y` (boot `p8a_v1`) + `hexagonrpcd` estático no lugar do `sscrpcd` (arquivos em `/data/vendor/firmware_612/hexagonrpc`, `vendor.sensors.sscrpcd.rc` e rc do HAL de sensores editados in-place, backups `.pre8a.bak` em `C:\k612\lineage24\rc_baks\`). 30 sensores no Android, acelerômetro com valores reais, rotação automática ligada. 🟩 8B rótulos SELinux: todos os wakeup sources como `sysfs_wakeup` (`tools/selinux`, política recompilada no tablet, backups `.pre8b.bak`), 0 negações do `system_suspend`. 🟩 8D sensor de luz STK3329: precisava do LDO L21 2,4 V sempre ligado como no 4.19 (commit `f17ae1f`, boot `p8d_v1`); brilho automático funciona, 32 sensores. As câmeras (8C) viraram a Fase 9.
- 🟩 Fase 9: câmeras, detalhes no fim deste arquivo.

## Pendências do kernel (revisão de 12/12)
- 🟩 Rótulo SELinux dos nós `wakeupN` (Fase 8B, 13/12).
- 🟨 Teste da noite sem cabo (13/12, `p8d_v1`): 100%→61% em 10h47 (~3,6%/h) com 0 suspensões. Causa: AOD ligado (tela em `DOZE_SUSPEND`, nunca OFF), e o Android segura `PowerManager.SuspendLockout`; nenhum wakeup do kernel segurou. Refazer com `doze_always_on 0` (só `s2idle` em `mem_sleep`).
- 🟩 8E: sem o AOD, a primeira suspensão travava o tablet (ADSP `sensor_process` fatal). O `hexagonrpcd` agora para 30 s depois do boot (`0f00aae`), e o USB volta depois de dormir (patch `0011`, `336e608`, boot `p8e_v2`). 🟩 8F: o wakeup do RX da UART do BT (GPIO 11) era nível alto e acordava o tablet ~3,6 vezes/s; agora é borda de descida (`42b88a6`, boot `p8f_v1`). 🟩 teste de bateria sem cabo com AOD desligado: ~0,5 %/h (45→44 % em 2h10). Fase 8 concluída. Pendente para a Fase 10: com o tablet dormindo o USB (adb) desconecta e volta ao desbloquear.
- 🟩 8C câmera virou a Fase 9, concluída (decisão 13/12): traseira S5K4H7, frontal S5K5E9 (RAW), sem driver mainline; CAMSS QCM2290 só no mainline (precisa backport para o 6.12); CamX da vendor exige o driver de câmera do 4.19. Etapas: backport do CAMSS + imagem de teste (TPG), ID dos sensores via CCI, driver S5K4H7, libcamera no Android.
- ⬜ Áudio sumiu uma vez no boot (13/12, `p8d_v1`): `va_macro` (a730000) não fez probe, sem placa de som; o reboot seguinte com a mesma imagem voltou normal. Log perdido porque o dmesg enche em menos de 30 s; o log de 2 MiB já está na `p10b_v1`.
- ⬜ Capacidade real da bateria (a do tablet não é OEM): medir um ciclo completo e ajustar o `charge_full` se for menor que 7040 mAh.
- ⬜ Tela preta uma única vez no 1º boot da `p6c_v3` (luz acesa, sem imagem), nunca mais repetiu. Logs em `C:\k612\phase6\v3_blackscreen`.
- ⬜ HAL `android.hardware.thermal.IThermal` não declarado no VINTF (a proteção térmica do kernel funciona; só a API térmica do Android fica sem HAL).
- ⬜ KernelSU-Next: ainda não integrado (`CONFIG_KPROBES=y` já ligado).
- 🟨 EROFS: `CONFIG_EROFS_FS=y` já está no kernel; `/vendor`, `/product` e `/odm` continuam ext4. Converter é mudança na ROM (EROFS é só leitura, então edições in-place exigiriam reconstruir a imagem).
- ⬜ ZRAM: `CONFIG_ZRAM=m` mas sem swap (`Swap: 0K`), fica para a etapa 10.3.

## Pontos de atenção novos
- **`adb root` está ativo** nas Opções do desenvolvedor do LineageOS: dá para gravar `boot.img` direto em `/dev/block/bootdevice/by-name/boot` sem ir ao Recovery!
- **`/vendor` tem apenas 15 inodes livres** (`df -i`): NÃO criar arquivos extras no `/vendor`, usar `/data/vendor/firmware_612/` e editar arquivos `.rc` in-place.
- **Navegador Jelly (WebView):** sites não abriram no Jelly por erro de `ashmem` no sandbox do Chromium + loop `AudioManager: listAudioPorts failed` (Fase 7); a rede Wi-Fi em si está 100% ok (`curl https://google.com` 200 OK). Investigar `CONFIG_MEMFD_ASHMEM_SHIM` / áudio depois.

## Pontos de atenção
- `ramoops@71300000` usa `ecc-size = <16>` e `mem-type = <0>` (write-combine, evitando Alignment Fault em `/dev/pmsg0`). O `probe-init` copia `/sys/fs/pstore/*` para `cache:/k612/pstore_*.log` a cada boot 6.12.
- MTP + adb funcionando desde a Fase 6 (Type-C em modo duplo). Backup antigo do `persist.sys.usb.config` em `C:\k612\run29\persistent_properties.bak`.
- Para voltar ao normal: gravar `boot_backup.img` e `dtbo_backup.img` (backups em `C:\k612`).

## Fase 9: câmeras (`6.12-phase9-camera`) 🟩

- 🟩 9.1: driver CAMSS do Linux 6.18 compila no 6.12 e sobe no tablet (boot `p9a_v1`).
- 🟩 9.2: T500 não tem PM8008; câmera traseira S5K4H7 responde no CCI 0 com o ID `0x487B` (boot `p9c_v1`, energia pelos GPIO 26/83/93).
- 🟩 9.3: driver V4L2 do S5K4H7 manda 3264x2448 RAW10 a 30 fps; barras de teste e foto real capturadas (boot `p9f_v1`, patch `0015` no clock da câmera).
- 🟩 9.4: câmera frontal é uma Hynix Hi-556 (0x28, MCLK1, gpio66): driver `hi556` + CSIPHY2 (patch `0016`), 2592x1944 a 30 fps capturada (boot `p9j_v1`).
- 🟩 9.5: as duas câmeras no app de câmera do Android: libcamera (pipeline simple + ISP por software) como HAL do provider Samsung da Lineage, preview NV12, foto JPEG, shim de gralloc para o Mesa ler NV12; tudo em `/data/vendor/libcamera` com bind mounts no rc do provider (backup `rc_baks\...samsung.rc.pre9e.bak`).
- Pendências da câmera para a Fase 10: foco automático da traseira (driver do motor de foco), imagem piscando no preview, modo 2x2 da traseira (preview mais leve), detecção do sensor frontal (Hi-556 ou S5K5E9).
- Pendências para a Fase 10: USB solta quando o tablet dorme com cabo; "Carregando" com corrente negativa na porta do PC; som de carregamento picotado no primeiro som depois de acordar.
