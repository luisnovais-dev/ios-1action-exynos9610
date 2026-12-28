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
| GIC, timer, PSCI, SMP | igual | igual | loader/XNU | 2, 4, 7 e 8 núcleos, carga, vigia e leitura do UFS com 7 no aparelho ([SMP.md](SMP.md)). Padrão: 1 núcleo | P0 |
| Watchdogs | 0x10050000 / 0x10060000 | igual | `shim.c`, `loader.c` | reaproveitar (bit do PMU não confirmado) | P0 |
| Memória RAM (4 GB) | mapa próprio | | `xnuloader/loader.c` | o XNU usa só 2 GB ([log](logs/2026-12-27-primeiro-hello-console.log)); o resto exige mudar o pmap ([CONTINUAR.md](CONTINUAR.md)) | P1 |
| UFS | 0x13520000 | igual | `drivers/storage/hakios.ufshc.c`, `.ufs.c` | leitura e autoteste de escrita no aparelho ([UFS.md](UFS.md)); falta montar volumes e medir | P0 |
| Teclas | gpa1-5/6/7 | igual | `drivers/input/hakios.exynos_keys.c` | ligado (`exynos_keys=2`), visto no aparelho pelo kernel ([TECLAS.md](TECLAS.md)) | P1 |
| Toque | Himax 0x48, i2c 0x13870000 | Melfas MSS100 | `hakios.melfas_mss100.c` (só o I2C) | `hakios.himax_tp.c`: lê e publica em `/dev/hakios-touch` no aparelho ([TOQUE-TESTE.md](TOQUE-TESTE.md)). Falta o arraste no barramento rápido e o iOS receber | P1 |
| GPU | Mali-G72 | igual | `drivers/gpu/hakios.mali.c/.cpp` | testes 1 a 5 passaram: passo 9 de 9, dois jobs a 260 MHz ([GPU.md](GPU.md)). Pendente: desenhar (precisa do iOS) e subir o clock | P1 |
| PMIC, ACPM, DVFS | S2MPU09 | igual | `drivers/core/hakios.exynos_acpm.c`, `.troika_pm.c` | leitura (`troika_pm=N`) testada no aparelho ([ENERGIA.md](ENERGIA.md)) | P1 |
| Plugin `fvp` | no boot de fábrica | igual (SHA-256 confere) | `tools/a50-fvp.py` | anexa no aparelho; `GET` devolve 0 kHz ([FVP.md](FVP.md)) | P1 |
| Temperatura | TMU 0x10070000 | igual | `drivers/power/hakios.a50_tmu.c` | sensores 0, 1 e 2 lidos no aparelho (o 1 já corrigido, [log](logs/2026-12-27-gpu-9-console.log)); a parada a 85 °C não foi exercitada ([TEMPERATURA.md](TEMPERATURA.md)) | P1 |
| Medidor de bateria | S2MU106, 0x3B em i2c 0x13830000 | SM5713 | `drivers/power/hakios.battery.c/.cpp` | `hakios.s2mu106.c` (só leitura): leu uma vez no aparelho; ligado por padrão (`s2mu106=1`) ([BATERIA.md](BATERIA.md)) | P1 |
| Carga, USB-PD/MUIC | S2MU106 + S2MCS02 | SM5713 | nenhum | escrever | P2 |
| Flip sem tearing | DPU vídeo | comando com TE | `drivers/gpu/hakios.exynos_dpu.c` | adaptado, compilado, não testado ([FLIP.md](FLIP.md)) | P2 |
| Brilho | I2C 0x36 em 0x11D10000 | DCS | `drivers/gpu/hakios.backlight.cpp` (interface) | `hakios.lm36923.c`, não testado ([FLIP.md](FLIP.md)); chip LM36923 visto no Android de fábrica ([BRILHO-CHIP.md](BRILHO-CHIP.md)) | P2 |
| Wi-Fi / Bluetooth | SCSC | igual | `drivers/wifi/`, `drivers/bluetooth/` | ligado no kernel (`scsc=N`), não testado ([WIFI-BT.md](WIFI-BT.md)) | P2 |
| Áudio SoC | ABOX 0x14A50000 | igual | `drivers/audio/hakios.exynos_abox.c` | adaptar rotas | P2 |
| Alto-falante | CS35L41 (SPI) | TFA9872 | só o barramento SPI | escrever, com limite de ganho | P2 |
| Codec | CS47L35 (SPI) | RT5665 | `drivers/audio/hakios.cs47l93.c` | adaptar | P2 |
| Vibração | `aw8695` 0x5A (há também `s2mu106-haptic`) | ERM em gpa2-1 | não serve | escrever | P2 |
| USB (log serial) | dwc3 0x13200000 | igual | `drivers/core/hakios.dwc3.c`, `.exynos_usb.c` | adaptado (`usb_gadget=`), não testado ([USB.md](USB.md)) | P2 |
| RTC | SoC / S2MPU09 | igual | `drivers/power/hakios.s2mps18_rtc.c` | adaptar | P3 |
| Lanterna, sensores, câmeras, digital (ET320), NFC, SAR (SX933x), microSD | | | parcial ou nenhum | escrever | P3 |
| Modem (rede celular) | | | nenhum | escrever, como última etapa do port | P4 |
| GNSS, FM | | | nenhum | fora do escopo | P3 |

## Ordem de trabalho (decidida em 2026-12-28)

1. Log por USB ([USB.md](USB.md)): prioridade, porque facilita depurar o iOS.
2. Armazenamento: medir a leitura, também com vários núcleos ([UFS.md](UFS.md)).
3. Primeiro boot do iOS com **1 núcleo** (`cpus=1`), para ter menos variáveis se falhar. Passar a 7 depois.
4. Depois do primeiro boot: carga, alto-falante, vibração, sensores, câmeras e digital.
5. Por último: modem.

A parada a 85 °C fica para conferir no uso real, acompanhando o log e a temperatura.

## Riscos antes do primeiro boot

1. O troika é reconhecido como A50 (`samsung,exynos9610`): framebuffer 0xCA000000 (certo: reserva em 0xEC000000),
   pstore 0xF9D10000 (no troika: 0xF9410000, RAMOOPS.md) e keep-out da Samsung (`modem_if` está em 0xF0000000).
2. O framebuffer não vem nos bootargs. A análise do bootloader (ver DISPLAY.md, branch do painel) indica desenho
   em 0xED000000, passo 4320; falta confirmar no aparelho lendo os registradores do DECON/IDMA.
3. O kick de tela é para modo comando: usar `scion.kick=0` até adaptar.
4. Pinos perigosos: `torch=1` (sm5713) aciona gpa1-3, o reset do toque; `vib=1` aciona gpa2-1, o IRQ do S2MU106.
   Não ligar `melfas`, `sm5713`, `ea8076`, `tfa9872`, `rt5665`, `campwr` nem `vib`.
5. Armazenamento: as listas de proteção já têm as partições do troika e a escrita é por lista de permissão
   ([UFS.md](UFS.md)). Leitura
   ([log](logs/2026-12-27-ufs-b-console.log)) e autoteste de escrita
   ([log](logs/2026-12-27-ufs-escrita-console.log)) passaram no aparelho. Falta montar `system_b` e `/var`.

## Não confirmado

Início do shim pelo bootloader, início do framebuffer e SYSMMU, controlador de toque montado (DT traz Himax 0x48 e
Novatek 0x62) e firmware dele, vibrador, chip de backlight, reboot para recovery pelo PMU,
tabelas ASV. Um nó no DT não prova que o chip está soldado.
