# Primeira imagem completa (2026-12-28)

Junta na mesma imagem o que foi validado em separado. Parâmetros escolhidos pelo mantenedor.

| Item | Argumentos |
|---|---|
| 7 núcleos, clock por carga até 2314/1950 | `cpus=7 bootcpu=4 troika_cpu=4 troika_pm_write=1 troika_cpu_sleep=1` |
| GPU com clock variável até 1053 MHz | `mali=9 mali_troika=1 mali_acpm=1 acpm_soc=9610 troika_pm=2 mali_gov=1 mali_gov_max=1053 mali_uv_most=950000` |
| 4 GB de RAM | `ram_banks=1` |
| `/var` persistente | `ufs_native_ro=0 ufs_native_write=userdata ufs_native_data=1 var_hfs=ufs_userdata_data var_save_ms=0` |
| Toque, brilho, painel, bloqueio em 30 s | `himax=1 himax_div16=1 himax_scale=15 himax_lift=1 lcd_bl=3 hx83112a=2 autolock=30` |
| Wi-Fi | `scsc=6 wifi=1` |
| Volta ao fastboot | `loader_return_after=36000` (600 min) e `restart_to=fastboot` |

Ramdisk: `root-boot-gl.apfs`. O volume do sistema do iOS não mudou. A linha de comando passou do limite antigo, então
`BOOT_LINE_LENGTH` foi de 608 para 1024 no kernel (patch 1526) e no loader, que precisam ser do mesmo commit.
Compilar exige `xnuloader/identity.h` (gerado do seu IPSW) e `drivers/wifi/hakios.scsc_ka.h`, que não vão no git.

**Visto no log do aparelho** (um boot pela RAM): iOS com SpringBoard, `memory 3594 MB, 7 cpu`, `/private/var` de
`userdata`, governador da GPU ligado, governador da CPU com o teto caindo a 75 °C ou mais (pico lido de 81 °C), painel
apagando e o chip Wi-Fi iniciando o serviço WLAN. Nenhum panic nos primeiros 90 s.

Depois, o mantenedor informou que a imagem funcionou na tela ([trecho do log](logs/2026-12-28-imagem-completa-usb.log)).

**Ainda não conferido:** uso longo; 4 GB, GPU e `/var` sob
carga. A temperatura da bateria não é vigiada.

A data (`epoch=`) é a de quando a imagem foi montada: gravada numa partição, o relógio volta a ela a cada boot.

## Gravação no `boot_b` falhou

2026-12-28, de um Mac (fastboot 37.0.3). O `vbmeta_b` com a verificação desativada gravou com `OKAY`. O
`fastboot flash boot_b` com a imagem de 40 923 136 bytes falhou duas vezes: `Sending` com `OKAY` e
`Writing 'boot_b' FAILED (usb_read failed with status e00002ed)`; o bootloader passou a informar
`reason: Last time flashing failed`. Depois da primeira, `fastboot reboot` não iniciou o XNU. **O conteúdo do `boot_b`
é desconhecido** e não deve ser usado; `fastboot boot` e o TWRP do `boot_a` são os caminhos.

Hipótese não testada: as imagens que já gravaram neste aparelho têm 64 MB (o tamanho da partição) e rodapé AVB, e a
nossa não tem nenhum dos dois.
