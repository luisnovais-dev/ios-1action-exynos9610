# Drivers necessários para o Motorola One Action (troika)

Análise estática de 2026-12-27 (device tree, fontes, `boot_stock.img`). A tabela é o levantamento de antes dos testes: o
que já foi visto no aparelho está em [PORTAR.md](PORTAR.md), "O que está provado".
Caminhos relativos a `core/`. **K** = `vizPilot/kernel_motorola_exynos9610` (branch `twelve`), ainda não aberto:
caminhos dentro dele a conferir. P0 bloqueia o primeiro boot, P1 iOS utilizável, P2 recursos, P3 adiar.

| Componente | troika | A50 | Driver existente | Situação | Prio. |
|---|---|---|---|---|---|
| Boot shim | ABL Motorola | S-Boot | `devices/a50/soc/shim/` | adaptar | P0 |
| Plataforma do loader (memória, pstore, keep-out, reboot) | 9610 Motorola | 9610 Samsung | `xnuloader/loader.c` | adaptar (criar `troika`) | P0 |
| Framebuffer inicial | HX83112A, vídeo, 1080x2520 | EA8076, comando, 1080x2340 | shim | adaptar | P0 |
| GIC, timer, PSCI, SMP | igual | igual | loader/XNU | 2, 4, 7 e 8 núcleos, carga, vigia e leitura do UFS com 7 no aparelho ([SMP.md](SMP.md)). Padrão: 7 núcleos | P0 |
| Watchdogs | 0x10050000 / 0x10060000 | igual | `shim.c`, `loader.c` | reaproveitar (bit do PMU não confirmado) | P0 |
| Memória RAM (4 GB) | mapa próprio | | `xnuloader/loader.c` | o XNU usa só 2 GB ([log](logs/2026-12-27-primeiro-hello-console.log)); o resto exige mudar o pmap ([CONTINUAR.md](CONTINUAR.md)) | P1 |
| UFS | 0x13520000 | igual | `drivers/storage/hakios.ufshc.c`, `.ufs.c` | leitura, velocidade e autoteste de escrita no aparelho ([UFS.md](UFS.md), [bench](UFS-BENCH-RESULTADOS.md)); falta montar volumes | P0 |
| Teclas | gpa1-5/6/7 | igual | `drivers/input/hakios.exynos_keys.c` | ligado (`exynos_keys=2`), visto no aparelho pelo kernel ([TECLAS.md](TECLAS.md)) | P1 |
| Toque | Himax 0x48, i2c 0x13870000 | Melfas MSS100 | `hakios.melfas_mss100.c` (só o I2C) | `hakios.himax_tp.c`: lê e publica em `/dev/hakios-touch` no aparelho ([TOQUE-TESTE.md](TOQUE-TESTE.md)). Arraste no barramento rápido verificado; faltam os 8% de checksum errado e o iOS receber | P1 |
| GPU | Mali-G72 | igual | `drivers/gpu/hakios.mali.c/.cpp` | testes 1 a 5 passaram: passo 9 de 9, dois jobs a 260 MHz ([GPU.md](GPU.md)). O iOS desenha com ela (CoreAnimation, uma execução). Pendente: subir o clock (`mali_climb`, só compilado) e o [DVFS](GPU-DVFS.md) | P1 |
| PMIC, ACPM, DVFS | S2MPU09 | igual | `drivers/core/hakios.exynos_acpm.c`, `.troika_pm.c` | leitura (`troika_pm=N`) testada no aparelho ([ENERGIA.md](ENERGIA.md)) | P1 |
| Plugin `fvp` | no boot de fábrica | igual (SHA-256 confere) | `tools/a50-fvp.py` | anexa no aparelho; `GET` devolve 0 kHz ([FVP.md](FVP.md)) | P1 |
| Temperatura | TMU 0x10070000 | igual | `drivers/power/hakios.a50_tmu.c` | sensores 0, 1 e 2 lidos no aparelho (o 1 já corrigido, [log](logs/2026-12-27-gpu-9-console.log)); a parada a 85 °C não foi exercitada ([TEMPERATURA.md](TEMPERATURA.md)) | P1 |
| Medidor de bateria | S2MU106, 0x3B em i2c 0x13830000 | SM5713 | `drivers/power/hakios.battery.c/.cpp` | `hakios.s2mu106.c` (só leitura) respondeu no aparelho ([log](logs/2026-12-28-04-bateria-console.log)); ligado por padrão (`s2mu106=1`); não comparado com o Android ([BATERIA.md](BATERIA.md)) | P1 |
| Carga, USB-PD/MUIC | S2MU106 + S2MCS02 | SM5713 | nenhum | escrever | P2 |
| Flip sem tearing | DPU vídeo | comando com TE | `drivers/gpu/hakios.exynos_dpu.c` | adaptado; a sonda passou no aparelho ([log](logs/2026-12-28-14-brilho1-console.log)); flip com algo desenhando não testado ([FLIP.md](FLIP.md)) | P2 |
| Brilho | I2C 0x36 em 0x11D10000 | DCS | `drivers/gpu/hakios.backlight.cpp` (interface) | `hakios.lm36923.c` funciona no aparelho, também pelo controle do iOS (`lcd_bl=3`, [BRILHO-RESULTADOS.md](BRILHO-RESULTADOS.md)) | P2 |
| Wi-Fi / Bluetooth | SCSC | igual | `drivers/wifi/`, `drivers/bluetooth/` | chip e serviço WLAN iniciam (`scsc=3`, [WIFI-BT.md](WIFI-BT.md)); varredura, conexão e Bluetooth não testados | P2 |
| Áudio SoC | ABOX 0x14A50000 | igual | `drivers/audio/hakios.exynos_abox.c` | adaptar rotas | P2 |
| Alto-falante | CS35L41 (SPI) | TFA9872 | só o barramento SPI | escrever, com limite de ganho | P2 |
| Codec | CS47L35 (SPI) | RT5665 | `drivers/audio/hakios.cs47l93.c` | adaptar | P2 |
| Vibração | `aw8695` 0x5A (há também `s2mu106-haptic`) | ERM em gpa2-1 | não serve | escrever | P2 |
| USB (log serial) | dwc3 0x13200000 | igual | `drivers/core/hakios.dwc3.c`, `.exynos_usb.c` | log por serial USB funciona (`usb_gadget=5`, [USB.md](USB.md)) | P2 |
| RTC | SoC / S2MPU09 | igual | `drivers/power/hakios.s2mps18_rtc.c` | adaptar | P3 |
| Lanterna, sensores, câmeras, digital (ET320), NFC, SAR (SX933x), microSD | | | parcial ou nenhum | escrever | P3 |
| Modem (rede celular) | | | nenhum | escrever, como última etapa do port | P4 |
| GNSS, FM | | | nenhum | fora do escopo | P3 |

