# Kernel 6.12 SM-T500: onde parei (25/12/2026, Fase 11 em andamento)

**Correção (27/12/2026):** os consumos em sono anotados abaixo (0,2 a 0,5%/h, ~15 mA) não valem: o driver supunha 15 mA no sono. Medido com o CW2017: cerca de 1,4%/h. Estado atual em [HYPEROS4.md](HYPEROS4.md).

## Fase 11: KGSL + driver Adreno, na HyperOS 4 🟨

Branch: `claude/project-thread-wop87y` (sem PR ainda). Um kernel, dois modos: Mesa é o padrão, e `msm.skip_gpu=1 msm_kgsl.enable=1` liga o KGSL.
No tablet: HyperOS 4, boot KGSL v4 (`7a54c72`, run 218) e vendor KGSL v4. Tudo em `C:\k612\kgsl612` (ler `LEIA_ME.md`); a volta para o Mesa fica em `volta\`.

- 🟩 KGSL roda no 6.12, com UBWC e imagem certa. Menos quadros atrasados que o Mesa em Recentes e ao abrir app; empate técnico com o 4.19 ao abrir app.
- 🟩 Sono: mesmo tempo suspenso que com o Mesa (o 0,22%/h não vale, ver a correção acima). SELinux enforcing.
- 🟩 Bluetooth da HyperOS liga sozinho após reiniciar (vendor v3).
- 🟨 Matriz de cor do display (patch `0030`, run 218): no tablet desde 25/12, falta o teste da saturação.
- 🟩 Câmera no KGSL (`libcamera/patches/0031` a `0033`): frontal e traseira funcionam, já no vendor v4. Falta conferir foco traseiro e vídeo.
- ⬜ Câmera traseira menos ágil que a frontal (Joao, 25/12): rever fluidez da prévia e foco, depois da lentidão e do vendor v4.
- ⬜ HyperOS fica lenta com o tempo de uso, no 4.19 e no 6.12: registro em andamento, causa desconhecida.
- ⬜ Reforço do processador no toque, blobs Adreno mais novos e escolha final entre Mesa e KGSL.

# Fase 10 (20/12/2026, concluída)

Repo: github.com/jessijs/android_kernel_samsung_gta4lwifi_6.12
Branch da fase: `6.12-phase10`. Fases 1 a 10 concluídas (Fase 10 na `main`, PR #12).
ROM no tablet ao fechar a fase: **OneUI 9 (Android 17), somente 64 bits**, SELinux enforcing, KernelSU-Next.
Kernel da fase: `6.12.97-sm6115-gta4lwifi-g25115b688ed7` (CI `50667936084`), boot de release com o cmdline de `configs/cmdline-release.txt` (sem log na tela).
Histórico detalhado: `docs/HISTORY.md` no repo e `C:\k612\HISTORICO_FASES.md` no PC.

## Fase 10: concluída 🟩

- 🟩 10.0: log do kernel de 2 MiB, motivo do reset do PMIC impresso no boot (patch `0017`) e tablet acordado enquanto estiver ligado a uma porta de PC (patch `0004`). Commit `6958a28`.
- 🟩 10.1 sono e energia:
  - 🟩 **Reinício dormindo, causa achada:** o driver `i2c-qcom-cci` (barramento das câmeras) deixava um clock ligado a cada despertar. Na `p9a_v1`, o teste acelerado reiniciou na 4ª suspensão com o driver ligado (uma rodada só) e fez 285 suspensões sem reiniciar com ele desligado.
  - 🟩 **Correção:** patch `0018` (commit `1037faa`, igual ao mainline). A `p10b_v1` fez 282 suspensões no teste acelerado sem reiniciar.
  - 🟩 **Queda do Android às 00h33 de 16/12 (não foi reinício do kernel):** o watchdog do Android disparou com o `ActivityManager` ocioso. No sono, os processadores entravam e saíam do modo de economia sem parar (366 mil vezes em 30 s) e o relógio monotônico continuava andando. Causa: os códigos PSCI dos clusters no `sm6115.dtsi` não batem com os do stock. Corrigidos no DTS do tablet (`0x41000023` e `0x41000043`). Na `p10c_v1`, o mesmo teste deu 1 sono contínuo, e o teste acelerado fez 296 suspensões sem reiniciar.
  - 🟩 **Noite sem cabo (`p10c_v1`, LOS 24):** PASSOU (17/12, 11h00 sem reiniciar, 0 eventos novos no dropbox, +115 suspensões `296 → 411`, bateria `34% → 32%` em ~10 h fora do cabo).
  - ⬜ A porcentagem da bateria pulou de 49% para 31% num reinício, com o cabo ligado (estimativa refeita pela tensão do boot). Rever a regra de usar o valor salvo.
  - 🟩 **Temperatura da bateria parada em 26,2 °C (causa confirmada em 17/12):** teste de aquecimento de 14 min na LineageOS 23.2 (`p10c_v1`, tela no brilho máximo + 6 workers de CPU no cabo) elevou o SoC de `45,0 → 76,5 °C`, `pm6125_die` de `39,8 → 49,2 °C` e `chg_temp` de `34,7 → 39,9 °C`, enquanto `bat_therm_30k` (`0x2a`) ficou travado em `469,72–469,92 mV` (10,03 kΩ) e `bat_therm_100k` (`0x4a`) em `170,18–170,44 mV` (10,00 kΩ). Confirmado **resistor fixo de 10 kΩ** na bateria paralela deste tablet — driver ADC e tabela NTC stock estão corretos (mas **não** servem como proteção térmica neste aparelho específico; decidido **não** fazer overclock).
  - 🟩 **USB sem cair com o tablet bloqueado e acordando ao reconectar (Etapa 4, `p10f_v1` + `p10i_v1`, 18/12):** causa raiz 1 (`p10f_v1`, commit `9ed755f`, CI `50220504789`): após hot-plug, o APSD lia `0x02` (`OCP`) com D+ alto e soltava `pm_stay_awake()`; corrigido expondo `usb_udc_any_configured()` (patch `0019`) e checando UDC enumerado no `pmi632_chg_lite.c` (patch `0004`). Causa raiz 2 (`p10i_v1`, commit `1cb03d4`, CI `50340796150`): faltava `enable_irq_wake()` na IRQ `usbin-plugin` (IRQ 41) e um lease temporário de 8 s (`pm_wakeup_event`) ao plugar o cabo, então o tablet voltava para `s2idle` no meio da enumeração. Validado saindo de `s2idle` com tela apagada: `Resume caused by IRQ 41, pmi632-usbin-plugin` → `PC port connected, staying awake` em `440 ms`, `adb` subindo sozinho sem precisar acordar a tela.
  - 🟩 **"Carregando" com corrente negativa na porta do PC:** confirmado esperado na porta USB 2.0 (500 mA): o `pmi632_chg_lite.c` já inverte o sinal (`current_now > 0` carregando, `< 0` descarregando); com tela apagada a bateria sobe normalmente (`78% → 88%` no PC), e com tela acesa o consumo supera 500 mA.
- 🟩 10.2 áudio (Etapa 5):
  - 🟩 **Chiado no primeiro som ao acordar:** diagnóstico comparando `fs18xx.c` com o 4.19 (`fsm_core.c`) concluído; após o fix `ec9cdc3` no `audio_hw_612.c`, Joao confirmou nos alto-falantes (sem fone BT) que o áudio está normal e sem chiado ao acordar.
  - 🟩 **Espiral de XRUN no `AudioOut_D` (`MultiMedia1`, `15–18 kHz` / centenas de `0x10dab`) RESOLVIDA:** causa raiz era `start_threshold = 1 período` no `audio_hw_612.c` (`20 ms` sem margem → XRUN imediato → recuperação interna do `tinyalsa` fechando/reabrindo sessão APR em ~30 ms em loop). Corrigido com `start_threshold = period_size * 2` (commit `ec9cdc3`, CI `50185549774`): verificado ao vivo em 5.094 blocos (~102 s) com **`localSR = 48.001,3 Hz`**, **`Hal write jitter = +0,003 ms`**, **`0` underruns**, **`0` `0x10dab`** durante reprodução contínua (só 1 no `CMD_EOS` ao entrar em standby).
- 🟩 10.3 ZRAM e cartão SD:
  - 🟩 **ZRAM (`lz4`, 50% da RAM, Etapa 1):** configurado e verificado na LineageOS 23.2 (`1315 MB` = 50% dos `2631 MB`, `/sys/block/zram0/comp_algorithm = [lz4]`, `page-cluster = 0`, `init.ramplus.rc` + `fstab.ramplus` editados in-place); `CONFIG_ZRAM_BACKEND_LZ4=y` e `CONFIG_ZRAM_DEF_COMP_LZ4=y` commitados (`1ea59b4`).
  - 🟩 **Cartão SD (`sdhc_2` / `4784000.mmc`, Etapa 3):** nó `&sdhc_2` + L5/L22 + `gpio88` (`GPIO_ACTIVE_HIGH`) commitados (`8764faa`, `p10d_v1` CI `50168664488`). Detectado no boot (`mmcblk1: SA01G 942 MiB`), montado automaticamente pelo `vold` em `/storage/BE6A-236D` (`vfat`), leitura/escrita e **teste de sono de 8h44 (`116` ciclos de `s2idle` na `p10h_v1`, 18/12) aprovados** sem reinício, sem desmontar e com 0 erros no `dmesg`.
- 🟩 **Etapa 8 — Fluidez/GPU (prioridade logo depois do SD):**
  - 🟩 **Kernel `p10e_v1` (commit `5d58ed7`, CI `50176431011`, 0 warnings dtc):** adicionadas `cpu0_opp_table`/`cpu4_opp_table` com `interconnects` CPU→DDR (`RPM_ACTIVE_TAG`, copiando `ddr4-map` stock via `qcom-cpufreq-hw`, mantendo `1b8e300.pmu` como complemento) + piso ativo da GPU em `465 MHz` (faixa `465–950 MHz`, `suspended`/`0` em idle) + `opp-avg-kBps` e topo `7216000`. Validado: `dd bs=1M` a **`595 MB/s`** (`bs=64k` subiu `64–83 → 364 MB/s`), scroll no Configurações caiu para **`0,30%` jank / `p99 = 20 ms` / `+1` missed**.
  - 🟩 **Pilha gráfica `/vendor/build.prop` (editado in-place, backup em `rc_baks\vendor_build.prop.orig`):** `ro.vendor.hwc.use_overlay_planes=1` (`Composition efficiency` até `87,1%` em 1–2 camadas, 0 erros de commit), **UBWC ativado** (`vendor.minigbm.avoid_ubwc=false`, `vendor.gralloc.disable_ubwc=0`, `vendor.display.disable_rotator_ubwc=0`, modifier `0x500000000000001` ativo no DPU/GPU sem glitches; `RE Completion` caiu `11,25 → 6,61 ms`) e `debug.sf.enable_gl_backpressure=0`. Nas animações: `Launcher3` caiu de `34,9% → 12,5%` jank (`0` Missed Vsync, gaveta de apps `46 ms → 17 ms`), `SystemUI` `44,6% → 24,3%` (`p50 34 → 16 ms`), `Settings` `deq>5ms` zerou (`9 → 0`). *(Turnip `skiavkthreaded` testado e revertido: reporta Vulkan `1.0.354`, abaixo de `1.1.0` exigido pelo Android 16 RenderEngine.)*
  - 🟩 **Teste de sono sem cabo (18/12, `04:46 → 13:30`, `8h 44m 16s`, `p10h_v1`):** **0 reinícios**, **`116` suspends OK (`0` falhas de resume)**, bateria `100% → 98%` (`-2%` = **`0,23%/h`**; `charge_counter 7040 → 6913 mAh` = **`14,5 mA`** médios), dentro da meta `0,2–0,5%/h` (logs em `C:\k612\phase10\sleep_{baseline,after}_1812.txt`). Novo teste de sono na **`p10j_v1`** (com `dw9714` + USB wake IRQ 41, `2h 05min` fora do cabo, 18/12): **99,1% dormindo**, descarga **`31,9 mAh`** (~`15,3 mA` / `~0,22%/h`), 29 suspends OK, 0 reboots, e IRQ 41 (`pmi632-usbin-plugin`) acordou direto do `s2idle` ao plugar o cabo.
- 🟩 **Etapa 9 — PIN/TrustZone (`qseecom`, depois da Etapa 8):** levantamento read-only concluído em 17/12 (sem alterações). Gatekeeper (`gatekeeper.mdfpp.so`) e Keymaster Samsung (`android.hardware.keymaster@4.0-service.samsung`, TA `skeymast`) usam `/dev/qseecom` (`libQSEEComAPI.so`), não `/dev/smcinvoke` (usado só por `ssgtzd`). `qseecomd` exige listeners RPMB (`librpmb.so`, `/dev/mmcblk0rpmb` já existe no 6.12), SSD, FS/SFS, GPFile, Time e OPS. O `qcom_qseecom` upstream do 6.12 é só in-kernel (`uefisecapp`), sem `/dev/qseecom` nem listeners; o port do 4.19 (`qseecom.c` ~9,9k linhas + headers ~1,2k) exige trocar ION→dma-buf/CMA, `msm_bus`→interconnect e `scm_call2`→`qcom_scm`/`qcom_tzmem`.
- 🟨 10.4 câmera (Etapa 6):
  - 🟩 **6A (`p10g_v1`, commit `8fc1a18` + `libcamera` `f6ed483`/`d84c51c`, CI `50242847496`):** modo 2×2 binned `1632×1224 @ 30 FPS` + `GROUP_HOLD` (`0x0104`) no `s5k4h7`; HAL `libcamera` atualizado in-place no `/vendor` (0 inodes, backups em `rc_baks\`) corrigindo orientação (`90°`/`270°`), cores (`Awb` + `Ccm` em `uncalibrated.yaml`), ordem `0=Traseira`/`1=Frontal`, `DelayedControls` (`SIGABRT`), travamento de 5 s ao fechar/girar (`close 5260 → 21 ms`), modo Vídeo multi-stream (`PostProcessorYuv`) e compensação AE EV `[-12, 12]`. Gravação de vídeo funcional com encoders `OMX.qcom` 32-bit desativados in-place em `/vendor/etc/media_codecs.xml` + `debug.stagefright.c2inputsurface=-1` persistido no `/vendor/build.prop` *(pendência menor: compilar `mapper@4.0-impl.so` 32-bit para miniaturas no `mediaserver`)*.
  - 🟨 **6B (foco traseiro VCM `dw9714` + `libcamera` patches `0012`–`0015`):**
    - 🟩 Kernel **`p10j_v1`** (commit `60f221d`, CI `50345604037`, **gravado no tablet**): trocou `lens@c` para driver mainline `CONFIG_VIDEO_DW9714=y` / `dongwoon,dw9714` com `vcc-supply = <&cam_vaf>` (GPIO 25, 2,8 V), após teste I2C/óptico comprovar 2 bytes diretos (`80,7 → 129,0 → 136,5 → 70,2`). `v4l-subdev14: dw9714 0-000c` sobe limpo, estaciona em `0x00 0x00` no idle e o sono de `2h 05min` passou sem erros.
    - 🟩 **`libcamera` patches `0012` (`1451be5`/`3d0c380`) + `0013` (`1b4d5fb`) + `0014` (`ad471e5`):** autofoco CDAF silencioso na traseira (rampa de 36 passos no `afMoveLens()`), 4 threads + fast-path `1600×1200` + `shrink_to_fit()` no `DebayerCpu::stop()`, **zoom `1x–4x` funcionando no Aperture** (semeando `ANDROID_SCALER_CROP_REGION` em `requestTemplatePreview()` para o `ZoomRatioMapper` do Android 16), e EV `-12..+12` funcionando (corrigido histograma `(i + 0.5)` + constraints escalados por `exposureCompensation`). Comparação visual `1600×1200` vs `3256×2448` da traseira (`s5k4h7`) confirmou FOV 100% idêntico no modo 2×2 binned (`1632×1224`).
    - 🟩 **`libcamera v6` — patch `0015` + `uncalibrated.yaml` (`97ef329`, CI `50408506199`, INSTALADO IN-PLACE NO `/vendor`, inodes `1382/1385/1386/1395/1429` preservados):**
      - **Cores + contraste:** `blackLevel: 4224`, `colourGains` `[1.35..2.40]`, `Ccm` `1.65/-0.45/-0.20` e `Adjust` default `contrast = 1.12f` (`contrastExp = 1.21`). Validado ao vivo via `cam`: branco neutro (`mean RGB = 68,3 / 68,0 / 68,2`) e cores naturais (removeu o aspecto esverdeado/ciano lavado).
      - **EV rápido + 30 FPS interno:** `kStatPerNumFrames = 2`, `filterExposure speed = 0.70`, e `AeExposureMode` segurando 30 FPS (`33 ms`) até ganho `8×`. Validado ao vivo: degrau `EV 0 → -3.0` convergiu em **3 frames (~100 ms)** mantendo **30 FPS**.
      - **Proporção no `PostProcessorYuv`:** center-crop preservando aspect ratio antes do `libyuv::NV12Scale` em streams de proporção diferente (evita imagem esticada em vídeo/preview).
    - 🟨 **Pendências na 6B:**
      - Confirmar com o Joao no Aperture as cores e velocidade do EV no `v6`.
      - **Resolução da foto salva (`1600×1200` traseira / `1280×960` frontal):** o patch `0002` encoda o JPEG a partir do único stream de Preview do SoftISP para manter 30 FPS no preview (em CPU SoftISP, `3256×2448` na traseira roda a ~6 FPS e `2584×1944` na frontal a ~12 FPS). Se quiser fotos salvas em 8 MP / 5 MP reais, será preciso um caminho dedicado de captura em alta resolução ao disparar o obturador (ou reconfiguração temporária).
  - ⬜ **6C:** detecção no boot da câmera frontal (`Hi-556` `0x28` vs `S5K5E9` `0x559b`).
- 🟩 10.5 KernelSU-Next v3.4.2 embutido; kernel com nome `6.12.97-sm6115-gta4lwifi-g<commit>`; SELinux enforcing na OneUI 9 com todos os HALs do vendor em enforcing, menos o provider da câmera (`tools/selinux/vendor_enforcing_rules.cil`).
- 🟩 10.6 commit do ACK fixado no CI (`f95350d9`), boot de release (`tools/release/mk_release_boot.py`: sem `permissive`, sem `k612.adb`, sem a pausa de 5 s do probe-init e sem log na tela) e PIN que sobrevive ao reinício (driver `grdm`, patch `0024`).
- ⬜ Para depois: câmera em enforcing, gravação de vídeo lenta (ISP por software), detecção da câmera frontal S5K5E9.

### Próximo passo
1. Uso normal por alguns dias na OneUI 9 (reinícios, som, vídeo).
2. Câmera: provider em enforcing e gravação de vídeo.

Ferramentas em `C:\k612\phase10`: `flashtest.ps1` (grava e confere o boot), `stress_run.ps1 -Tag <tag> -Cycles 300` (teste acelerado de sono), `start_soak.sh` e `collect_soak.ps1` (teste longo), `install_lc15_inplace.sh` (instalou `ci_libcamera_v6` in-place no `/vendor`).

### Outras ROMs no 6.12 (só no PC, nada gravado nem testado)
- LineageOS 23.2: imagens em `C:\k612\los232\out` (boot, vendor, odm e product), instruções em `C:\k612\los232\LEIA_ME.md`.
- OneUI 9: vendor em `C:\k612\oneui612\out\vendor_oneui_612.img`, instruções em `C:\k612\oneui612\LEIA_ME.md`, plano em `C:\k612\PLANO_VENDOR_ONEUI.md`. Backup completo da OneUI 9 funcional em `C:\k612\backup_oneui612_1712\`.

### Regras
- Nada de gravar, commit, push, PR ou merge sem o ok do Joao. Avisar no chat antes de cada reinício.
- Não apagar os backups em `C:\k612`.

## Status das fases anteriores
- 🟩 Fase 1: boot mínimo. Kernel 6.12 roda até `/init`, eMMC, cpufreq, watchdog, log na tela (build 7, PR #1).
- 🟩 Fase 2: reguladores + USB/adb + ramdisk Android (PR #2 e PR #3, run29).
  - 🟩 Reguladores do USB (L4 925 mV, L12 1,8 V, L15 3,0 V) + COM7 / shell `k612#` (run17).
  - 🟩 Caminho do eMMC `/sys/devices/platform/soc/4744000.sdhci` + UDC `4e00000.dwc3`.
  - 🟩 Android first stage + `super` (`dm-0..dm-3`) + SELinux + `/data` (`f2fs` + FsCrypt) + APEXes + `Zygote` + HALs.
  - 🟩 **`adb` funcionando no Android 6.12** (`device`, `Linux localhost 6.12.97-gta4lwifi+`, 6,4 MB de `logcat` coletados).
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
- 🟩 Fase 6 CONCLUÍDA em 12/12 e mergeada na `main` (PR #7 `c6fe3d1`, branch `6.12-phase6-battery`): 🟩 6A PMI632 no DT (`a0e9a9f`, CI `48882825907`): ADC lendo `vbat_sns`/`usb_in_v`/`usb_in_i`, hardware carrega no 6.12 (VBAT cai sem cabo e sobe com cabo). 🟩 6B carregador SMB5 só leitura (`pmi632_chg_lite`, patch 0004, CI `48891762928`): Android mostra Carregando e nível estimado pela tensão. Toque duplo para acordar (DT2W) confirmado funcionando no 6.12. Correção: o driver alimenta o watchdog do SMB5 (sem isso a carga parava em ~2 min), commit `566829b`, CI `48914774858`. 🟩 6D: rótulos SELinux do `battery`/`pmi632-usb` no `vendor_sepolicy.cil` + `precompiled_sepolicy` recompilado no tablet, 0 negações do health HAL. 🟩 6C medidor de bateria (contador de carga do QG com o perfil stock Lishen 7040 mAh, commit `edcec6b`, CI `48917467170`): % real, `current_now`, `charge_counter`. Carga rápida na tomada: limite de entrada 1,55 A quando o carregador é DCP, 500 mA no PC (commit `702a0f7`, CI `48920539542`). % guardada na SDAM do QG entre reboots (commit `9e71921`, CI `48921875690`, boot `p6c_v3` gravado). 🟩 RTC do PM6125 (commit `2ba7076`, CI `48926475277`, boot `p6r_v1` gravado): `/dev/rtc0` ativo, `time_daemon` guarda a diferença, hora certa no boot mesmo sem Wi-Fi. 🟩 6A-2 Type-C + OTG (commit `ae12feb`, CI `48928963769`, boot `p6t_v1` gravado): porta Type-C em modo duplo, adb/MTP no PC, pendrive monta pelo OTG (regra do vold no `/vendor/etc/fstab.emmc` trocada de `*.ssusb/*.dwc3` para `*/*.dwc3`). 🟩 Temperatura da bateria pelo termistor (patch 0005 + tabela do stock, commit `9655595`) e proteção térmica do SoC (TSENS + redução de frequência da CPU/GPU, desligamento a 110 °C, commit `8bf604c`), boot `p6th_v1` gravado: bateria 26,2 °C, CPU 44–46 °C. Fica para depois: rótulo SELinux dos nós `wakeupN` do `pmi632-usb`.
- 🟩 Fase 7: áudio, concluída (branch `6.12-phase7-audio`): 🟩 7A ADSP + APR (q6core/q6afe/q6asm/q6adm) + pinos LPASS LPI no DT (patch 0006, CI `49024992625`); 🟩 7B alto-falantes: driver próprio `fs18xx` para os 4 amplificadores FourSemi (patch 0007, CI `49025763849`), placa `gta4lwifi` (sm8250.c) no PRI_MI2S, boot `C:\k612\phase7\boot_los24_612_p7b_v1.img` SHA-256 `309cf656…2d2a` gravado; ADSP ligado no `post-fs-data` pelo `vendor.qti.rmt_storage.rc` (in-place, backup `rc_baks\vendor.qti.rmt_storage.rc.pre7b.bak`); teste `tinyplay` ouvido pelo Joao nos 4 alto-falantes (esquerda/direita, sem chiado; volume baixo no teste); 🟩 7C fone/microfones: WCD9370 em SoundWire (patches 0008 lpasscc-sm6115, 0009 rx-macro sm6115, 0010 nós LPASS rx/tx/va-macro + swr0/swr1; DT do tablet com reset gpio92, L9/L14, micbias 2,4 V, portas TX `<1 2 3 3>` como no stock), boot `C:\k612\phase7\boot_los24_612_p7c_v3.img` SHA-256 `3385a12f…bff1` gravado; os dois SoundWire enumeram, entrada "gta4lwifi Headset Jack" existe, alto-falantes continuam ok; HAL v3 (commit `57c2b50`) grava pelo microfone principal AMIC3 com ganhos do stock +12 dB e manda o som para o fone quando ligado; gravação de voz no Gravador confirmada "normal" pelo Joao; fone P2 sem teste físico (Joao não tem fone com fio); 🟩 7D HAL de áudio próprio `audio_hw_612` (commit `8421162`, CI `49046564751`; legacy audio.primary ARMv7 com tinyalsa, carregado pelo serviço HIDL 6.0 32-bit; instalado in-place em `/vendor/lib/hw/audio.primary.bengal.so`, backup `rc_baks\audio.primary.bengal.so.orig32`): som do Android nos alto-falantes confirmado pelo Joao (Twelve e YouTube no Jelly), volume pelos botões, loop `listAudioPorts failed` sumiu, persiste após reboot.
- 🟩 Fase 8: sensores, concluída (branch `6.12-phase8-sensors`, 13/12): 🟩 8A sensores: `CONFIG_QCOM_FASTRPC=y` (boot `p8a_v1`) + `hexagonrpcd` estático no lugar do `sscrpcd` (arquivos em `/data/vendor/firmware_612/hexagonrpc`, `vendor.sensors.sscrpcd.rc` e rc do HAL de sensores editados in-place, backups `.pre8a.bak` em `C:\k612\lineage24\rc_baks\`). 30 sensores no Android, acelerômetro com valores reais, rotação automática ligada. 🟩 8B rótulos SELinux: todos os wakeup sources como `sysfs_wakeup` (`tools/selinux`, política recompilada no tablet, backups `.pre8b.bak`), 0 negações do `system_suspend`. 🟩 8D sensor de luz STK3329: precisava do LDO L21 2,4 V sempre ligado como no 4.19 (commit `f17ae1f`, boot `p8d_v1`); brilho automático funciona, 32 sensores. As câmeras (8C) viraram a Fase 9.
- 🟩 Fase 9: câmeras, detalhes no fim deste arquivo.

## Pendências do kernel (revisão de 18/12)
- 🟩 Rótulo SELinux dos nós `wakeupN` (Fase 8B, 13/12).
- 🟩 Sono sem cabo e consumo (`p10h_v1`, 18/12): 8h44, 116 suspensões, 0 reinícios, `0,23%/h` (`14,5 mA`).
- 🟩 USB sem cair dormindo e acordando ao reconectar (`p10f_v1` + `p10i_v1`, 18/12).
- 🟩 ZRAM (`lz4`, 50% RAM) e microSD (`sdhc_2`, validado 8h44 dormindo).
- ⬜ Áudio sumiu uma vez no boot (13/12, `p8d_v1`): `va_macro` (a730000) não fez probe; nunca mais repetiu até 18/12.
- ⬜ Capacidade real da bateria (a do tablet não é OEM): medir um ciclo completo e ajustar o `charge_full` se for menor que 7040 mAh.
- ⬜ Tela preta uma única vez no 1º boot da `p6c_v3` (luz acesa, sem imagem), nunca mais repetiu. Logs em `C:\k612\phase6\v3_blackscreen`.
- ⬜ HAL `android.hardware.thermal.IThermal` não declarado no VINTF (a proteção térmica do kernel funciona; só a API térmica do Android fica sem HAL).
- 🟩 KernelSU-Next v3.4.2 integrado (20/12).
- 🟨 EROFS: `CONFIG_EROFS_FS=y` já está no kernel; `/vendor`, `/product` e `/odm` continuam ext4.

## Pontos de atenção
- **`adb root` está ativo** nas Opções do desenvolvedor do LineageOS: dá para gravar `boot.img` direto em `/dev/block/bootdevice/by-name/boot` sem ir ao Recovery.
- **`/vendor` tem apenas ~15 inodes livres** (`df -i`): NÃO criar arquivos extras no `/vendor`, usar `/data/vendor/firmware_612/` e editar arquivos in-place via `dmctl create vendor_rw ...` + `dmctl getpath vendor_rw` + `cat ... > ...` + `drop_caches` (sempre matando processos que mapeiam o `.so` antes de `drop_caches`).
- `ramoops@71300000` usa `ecc-size = <16>` e `mem-type = <0>` (write-combine, evitando Alignment Fault em `/dev/pmsg0`). O `probe-init` copia `/sys/fs/pstore/*` para `cache:/k612/pstore_*.log` a cada boot 6.12.
- MTP + adb funcionando desde a Fase 6 (Type-C em modo duplo). Backup antigo do `persist.sys.usb.config` em `C:\k612\run29\persistent_properties.bak`.
- Para voltar ao normal: gravar `boot_backup.img` e `dtbo_backup.img` (backups em `C:\k612`).

## Fase 9: câmeras (`6.12-phase9-camera`) 🟩

- 🟩 9.1: driver CAMSS do Linux 6.18 compila no 6.12 e sobe no tablet (boot `p9a_v1`).
- 🟩 9.2: T500 não tem PM8008; câmera traseira S5K4H7 responde no CCI 0 com o ID `0x487B` (boot `p9c_v1`, energia pelos GPIO 26/83/93).
- 🟩 9.3: driver V4L2 do S5K4H7 manda 3264x2448 RAW10 a 30 fps; barras de teste e foto real capturadas (boot `p9f_v1`, patch `0015` no clock da câmera).
- 🟩 9.4: câmera frontal é uma Hynix Hi-556 (0x28, MCLK1, gpio66): driver `hi556` + CSIPHY2 (patch `0016`), 2592x1944 a 30 fps capturada (boot `p9j_v1`).
- 🟩 9.5: as duas câmeras no app de câmera do Android: libcamera (pipeline simple + ISP por software) como HAL do provider Samsung da Lineage, preview NV12, foto JPEG, shim de gralloc para o Mesa ler NV12; tudo em `/vendor/lib64/camera` (na LOS 23.2).