## Ordem de trabalho (decidida em 2026-12-28)

1. ~~Log por USB~~ feito ([USB.md](USB.md)).
2. ~~Medir a leitura do armazenamento, também com vários núcleos~~ feito ([UFS-BENCH-RESULTADOS.md](UFS-BENCH-RESULTADOS.md)).
3. ~~Primeiro boot do iOS com 1 núcleo~~ iOS iniciou ([IOS-BOOT.md](IOS-BOOT.md)).
   **Próximo:** iOS com 7 núcleos; 8 só se os 7 ficarem estáveis.
4. Depois: carga, alto-falante, vibração, sensores, câmeras e digital.
5. Por último: modem.

A parada a 85 °C fica para conferir no uso real, acompanhando o log e a temperatura.

## Riscos levantados antes do primeiro boot

Tratados: o troika era reconhecido como A50 (framebuffer, pstore e keep-out errados), o framebuffer em 0xED000000
precisava ser confirmado e o kick de tela é de modo comando ([PRIMEIRO-BOOT.md](PRIMEIRO-BOOT.md), [SONDA.md](SONDA.md)).

Continuam valendo:

- Pinos perigosos: `torch=1` (sm5713) aciona gpa1-3, o reset do toque; `vib=1` aciona gpa2-1, o IRQ do S2MU106.
  Não ligar `melfas`, `sm5713`, `ea8076`, `tfa9872`, `rt5665`, `campwr` nem `vib`.
- Armazenamento: a proteção é por lista de proibição e de permissão ([UFS.md](UFS.md)). `system_b` já serve de raiz; falta
  `/var`.

## Não confirmado

SYSMMU, firmware do controlador de toque, vibrador, reboot para recovery pelo PMU, tabelas ASV. Um nó no DT não prova
que o chip está soldado.
